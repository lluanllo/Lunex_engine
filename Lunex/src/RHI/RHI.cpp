#include "stpch.h"
#include "RHI.h"
#include "Log/Log.h"

#include <glad/glad.h>

#include <filesystem>
#include <fstream>
#include <optional>

namespace Lunex {
namespace RHI {

	// Static instance pointers
	RHIDevice* RHIDevice::s_Instance = nullptr;
	RHIContext* RHIContext::s_Instance = nullptr;
	
	// Module state
	static bool s_Initialized = false;
	static GraphicsAPI s_CurrentAPI = GraphicsAPI::None;
	static Scope<RHIContext> s_Context = nullptr;
	static Ref<RHIDevice> s_Device = nullptr;
	static Ref<RHICommandList> s_ImmediateCommandList = nullptr;

	// ============================================================================
	// RHI INITIALIZATION
	// ============================================================================
	
	bool Initialize(GraphicsAPI api, void* windowHandle) {
		if (s_Initialized) {
			LNX_LOG_WARN("RHI already initialized!");
			return true;
		}
		
		LNX_LOG_INFO("Initializing RHI with API: {0}", 
			api == GraphicsAPI::OpenGL ? "OpenGL" :
			api == GraphicsAPI::Vulkan ? "Vulkan" :
			api == GraphicsAPI::DirectX12 ? "DirectX12" :
			api == GraphicsAPI::Metal ? "Metal" : "Unknown");
		
		// Create context
		s_Context = RHIContext::Create(api, windowHandle);
		if (!s_Context || !s_Context->Initialize()) {
			LNX_LOG_ERROR("Failed to create RHI context!");
			return false;
		}
		
		// Create device
		s_Device = RHIDevice::Create(api, windowHandle);
		if (!s_Device) {
			LNX_LOG_ERROR("Failed to create RHI device!");
			s_Context->Shutdown();
			s_Context = nullptr;
			return false;
		}
		
		// Create immediate command list
		s_ImmediateCommandList = RHICommandList::CreateGraphics();
		if (!s_ImmediateCommandList) {
			LNX_LOG_ERROR("Failed to create immediate command list!");
			s_Device = nullptr;
			s_Context->Shutdown();
			s_Context = nullptr;
			return false;
		}
		
		s_CurrentAPI = api;
		s_Initialized = true;
		
		// Log device info
		const auto& caps = s_Device->GetCapabilities();
		LNX_LOG_INFO("RHI Device: {0}", caps.DeviceName);
		LNX_LOG_INFO("RHI Vendor: {0}", caps.VendorName);
		LNX_LOG_INFO("RHI Driver: {0}", caps.DriverVersion);
		LNX_LOG_INFO("RHI Max Texture Size: {0}", caps.MaxTextureSize);
		LNX_LOG_INFO("RHI Compute Support: {0}", caps.SupportsCompute ? "Yes" : "No");
		
		return true;
	}
	
	void Shutdown() {
		if (!s_Initialized) {
			return;
		}
		
		LNX_LOG_INFO("Shutting down RHI...");
		
		// Wait for GPU to finish
		if (s_Device) {
			s_Device->WaitIdle();
		}
		
		// Release immediate command list
		s_ImmediateCommandList = nullptr;
		
		// Release device
		s_Device = nullptr;
		RHIDevice::s_Instance = nullptr;
		
		// Shutdown context
		if (s_Context) {
			s_Context->Shutdown();
			s_Context = nullptr;
		}
		RHIContext::s_Instance = nullptr;
		
		s_CurrentAPI = GraphicsAPI::None;
		s_Initialized = false;
		
		LNX_LOG_INFO("RHI shutdown complete");
	}
	
	bool IsInitialized() {
		return s_Initialized;
	}
	
	GraphicsAPI GetCurrentAPI() {
		return s_CurrentAPI;
	}

	// ============================================================================
	// GRAPHICS API SELECTION
	// ============================================================================

	static GraphicsAPI s_RequestedAPI = GraphicsAPI::OpenGL;

	static std::filesystem::path PreferenceFile() {
		char* appData = nullptr;
		size_t len = 0;
		std::filesystem::path base = std::filesystem::current_path();
		if (_dupenv_s(&appData, &len, "APPDATA") == 0 && appData) { base = std::filesystem::path(appData) / "Lunex"; free(appData); }
		return base / "GraphicsAPI.txt";
	}

