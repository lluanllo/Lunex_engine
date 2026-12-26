#include "stpch.h"
#include "RuntimeLayer.h"

#include "Core/Application.h"
#include "Core/FrameProfiler.h"
#include "Core/Input.h"
#include "Core/JobSystem/JobSystem.h"
#include "Events/KeyEvent.h"
#include "Input/InputManager.h"
#include "Network/NetSession.h"
#include "Project/Project.h"
#include "Project/ProjectManager.h"
#include "Project/Settings/EngineSettings.h"
#include "Renderer/Benchmark/FrameCounters.h"
#include "Renderer/Deferred/DeferredRenderer.h"
#include "Renderer/Pipeline/RenderPipeline.h"
#include "Renderer/Renderer2D.h"
#include "Renderer/Renderer3D.h"
#include "Renderer/SkyboxRenderer.h"
#include "Renderer/Vulkan/VulkanSceneRenderer.h"
#include "RHI/RHI.h"
#include "RHI/Vulkan/Streamline/FrameGeneration.h"
#include "Renderer/PostProcess/PostProcessRenderer.h"
#include "Scene/Scene.h"
#include "Scene/Entity.h"
#include "Scene/Components.h"
#include "Scene/Systems/SceneRenderSystem.h"
#include "Gameplay/DebugDraw.h"
#include "Scene/Systems/UISystem.h"
#include "Scene/World/World.h"
#include "Scripting/ScriptBuild.h"
#include "Scripting/Runtime/GameOptions.h"
#include "Scripting/Runtime/GameSettings.h"

#include "Core/WindowCapture.h"

#include <GLFW/glfw3.h>
#include <imgui.h>
#include <stb_image_write.h>

#include <glm/gtc/matrix_transform.hpp>

namespace Lunex {

	namespace {
		bool IsVulkan() { return RHI::GetCurrentAPI() == RHI::GraphicsAPI::Vulkan; }

		GLFWwindow* NativeWindow() {
			return static_cast<GLFWwindow*>(Application::Get().GetWindow().GetNativeWindow());
		}
	}

	RuntimeLayer::RuntimeLayer(GameBoot boot)
		: Layer("Runtime"), m_Boot(std::move(boot)) {
	}

	void RuntimeLayer::OnAttach() {
		InitEngineServices();
		// The game's input goes to the game, the UI reads the mouse through ImGui
		Application::Get().GetImGuiLayer()->BlockEvents(false);
		ImGui::GetIO().IniFilename = nullptr;
		ImGui::GetIO().ConfigFlags &= ~ImGuiConfigFlags_NavEnableKeyboard;

		FramebufferSpecification spec;
		spec.Attachments = { FramebufferTextureFormat::RGBA16F, FramebufferTextureFormat::RED_INTEGER, FramebufferTextureFormat::Depth };
		spec.Width = 1280;
		spec.Height = 720;
		m_Framebuffer = Framebuffer::Create(spec);

		if (!LoadGame()) {
			Application::Get().Close();
			return;
		}
		m_Running = true;

		if (m_Boot.DevTools()) {
			DevTools::Context context;
			context.Session = &m_Session;
			context.DebugDraw = &m_Boot.DebugDraw;
			context.Quit = [] { Scene::RequestQuit(); };
			m_Dev.Init(context, m_Boot.ShowConsole, m_Boot.ShowStats);
			if (!m_Boot.Exec.empty()) m_Dev.Execute(m_Boot.Exec);
		}
		StartNetwork();
	}

