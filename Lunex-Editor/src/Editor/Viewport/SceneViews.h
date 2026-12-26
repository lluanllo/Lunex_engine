#pragma once

/**
 * @file SceneViews.h
 * @brief Where the editor looks at each scene from: the view it was left with, put back when the
 * scene is opened again, and the views saved with a name to come back to a place of the map.
 *
 * A scene opened for the first time is seen through its own camera. The saved views belong to the
 * project (EditorViews.txt, next to the project file); the last ones to this computer
 * (Cache/Editor/LastViews.txt).
 */

#include <glm/glm.hpp>

#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace Lunex {

	class EditorCamera;
	class Scene;

	struct EditorView {
		std::string Name;
		glm::vec3 Position{ 0.0f };
		glm::vec3 Forward{ 0.0f, 0.0f, -1.0f };
		float Distance = 10.0f;   // to the point it orbits around

		static EditorView Of(const EditorCamera& camera, std::string name = {});
		void ApplyTo(EditorCamera& camera) const;
		bool SamePlace(const EditorView& other) const;
	};

	class SceneViews {
	public:
		// Once per frame while editing: puts the view back when another scene was opened
		void Update(float deltaSeconds, const std::filesystem::path& scene, Scene& world, EditorCamera& camera);
		// Writes what is not on disk yet (the editor closes)
		void Flush();

		// The saved views of the scene that is open, in the order of their keys (Shift+1 to Shift+9)
		const std::vector<EditorView>& Saved() const;
		// A view that has a scene file to belong to
		bool CanSave() const { return !m_Key.empty(); }
		// At `index`, or at the end when there are not so many. The name stays when none is given
		void Save(size_t index, const EditorCamera& camera, const std::string& name = {});
		void Remove(size_t index);
		bool Go(size_t index, EditorCamera& camera) const;

	private:
		using Views = std::map<std::string, std::vector<EditorView>>;   // by scene, from the project folder
		void Load(const std::filesystem::path& project);
		static Views Read(const std::filesystem::path& file);
		static void Write(const std::filesystem::path& file, const Views& views);
		std::filesystem::path SavedFile() const { return m_Project / "EditorViews.txt"; }
		std::filesystem::path LastFile() const { return m_Project / "Cache" / "Editor" / "LastViews.txt"; }

		std::filesystem::path m_Project;
		std::filesystem::path m_Scene;
		std::string m_Key;
		Views m_Saved, m_Last;
		bool m_LastChanged = false;
		float m_Elapsed = 0.0f;
	};

}
