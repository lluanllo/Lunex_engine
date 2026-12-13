#include "stpch.h"
#include "TraceShaders.h"

#include "Renderer/Shaders/ShaderSource.h"
#include "Renderer/Shaders/SpirvCache.h"
#include "Log/Log.h"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>

namespace Lunex::PathTrace {

	using namespace RHI::Vk;

	std::string TracerSource(const char* file) { return ShaderSource::Load(std::string("vulkan/pathtracer/") + file); }

	std::vector<uint32_t> CompileStage(const std::string& source, shaderc_shader_kind kind, const std::string& name, const std::vector<const char*>& defines) {
		const bool clock = VulkanContext::Get().HasShaderClock();
		std::vector<std::string> flags = { "pathtracer", "vulkan1.3", "performance" };
		for (const char* d : defines) flags.emplace_back(d);
		if (clock) flags.emplace_back("PT_CLOCK");
		const std::string key = SpirvCache::Key(source, static_cast<int>(kind), flags);
		std::vector<uint32_t> spirv;
		if (SpirvCache::Load(key, spirv)) return spirv;

		shaderc::Compiler compiler;
		shaderc::CompileOptions options;
		options.SetTargetEnvironment(shaderc_target_env_vulkan, shaderc_env_version_vulkan_1_3);
		options.SetOptimizationLevel(shaderc_optimization_level_performance);
		for (const char* d : defines) {   // NAME or NAME=VALUE
			if (const char* eq = std::strchr(d, '=')) options.AddMacroDefinition(std::string(d, eq), std::string(eq + 1));
			else options.AddMacroDefinition(d);
		}
		if (clock) options.AddMacroDefinition("PT_CLOCK");
		auto result = compiler.CompileGlslToSpv(source, kind, name.c_str(), options);
		if (result.GetCompilationStatus() != shaderc_compilation_status_success) {
			LNX_LOG_ERROR("Path tracer shader {0}: {1}", name, result.GetErrorMessage());
			return {};
		}
		spirv.assign(result.cbegin(), result.cend());
		SpirvCache::Store(key, spirv);
		return spirv;
	}

	namespace {
		std::mutex s_PipelineCacheMutex;
		VkPipelineCache s_PipelineCache = VK_NULL_HANDLE;
		bool s_PipelineCacheTried = false;

		VkPhysicalDeviceProperties DeviceProperties() {
			VkPhysicalDeviceProperties p{};
			vkGetPhysicalDeviceProperties(VulkanContext::Get().GetPhysicalDevice(), &p);
			return p;
		}

		std::filesystem::path PipelineCacheFile(const VkPhysicalDeviceProperties& p) {
			char name[64] = {};
			for (int i = 0; i < VK_UUID_SIZE; i++) std::snprintf(name + i * 2, 3, "%02x", p.pipelineCacheUUID[i]);
			return std::filesystem::path("assets/cache/pipelines") / (std::string(name) + ".bin");
		}

		// The header names the GPU and driver it was made by (the driver checks it too)
		bool CacheMatches(const std::vector<char>& data, const VkPhysicalDeviceProperties& p) {
			if (data.size() < 16 + VK_UUID_SIZE) return false;
			uint32_t header[4];
			std::memcpy(header, data.data(), sizeof(header));
			return header[1] == VK_PIPELINE_CACHE_HEADER_VERSION_ONE && header[2] == p.vendorID && header[3] == p.deviceID &&
				std::memcmp(data.data() + 16, p.pipelineCacheUUID, VK_UUID_SIZE) == 0;
		}
	}

	VkPipelineCache PipelineCache() {
		std::lock_guard<std::mutex> lock(s_PipelineCacheMutex);
		if (s_PipelineCacheTried) return s_PipelineCache;
		s_PipelineCacheTried = true;
		const VkPhysicalDeviceProperties props = DeviceProperties();
		std::vector<char> data;
		if (std::ifstream in{ PipelineCacheFile(props), std::ios::binary | std::ios::ate }) {
			data.resize(static_cast<size_t>(in.tellg()));
			in.seekg(0);
			if (!in.read(data.data(), static_cast<std::streamsize>(data.size())) || !CacheMatches(data, props)) data.clear();
		}
		VkPipelineCacheCreateInfo info{ VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO };
		info.initialDataSize = data.size();
		info.pInitialData = data.empty() ? nullptr : data.data();
		const VkDevice dev = VulkanContext::Get().GetDevice();
		if (vkCreatePipelineCache(dev, &info, nullptr, &s_PipelineCache) != VK_SUCCESS) {
			info.initialDataSize = 0;
			info.pInitialData = nullptr;
			if (vkCreatePipelineCache(dev, &info, nullptr, &s_PipelineCache) != VK_SUCCESS) s_PipelineCache = VK_NULL_HANDLE;
		}
		return s_PipelineCache;
	}

	void SavePipelineCache() {
		std::lock_guard<std::mutex> lock(s_PipelineCacheMutex);
		if (!s_PipelineCache) return;
		const VkDevice dev = VulkanContext::Get().GetDevice();
		size_t size = 0;
		if (vkGetPipelineCacheData(dev, s_PipelineCache, &size, nullptr) != VK_SUCCESS || size == 0) return;
		std::vector<char> data(size);
		if (vkGetPipelineCacheData(dev, s_PipelineCache, &size, data.data()) != VK_SUCCESS) return;
		const std::filesystem::path file = PipelineCacheFile(DeviceProperties());
		std::error_code ec;
		std::filesystem::create_directories(file.parent_path(), ec);
		std::filesystem::path temp = file;
		temp += ".tmp";
		{
			std::ofstream out(temp, std::ios::binary | std::ios::trunc);
			if (!out || !out.write(data.data(), static_cast<std::streamsize>(size))) return;
		}
		std::filesystem::rename(temp, file, ec);
		if (ec) std::filesystem::remove(temp, ec);
	}

	void DestroyPipelineCache() {
		SavePipelineCache();
		std::lock_guard<std::mutex> lock(s_PipelineCacheMutex);
		if (s_PipelineCache) vkDestroyPipelineCache(VulkanContext::Get().GetDevice(), s_PipelineCache, nullptr);
		s_PipelineCache = VK_NULL_HANDLE;
		s_PipelineCacheTried = false;
	}

	VkShaderModule MakeModule(const std::vector<uint32_t>& spirv) {
		if (spirv.empty()) return VK_NULL_HANDLE;
		VkShaderModuleCreateInfo info{ VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO };
		info.codeSize = spirv.size() * 4;
		info.pCode = spirv.data();
		VkShaderModule m = VK_NULL_HANDLE;
		vkCreateShaderModule(VulkanContext::Get().GetDevice(), &info, nullptr, &m);
		return m;
	}

	VkPipeline CreateComputePipeline(const std::string& source, const char* name, VkPipelineLayout layout, const std::vector<const char*>& defines) {
		const VkDevice dev = VulkanContext::Get().GetDevice();
		VkShaderModule mod = MakeModule(CompileStage(source, shaderc_compute_shader, name, defines));
		VkPipeline p = VK_NULL_HANDLE;
		if (!mod) return p;
		VkComputePipelineCreateInfo info{ VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO };
		info.stage = { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_COMPUTE_BIT, mod, "main" };
		info.layout = layout;
		vkCreateComputePipelines(dev, VK_NULL_HANDLE, 1, &info, nullptr, &p);
		vkDestroyShaderModule(dev, mod, nullptr);
		return p;
	}

}
