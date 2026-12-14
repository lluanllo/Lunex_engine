#include "stpch.h"
#include "FrameGeneration.h"
#include "FrameGenerationHooks.h"

#include "Log/Log.h"

namespace Lunex::RHI::Vk {

	static bool s_Requested = false;

	void FrameGeneration::Request(bool wanted) { s_Requested = wanted; }
	bool FrameGeneration::IsRequested() { return s_Requested; }
#ifdef LNX_HAS_STREAMLINE
	bool FrameGeneration::IsBuilt() { return true; }
#else
	bool FrameGeneration::IsBuilt() { return false; }
#endif

}

#ifndef LNX_HAS_STREAMLINE

namespace Lunex::RHI::Vk {

	static const std::string s_NotBuilt = "the engine was built without NVIDIA Streamline (scripts/Streamline.py)";
	bool FrameGenerationHooks::Load() {
		if (s_Requested) LNX_LOG_WARN("DLSS Frame Generation: {0}", s_NotBuilt);
		return false;
	}
	bool FrameGenerationHooks::IsLoaded() { return false; }
	std::vector<std::string> FrameGenerationHooks::InstanceExtensions() { return {}; }
	FrameGenerationHooks::DeviceNeeds FrameGenerationHooks::DeviceRequirements() { return {}; }
	void FrameGenerationHooks::EnableFeatures(const DeviceNeeds&, VkPhysicalDeviceVulkan12Features&, VkPhysicalDeviceVulkan13Features&,
		const VkPhysicalDeviceVulkan12Features&, const VkPhysicalDeviceVulkan13Features&) {}
	bool FrameGenerationHooks::AttachDevice(const DeviceInfo&) { return false; }
	const FrameGenerationHooks::Proxies& FrameGenerationHooks::GetProxies() { static Proxies none; return none; }
	PFN_vkVoidFunction FrameGenerationHooks::InstanceProc(VkInstance, const char*) { return nullptr; }
	void FrameGenerationHooks::BeginFrame() {}
	void FrameGeneration::Mark(Marker) {}
	void FrameGenerationHooks::OnSwapchainRecreated() {}
	void FrameGenerationHooks::Shutdown() {}
	bool FrameGeneration::IsAvailable() { return false; }
	void FrameGeneration::SetEnabled(bool) {}
	bool FrameGeneration::IsEnabled() { return false; }
	const std::string& FrameGeneration::GetUnavailableReason() { return s_NotBuilt; }
	uint32_t FrameGeneration::GetMultiplier() { return 1; }
	float FrameGeneration::GetPresentedFps() { return 0.0f; }
	void FrameGeneration::TagFrame(const FrameInputs&) {}

}

#else

#include "RHI/Vulkan/VulkanContext.h"
#include "RHI/Vulkan/VulkanTexture.h"

#include <GLFW/glfw3.h>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>

#include <sl.h>
#include <sl_dlss_g.h>
#include <sl_reflex.h>
#include <sl_pcl.h>
#include <sl_helpers_vk.h>
#include <sl_security.h>   // defines its functions: included by this file only
#pragma comment(lib, "wintrust.lib")
#pragma comment(lib, "crypt32.lib")

#include <chrono>
#include <cstring>
#include <filesystem>
#include <memory>

namespace Lunex::RHI::Vk {

	namespace {

		// sl.interposer.dll is loaded by hand (Vulkan: linking it would route every call through it)
		struct Api {
			HMODULE Module = nullptr;
			PFun_slInit* Init = nullptr;
			PFun_slShutdown* Shutdown = nullptr;
			PFun_slIsFeatureSupported* IsFeatureSupported = nullptr;
			PFun_slGetFeatureRequirements* GetFeatureRequirements = nullptr;
			PFun_slSetVulkanInfo* SetVulkanInfo = nullptr;
			PFun_slSetTagForFrame* SetTagForFrame = nullptr;
			PFun_slSetConstants* SetConstants = nullptr;
			PFun_slGetFeatureFunction* GetFeatureFunction = nullptr;
			PFun_slGetNewFrameToken* GetNewFrameToken = nullptr;
			PFN_vkGetInstanceProcAddr GetInstanceProcAddr = nullptr;
			PFN_vkGetDeviceProcAddr GetDeviceProcAddr = nullptr;
			// Of the features, once the device is known
			PFun_slDLSSGSetOptions* DLSSGSetOptions = nullptr;
			PFun_slDLSSGGetState* DLSSGGetState = nullptr;
			PFun_slReflexSetOptions* ReflexSetOptions = nullptr;
			PFun_slReflexSleep* ReflexSleep = nullptr;
			PFun_slPCLSetMarker* PCLSetMarker = nullptr;
		};

