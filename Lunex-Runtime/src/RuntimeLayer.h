#pragma once

/**
 * @file RuntimeLayer.h
 * @brief The game window: the scene drawn from its primary camera over the whole window,
 * with the game UI on top. No editor: no panels, gizmos, grid or icons.
 */

#include "Core/FrameLimiter.h"
#include "DevTools.h"
#include "GameBoot.h"
#include "GameSession.h"

#include "Core/Layer.h"
#include "Renderer/FrameBuffer.h"
#include "Scripting/Runtime/GameWindow.h"

#include <chrono>

namespace Lunex {

	class KeyPressedEvent;

	class RuntimeLayer : public Layer {
	public:
		explicit RuntimeLayer(GameBoot boot);

		void OnAttach() override;
		void OnDetach() override;
		void OnUpdate(Timestep ts) override;
		void OnImGuiRender() override;
		void OnEvent(Event& e) override;

	private:
		void InitEngineServices();
		bool LoadGame();
		void OnGameStarted();
		void StartNetwork();
		void ApplyWindow(const GameWindow::Change& change);
		void Resize();
		void BeginFrame();
		void FinishOpenGLFrame(Scene& scene);
		void RenderVulkan(Scene& scene);
		bool OnKeyPressed(KeyPressedEvent& e);
		void TakeScreenshot();

		GameBoot m_Boot;
		GameSession m_Session;
		Ref<Framebuffer> m_Framebuffer;
		uint32_t m_Width = 0, m_Height = 0;
		uint64_t m_Frames = 0;
		bool m_Running = false;
		bool m_Started = false;                            // the first scene plays
		std::string m_FirstScene;
		bool m_Fullscreen = false;
		int m_WindowedRect[4] = { 100, 100, 1280, 720 };   // where the window goes back to from full screen
		int m_WindowedSize[2] = { 0, 0 };                  // the size asked for when it was there
		const Scene* m_FrameGenScene = nullptr;
		bool m_FrameGenApplied = false;   // DLSS Frame Generation resets on a new scene
		DevTools m_Dev;                   // Development builds only
		bool m_WasOnline = false;         // --quit-on-disconnect
		bool m_JoinFirstPending = false;  // --join-first: waiting for a game
		FrameLimiter m_Limiter;
	};

}
