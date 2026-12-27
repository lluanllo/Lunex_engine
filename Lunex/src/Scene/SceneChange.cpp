#include "stpch.h"
#include "SceneChange.h"

#include "Network/NetSession.h"
#include "Project/Project.h"
#include "Renderer/Vulkan/VulkanSceneRenderer.h"
#include "RHI/RHI.h"
#include "Scene/Scene.h"
#include "Scene/SceneLoader.h"

#include <imgui.h>

#include <cmath>

namespace Lunex {

	namespace {
		constexpr float kUnseen = 0.12f;            // shorter than this: no screen
		constexpr float kLoadMs = 14.0f, kShaderMs = 24.0f;
		constexpr float kLongestShaders = 120.0f;   // whatever happens, the game begins
		constexpr float kSceneShare = 0.8f;         // of the bar; the rest, the shaders

		bool IsVulkan() { return RHI::GetCurrentAPI() == RHI::GraphicsAPI::Vulkan; }

		bool AnyKey() {
			for (int key = ImGuiKey_NamedKey_BEGIN; key < ImGuiKey_NamedKey_END; key++)
				if (ImGui::IsKeyPressed(static_cast<ImGuiKey>(key), false)) return true;
			return false;
		}
	}

	bool SceneChange::Begin(const std::string& scene, const std::string& slot, bool first) {
		if (m_State == State::Loading && scene == m_Scene && slot == m_Slot) return true;   // (asked for every frame)
		if (!LoadingScreenConfig::Get().Enabled || SceneLoader::Get().IsReady(scene) || !SceneLoader::Get().Exists(scene)) {
			Cancel();
			return false;
		}
		const bool shown = m_State != State::None;
		m_Scene = scene;
		m_Slot = slot;
		m_Online = NetSession::GetRole() != NetSession::Role::Offline;
		m_Shown = {};
		m_Shown.Scene = LoadingView::NameOf(scene);
		m_Target = 0.0f;
		m_Time = 0.0f;
		if (!shown) m_View.Reset();
		if (first) m_Alpha = 1.0f;
		else if (!shown) m_Alpha = 0.0f;
		Go(State::Loading);
		SceneLoader::Get().Request(scene);
		return true;
	}

	void SceneChange::Go(State state) {
		m_State = state;
		m_StateTime = 0.0f;
		m_Frames = 0;
	}

	bool SceneChange::Update(float seconds) {
		if (m_State == State::None) return false;
		const LoadingScreenConfig& config = LoadingScreenConfig::Get();
		// (a frame that took long must not end a fade at once)
		const float dt = std::min(seconds, 0.05f), fade = dt / std::max(config.FadeSeconds, 0.01f);
		m_Time += dt;
		m_StateTime += seconds;
		m_Frames++;
		m_Shown.Progress += (m_Target - m_Shown.Progress) * (1.0f - std::exp(-dt * 12.0f));
		if (m_State != State::Leaving && (m_Alpha > 0.0f || m_Time > kUnseen)) m_Alpha = std::min(m_Alpha + fade, 1.0f);

		switch (m_State) {
			case State::None: break;
			case State::Loading: {
				SceneLoader& loader = SceneLoader::Get();
				loader.Update(kLoadMs);
				const SceneLoader::Status status = loader.GetStatus();
				if (status.Progress < 0.0f) return true;   // it could not be read: Take says it
				m_Shown.Stage = status.What;
				m_Shown.Detail = status.Detail;
				// (with a minimum time the bar takes it, instead of waiting full)
				const float time = config.MinimumSeconds > 0.0f ? std::min(m_Time / config.MinimumSeconds, 1.0f) : 1.0f;
				m_Target = std::max(m_Target, std::min(status.Progress, time) * kSceneShare);
				// Not in the middle of coming in, nor before what is written can be read
				return status.Progress >= 1.0f && (m_Alpha <= 0.0f || (m_Alpha >= 1.0f && m_Time >= config.MinimumSeconds));
			}
			case State::Shaders:
				if (UpdateShaders()) {
					if (IsVulkan()) VulkanSceneRenderer::Get().SetCompileBudget(-1.0f);
					m_Target = 1.0f;
					if (config.WaitForKey && !m_Online) { m_Shown.Waiting = true; Go(State::Waiting); }
					else Leave();
				}
				break;
			case State::Waiting:
				if (m_Frames > 1 && AnyKey()) Leave();
				break;
			case State::Leaving:
				m_Alpha -= fade;
				if (m_Alpha <= 0.0f) Cancel();
				break;
		}
		return false;
	}

	bool SceneChange::UpdateShaders() {
		if (m_Frames < 3) return false;   // (counted by the frames before)
		uint32_t left = 0;
		if (IsVulkan()) {
			const auto& stats = VulkanSceneRenderer::Get().GetStats();
			left = stats.ShadersWaiting + stats.PathCompiling;
		}
		m_MostShaders = std::max(m_MostShaders, left);
		if (left == 0) return true;
		if (m_StateTime > kLongestShaders) {
			LNX_LOG_WARN("Loading screen: {0} shaders are still compiling after {1:.0f} s, the game begins without them", left, m_StateTime);
			return true;
		}
		const uint32_t done = m_MostShaders - left;
		m_Shown.Stage = "Compiling shaders";
		m_Shown.Detail = std::to_string(done) + " of " + std::to_string(m_MostShaders);
		m_Target = std::max(m_Target, kSceneShare + (1.0f - kSceneShare) * static_cast<float>(done) / static_cast<float>(m_MostShaders));
		return false;
	}

	void SceneChange::Taken(bool changed) {
		if (m_State != State::Loading) return;
		if (m_Alpha <= 0.0f || !changed) { if (m_Alpha <= 0.0f) Cancel(); else Leave(); return; }
		LNX_LOG_INFO("Loading screen: {0} in {1:.1f} s", m_Scene, m_StateTime);
		m_MostShaders = 0;
		if (IsVulkan()) VulkanSceneRenderer::Get().SetCompileBudget(kShaderMs);
		Go(State::Shaders);
	}

	void SceneChange::Leave() {
		m_Shown.Progress = 1.0f;
		Go(State::Leaving);
	}

	void SceneChange::Cancel() {
		if (m_State == State::Shaders && IsVulkan()) VulkanSceneRenderer::Get().SetCompileBudget(-1.0f);
		m_State = State::None;
		m_Alpha = 0.0f;
		m_View.Reset();
	}

	void SceneChange::HoldStill(Scene& scene) {
		const Scene* const held = Holds() ? &scene : nullptr;
		if (held == m_Held) return;
		if (held || m_Held == &scene) scene.SetPaused(held != nullptr);
		m_Held = held;
	}

	void SceneChange::Draw(ImDrawList* dl, const glm::vec2& min, const glm::vec2& size) {
		if (m_State != State::None) m_View.Draw(dl, min, size, m_Shown, m_Time, m_Alpha, true);
	}

}
