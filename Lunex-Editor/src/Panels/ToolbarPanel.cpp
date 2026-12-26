/**
 * @file ToolbarPanel.cpp
 * @brief Toolbar Panel - Floating Play/Stop/Simulate/Pause/Step toolbar
 * 
 * Features:
 * - Floating toolbar positioned above viewport
 * - Play, Stop, Simulate, Pause and Step buttons with icons
 * - Translucent style matching editor theme
 * - State-aware button display
 */

#include "ToolbarPanel.h"
#include "UI/Controls/ValueSlider.h"
#include "UI/UICore.h"
#include "../Viewport/ViewportOverlayBar.h"
#include "Log/Log.h"
#include "../UI/Icons/ImageIcon.h"
#include "UI/Controls/ContextMenu.h"

// Lunex UI Framework
#include "../UI/UICore.h"
#include "../UI/UIComponents.h"
#include "../UI/UILayout.h"

#include "Editor/Scene/PlayNetwork.h"
#include "Network/NetSession.h"

#include <imgui.h>

#include <algorithm>
#include <string>

namespace Lunex {

	// ============================================================================
	// TOOLBAR CONSTANTS
	// ============================================================================
	
	namespace {
		constexpr float kButtonSize = 32.0f;
		constexpr float kSpacing = 8.0f;
		constexpr float kPadding = 32.0f;
		constexpr int kButtonCount = 4;  // Play/Stop + Simulate + Pause + Step
		constexpr float kModeSelectorWidth = 170.0f;   // the mode of the viewport ("Object Mode"), at the top left
		constexpr float kOptionsWidth = 14.0f;   // the arrow next to Play: players, network
	}

	// ============================================================================
	// MAIN RENDER
	// ============================================================================

	void ToolbarPanel::LoadIcons() {
		m_IconPlay = UI::LoadImageIcon("PlayStopButtons/PlayButtonIcon.png");
		m_IconSimulate = UI::LoadImageIcon("PlayStopButtons/SimulateButtonIcon.png");
		m_IconStop = UI::LoadImageIcon("PlayStopButtons/StopButtonIcon.png");
		m_IconPause = UI::LoadImageIcon("PlayStopButtons/PauseButtonIcon.png");
		m_IconStep = UI::LoadImageIcon("PlayStopButtons/StepButtonIcon.png");
	}

	void ToolbarPanel::OnImGuiRender(SceneMode sceneState, bool toolbarEnabled,
									 const glm::vec2& viewportBounds, const glm::vec2& viewportSize) {
		using namespace UI;
		
		// Skip if viewport too small
		if (viewportSize.x < 100 || viewportSize.y < 100) return;
		
		// Calculate dimensions
		float totalWidth = (kButtonSize * kButtonCount) + (kSpacing * kButtonCount) + kOptionsWidth + (kPadding * 2);
		float totalHeight = kButtonSize + (kPadding * 2);
		
		// Position: centered horizontally, top of viewport; to the left when the bar of the viewport would cover it
		float toolbarX = viewportBounds.x + (viewportSize.x * 0.5f) - (totalWidth * 0.5f);
		toolbarX = std::min(toolbarX, viewportBounds.x + viewportSize.x - ViewportOverlayBar::ReservedWidth(viewportSize.x) - totalWidth + kPadding - kSpacing);
		float toolbarY = viewportBounds.y - 20.0f;
		// No room next to the mode selector: a row lower, from the left
		if (toolbarX + kPadding < viewportBounds.x + kModeSelectorWidth) {
			toolbarX = viewportBounds.x + kModeSelectorWidth * 0.3f - kPadding;
			toolbarY += kButtonSize + kSpacing;
		}
		
		ImGui::SetNextWindowPos(ImVec2(toolbarX, toolbarY), ImGuiCond_Always);
		ImGui::SetNextWindowSize(ImVec2(totalWidth, totalHeight), ImGuiCond_Always);
		
		// Transparent container style
		ScopedStyle windowPadding(ImGuiStyleVar_WindowPadding, ImVec2(kPadding, kPadding));
		ScopedStyle windowRounding(ImGuiStyleVar_WindowRounding, 0.0f);
		ScopedStyle windowItemSpacing(ImGuiStyleVar_ItemSpacing, ImVec2(kSpacing, 0));
		ScopedStyle windowBorder(ImGuiStyleVar_WindowBorderSize, 0.0f);
		
		ScopedColor windowColors({
			{ImGuiCol_WindowBg, Color(0, 0, 0, 0)},
			{ImGuiCol_Border, Color(0, 0, 0, 0)}
		});
		
		ImGuiWindowFlags windowFlags = 
			ImGuiWindowFlags_NoDecoration | 
			ImGuiWindowFlags_NoMove | 
			ImGuiWindowFlags_NoScrollbar | 
			ImGuiWindowFlags_NoScrollWithMouse |
			ImGuiWindowFlags_NoSavedSettings |
			ImGuiWindowFlags_NoFocusOnAppearing |
			ImGuiWindowFlags_NoDocking;
		
		ImGui::Begin("##FloatingToolbar", nullptr, windowFlags);
		
		// Play/Stop Button
		RenderPlayStopButton(sceneState, toolbarEnabled);
		ImGui::SameLine(0.0f, 2.0f);
		RenderPlayOptions(sceneState);
		
		SameLine();
		
		// Simulate Button
		RenderSimulateButton(sceneState, toolbarEnabled);

		SameLine();

		// Pause / Step: only while Play or Simulate runs
		RenderPauseButtons(sceneState, toolbarEnabled);
		
		ImGui::End();
	}