	// --host / --join: the session opens once the first scene runs
	void RuntimeLayer::StartNetwork() {
		NetSession::Settings& net = NetSession::GetSettings();
		if (!m_Boot.PlayerName.empty()) net.PlayerName = m_Boot.PlayerName;
		if (m_Boot.MaxPlayers) net.MaxPlayers = m_Boot.MaxPlayers;
		net.BindAddress = m_Boot.BindAddress;
		net.SimulatedLatencyMs = m_Boot.NetLag;
		net.SimulatedJitterMs = m_Boot.NetJitter;
		net.SimulatedLossPercent = m_Boot.NetLoss;
		if (!m_Boot.SessionName.empty()) net.SessionName = m_Boot.SessionName;
		if (!m_Boot.MasterServer.empty()) net.MasterServer = m_Boot.MasterServer;
		if (m_Boot.DiscoveryPort) net.DiscoveryPort = m_Boot.DiscoveryPort;
		net.Public = !m_Boot.Private;
		std::string error;
		if (m_Boot.JoinFirst > 0.0f && !m_Boot.NetHost && m_Boot.NetJoin.empty()) {
			m_JoinFirstPending = NetSession::FindGames(m_Boot.JoinFirst);
			if (!m_JoinFirstPending) LNX_LOG_ERROR("Network: could not look for games: {0}", NetSession::LastError());
			return;
		}
		if (m_Boot.NetHost && !NetSession::Host(m_Boot.NetPort, &error)) LNX_LOG_ERROR("Network: could not host on port {0}: {1}", m_Boot.NetPort, error);
		else if (!m_Boot.NetJoin.empty() && !NetSession::Join(m_Boot.NetJoin, m_Boot.NetPort, &error)) LNX_LOG_ERROR("Network: could not join {0}: {1}", m_Boot.NetJoin, error);
	}

	void RuntimeLayer::OnDetach() {
		m_Dev.Shutdown();
		m_Session.Stop();
		NetSession::Shutdown();
#ifdef _WIN32
		if (m_FrameTimer) CloseHandle(m_FrameTimer);
#endif
		m_FrameTimer = nullptr;
	}

	void RuntimeLayer::InitEngineServices() {
		JobSystemConfig jobs;
		jobs.NumWorkers = std::max(1u, std::thread::hardware_concurrency() - 1);
		jobs.NumIOWorkers = 2;
		jobs.EnableWorkStealing = true;
		JobSystem::Init(jobs);
		InputManager::Get().Initialize();
		EngineSettings::RegisterSections();
		// A compiled game brings its script DLLs: there is no compiler on a player's machine. A project
		// run from its folder (--project) compiles the scripts and plugins that are out of date, like the editor
		ScriptBuild::SetPrebuiltOnly(!m_Boot.FromSource);
	}

	bool RuntimeLayer::LoadGame() {
		Ref<Project> project = ProjectManager::Load(m_Boot.ProjectFile);
		if (!project) {
			GameBoot::ShowError("Could not load the game project: " + m_Boot.ProjectFile.string());
			return false;
		}
		const ProjectConfig& config = project->GetConfig();
		const BuildProfile& profile = m_Boot.Profile;
		const std::string engine = m_Boot.RenderEngine.empty() ? config.RenderEngine : m_Boot.RenderEngine;
		RenderPipelineRegistry::SetRequested(RenderEngineFromString(engine));
		GameWindow::State window;
		if (profile.Width || config.Width) window.Width = static_cast<int>(profile.Width ? profile.Width : config.Width);
		if (profile.Height || config.Height) window.Height = static_cast<int>(profile.Height ? profile.Height : config.Height);
		window.Fullscreen = m_Boot.Fullscreen;
		window.VSync = profile.VSync >= 0 ? profile.VSync == 1 : config.VSync;
		window.FrameRateLimit = profile.FrameRateLimit;
		GameWindow::Begin(window, GameWindow::QueryScreen(), true);
		// The settings this build changes (a Low profile without the expensive effects...)
		std::vector<std::string> failed;
		const int applied = BuildProfiles::ApplyOverrides(profile.Overrides, &failed);
		for (const std::string& path : failed) LNX_LOG_WARN("Build profile {0}: no setting {1} (or the value does not fit it)", profile.Name, path);
		if (applied) LNX_LOG_INFO("Build profile {0}: {1} settings changed", profile.Name, applied);
		// Then the player's own options, and over them what the command line asks for
		GameOptions::Begin(m_Boot.DefaultOptions);
		GameOptions::Apply();
		if (m_Boot.ForceWindowMode) GameWindow::SetFullscreen(m_Boot.Fullscreen);
		if (m_Boot.ForceRenderEngine) RenderPipelineRegistry::SetRequested(RenderEngineFromString(engine));
		GameSettings::AcceptAll();
		Application::Get().GetWindow().SetVSync(GameWindow::Current().VSync);
		glfwSetWindowTitle(NativeWindow(), m_Boot.Title.c_str());
		GameWindow::Change start;
		GameWindow::TakeChange(start);
		ApplyWindow({ GameWindow::Current(), true });
		Resize();

		const std::string scene = m_Boot.StartScene.empty() ? config.StartScene.generic_string() : m_Boot.StartScene;
		if (!m_Session.Start(scene)) {
			GameBoot::ShowError("Could not load the start scene: " + scene);
			return false;
		}
		if (!m_Session.Active()->GetPrimaryCameraEntity())
			LNX_LOG_WARN("The scene {0} has no primary camera: drawn from a default view", scene);
		LNX_LOG_INFO("Game started: {0} ({1}, {2})", m_Boot.Title, scene, RenderEngineToString(RenderPipelineRegistry::GetRequested()));
		return true;
	}

