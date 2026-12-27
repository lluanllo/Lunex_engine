#include "stpch.h"
#include "Application.h"
#include "Assets/Materials/MaterialAsset.h"
#include "Network/NetSession.h"
#include "Plugins/PluginManager.h"

#include "Renderer/Renderer.h"
#include "Renderer/Textures/TextureStreaming.h"
#include "Core/JobSystem/JobSystem.h"
#include "RHI/RHI.h"
#include "RHI/Vulkan/VulkanContext.h"
#include "Assets/Materials/MaterialRegistry.h"

// NEW: Unified Asset System
#include "Assets/Core/AssetCore.h"
#include "Audio/AudioEngine.h"

#include "Input.h"
#include "Utils/PlatformUtils.h"

#include <GLFW/glfw3.h>
#include <chrono>
#include <filesystem>
#include <thread>

namespace Lunex{	
	Application* Application::s_Instance = nullptr;
	
	Application::Application(const std::string& name, ApplicationCommandLineArgs args)
		: m_CommandLineArgs(args)
	{
		
		LNX_PROFILE_FUNCTION();
		
		LNX_CORE_ASSERT(s_Instance == nullptr, "Application already exists!");
		s_Instance = this;
		KeepFullSpeedInBackground();
		
		// ========================================
		// CREATE WINDOW FIRST (will create OpenGL context via GLFW)
		// ========================================
		// WindowsWindow::Init creates GLFW window and OpenGL context
		// GraphicsContext wraps the existing context
		// Graphics API for this run (command line or saved preference); the window depends on it
		const RHI::GraphicsAPI api = RHI::ResolveStartupAPI(args.Count, args.Args);
		RHI::SetRequestedAPI(api);
		m_Window = Window::Create(WindowProps(name));
		m_Window->SetEventCallback(LNX_BIND_EVENT_FN(Application::OnEvent));
		
		// ========================================
		// INITIALIZE RHI (uses existing OpenGL context from window)
		// ========================================
		// Pass the GLFW window handle so RHI can use the existing context
		auto* glfwWindow = static_cast<GLFWwindow*>(m_Window->GetNativeWindow());
		if (!RHI::Initialize(api, glfwWindow)) {
			if (api == RHI::GraphicsAPI::Vulkan) {
				// No usable Vulkan device: start with OpenGL instead of failing
				LNX_LOG_ERROR("Vulkan could not be initialized, falling back to OpenGL");
				RHI::SetPreferredAPI(RHI::GraphicsAPI::OpenGL);
				RHI::SetRequestedAPI(RHI::GraphicsAPI::OpenGL);
				m_Window = Window::Create(WindowProps(name));
				m_Window->SetEventCallback(LNX_BIND_EVENT_FN(Application::OnEvent));
				glfwWindow = static_cast<GLFWwindow*>(m_Window->GetNativeWindow());
				if (!RHI::Initialize(RHI::GraphicsAPI::OpenGL, glfwWindow)) LNX_LOG_ERROR("Failed to initialize RHI!");
			}
			else {
				LNX_LOG_ERROR("Failed to initialize RHI!");
			}
		}
		
		// Complete renderer initialization
		Renderer::Init();
		
		// ========================================
		// Initialize Unified Asset System (NEW)
		// ========================================
		AssetManager::Initialize();
		LNX_LOG_INFO("✓ Unified Asset System initialized (with JobSystem)");
		
		// ========================================
		// Initialize Material System (Legacy - now uses AssetManager)
		// ========================================
		MaterialRegistry::Get();
		LNX_LOG_INFO("✓ Material System initialized");
		
		m_ImGuiLayer = new ImGuiLayer;
		PushOverlay(m_ImGuiLayer);
	}
	
	Application::~Application() {
		LNX_PROFILE_FUNCTION();

		// The layers save what they keep and stop their scenes while the whole engine is still there. (Not the one of
		// ImGui: the panels, that go later with their layer, still hold textures of its)
		for (auto it = m_LayerStack.end(); it != m_LayerStack.begin();)
			if (Layer* layer = *--it; layer != m_ImGuiLayer) layer->OnDetach();

		// A multiplayer session says goodbye: the other players learn it now, not after a timeout
		NetSession::Shutdown();
		// Plugins go while the engine they use is still there
		Plugins::UnloadAll();

		AudioEngine::Shutdown();
		// Streamline (DLSS Frame Generation) has threads and its own swapchain: it goes while the
		// device is still whole (the Vulkan context itself is released with the process)
		if (RHI::Vk::VulkanContext::IsActive()) RHI::Vk::VulkanContext::Get().ShutdownFrameGeneration();
		
		// ========================================
		// Shutdown Material System
		// ========================================
		MaterialRegistry::Get().ClearAll();
		LNX_LOG_INFO("Material System shutdown");
		
		// ========================================
		// Shutdown Unified Asset System (NEW)
		// ========================================
		AssetManager::Shutdown();
		LNX_LOG_INFO("Unified Asset System shutdown");
		
		Renderer::Shutdown();

		// Worker threads log while stopping: join them now, while the logger is still alive
		// (left to static destruction they crashed spdlog on exit)
		if (JobSystem::IsInitialized()) JobSystem::Shutdown();
	}
	
