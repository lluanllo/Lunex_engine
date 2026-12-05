#pragma once

/**
 * @file GraphicsAPISwitch.h
 * @brief Switching between OpenGL and Vulkan: the editor relaunches itself on the other API
 * and the new process picks up where this one was (scene, unsaved changes included, its file,
 * camera, selection and window), through an EditorSessionState in a temporary folder.
 */

#include <functional>

namespace Lunex {

	class SceneSession;
	class EditorCamera;
	class EntitySelection;

	class GraphicsAPISwitch {
	public:
		GraphicsAPISwitch(SceneSession& scenes, EditorCamera& camera, EntitySelection& selection)
			: m_Scenes(scenes), m_Camera(camera), m_Selection(selection) {}

		// Stops the game, saves this session and relaunches the editor
		void Switch(bool vulkan);

		// In the relaunched editor, once its project is open: restores the session the first
		// time it is called. True when a session was restored
		bool RestoreOnce();

	private:
		bool Restore();

		SceneSession& m_Scenes;
		EditorCamera& m_Camera;
		EntitySelection& m_Selection;
		bool m_RestoreChecked = false;
	};

}