		struct State {
			Api Sl;
			bool Loaded = false, Attached = false, Available = false;
			bool Enabled = true;          // what the game wants (on by default once requested)
			bool OptionsDirty = true;
			uint32_t PauseFrames = 0;     // off for a few frames around a swapchain change
			bool NeedReset = true;
			std::string Unavailable = "not requested";
			FrameGenerationHooks::Proxies Proxies;
			sl::FrameToken* Token = nullptr;
			bool SimulationEnded = false;
			// Previous camera, for the clip-to-previous-clip matrix
			bool HasPrevious = false;
			glm::mat4 PrevViewProj{ 1.0f };
			// The inputs in the window's row order (the renderer's are bottom-up)
			std::unique_ptr<VulkanTexture2D> Color, Depth, Motion;
			// Presented frames per second
			std::chrono::steady_clock::time_point Since = std::chrono::steady_clock::now();
			float PresentedFps = 0.0f;
			uint32_t RenderedSince = 0;
			bool StatusLogged = false;
		};
		State s;

		const sl::ViewportHandle kViewport{ 0 };

		void SlLog(sl::LogType type, const char* message) {
			std::string text = message ? message : "";
			while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) text.pop_back();
			if (type == sl::LogType::eError) LNX_LOG_ERROR("[Streamline] {0}", text);
			else if (type == sl::LogType::eWarn) LNX_LOG_WARN("[Streamline] {0}", text);
			else if (std::getenv("LUNEX_SL_VERBOSE")) LNX_LOG_INFO("[Streamline] {0}", text);
		}

		std::filesystem::path ExecutableFolder() {
			wchar_t path[MAX_PATH] = {};
			GetModuleFileNameW(nullptr, path, MAX_PATH);
			return std::filesystem::path(path).parent_path();
		}

		template<typename T> bool Resolve(T*& out, const char* name) {
			out = reinterpret_cast<T*>(GetProcAddress(s.Sl.Module, name));
			if (!out) LNX_LOG_WARN("DLSS Frame Generation: sl.interposer.dll has no {0}", name);
			return out != nullptr;
		}

		template<typename T> bool Feature(sl::Feature feature, T*& out, const char* name) {
			void* fn = nullptr;
			if (s.Sl.GetFeatureFunction(feature, name, fn) != sl::Result::eOk || !fn) {
				LNX_LOG_WARN("DLSS Frame Generation: Streamline has no {0}", name);
				return false;
			}
			out = reinterpret_cast<T*>(fn);
			return true;
		}

		void Unavailable(const std::string& why) {
			s.Available = false;
			s.Unavailable = why;
			LNX_LOG_WARN("DLSS Frame Generation unavailable: {0}", why);
		}

		sl::float4x4 ToSl(const glm::mat4& m) {
			// Streamline's matrices are row major for row vectors: the transpose of glm's, which
			// stored column by column gives exactly its rows
			sl::float4x4 r;
			for (int i = 0; i < 4; i++) r.row[i] = sl::float4(m[i].x, m[i].y, m[i].z, m[i].w);
			return r;
		}

		sl::float3 ToSl(const glm::vec3& v) { return sl::float3(v.x, v.y, v.z); }

		bool SizeIs(const std::unique_ptr<VulkanTexture2D>& t, uint32_t w, uint32_t h) {
			return t && t->GetWidth() == w && t->GetHeight() == h;
		}

