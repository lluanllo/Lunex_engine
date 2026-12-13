#include "stpch.h"
#include "NgxRuntime.h"
#include "NgxFeature.h"

#include "RHI/Vulkan/VulkanContext.h"
#include "RHI/Vulkan/VulkanExtensionRequests.h"
#include "Log/Log.h"

#ifdef LNX_HAS_DLSS
#include <nvsdk_ngx_vk.h>
#include <nvsdk_ngx_helpers.h>
#include <nvsdk_ngx_defs_dlssd.h>
#endif

#include <algorithm>
#include <filesystem>
#include <vector>

namespace Lunex::RHI::Vk::Ngx {

#ifdef LNX_HAS_DLSS

	namespace {
		// Identifies the engine to NGX (custom engine: any stable GUID of its own)
		constexpr const char* kProjectId = "6f3b1c2e-8d4a-4e1b-9a57-2c4d7e9f1a03";
		constexpr const char* kEngineVersion = "1.0";

		struct State {
			bool Tried = false, Initialized = false, Available = false, Reconstruction = false;
			std::string Status = "DLSS has not been checked yet";
			std::string ReconstructionStatus = "DLSS has not been checked yet";
			NVSDK_NGX_Parameter* Params = nullptr;
			std::vector<NgxFeature*> Features;
			std::wstring DataPath;
		};

		State& S() {
			static State s;
			return s;
		}

		std::string ToUtf8(const wchar_t* text) {
			std::string out;
			for (; text && *text; ++text) out += *text < 128 ? static_cast<char>(*text) : '?';
			return out;
		}

		std::string ResultText(NVSDK_NGX_Result r) { return ToUtf8(GetNGXResultAsString(r)); }

		// Folder NGX writes its logs into
		const wchar_t* DataPath() {
			State& s = S();
			if (s.DataPath.empty()) {
				std::error_code ec;
				std::filesystem::path path = std::filesystem::temp_directory_path(ec) / "Lunex" / "NGX";
				std::filesystem::create_directories(path, ec);
				s.DataPath = path.wstring();
			}
			return s.DataPath.c_str();
		}

		void NGXLog(const char* message, NVSDK_NGX_Logging_Level, NVSDK_NGX_Feature) { LNX_LOG_INFO("[NGX] {0}", message); }

		NVSDK_NGX_FeatureCommonInfo CommonInfo() {
			NVSDK_NGX_FeatureCommonInfo info{};
			// LUNEX_NGX_LOG: NGX's own messages in the engine log
			if (std::getenv("LUNEX_NGX_LOG")) {
				info.LoggingInfo.LoggingCallback = NGXLog;
				info.LoggingInfo.MinimumLoggingLevel = NVSDK_NGX_LOGGING_LEVEL_ON;
			}
			return info;
		}

		NVSDK_NGX_FeatureDiscoveryInfo DiscoveryInfo(const NVSDK_NGX_FeatureCommonInfo& common) {
			NVSDK_NGX_FeatureDiscoveryInfo d{};
			d.SDKVersion = NVSDK_NGX_Version_API;
			d.FeatureID = NVSDK_NGX_Feature_SuperSampling;
			d.Identifier.IdentifierType = NVSDK_NGX_Application_Identifier_Type_Project_Id;
			d.Identifier.v.ProjectDesc.ProjectId = kProjectId;
			d.Identifier.v.ProjectDesc.EngineType = NVSDK_NGX_ENGINE_TYPE_CUSTOM;
			d.Identifier.v.ProjectDesc.EngineVersion = kEngineVersion;
			d.ApplicationDataPath = DataPath();
			d.FeatureInfo = &common;
			return d;
		}

		std::vector<std::string> Names(uint32_t count, const VkExtensionProperties* props) {
			std::vector<std::string> names;
			for (uint32_t i = 0; i < count && props; i++) names.emplace_back(props[i].extensionName);
			return names;
		}

		void Shutdown() {
			State& s = S();
			if (!s.Initialized) return;
			VkDevice device = VulkanContext::Get().GetDevice();
			vkDeviceWaitIdle(device);
			for (NgxFeature* f : std::vector<NgxFeature*>(s.Features)) f->ReleaseNow();
			if (s.Params) NVSDK_NGX_VULKAN_DestroyParameters(s.Params);
			s.Params = nullptr;
			NVSDK_NGX_VULKAN_Shutdown1(device);
			s.Initialized = s.Available = s.Reconstruction = false;
		}