	void Application::PushLayer(Layer* layer) {
		LNX_PROFILE_FUNCTION();
		m_LayerStack.PushLayer(layer);
		layer->OnAttach();
	}
	
	void Application::PushOverlay(Layer* overlay) {
		LNX_PROFILE_FUNCTION();
		m_LayerStack.PushOverlay(overlay);
		overlay->OnAttach();
	}
	
	void Application::Close() {
		m_Running = false;
	}
	
	void Application::OnEvent(Event& e) {
		
		LNX_PROFILE_FUNCTION();
		EventDispatcher dispatcher(e);
		dispatcher.Dispatch<WindowResizeEvent>(LNX_BIND_EVENT_FN(Application::OnWindowResize));
		
		for (auto it = m_LayerStack.end(); it != m_LayerStack.begin();) {
			--it;
			if (e.m_Handled)
				break;
			(*it)->OnEvent(e);
		}

		// After the layers: one that handles the close request (unsaved changes) keeps it open
		if (e.GetEventType() == EventType::WindowClose) {
			if (!e.m_Handled) dispatcher.Dispatch<WindowCloseEvent>(LNX_BIND_EVENT_FN(Application::OnWindowClose));
			else if (m_Minimized) glfwRestoreWindow(static_cast<GLFWwindow*>(m_Window->GetNativeWindow()));
		}
	}
	
	void Application::Run() {
		LNX_PROFILE_FUNCTION();
		// From here: the first frame does not count the loading of OnAttach as game time
		m_LastFrameTime = (float)glfwGetTime();
		while (m_Running) {	
			
			LNX_PROFILE_SCOPE("RunLoop");
			
			float time = (float)glfwGetTime();
			Timestep timestep = time - m_LastFrameTime;
			m_LastFrameTime = time;
			
			// Update Asset System (hot-reload, async callbacks)
			AssetManager::Update(timestep.GetSeconds());
			MaterialAsset::UpdateShaderFiles();

			AudioEngine::Update(timestep.GetSeconds());

			// Vulkan: acquire the swapchain image and open the frame's command buffer before any rendering
			if (RHI::GetCurrentAPI() == RHI::GraphicsAPI::Vulkan && !m_Minimized) RHI::Vk::VulkanContext::Get().BeginFrame();
			if (!m_Minimized) TextureStreaming::Update();
			
			if (!m_Minimized) {
				{
					LNX_PROFILE_SCOPE("LayerStack OnUpdate");
					
					for (Layer* layer : m_LayerStack)
						layer->OnUpdate(timestep);
				}
				
				m_ImGuiLayer->Begin();
				{
					LNX_PROFILE_SCOPE("LayerStack OnImGuiRender");
					
					for (Layer* layer : m_LayerStack)
						layer->OnImGuiRender();
				}
				m_ImGuiLayer->End();
			}
			
			m_Window->OnUpdate();
			if (m_Minimized) std::this_thread::sleep_for(std::chrono::milliseconds(15));   // (nothing is drawn: it would only spin)
		}
	}
	
	bool Application::OnWindowClose(WindowCloseEvent& e) {
		m_Running = false;
		return true;
	}
	
	bool Application::OnWindowResize(WindowResizeEvent& e) {
		LNX_PROFILE_FUNCTION();
		if (e.GetWidth() == 0 || e.GetHeight() == 0) {
			m_Minimized = true;
			return false;
		}
		m_Minimized = false;
		Renderer::onWindowResize(e.GetWidth(), e.GetHeight());
		if (RHI::GetCurrentAPI() == RHI::GraphicsAPI::Vulkan) RHI::Vk::VulkanContext::Get().OnResize(e.GetWidth(), e.GetHeight());
		
		return false;
	}
}