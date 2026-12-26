/**
 * @file ToolbarPanel.h
 * @brief Toolbar Panel - Floating Play/Stop/Simulate/Pause/Step toolbar
 * 
 * Features:
 * - Floating toolbar positioned above viewport
 * - Play, Stop, Simulate buttons with icons
 * - Translucent style matching editor theme
 * - State-aware button display
 */

#pragma once

#include "Core/Core.h"
#include "Renderer/Texture.h"
#include "Scene/Core/SceneMode.h"

#include <functional>
#include <glm/glm.hpp>

namespace Lunex {
	// Legacy alias for backwards compatibility
	using SceneState = SceneMode;

	class ToolbarPanel {
	public:
		ToolbarPanel() = default;
		~ToolbarPanel() = default;

		void OnImGuiRender(SceneMode sceneState, bool toolbarEnabled,
						   const glm::vec2& viewportBounds, const glm::vec2& viewportSize);

		// Play / Simulate / Stop images (missing files: drawn buttons)
		void LoadIcons();

		// Callbacks
		void SetOnPlayCallback(std::function<void()> callback) { m_OnPlayCallback = callback; }
		void SetOnSimulateCallback(std::function<void()> callback) { m_OnSimulateCallback = callback; }
		void SetOnStopCallback(std::function<void()> callback) { m_OnStopCallback = callback; }
		void SetOnPauseCallback(std::function<void()> callback) { m_OnPauseCallback = callback; }
		void SetOnStepCallback(std::function<void()> callback) { m_OnStepCallback = callback; }
		// Whether Play / Simulate is held (shown on the pause button)
		void SetIsPausedQuery(std::function<bool()> query) { m_IsPaused = query; }
		bool IsPaused() const { return m_IsPaused && m_IsPaused(); }

	private:
		// Render helpers
		void RenderPlayStopButton(SceneMode sceneState, bool enabled);
		void RenderPlayOptions(SceneMode sceneState);
		void RenderSimulateButton(SceneMode sceneState, bool enabled);
		void RenderPauseButtons(SceneMode sceneState, bool enabled);

	private:
		// Icons
		Ref<Texture2D> m_IconPlay;
		Ref<Texture2D> m_IconSimulate;
		Ref<Texture2D> m_IconStop;
		Ref<Texture2D> m_IconPause;
		Ref<Texture2D> m_IconStep;

		// Callbacks
		std::function<void()> m_OnPlayCallback;
		std::function<void()> m_OnSimulateCallback;
		std::function<void()> m_OnStopCallback;
		std::function<void()> m_OnPauseCallback;
		std::function<void()> m_OnStepCallback;
		std::function<bool()> m_IsPaused;
	};

} // namespace Lunex