	const char* GraphicsAPIName(GraphicsAPI api) {
		switch (api) {
			case GraphicsAPI::OpenGL: return "OpenGL";
			case GraphicsAPI::Vulkan: return "Vulkan";
			case GraphicsAPI::DirectX12: return "DirectX12";
			case GraphicsAPI::Metal: return "Metal";
			default: return "None";
		}
	}

	// The file is read once: only SetPreferredAPI changes it while the editor runs (the Settings
	// panel asks every frame)
	static std::optional<GraphicsAPI> s_PreferredAPI;

	GraphicsAPI GetPreferredAPI() {
		if (!s_PreferredAPI) {
			std::ifstream in(PreferenceFile());
			std::string value;
			in >> value;
			s_PreferredAPI = value == "Vulkan" ? GraphicsAPI::Vulkan : GraphicsAPI::OpenGL;
		}
		return *s_PreferredAPI;
	}

	void SetPreferredAPI(GraphicsAPI api) {
		s_PreferredAPI = api;
		const auto file = PreferenceFile();
		std::error_code ec;
		std::filesystem::create_directories(file.parent_path(), ec);
		std::ofstream(file, std::ios::trunc) << GraphicsAPIName(api);
	}

	GraphicsAPI ResolveStartupAPI(int argc, char** argv) {
		for (int i = 1; i < argc; i++) {
			const std::string a = argv[i] ? argv[i] : "";
			if (a == "--vulkan") return GraphicsAPI::Vulkan;
			if (a == "--opengl") return GraphicsAPI::OpenGL;
		}
		return GetPreferredAPI();
	}

	GraphicsAPI GetRequestedAPI() { return s_RequestedAPI; }
	void SetRequestedAPI(GraphicsAPI api) { s_RequestedAPI = api; }
	
	RHICommandList* GetImmediateCommandList() {
		return s_ImmediateCommandList.get();
	}
	
	void InitializeRenderState() {
		if (!s_Initialized) {
			LNX_LOG_ERROR("RHI not initialized!");
			return;
		}
		
		// Initialize OpenGL state
		#ifdef LNX_DEBUG
			glEnable(GL_DEBUG_OUTPUT);
			glEnable(GL_DEBUG_OUTPUT_SYNCHRONOUS);
		#endif
		
		glEnable(GL_BLEND);
		glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
		
		glEnable(GL_DEPTH_TEST);
		glEnable(GL_LINE_SMOOTH);
	}

	// ============================================================================
	// RHI DEVICE CONVENIENCE METHODS
	// ============================================================================
	
	Ref<RHIBuffer> RHIDevice::CreateVertexBuffer(const void* data, uint64_t size, uint32_t stride, BufferUsage usage) {
		BufferCreateInfo info;
		info.Type = BufferType::Vertex;
		info.Usage = usage;
		info.Size = size;
		info.Stride = stride;
		info.InitialData = data;
		return CreateBuffer(info);
	}
	
	Ref<RHIBuffer> RHIDevice::CreateIndexBuffer(const uint32_t* indices, uint32_t count, BufferUsage usage) {
		BufferCreateInfo info;
		info.Type = BufferType::Index;
		info.Usage = usage;
		info.Size = count * sizeof(uint32_t);
		info.IndexFormat = IndexType::UInt32;
		info.InitialData = indices;
		return CreateBuffer(info);
	}
	
	Ref<RHIBuffer> RHIDevice::CreateUniformBuffer(uint64_t size, BufferUsage usage) {
		BufferCreateInfo info;
		info.Type = BufferType::Uniform;
		info.Usage = usage;
		info.Size = size;
		return CreateBuffer(info);
	}
	
	Ref<RHIShader> RHIDevice::CreateShaderFromFile(const std::string& filePath) {
		ShaderCreateInfo info;
		info.FilePath = filePath;
		info.DebugName = filePath;
		return CreateShader(info);
	}
	
	Ref<RHITexture2D> RHIDevice::CreateTexture2DFromFile(const std::string& filePath, bool generateMips) {
		// This will be implemented when we have texture loading utilities
		// For now, return nullptr - backends will implement their own loaders
		TextureCreateInfo info;
		info.DebugName = filePath;
		info.GenerateMipmaps = generateMips;
		// Note: Actual file loading happens in backend implementation
		return nullptr;
	}

} // namespace RHI
} // namespace Lunex