	// ============================================================================
	// PLAY/STOP BUTTON
	// ============================================================================

	void ToolbarPanel::RenderPlayStopButton(SceneMode sceneState, bool enabled) {
		using namespace UI;
		
		bool isPlaying = (sceneState == SceneState::Play);
		Ref<Texture2D> icon = isPlaying ? m_IconStop : m_IconPlay;
		const char* fallback = isPlaying ? "■" : "▶";
		const char* tooltip = isPlaying ? "Stop (Ctrl+P)" : "Play (Ctrl+P)";
		
		ToolbarButtonProps props;
		props.Id = "PlayButton";
		props.Icon = icon;
		props.FallbackText = fallback;
		props.Size = kButtonSize;
		props.IsEnabled = enabled;
		props.TooltipTitle = tooltip;
		props.Tint = enabled ? Colors::TextPrimary() : Colors::TextMuted();
		
		if (ToolbarButton(props)) {
			if (sceneState == SceneState::Edit || sceneState == SceneState::Simulate) {
				LNX_LOG_INFO("Play button clicked");
				if (m_OnPlayCallback) m_OnPlayCallback();
			}
			else if (sceneState == SceneState::Play) {
				LNX_LOG_INFO("Stop button clicked");
				if (m_OnStopCallback) m_OnStopCallback();
			}
		}
	}

	// ============================================================================
	// PLAY OPTIONS: players (multiplayer Play), simulated network
	// ============================================================================

	void ToolbarPanel::RenderPlayOptions(SceneMode sceneState) {
		PlayNetwork::Options& o = PlayNetwork::Get();
		const ImVec2 at = ImGui::GetCursorScreenPos();
		ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
		if (ImGui::Button("##playoptions", ImVec2(kOptionsWidth, kButtonSize))) ImGui::OpenPopup("PlayOptions");
		ImGui::PopStyleColor();
		ImDrawList* dl = ImGui::GetWindowDrawList();
		const ImU32 col = ImGui::GetColorU32(o.Players > 1 ? UI::Colors::Info().ToImVec4() : UI::Colors::TextSecondary().ToImVec4());
		const float cx = at.x + kOptionsWidth * 0.5f, cy = at.y + kButtonSize * 0.5f;
		dl->AddTriangleFilled(ImVec2(cx - 4.0f, cy - 2.0f), ImVec2(cx + 4.0f, cy - 2.0f), ImVec2(cx, cy + 3.0f), col);
		if (o.Players > 1) dl->AddText(ImVec2(at.x + 1.0f, at.y - 2.0f), col, std::to_string(o.Players).c_str());
		if (ImGui::IsItemHovered()) ImGui::SetTooltip(o.Players > 1 ? "Play options: %d players (this editor hosts)" : "Play options: players, network", o.Players);

		ImGui::SetNextWindowSizeConstraints(ImVec2(300.0f, 0.0f), ImVec2(380.0f, 600.0f));
		if (!UI::ContextMenu::Begin("PlayOptions")) return;
		const bool editing = sceneState != SceneState::Play;
		ImGui::TextDisabled("Multiplayer");
		ImGui::BeginDisabled(!editing);
		ImGui::SetNextItemWidth(140.0f);
		UI::SliderInt("Players", &o.Players, 1, 4, o.Players == 1 ? "1 (offline)" : "%d");
		if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
			ImGui::SetTooltip("More than 1: Play hosts the game in this editor and opens a game window for each other player, which joins it");
		int port = o.Port;
		ImGui::SetNextItemWidth(140.0f);
		if (ImGui::InputInt("Port", &port, 0)) o.Port = static_cast<uint16_t>(std::clamp(port, 1024, 65535));
		ImGui::Spacing();
		ImGui::TextDisabled("Simulated network (every player)");
		ImGui::SetNextItemWidth(140.0f);
		ImGui::DragFloat("Lag (ms)", &o.LagMs, 1.0f, 0.0f, 1000.0f, "%.0f");
		ImGui::SetNextItemWidth(140.0f);
		ImGui::DragFloat("Jitter (ms)", &o.JitterMs, 1.0f, 0.0f, 500.0f, "%.0f");
		ImGui::SetNextItemWidth(140.0f);
		ImGui::DragFloat("Loss (%)", &o.LossPercent, 0.5f, 0.0f, 50.0f, "%.1f");
		ImGui::EndDisabled();
		if (!editing) ImGui::TextDisabled("(applies to the next Play)");

		// The session while it runs
		if (NetSession::GetRole() != NetSession::Role::Offline) {
			ImGui::Separator();
			const NetSession::Stats stats = NetSession::GetStats();
			ImGui::Text("Hosting on port %u: %zu players, %u objects", NetSession::GetPort(), NetSession::GetPlayers().size(), stats.Objects);
			ImGui::Text("up %.1f KB/s  down %.1f KB/s", stats.SentKBs, stats.ReceivedKBs);
			for (const NetSession::Player& p : NetSession::GetPlayers())
				ImGui::BulletText("%u  %s%s  %.0f ms", p.Id, p.Name.c_str(), p.InScene ? "" : " (loading)", p.PingMs);
		}
		if (!PlayNetwork::LastError().empty()) ImGui::TextColored(UI::Colors::Danger().ToImVec4(), "%s", PlayNetwork::LastError().c_str());
		UI::ContextMenu::End();
	}