		// After super resolution (ray reconstruction builds on it)
		void CheckRayReconstruction() {
			State& s = S();
			int needsDriver = 0, available = 0, init = 0;
			unsigned int major = 0, minor = 0;
			if (NVSDK_NGX_SUCCEED(NVSDK_NGX_Parameter_GetI(s.Params, NVSDK_NGX_Parameter_SuperSamplingDenoising_NeedsUpdatedDriver, &needsDriver)) && needsDriver) {
				NVSDK_NGX_Parameter_GetUI(s.Params, NVSDK_NGX_Parameter_SuperSamplingDenoising_MinDriverVersionMajor, &major);
				NVSDK_NGX_Parameter_GetUI(s.Params, NVSDK_NGX_Parameter_SuperSamplingDenoising_MinDriverVersionMinor, &minor);
				s.ReconstructionStatus = "DLSS ray reconstruction needs NVIDIA driver " + std::to_string(major) + "." + std::to_string(minor) + " or newer";
			}
			else if (NVSDK_NGX_FAILED(NVSDK_NGX_Parameter_GetI(s.Params, NVSDK_NGX_Parameter_SuperSamplingDenoising_Available, &available)) || !available) {
				NVSDK_NGX_Parameter_GetI(s.Params, NVSDK_NGX_Parameter_SuperSamplingDenoising_FeatureInitResult, &init);
				s.ReconstructionStatus = "DLSS ray reconstruction is not available (" + ResultText(static_cast<NVSDK_NGX_Result>(init)) + "; nvngx_dlssd.dll next to the executable?)";
			}
			else {
				s.Reconstruction = true;
				s.ReconstructionStatus.clear();
				LNX_LOG_INFO("DLSS: ray reconstruction available");
				return;
			}
			LNX_LOG_WARN("DLSS: {0}", s.ReconstructionStatus);
		}

		void Initialize() {
			State& s = S();
			if (s.Tried) return;
			s.Tried = true;
			auto& ctx = VulkanContext::Get();
			if (!VulkanContext::IsActive()) { s.Status = "DLSS needs the Vulkan renderer"; return; }
			for (const char* e : { "VK_NVX_binary_import", "VK_NVX_image_view_handle" })
				if (!ctx.IsDeviceExtensionEnabled(e)) { s.Status = std::string("DLSS needs an NVIDIA RTX GPU (") + e + " missing)"; return; }

			const NVSDK_NGX_FeatureCommonInfo common = CommonInfo();
			NVSDK_NGX_Result r = NVSDK_NGX_VULKAN_Init_with_ProjectID(kProjectId, NVSDK_NGX_ENGINE_TYPE_CUSTOM, kEngineVersion, DataPath(),
				ctx.GetInstance(), ctx.GetPhysicalDevice(), ctx.GetDevice(), vkGetInstanceProcAddr, vkGetDeviceProcAddr, &common);
			if (NVSDK_NGX_FAILED(r)) { s.Status = "NGX could not start: " + ResultText(r); LNX_LOG_WARN("DLSS: {0}", s.Status); return; }
			s.Initialized = true;
			ctx.AddShutdownCallback(Shutdown);

			r = NVSDK_NGX_VULKAN_GetCapabilityParameters(&s.Params);
			if (NVSDK_NGX_FAILED(r) || !s.Params) { s.Status = "NGX gave no parameters: " + ResultText(r); LNX_LOG_WARN("DLSS: {0}", s.Status); return; }
			int needsDriver = 0;
			unsigned int major = 0, minor = 0;
			if (NVSDK_NGX_SUCCEED(NVSDK_NGX_Parameter_GetI(s.Params, NVSDK_NGX_Parameter_SuperSampling_NeedsUpdatedDriver, &needsDriver)) && needsDriver) {
				NVSDK_NGX_Parameter_GetUI(s.Params, NVSDK_NGX_Parameter_SuperSampling_MinDriverVersionMajor, &major);
				NVSDK_NGX_Parameter_GetUI(s.Params, NVSDK_NGX_Parameter_SuperSampling_MinDriverVersionMinor, &minor);
				s.Status = "DLSS needs NVIDIA driver " + std::to_string(major) + "." + std::to_string(minor) + " or newer";
				LNX_LOG_WARN("DLSS: {0}", s.Status);
				return;
			}
			int available = 0;
			NVSDK_NGX_Parameter_GetI(s.Params, NVSDK_NGX_Parameter_SuperSampling_Available, &available);
			if (!available) {
				int init = 0;
				NVSDK_NGX_Parameter_GetI(s.Params, NVSDK_NGX_Parameter_SuperSampling_FeatureInitResult, &init);
				s.Status = "DLSS is not available on this GPU (" + ResultText(static_cast<NVSDK_NGX_Result>(init)) + ")";
				LNX_LOG_WARN("DLSS: {0}", s.Status);
				return;
			}
			s.Available = true;
			s.Status.clear();
			LNX_LOG_INFO("DLSS: super resolution available");
			CheckRayReconstruction();
		}
	}