	void RuntimeLayer::Resize() {
		int width = 0, height = 0;
		glfwGetFramebufferSize(NativeWindow(), &width, &height);
		if (width <= 0 || height <= 0) return;
		const uint32_t w = static_cast<uint32_t>(width), h = static_cast<uint32_t>(height);
		if (w == m_Width && h == m_Height) return;
		m_Width = w;
		m_Height = h;
		m_Framebuffer->Resize(w, h);
		m_Session.SetViewportSize(w, h);
		if (DeferredRenderer::IsEnabled()) DeferredRenderer::OnViewportResize(w, h);
	}

	// ------------------------------------------------------------------------
	// Frame
	// ------------------------------------------------------------------------

	void RuntimeLayer::OnUpdate(Timestep ts) {
		if (!m_Running) return;
		LimitFrameRate();
		FrameProfiler::BeginFrame(ts.GetMilliseconds());   // (without it the sections of every frame would pile up)
		JobSystem::Get().FlushMainThreadCommands(0);
		InputManager::Get().Update(ts);
		World::Get().ApplyIfChanged();
		GameWindow::Change window;
		if (GameWindow::TakeChange(window)) ApplyWindow(window);
		Resize();
		if (m_Width == 0 || m_Height == 0) return;

		BeginFrame();
		m_Session.Update(ts);
		Ref<Scene> scene = m_Session.Active();
		if (!IsVulkan()) FinishOpenGLFrame(*scene);

		// Scene changes, saves and loads the game asked for, once its frame is simulated
		if (!m_Session.ProcessRequests()) {
			m_Running = false;
			m_Framebuffer->Unbind();
			Application::Get().Close();
			return;
		}
		if (IsVulkan()) RenderVulkan(*m_Session.Active());
		ReportFrameCounters();
		m_Framebuffer->Unbind();
		++m_Frames;

		// --join-first: the first game found
		if (m_JoinFirstPending) {
			const auto& found = NetSession::FoundGames();
			if (!found.empty()) {
				m_JoinFirstPending = false;
				NetSession::JoinListing(found.front());
			}
			else if (!NetSession::IsSearching()) {
				m_JoinFirstPending = false;
				LNX_LOG_ERROR("Network: no game found (--join-first)");
				if (m_Boot.QuitOnDisconnect) { m_Running = false; Application::Get().Close(); return; }
			}
		}

		// --quit-on-disconnect: a client without its server closes
		const bool online = NetSession::GetRole() != NetSession::Role::Offline;
		if (m_Boot.QuitOnDisconnect && m_WasOnline && !online) {
			LNX_LOG_WARN("Runtime: the network session ended, quitting (--quit-on-disconnect)");
			m_Running = false;
			Application::Get().Close();
		}
		m_WasOnline = online;
	}

	void RuntimeLayer::BeginFrame() {
		Renderer2D::ResetStats();
		Renderer3D::ResetStats();
		DeferredRenderer::ResetStats();
		m_Framebuffer->Bind();
		if (auto* commands = RHI::GetImmediateCommandList()) {
			commands->SetViewport(0.0f, 0.0f, static_cast<float>(m_Width), static_cast<float>(m_Height));
			const glm::vec4 clear = SkyboxRenderer::HasEnvironmentLoaded()
				? glm::vec4(0.1f, 0.1f, 0.1f, 1.0f) : glm::vec4(SkyboxRenderer::GetBackgroundColor(), 1.0f);
			commands->SetClearColor(clear);
			commands->Clear();
		}
		m_Framebuffer->ClearAttachment(1, -1);
		if (IsVulkan()) VulkanSceneRenderer::Get().Clear2D();
	}

