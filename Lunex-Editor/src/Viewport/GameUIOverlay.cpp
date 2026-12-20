#include "stpch.h"
#include "GameUIOverlay.h"

#include "Editor/Selection/EntitySelection.h"
#include "Gameplay/DebugDraw.h"
#include "Scene/Scene.h"
#include "Scene/Components.h"
#include "Scene/Systems/UISystem.h"
#include "Cinematics/SequenceScreen.h"

#include <imgui.h>

namespace Lunex {

	void GameUIOverlay::Draw(Scene* scene, EntitySelection& selection, const ViewportProjection& projection, SceneMode mode, bool hovered, bool focused) {
		m_Editing = false;
		if (!scene) return;
		if (mode == SceneMode::Edit && !ShowWhileEditing) {
			// The fades and subtitles of the Sequencer still show
			const auto& rect = projection.GetRect();
			Cinematics::DrawScreen(ImGui::GetWindowDrawList(), rect.Min, rect.Size());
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
		view.Pointer = play && hovered;
		view.Keys = play && (hovered || focused) && (!ImGui::GetIO().WantTextInput || UISystem::IsTyping());
		view.ViewProjection = &viewProjection;
		if (editing) view.Highlight = static_cast<uint32_t>(selected);
		if (mode != SceneMode::Edit) DebugDraw::Render(ImGui::GetWindowDrawList(), viewProjection, view.Min, view.Size, scene->IsPaused() ? 0.0f : ImGui::GetIO().DeltaTime);
		UISystem::Render(*scene, ImGui::GetWindowDrawList(), view);
		if (!editing) return;

		m_Gizmo.Draw(*scene, selection, ImGui::GetWindowDrawList(), hovered, {});
		m_Editing = m_Gizmo.IsOver();
	}

}