		// `src` turned upside down into `dst` (the window's row order)
		void FlipCopy(VkCommandBuffer cmd, const VulkanTexture2D& src, VulkanTexture2D& dst, bool depth) {
			const VkImageLayout before = src.GetLayout();
			src.Transition(cmd, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
			dst.Transition(cmd, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
			const VkImageAspectFlags aspect = depth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT;
			VkImageBlit blit{};
			blit.srcSubresource = { aspect, 0, 0, 1 };
			blit.srcOffsets[1] = { static_cast<int32_t>(src.GetWidth()), static_cast<int32_t>(src.GetHeight()), 1 };
			blit.dstSubresource = { aspect, 0, 0, 1 };
			blit.dstOffsets[0] = { 0, static_cast<int32_t>(dst.GetHeight()), 0 };
			blit.dstOffsets[1] = { static_cast<int32_t>(dst.GetWidth()), 0, 1 };
			vkCmdBlitImage(cmd, src.GetImage(), VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, dst.GetImage(), VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit,
				depth ? VK_FILTER_NEAREST : VK_FILTER_LINEAR);
			// The renderer's passes expect their images as they left them
			if (before != VK_IMAGE_LAYOUT_UNDEFINED) src.Transition(cmd, before);
			dst.Transition(cmd, depth ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		}

		sl::Resource Describe(const VulkanTexture2D& t, VkImageUsageFlags usage) {
			sl::Resource r(sl::ResourceType::eTex2d, reinterpret_cast<void*>(t.GetImage()), nullptr, reinterpret_cast<void*>(t.GetView()),
				static_cast<uint32_t>(t.GetLayout()));
			r.width = t.GetWidth();
			r.height = t.GetHeight();
			r.nativeFormat = static_cast<uint32_t>(t.GetVkFormat());
			r.mipLevels = 1;
			r.arrayLayers = 1;
			r.flags = 0;
			r.usage = usage;
			return r;
		}

		void ApplyOptions() {
			if (!s.Available || !s.Sl.DLSSGSetOptions) return;
			sl::DLSSGOptions options;
			options.mode = s.Enabled && s.PauseFrames == 0 ? sl::DLSSGMode::eOn : sl::DLSSGMode::eOff;
			options.numFramesToGenerate = 1;
			options.onErrorCallback = nullptr;
			if (s.Sl.DLSSGSetOptions(kViewport, options) != sl::Result::eOk) LNX_LOG_WARN("DLSS Frame Generation: slDLSSGSetOptions failed");
			s.OptionsDirty = false;
		}
	}

	bool FrameGenerationHooks::Load() {
		if (!s_Requested || s.Loaded) return s.Loaded;
		const std::filesystem::path folder = ExecutableFolder();
		const std::filesystem::path interposer = folder / "sl.interposer.dll";
		if (!std::filesystem::exists(interposer)) { Unavailable("sl.interposer.dll is not next to the executable"); return false; }
		// Only a library signed by NVIDIA (it loads the other plugins)
		if (!sl::security::verifyEmbeddedSignature(interposer.wstring().c_str())) { Unavailable("sl.interposer.dll is not signed by NVIDIA"); return false; }
		s.Sl.Module = LoadLibraryExW(interposer.wstring().c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
		if (!s.Sl.Module) { Unavailable("sl.interposer.dll could not be loaded"); return false; }
		bool ok = Resolve(s.Sl.Init, "slInit") && Resolve(s.Sl.Shutdown, "slShutdown") && Resolve(s.Sl.IsFeatureSupported, "slIsFeatureSupported") &&
			Resolve(s.Sl.GetFeatureRequirements, "slGetFeatureRequirements") && Resolve(s.Sl.SetVulkanInfo, "slSetVulkanInfo") &&
			Resolve(s.Sl.SetTagForFrame, "slSetTagForFrame") && Resolve(s.Sl.SetConstants, "slSetConstants") &&
			Resolve(s.Sl.GetFeatureFunction, "slGetFeatureFunction") && Resolve(s.Sl.GetNewFrameToken, "slGetNewFrameToken");
		s.Sl.GetInstanceProcAddr = reinterpret_cast<PFN_vkGetInstanceProcAddr>(GetProcAddress(s.Sl.Module, "vkGetInstanceProcAddr"));
		s.Sl.GetDeviceProcAddr = reinterpret_cast<PFN_vkGetDeviceProcAddr>(GetProcAddress(s.Sl.Module, "vkGetDeviceProcAddr"));
		if (!ok || !s.Sl.GetInstanceProcAddr || !s.Sl.GetDeviceProcAddr) {
			FreeLibrary(s.Sl.Module);
			s.Sl = {};
			Unavailable("sl.interposer.dll is not the expected version");
			return false;
		}

		static const sl::Feature features[] = { sl::kFeatureDLSS_G, sl::kFeatureReflex, sl::kFeaturePCL };
		static std::wstring pluginFolder;
		static const wchar_t* pluginPaths[1];
		pluginFolder = folder.wstring();
		pluginPaths[0] = pluginFolder.c_str();
		static std::wstring logFolder;
		sl::Preferences prefs;
		prefs.showConsole = false;
		prefs.logLevel = std::getenv("LUNEX_SL_VERBOSE") ? sl::LogLevel::eVerbose : sl::LogLevel::eDefault;
		prefs.pathsToPlugins = pluginPaths;
		prefs.numPathsToPlugins = 1;
		if (const char* logs = std::getenv("LUNEX_SL_LOG")) { logFolder = std::filesystem::path(logs).wstring(); prefs.pathToLogsAndData = logFolder.c_str(); }
		prefs.logMessageCallback = SlLog;
		// Manual hooking; no plugins downloaded at run time (the ones shipped with the game are used)
		prefs.flags = sl::PreferenceFlags::eDisableCLStateTracking | sl::PreferenceFlags::eUseManualHooking | sl::PreferenceFlags::eUseFrameBasedResourceTagging;
		prefs.featuresToLoad = features;
		prefs.numFeaturesToLoad = static_cast<uint32_t>(std::size(features));
		prefs.engine = sl::EngineType::eCustom;
		prefs.engineVersion = "Lunex";
		prefs.projectId = "4c756e65-7845-6e67-696e-654c4e584647";
		prefs.renderAPI = sl::RenderAPI::eVulkan;
		const sl::Result r = s.Sl.Init(prefs, sl::kSDKVersion);
		if (r != sl::Result::eOk) {
			FreeLibrary(s.Sl.Module);
			s.Sl = {};
			Unavailable("slInit failed (" + std::to_string(static_cast<int>(r)) + ")");
			return false;
		}
		s.Loaded = true;
		s.Unavailable = "the Vulkan device was not created yet";
		LNX_LOG_INFO("DLSS Frame Generation: Streamline {0}.{1}.{2} loaded", SL_VERSION_MAJOR, SL_VERSION_MINOR, SL_VERSION_PATCH);
		return true;
	}

	bool FrameGenerationHooks::IsLoaded() { return s.Loaded; }

	std::vector<std::string> FrameGenerationHooks::InstanceExtensions() {
		std::vector<std::string> out;
		if (!s.Loaded) return out;
		for (sl::Feature f : { sl::kFeatureDLSS_G, sl::kFeatureReflex, sl::kFeaturePCL }) {
			sl::FeatureRequirements req;
			if (s.Sl.GetFeatureRequirements(f, req) != sl::Result::eOk) continue;
			for (uint32_t i = 0; i < req.vkNumInstanceExtensions; i++) out.emplace_back(req.vkInstanceExtensions[i]);
		}
		return out;
	}

	FrameGenerationHooks::DeviceNeeds FrameGenerationHooks::DeviceRequirements() {
		DeviceNeeds needs;
		if (!s.Loaded) return needs;
		for (sl::Feature f : { sl::kFeatureDLSS_G, sl::kFeatureReflex, sl::kFeaturePCL }) {
			sl::FeatureRequirements req;
			if (s.Sl.GetFeatureRequirements(f, req) != sl::Result::eOk) continue;
			for (uint32_t i = 0; i < req.vkNumDeviceExtensions; i++) needs.Extensions.emplace_back(req.vkDeviceExtensions[i]);
			for (uint32_t i = 0; i < req.vkNumFeatures12; i++) needs.Features12.push_back(req.vkFeatures12[i]);
			for (uint32_t i = 0; i < req.vkNumFeatures13; i++) needs.Features13.push_back(req.vkFeatures13[i]);
			needs.GraphicsQueues += req.vkNumGraphicsQueuesRequired;
			needs.ComputeQueues += req.vkNumComputeQueuesRequired;
			needs.OpticalFlowQueues += req.vkNumOpticalFlowQueuesRequired;
			if (static_cast<uint32_t>(req.flags) & static_cast<uint32_t>(sl::FeatureRequirementFlags::eVSyncOffRequired)) needs.VSyncOff = true;
		}
		return needs;
	}

	void FrameGenerationHooks::EnableFeatures(const DeviceNeeds& needs, VkPhysicalDeviceVulkan12Features& v12, VkPhysicalDeviceVulkan13Features& v13,
		const VkPhysicalDeviceVulkan12Features& supported12, const VkPhysicalDeviceVulkan13Features& supported13) {
		VkPhysicalDeviceVulkan12Features want12 = sl::getVkPhysicalDeviceVulkan12Features(static_cast<uint32_t>(needs.Features12.size()),
			const_cast<const char**>(needs.Features12.data()));
		VkPhysicalDeviceVulkan13Features want13 = sl::getVkPhysicalDeviceVulkan13Features(static_cast<uint32_t>(needs.Features13.size()),
			const_cast<const char**>(needs.Features13.data()));
		// What the engine already turned on stays; the merge keeps only what the GPU supports
		void* next12 = v12.pNext;
		void* next13 = v13.pNext;
		sl::getMergedSupportedVkPhysicalDeviceVulkanFeatures(reinterpret_cast<VkBaseOutStructure*>(&v12), reinterpret_cast<const VkBaseOutStructure*>(&want12),
			reinterpret_cast<const VkBaseOutStructure*>(&supported12));
		sl::getMergedSupportedVkPhysicalDeviceVulkanFeatures(reinterpret_cast<VkBaseOutStructure*>(&v13), reinterpret_cast<const VkBaseOutStructure*>(&want13),
			reinterpret_cast<const VkBaseOutStructure*>(&supported13));
		v12.pNext = next12;
		v13.pNext = next13;
	}

	bool FrameGenerationHooks::AttachDevice(const DeviceInfo& info) {
		if (!s.Loaded) return false;
		sl::VulkanInfo vk;
		vk.instance = info.Instance;
		vk.physicalDevice = info.PhysicalDevice;
		vk.device = info.Device;
		vk.graphicsQueueFamily = info.GraphicsFamily;
		vk.graphicsQueueIndex = info.GraphicsIndex;
		vk.computeQueueFamily = info.ComputeFamily;
		vk.computeQueueIndex = info.ComputeIndex;
		vk.opticalFlowQueueFamily = info.OpticalFlowFamily;
		vk.opticalFlowQueueIndex = info.OpticalFlowIndex;
		vk.useNativeOpticalFlowMode = info.NativeOpticalFlow;
		if (s.Sl.SetVulkanInfo(vk) != sl::Result::eOk) { Unavailable("slSetVulkanInfo failed"); return false; }
		s.Attached = true;

		// The calls Streamline sits in
		auto device = [&](const char* name) { return s.Sl.GetDeviceProcAddr(info.Device, name); };
		auto instance = [&](const char* name) { return s.Sl.GetInstanceProcAddr(info.Instance, name); };
		Proxies& p = s.Proxies;
		p.CreateSwapchain = reinterpret_cast<PFN_vkCreateSwapchainKHR>(device("vkCreateSwapchainKHR"));
		p.DestroySwapchain = reinterpret_cast<PFN_vkDestroySwapchainKHR>(device("vkDestroySwapchainKHR"));
		p.GetSwapchainImages = reinterpret_cast<PFN_vkGetSwapchainImagesKHR>(device("vkGetSwapchainImagesKHR"));
		p.AcquireNextImage = reinterpret_cast<PFN_vkAcquireNextImageKHR>(device("vkAcquireNextImageKHR"));
		p.QueuePresent = reinterpret_cast<PFN_vkQueuePresentKHR>(device("vkQueuePresentKHR"));
		p.DeviceWaitIdle = reinterpret_cast<PFN_vkDeviceWaitIdle>(device("vkDeviceWaitIdle"));
		p.DestroySurface = reinterpret_cast<PFN_vkDestroySurfaceKHR>(instance("vkDestroySurfaceKHR"));

		sl::AdapterInfo adapter;
		adapter.vkPhysicalDevice = info.PhysicalDevice;
		const sl::Result supported = s.Sl.IsFeatureSupported(sl::kFeatureDLSS_G, adapter);
		if (supported != sl::Result::eOk) {
			const char* why = supported == sl::Result::eErrorOSDisabledHWS ? "hardware-accelerated GPU scheduling is off in Windows (Settings > Display > Graphics)"
				: supported == sl::Result::eErrorAdapterNotSupported ? "this GPU does not support it (GeForce RTX 40 or newer)"
				: supported == sl::Result::eErrorDriverOutOfDate ? "the NVIDIA driver is too old"
				: supported == sl::Result::eErrorOSOutOfDate ? "Windows is too old"
				: "not supported here";
			Unavailable(std::string(why) + " (" + std::to_string(static_cast<int>(supported)) + ")");
			return false;
		}
		bool ok = Feature(sl::kFeatureDLSS_G, s.Sl.DLSSGSetOptions, "slDLSSGSetOptions") && Feature(sl::kFeatureDLSS_G, s.Sl.DLSSGGetState, "slDLSSGGetState") &&
			Feature(sl::kFeatureReflex, s.Sl.ReflexSetOptions, "slReflexSetOptions") && Feature(sl::kFeatureReflex, s.Sl.ReflexSleep, "slReflexSleep") &&
			Feature(sl::kFeaturePCL, s.Sl.PCLSetMarker, "slPCLSetMarker");
		if (!ok) { Unavailable("Streamline's plugins are incomplete"); return false; }
		// Frame generation needs Reflex on
		sl::ReflexOptions reflex;
		reflex.mode = sl::ReflexMode::eLowLatency;
		if (s.Sl.ReflexSetOptions(reflex) != sl::Result::eOk) LNX_LOG_WARN("DLSS Frame Generation: Reflex could not be turned on");
		s.Available = true;
		s.Unavailable.clear();
		s.OptionsDirty = true;
		LNX_LOG_INFO("DLSS Frame Generation available{0}", info.NativeOpticalFlow ? " (native optical flow)" : "");
		return true;
	}

	const FrameGenerationHooks::Proxies& FrameGenerationHooks::GetProxies() {
		static Proxies none;
		return s.Attached ? s.Proxies : none;
	}

	PFN_vkVoidFunction FrameGenerationHooks::InstanceProc(VkInstance instance, const char* name) {
		return s.Loaded ? s.Sl.GetInstanceProcAddr(instance, name) : nullptr;
	}

	void FrameGenerationHooks::BeginFrame() {
		if (!s.Available) return;
		s.Token = nullptr;
		if (s.Sl.GetNewFrameToken(s.Token, nullptr) != sl::Result::eOk || !s.Token) return;
		s.Sl.ReflexSleep(*s.Token);
		s.Sl.PCLSetMarker(sl::PCLMarker::eSimulationStart, *s.Token);
		s.SimulationEnded = false;
		if (s.PauseFrames > 0 && --s.PauseFrames == 0) { s.OptionsDirty = true; s.NeedReset = true; }
		if (s.OptionsDirty) ApplyOptions();

		// Presented frames per second (Streamline counts the frames shown per rendered frame), and
		// why it does not generate (once)
		s.RenderedSince++;
		const auto now = std::chrono::steady_clock::now();
		const float seconds = std::chrono::duration<float>(now - s.Since).count();
		if (seconds >= 0.5f) {
			sl::DLSSGState state;
			uint32_t perFrame = 1;
			if (s.Sl.DLSSGGetState(kViewport, state, nullptr) == sl::Result::eOk) {
				perFrame = std::max(1u, state.numFramesActuallyPresented);
				if (state.status != sl::DLSSGStatus::eOk && !s.StatusLogged && s.Enabled) {
					LNX_LOG_WARN("DLSS Frame Generation status {0}", static_cast<uint32_t>(state.status));
					s.StatusLogged = true;
				}
			}
			s.PresentedFps = static_cast<float>(s.RenderedSince * perFrame) / seconds;
			s.RenderedSince = 0;
			s.Since = now;
		}
	}

	void FrameGeneration::Mark(Marker marker) {
		if (!s.Available || !s.Token) return;
		sl::PCLMarker m = sl::PCLMarker::eSimulationEnd;
		switch (marker) {
			case Marker::SimulationEnd: if (s.SimulationEnded) return; s.SimulationEnded = true; m = sl::PCLMarker::eSimulationEnd; break;
			case Marker::RenderSubmitStart: m = sl::PCLMarker::eRenderSubmitStart; break;
			case Marker::RenderSubmitEnd: m = sl::PCLMarker::eRenderSubmitEnd; break;
			case Marker::PresentStart: m = sl::PCLMarker::ePresentStart; break;
			case Marker::PresentEnd: m = sl::PCLMarker::ePresentEnd; break;
		}
		s.Sl.PCLSetMarker(m, *s.Token);
	}

	void FrameGenerationHooks::OnSwapchainRecreated() {
		if (!s.Available) return;
		// Off while the window changes, back on a few frames later
		s.PauseFrames = 3;
		ApplyOptions();
	}

	void FrameGenerationHooks::Shutdown() {
		if (!s.Loaded) return;
		s.Color.reset();
		s.Depth.reset();
		s.Motion.reset();
		s.Sl.Shutdown();
		s.Loaded = s.Attached = s.Available = false;
		s.Proxies = {};
		s.Unavailable = "shut down";
	}

	bool FrameGeneration::IsAvailable() { return s.Available; }

	void FrameGeneration::SetEnabled(bool enabled) {
		if (s.Enabled == enabled) return;
		s.Enabled = enabled;
		s.OptionsDirty = true;
		s.NeedReset = true;
		s.StatusLogged = false;
		if (s.Available) LNX_LOG_INFO("DLSS Frame Generation {0}", enabled ? "on" : "off");
	}

	bool FrameGeneration::IsEnabled() { return s.Available && s.Enabled; }
	const std::string& FrameGeneration::GetUnavailableReason() { return s.Unavailable; }
	uint32_t FrameGeneration::GetMultiplier() { return IsEnabled() && s.PauseFrames == 0 ? 2u : 1u; }
	float FrameGeneration::GetPresentedFps() { return s.PresentedFps; }

	void FrameGeneration::TagFrame(const FrameInputs& in) {
		const VkCommandBuffer cmd = VulkanContext::Get().GetCommandBuffer();
		if (!s.Available || !s.Token || !in.Color || !in.Depth || !in.Motion) return;
		Mark(Marker::SimulationEnd);
		const uint32_t w = in.Color->GetWidth(), h = in.Color->GetHeight();
		if (!SizeIs(s.Color, w, h)) {
			s.Color = std::make_unique<VulkanTexture2D>(RHI::TextureDesc::RenderTarget(w, h, RHI::TextureFormat::RGBA8));
			s.Depth = std::make_unique<VulkanTexture2D>(RHI::TextureDesc::RenderTarget(w, h, RHI::TextureFormat::Depth32F));
			s.Motion = std::make_unique<VulkanTexture2D>(RHI::TextureDesc::RenderTarget(w, h, RHI::TextureFormat::RG16F));
			s.NeedReset = true;
		}
		FlipCopy(cmd, *in.Color, *s.Color, false);
		FlipCopy(cmd, *in.Depth, *s.Depth, true);
		if (in.CameraMotionOnly) {
			s.Motion->Transition(cmd, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
			const VkClearColorValue zero{};
			const VkImageSubresourceRange range{ VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
			vkCmdClearColorImage(cmd, s.Motion->GetImage(), VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &zero, 1, &range);
			s.Motion->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		}
		else FlipCopy(cmd, *in.Motion, *s.Motion, false);

		const VkImageUsageFlags color = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
		const VkImageUsageFlags depth = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
		sl::Resource hudless = Describe(*s.Color, color);
		sl::Resource depthRes = Describe(*s.Depth, depth);
		sl::Resource motion = Describe(*s.Motion, color);
		const sl::Extent extent{ 0, 0, w, h };
		const sl::ResourceTag tags[] = {
			sl::ResourceTag(&depthRes, sl::kBufferTypeDepth, sl::ResourceLifecycle::eValidUntilPresent, &extent),
			sl::ResourceTag(&motion, sl::kBufferTypeMotionVectors, sl::ResourceLifecycle::eValidUntilPresent, &extent),
			sl::ResourceTag(&hudless, sl::kBufferTypeHUDLessColor, sl::ResourceLifecycle::eValidUntilPresent, &extent),
		};
		s.Sl.SetTagForFrame(*s.Token, kViewport, tags, static_cast<uint32_t>(std::size(tags)), reinterpret_cast<sl::CommandBuffer*>(cmd));

		// Camera. The flipped images follow D3D's convention for GL's clip space (+y up = the top
		// row); depth is GL's z remapped to 0..1 as the depth buffer stores it.
		glm::mat4 toDepth(1.0f);
		toDepth[2][2] = 0.5f;
		toDepth[3][2] = 0.5f;
		const glm::mat4 viewToClip = toDepth * in.Projection;
		const glm::mat4 viewProj = viewToClip * in.View;
		const bool reset = in.Reset || s.NeedReset || !s.HasPrevious;
		const glm::mat4 clipToPrevClip = reset ? glm::mat4(1.0f) : s.PrevViewProj * glm::inverse(viewProj);
		s.PrevViewProj = viewProj;
		s.HasPrevious = true;
		s.NeedReset = false;
		const glm::mat4 world = glm::inverse(in.View);

		sl::Constants c;
		c.cameraViewToClip = ToSl(viewToClip);
		c.clipToCameraView = ToSl(glm::inverse(viewToClip));
		c.clipToLensClip = ToSl(glm::mat4(1.0f));
		c.clipToPrevClip = ToSl(clipToPrevClip);
		c.prevClipToClip = ToSl(glm::inverse(clipToPrevClip));
		c.jitterOffset = sl::float2(0.0f, 0.0f);
		// Motion = this uv - last uv; Streamline wants towards last frame, and the flip turns y over
		c.mvecScale = sl::float2(-1.0f, 1.0f);
		c.cameraPinholeOffset = sl::float2(0.0f, 0.0f);
		c.cameraPos = ToSl(in.CameraPosition);
		c.cameraRight = ToSl(glm::normalize(glm::vec3(world[0])));
		c.cameraUp = ToSl(glm::normalize(glm::vec3(world[1])));
		c.cameraFwd = ToSl(-glm::normalize(glm::vec3(world[2])));
		c.cameraNear = in.Near;
		c.cameraFar = in.Far;
		const bool ortho = in.Projection[3][3] == 1.0f;
		c.cameraFOV = ortho ? 1.0f : 2.0f * std::atan(1.0f / in.Projection[1][1]);
		c.cameraAspectRatio = in.Projection[1][1] / in.Projection[0][0];
		c.depthInverted = sl::Boolean::eFalse;
		c.cameraMotionIncluded = in.CameraMotionOnly ? sl::Boolean::eFalse : sl::Boolean::eTrue;
		c.motionVectorsInvalidValue = 0.0f;
		c.motionVectors3D = sl::Boolean::eFalse;
		c.reset = reset ? sl::Boolean::eTrue : sl::Boolean::eFalse;
		c.orthographicProjection = ortho ? sl::Boolean::eTrue : sl::Boolean::eFalse;
		c.motionVectorsDilated = sl::Boolean::eFalse;
		c.motionVectorsJittered = sl::Boolean::eFalse;
		s.Sl.SetConstants(c, *s.Token, kViewport);
	}

}

#endif