	// ============================================================================
	// SIMULATE BUTTON
	// ============================================================================

	void ToolbarPanel::RenderSimulateButton(SceneMode sceneState, bool enabled) {
		using namespace UI;
		
		bool isSimulating = (sceneState == SceneState::Simulate);
		Ref<Texture2D> icon = isSimulating ? m_IconStop : m_IconSimulate;
		const char* fallback = isSimulating ? "■" : "🔁";
		const char* tooltip = isSimulating ? "Stop simulating" : "Simulate: the physics without the scripts of the game, seen from the editor.\nGrab, push and move what there is";
		
		ToolbarButtonProps props;
		props.Id = "SimulateButton";
		props.Icon = icon;
		props.FallbackText = fallback;
		props.Size = kButtonSize;
		props.IsEnabled = enabled;
		props.TooltipTitle = tooltip;
		props.Tint = enabled ? Colors::TextPrimary() : Colors::TextMuted();
		
		if (ToolbarButton(props)) {
			if (sceneState == SceneState::Edit || sceneState == SceneState::Play) {
				LNX_LOG_INFO("Simulate button clicked");
				if (m_OnSimulateCallback) m_OnSimulateCallback();
			}
			else if (sceneState == SceneState::Simulate) {
				LNX_LOG_INFO("Stop simulate button clicked");
				if (m_OnStopCallback) m_OnStopCallback();
			}
		}
	}

	// ============================================================================
	// PAUSE / STEP BUTTONS
	// ============================================================================

	void ToolbarPanel::RenderPauseButtons(SceneMode sceneState, bool enabled) {
		using namespace UI;

		const bool running = enabled && sceneState != SceneState::Edit;
		const bool paused = running && m_IsPaused && m_IsPaused();

		ToolbarButtonProps pause;
		pause.Id = "PauseButton";
		pause.Icon = paused ? m_IconPlay : m_IconPause;
		pause.FallbackText = paused ? "▶" : "||";
		pause.Size = kButtonSize;
		pause.IsEnabled = running;
		pause.IsSelected = paused;
		pause.TooltipTitle = paused ? "Resume (Ctrl+Shift+P)" : "Pause (Ctrl+Shift+P)";
		pause.TooltipDescription = running ? nullptr : "Available while playing or simulating";
		pause.Tint = running ? Colors::TextPrimary() : Colors::TextMuted();
		if (ToolbarButton(pause) && m_OnPauseCallback) m_OnPauseCallback();

		SameLine();

		ToolbarButtonProps step;
		step.Id = "StepButton";
		step.Icon = m_IconStep;
		step.FallbackText = ">|";
		step.Size = kButtonSize;
		step.IsEnabled = paused;
		step.TooltipTitle = "Next frame (F10)";
		step.TooltipDescription = paused ? nullptr : "Pause first to advance frame by frame";
		step.Tint = paused ? Colors::TextPrimary() : Colors::TextMuted();
		if (ToolbarButton(step) && m_OnStepCallback) m_OnStepCallback();
	}

} // namespace Lunex