	// OpenGL deferred: lighting, the sky, sprites and particles, then post-processing
	void RuntimeLayer::FinishOpenGLFrame(Scene& scene) {
		if (!DeferredRenderer::IsEnabled()) return;   // forward drew everything in the update
		DeferredRenderer::ExecuteLightingPass(m_Framebuffer, &scene);
		if (auto* renderSystem = scene.GetSystem<SceneRenderSystem>()) {
			if (Entity camera = scene.GetPrimaryCameraEntity())
				renderSystem->RenderPostLightingRuntime(camera.GetComponent<CameraComponent>().Camera, scene.GetCameraTransform(camera));
		}
		DeferredRenderer::ExecutePostProcessing(m_Framebuffer);
	}

	void RuntimeLayer::RenderVulkan(Scene& scene) {
		VulkanRenderView view;
		view.Width = m_Width;
		view.Height = m_Height;
		view.DrawGrid = false;
		view.DrawOverlays2D = false;
		if (Entity camera = scene.GetPrimaryCameraEntity()) {
			const glm::mat4 world = scene.GetCameraTransform(camera);
			auto& lens = camera.GetComponent<CameraComponent>();
			view.Projection = lens.Camera.GetProjection();
			view.View = glm::inverse(world);
			view.CameraPosition = glm::vec3(world[3]);
			view.LensRadius = lens.GetLensRadius();
			view.LensFocus = lens.FocusDistance;
			view.LensBlades = lens.ApertureBlades;
			// Sprites, circles, text and billboard particles: drawn with the scene, before post-processing
			if (auto* renderSystem = scene.GetSystem<SceneRenderSystem>()) renderSystem->RenderPostLightingRuntime(lens.Camera, world);
		}
		else {
			view.CameraPosition = glm::vec3(4.0f, 3.0f, 6.0f);
			view.View = glm::lookAt(view.CameraPosition, glm::vec3(0.0f, 0.75f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f));
			view.Projection = glm::perspective(glm::radians(45.0f), static_cast<float>(m_Width) / static_cast<float>(m_Height), 0.1f, 1000.0f);
		}
		using RHI::Vk::FrameGeneration;
		// The game's setting, as scripts may change it while playing
		PostProcessConfig& pp = PostProcessRenderer::GetConfig();
		if (!m_FrameGenApplied) {
			// --frame-generation on a project that has it off: on from the start
			if (m_Boot.FrameGeneration != 0 && pp.FrameGeneration == 0) pp.FrameGeneration = m_Boot.FrameGeneration;
			m_FrameGenApplied = true;
		}
		FrameGeneration::SetEnabled(pp.FrameGeneration == 1);
		FrameGeneration::Mark(FrameGeneration::Marker::SimulationEnd);
		VulkanSceneRenderer::Get().Render(scene, view);
		if (FrameGeneration::IsAvailable()) {
			const VulkanSceneRenderer::FrameImages images = VulkanSceneRenderer::Get().GetFrameImages(0);
			FrameGeneration::FrameInputs in;
			in.Color = images.Color;
			in.Depth = images.Depth;
			in.Motion = images.Motion;
			in.CameraMotionOnly = images.PathTraced;
			in.View = view.View;
			in.Projection = view.Projection;
			in.CameraPosition = view.CameraPosition;
			if (Entity camera = scene.GetPrimaryCameraEntity()) {
				const SceneCamera& lens = camera.GetComponent<CameraComponent>().Camera;
				in.Near = lens.GetPerspectiveNearClip();
				in.Far = lens.GetPerspectiveFarClip();
			}
			// A new scene: nothing to blend with the last frame
			in.Reset = &scene != m_FrameGenScene;
			m_FrameGenScene = &scene;
			FrameGeneration::TagFrame(in);
		}
	}

	// ------------------------------------------------------------------------
	// Image and game UI
	// ------------------------------------------------------------------------

