#include "stpch.h"
#include "GraphicsAPISwitch.h"

#include "EditorSessionState.h"
#include "Editor/Scene/SceneSession.h"
#include "Editor/Selection/EntitySelection.h"
#include "Scene/Scene.h"
#include "Scene/Camera/EditorCamera.h"
#include "Project/Project.h"
#include "Project/ProjectManager.h"
#include "Core/Application.h"
#include "Utils/PlatformUtils.h"
#include "RHI/RHI.h"

namespace Lunex {

	void GraphicsAPISwitch::Switch(bool vulkan) {
		m_Scenes.Stop();
		RHI::SetPreferredAPI(vulkan ? RHI::GraphicsAPI::Vulkan : RHI::GraphicsAPI::OpenGL);

		std::vector<std::string> args;
		auto project = ProjectManager::GetActiveProject();
		if (project) args.push_back(project->GetProjectPath().string());
		args.push_back(vulkan ? "--vulkan" : "--opengl");

		// This session (unsaved scene too) in a temp folder for the relaunched editor
		if (project && m_Scenes.Edited()) {
			EditorSessionState state;
			state.CameraPosition = m_Camera.GetPosition();
			state.CameraForward = m_Camera.GetForwardDirection();
			state.CameraDistance = m_Camera.GetDistance();
			state.Orthographic = m_Camera.IsOrthographic();
			for (Entity e : m_Selection.GetAll())
				if (e) state.Selected.push_back(static_cast<uint64_t>(e.GetUUID()));
			state.Window = GetMainWindowPlacement();
			state.ScenePath = m_Scenes.Path();
			if (state.Write(EditorSessionState::StateFile())) {
				m_Scenes.SaveTo(EditorSessionState::SceneFile());
				args.push_back(EditorSessionState::RestoreFlag);
				args.push_back(EditorSessionState::StateFile().string());
			}
		}
		LNX_LOG_INFO("Switching graphics API to {0}", vulkan ? "Vulkan" : "OpenGL");
		if (RestartApplication(args)) Application::Get().Close();
		else LNX_LOG_ERROR("Could not relaunch the editor; the new graphics API applies on the next start");
	}

	bool GraphicsAPISwitch::RestoreOnce() {
		if (m_RestoreChecked) return false;
		m_RestoreChecked = true;
		return Restore();
	}

	bool GraphicsAPISwitch::Restore() {
		const std::filesystem::path stateFile = EditorSessionState::FromCommandLine();
		if (stateFile.empty()) return false;
		const auto state = EditorSessionState::Read(stateFile);
		if (!state) return false;

		const std::filesystem::path scene = stateFile.parent_path() / EditorSessionState::SceneFile().filename();
		if (std::filesystem::exists(scene)) {
			m_Scenes.Open(scene);
			m_Scenes.SetPath(state->ScenePath);   // Save keeps writing to the user's scene
		}
		m_Camera.SetDistance(state->CameraDistance);
		m_Camera.SetFromTransform(state->CameraPosition, state->CameraForward);
		m_Camera.SetOrthographic(state->Orthographic);
		for (uint64_t id : state->Selected)
			if (Entity e = m_Scenes.Active()->GetEntityByUUID(UUID(id))) m_Selection.Add(e);
		if (state->Window) SetMainWindowPlacement(*state->Window);

		EditorSessionState::Discard(stateFile);
		LNX_LOG_INFO("Session restored after the graphics API switch ({0})", RHI::GraphicsAPIName(RHI::GetCurrentAPI()));
		return true;
	}

}