	void RequestExtensions() {
		VulkanExtensionRequest request;
		request.Module = "DLSS";
		request.Instance = [] {
			const NVSDK_NGX_FeatureCommonInfo common = CommonInfo();
			const NVSDK_NGX_FeatureDiscoveryInfo discovery = DiscoveryInfo(common);
			uint32_t count = 0;
			VkExtensionProperties* props = nullptr;
			if (NVSDK_NGX_FAILED(NVSDK_NGX_VULKAN_GetFeatureInstanceExtensionRequirements(&discovery, &count, &props))) return std::vector<std::string>{};
			return Names(count, props);
		};
		request.Device = [](VkInstance instance, VkPhysicalDevice device) {
			const NVSDK_NGX_FeatureCommonInfo common = CommonInfo();
			const NVSDK_NGX_FeatureDiscoveryInfo discovery = DiscoveryInfo(common);
			uint32_t count = 0;
			VkExtensionProperties* props = nullptr;
			if (NVSDK_NGX_FAILED(NVSDK_NGX_VULKAN_GetFeatureDeviceExtensionRequirements(instance, device, &discovery, &count, &props))) return std::vector<std::string>{};
			return Names(count, props);
		};
		VulkanExtensionRequests::Add(std::move(request));
	}

	bool IsDlssAvailable() {
		Initialize();
		return S().Available;
	}

	const std::string& GetDlssStatus() {
		Initialize();
		return S().Status;
	}

	bool IsRayReconstructionAvailable() {
		Initialize();
		return S().Reconstruction;
	}

	const std::string& GetRayReconstructionStatus() {
		Initialize();
		State& s = S();
		return s.Available ? s.ReconstructionStatus : s.Status;
	}

	bool GetDlssRenderSize(uint32_t displayWidth, uint32_t displayHeight, DlssQuality quality, uint32_t& width, uint32_t& height) {
		width = displayWidth;
		height = displayHeight;
		if (!IsDlssAvailable()) return false;
		if (quality == DlssQuality::DLAA) return true;
		static constexpr NVSDK_NGX_PerfQuality_Value kModes[] = { NVSDK_NGX_PerfQuality_Value_DLAA, NVSDK_NGX_PerfQuality_Value_MaxQuality,
			NVSDK_NGX_PerfQuality_Value_Balanced, NVSDK_NGX_PerfQuality_Value_MaxPerf, NVSDK_NGX_PerfQuality_Value_UltraPerformance };
		unsigned int w = 0, h = 0, maxW = 0, maxH = 0, minW = 0, minH = 0;
		float sharpness = 0.0f;
		const NVSDK_NGX_Result r = NGX_DLSS_GET_OPTIMAL_SETTINGS(S().Params, displayWidth, displayHeight, kModes[static_cast<int>(quality)], &w, &h, &maxW, &maxH, &minW, &minH, &sharpness);
		if (NVSDK_NGX_FAILED(r) || w == 0 || h == 0) return false;
		width = w;
		height = h;
		return true;
	}

	namespace Detail {
		NVSDK_NGX_Parameter* Parameters() { return S().Params; }
		bool IsRunning() { return S().Initialized; }
		void Track(NgxFeature* feature) { S().Features.push_back(feature); }
		void Untrack(NgxFeature* feature) {
			auto& f = S().Features;
			f.erase(std::remove(f.begin(), f.end(), feature), f.end());
		}
	}

#else

	void RequestExtensions() {}
	bool IsDlssAvailable() { return false; }
	const std::string& GetDlssStatus() {
		static const std::string s = "This build has no DLSS (run scripts/DLSS.py and regenerate the projects)";
		return s;
	}
	bool IsRayReconstructionAvailable() { return false; }
	const std::string& GetRayReconstructionStatus() { return GetDlssStatus(); }
	bool GetDlssRenderSize(uint32_t displayWidth, uint32_t displayHeight, DlssQuality, uint32_t& width, uint32_t& height) {
		width = displayWidth;
		height = displayHeight;
		return false;
	}
	namespace Detail {
		NVSDK_NGX_Parameter* Parameters() { return nullptr; }
		bool IsRunning() { return false; }
		void Track(NgxFeature*) {}
		void Untrack(NgxFeature*) {}
	}

#endif

}
