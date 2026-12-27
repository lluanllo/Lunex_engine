#pragma once

/**
 * @file EditorLoading.h
 * @brief Opens projects and scenes a step per frame, with the loading screen saying which one:
 * the project, the models and entities of the scene, the renderer, the shaders of its materials.
 */

#include "LoadingScreen.h"

#include <functional>

namespace Lunex {

	class SceneSession;

	class EditorLoading {
	public:
		explicit EditorLoading(SceneSession& scenes) : m_Scenes(scenes) {}

		// `open` loads the project (and asks for its scene with OpenScene); it runs once the screen is seen
		// `work`: something that has to end before (a copy of the project); it says how far it is, 0..1, and what it does
		void OpenProject(const std::filesystem::path& projectFile, std::function<bool()> open, std::function<float(std::string&)> work = {});
		// `done` with whether it opened, before its first frame is drawn
		void OpenScene(const std::filesystem::path& file, std::function<void(bool)> done = {});

		// Once per frame, before the viewport is drawn
		void Update();
		void OnImGuiRender() { m_Screen.OnImGuiRender(); }

		bool IsActive() const { return m_Step != Step::None; }
		// Nothing of the scene is seen, and the renderer is not to be touched yet
		bool HoldsViewport() const { return m_Step == Step::Work || m_Step == Step::Project || m_Step == Step::Renderer || (m_Step == Step::Scene && m_Screen.Covers()); }

	private:
		enum class Step { None, Work, Project, Scene, Renderer, Shaders };
		void Go(Step step) { m_Step = step; m_Frames = 0; }
		void End();

		SceneSession& m_Scenes;
		LoadingScreen m_Screen;
		Step m_Step = Step::None;
		int m_Frames = 0;                // in this step
		uint32_t m_MostShaders = 0;
		std::function<float(std::string&)> m_Work;
		std::function<bool()> m_OpenProject;
		std::function<void(bool)> m_Done;
	};

}