	void RuntimeLayer::OnImGuiRender() {
		if (!m_Running || m_Width == 0 || m_Height == 0) return;
		const uint64_t texture = IsVulkan() ? VulkanSceneRenderer::Get().GetOutputTextureID() : m_Framebuffer->GetColorAttachmentRendererID();

		const ImGuiViewport* viewport = ImGui::GetMainViewport();
		ImGui::SetNextWindowPos(viewport->Pos);
		ImGui::SetNextWindowSize(viewport->Size);
		ImGui::SetNextWindowViewport(viewport->ID);
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
		ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
		ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
		ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 1.0f));
		const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
			ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNavFocus | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoScrollWithMouse;
		ImGui::Begin("##Game", nullptr, flags);
		const ImVec2 min = viewport->Pos;
		const ImVec2 max(min.x + viewport->Size.x, min.y + viewport->Size.y);
		// The renderer's image is bottom-up, like the editor viewport shows it
		if (texture) ImGui::GetWindowDrawList()->AddImage((ImTextureID)(intptr_t)texture, min, max, ImVec2(0.0f, 1.0f), ImVec2(1.0f, 0.0f));
		if (Ref<Scene> scene = m_Session.Active()) {
			UISystem::View view;
			view.Min = { min.x, min.y };
			view.Size = { viewport->Size.x, viewport->Size.y };
			view.Running = view.Keys = true;
			view.Pointer = ImGui::IsWindowHovered();
			glm::mat4 viewProjection;
			if (UISystem::GameViewProjection(*scene, viewProjection)) {
				view.ViewProjection = &viewProjection;
				DebugDraw::SetEnabled(m_Boot.DebugDraw);
				DebugDraw::Render(ImGui::GetWindowDrawList(), viewProjection, view.Min, view.Size, scene->IsPaused() ? 0.0f : ImGui::GetIO().DeltaTime);
			}
			UISystem::Render(*scene, ImGui::GetWindowDrawList(), view);
		}
		ImGui::End();
		ImGui::PopStyleColor();
		ImGui::PopStyleVar(3);
		m_Dev.Draw();

		if (m_Boot.QuitAfterFrames && m_Frames >= m_Boot.QuitAfterFrames) {
			if (!m_Boot.Screenshot.empty()) TakeScreenshot();
			LNX_LOG_INFO("Runtime: {0} frames drawn, quitting (--frames)", m_Frames);
			m_Running = false;
			Application::Get().Close();
		}
	}

	// ------------------------------------------------------------------------
	// Window
	// ------------------------------------------------------------------------

	void RuntimeLayer::OnEvent(Event& e) {
		EventDispatcher dispatcher(e);
		dispatcher.Dispatch<KeyPressedEvent>([this](KeyPressedEvent& event) { return OnKeyPressed(event); });
	}

	bool RuntimeLayer::OnKeyPressed(KeyPressedEvent& e) {
		if (e.GetRepeatCount() == 0 && m_Boot.DevTools() && m_Dev.OnKey(e.GetKeyCode())) return true;
		const bool alt = Input::IsKeyPressed(Key::LeftAlt) || Input::IsKeyPressed(Key::RightAlt);
		if (e.GetRepeatCount() == 0 && (e.GetKeyCode() == Key::F11 || (alt && e.GetKeyCode() == Key::Enter))) {
			SettingValue mode;   // as the game would, so that its options know the value it had
			mode.Count = 1;
			mode.Numbers[0] = m_Fullscreen ? 0.0f : 1.0f;
			GameSettings::Set("Window.Mode", mode);
			return true;
		}
		return false;
	}

	// The window follows GameWindow: what the build starts with, then what the game or F11 changes
	void RuntimeLayer::ApplyWindow(const GameWindow::Change& change) {
		const GameWindow::State& state = change.Now;
		Window& owner = Application::Get().GetWindow();
		if (owner.IsVSync() != state.VSync) owner.SetVSync(state.VSync);
		if (!change.Geometry) return;

		GLFWwindow* window = NativeWindow();
		GLFWmonitor* monitor = glfwGetPrimaryMonitor();
		if (state.Fullscreen && monitor) {
			if (!m_Fullscreen) {
				glfwGetWindowPos(window, &m_WindowedRect[0], &m_WindowedRect[1]);
				glfwGetWindowSize(window, &m_WindowedRect[2], &m_WindowedRect[3]);
			}
			// The desktop's mode, or the screen's fastest one of the size the game chose
			GLFWvidmode mode = *glfwGetVideoMode(monitor);
			if (state.SizeChosen && (mode.width != state.Width || mode.height != state.Height)) {
				int count = 0, best = -1;
				const GLFWvidmode* modes = glfwGetVideoModes(monitor, &count);
				for (int i = 0; i < count; i++)
					if (modes[i].width == state.Width && modes[i].height == state.Height && (best < 0 || modes[i].refreshRate >= modes[best].refreshRate)) best = i;
				if (best >= 0) mode = modes[best];
				else LNX_LOG_WARN("Window: the screen has no {0}x{1} mode, full screen at {2}x{3}", state.Width, state.Height, mode.width, mode.height);
			}
			glfwSetWindowMonitor(window, monitor, 0, 0, mode.width, mode.height, mode.refreshRate);
			m_Fullscreen = true;
			LNX_LOG_INFO("Window: full screen, {0}x{1} at {2} Hz", mode.width, mode.height, mode.refreshRate);
			return;
		}

		int rect[4] = { m_WindowedRect[0], m_WindowedRect[1], m_WindowedRect[2], m_WindowedRect[3] };
		const bool sameSize = m_WindowedSize[0] == state.Width && m_WindowedSize[1] == state.Height;
		if (!m_Fullscreen || !sameSize) {
			// As much of the size as fits on the screen, centered
			int x = 0, y = 0, areaWidth = 0, areaHeight = 0;
			if (monitor) glfwGetMonitorWorkarea(monitor, &x, &y, &areaWidth, &areaHeight);
			const auto [width, height] = GameWindow::FitSize(state.Width, state.Height, areaWidth, areaHeight);
			rect[0] = x + std::max(0, (areaWidth - width) / 2);
			rect[1] = y + std::max(0, (areaHeight - height) / 2);
			rect[2] = width;
			rect[3] = height;
			m_WindowedSize[0] = state.Width;
			m_WindowedSize[1] = state.Height;
		}
		if (m_Fullscreen) glfwSetWindowMonitor(window, nullptr, rect[0], rect[1], rect[2], rect[3], 0);
		else {
			if (monitor) glfwSetWindowPos(window, rect[0], rect[1]);
			glfwSetWindowSize(window, rect[2], rect[3]);
		}
		m_Fullscreen = false;
		LNX_LOG_INFO("Window: {0}x{1}", rect[2], rect[3]);
	}

	// The frame rate limit of the profile, or the game's own (Window.FrameRateLimit): the frame waits
	// until its time has passed (a high resolution
	// timer for most of it, then a short spin for the last half millisecond)
	void RuntimeLayer::LimitFrameRate() {
		const int limit = GameWindow::Current().FrameRateLimit;
		const auto now = std::chrono::steady_clock::now();
		if (limit <= 0 || m_FrameStart.time_since_epoch().count() == 0) { m_FrameStart = now; return; }
		const auto period = std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::duration<double>(1.0 / limit));
		const auto target = m_FrameStart + period;
		if (now < target) {
			const auto wait = std::chrono::duration_cast<std::chrono::microseconds>(target - now) - std::chrono::microseconds(500);
			if (wait.count() > 0) {
#ifdef _WIN32
				if (!m_FrameTimer) m_FrameTimer = CreateWaitableTimerExW(nullptr, nullptr, 0x2 /* HIGH_RESOLUTION */, TIMER_ALL_ACCESS);
				LARGE_INTEGER due;
				due.QuadPart = -static_cast<LONGLONG>(wait.count() * 10);   // 100 ns units, relative
				if (m_FrameTimer && SetWaitableTimer(m_FrameTimer, &due, 0, nullptr, nullptr, FALSE)) WaitForSingleObject(m_FrameTimer, INFINITE);
				else std::this_thread::sleep_for(wait);
#else
				std::this_thread::sleep_for(wait);   // already precise on Linux
#endif
			}
			while (std::chrono::steady_clock::now() < target) std::this_thread::yield();
		}
		// Late frames don't pile up: the next one counts from now
		m_FrameStart = std::max(target, std::chrono::steady_clock::now() - period);
	}

	// What the window shows (automated runs, --screenshot): the last presented frame
	void RuntimeLayer::TakeScreenshot() {
		int width = 0, height = 0;
		std::vector<uint8_t> pixels;
		if (!CaptureWindow(NativeWindow(), width, height, pixels)) { LNX_LOG_ERROR("Runtime: could not read the window for the screenshot"); return; }

		std::error_code ec;
		std::filesystem::create_directories(m_Boot.Screenshot.parent_path(), ec);
		if (stbi_write_png(m_Boot.Screenshot.string().c_str(), width, height, 4, pixels.data(), width * 4))
			LNX_LOG_INFO("Runtime: screenshot {0}", m_Boot.Screenshot.string());
		else LNX_LOG_ERROR("Runtime: could not write {0}", m_Boot.Screenshot.string());
	}

}
