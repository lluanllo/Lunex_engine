#include "stpch.h"
#include "GameUIOverlay.h"

#include "Editor/Selection/EntitySelection.h"
#include "Gameplay/DebugDraw.h"
#include "Scene/Scene.h"
#include "Scene/Components.h"
#include "Scene/SceneChange.h"
#include "Scene/Systems/UISystem.h"

#include <imgui.h>

namespace Lunex {

	void GameUIOverlay::Draw(Scene* scene, EntitySelection& selection, const ViewportProjection& projection, SceneMode mode, bool showInterface, bool hovered, bool focused) {
		m_Editing = false;
		if (!scene) return;
		// Only it, once nothing of the game is seen
		if (m_Loading && m_Loading->HidesGame()) {
			m_Loading->Draw(ImGui::GetWindowDrawList(), projection.GetRect().Min, projection.GetRect().Size());
			return;
		}
		const bool play = mode == SceneMode::Play;
		Entity selected = selection.GetActive();
		const bool editing = !play && selected && selected.HasComponent<UIElementComponent>();

		glm::mat4 viewProjection = projection.GetProjection() * projection.GetView();
		if (play) UISystem::GameViewProjection(*scene, viewProjection);
		UISystem::View view;
		view.Min = projection.GetRect().Min;
		view.Size = projection.GetRect().Size();
		view.Running = play;
		const bool waits = m_Loading && m_Loading->IsLoading();
		view.Pointer = play && hovered && !waits;
		view.Keys = play && !waits && (hovered || focused) && (!ImGui::GetIO().WantTextInput || UISystem::IsTyping());
		view.ViewProjection = &viewProjection;
		if (editing) view.Highlight = static_cast<uint32_t>(selected);
		const uint32_t shown = selected ? static_cast<uint32_t>(selected) : 0xFFFFFFFFu;
		if (mode == SceneMode::Edit && !showInterface) view.ScreenOf = &shown;
		if (mode != SceneMode::Edit) DebugDraw::Render(ImGui::GetWindowDrawList(), viewProjection, view.Min, view.Size, scene->IsPaused() ? 0.0f : ImGui::GetIO().DeltaTime);
		UISystem::Render(*scene, ImGui::GetWindowDrawList(), view);
		if (m_Loading) m_Loading->Draw(ImGui::GetWindowDrawList(), projection.GetRect().Min, projection.GetRect().Size());
		if (!editing) return;

		m_Gizmo.Draw(*scene, selection, ImGui::GetWindowDrawList(), hovered, {});
		m_Editing = m_Gizmo.IsOver();
	}

}
