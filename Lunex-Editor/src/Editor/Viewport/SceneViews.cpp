#include "stpch.h"
#include "SceneViews.h"

#include "Log/Log.h"
#include "Project/Project.h"
#include "Scene/Camera/EditorCamera.h"
#include "Scene/Components.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"

#include <fstream>
#include <sstream>

namespace Lunex {

	namespace {
		constexpr float kWriteEvery = 2.0f;   // seconds
	}

	// ---- A view ----

	EditorView EditorView::Of(const EditorCamera& camera, std::string name) {
		return { std::move(name), camera.GetPosition(), camera.GetForwardDirection(), camera.GetDistance() };
	}

	void EditorView::ApplyTo(EditorCamera& camera) const {
		if (glm::dot(Forward, Forward) < 1e-6f) return;
		camera.SetFromTransform(Position, Forward);
		camera.SetDistance(Distance);
	}

	bool EditorView::SamePlace(const EditorView& other) const {
		return glm::distance(Position, other.Position) < 1e-3f && glm::distance(Forward, other.Forward) < 1e-4f &&
			std::abs(Distance - other.Distance) < 1e-3f;
	}

	// ---- Following the open scene ----

	void SceneViews::Update(float deltaSeconds, const std::filesystem::path& scene, Scene& world, EditorCamera& camera) {
		const std::filesystem::path project = Project::GetActive() ? Project::GetActive()->GetProjectDirectory() : std::filesystem::path();
		if (project != m_Project) Load(project);

		if (scene != m_Scene) {
			m_Scene = scene;
			std::error_code error;
			const std::filesystem::path relative = scene.empty() || m_Project.empty() ? std::filesystem::path() : std::filesystem::relative(scene, m_Project, error);
			m_Key = error ? std::string() : relative.generic_string();
			if (m_Key.empty()) return;
			const auto last = m_Last.find(m_Key);
			if (last != m_Last.end() && !last->second.empty()) last->second.front().ApplyTo(camera);
			else if (Entity eye = world.GetPrimaryCameraEntity()) {
				const glm::mat4 transform = world.GetWorldTransform(eye);
				EditorView{ {}, glm::vec3(transform[3]), -glm::vec3(transform[2]), camera.GetDistance() }.ApplyTo(camera);
			}
			return;
		}
		if (m_Key.empty()) return;

		// (a straight view of an axis is a moment of work, not a place)
		if (!camera.IsOrthographic()) {
			std::vector<EditorView>& last = m_Last[m_Key];
			const EditorView now = EditorView::Of(camera);
			if (last.empty() || !last.front().SamePlace(now)) {
				last.assign(1, now);
				m_LastChanged = true;
			}
		}
		m_Elapsed += deltaSeconds;
		if (m_Elapsed >= kWriteEvery) {
			m_Elapsed = 0.0f;
			Flush();
		}
	}

	void SceneViews::Flush() {
		if (!m_LastChanged || m_Project.empty()) return;
		m_LastChanged = false;
		Write(LastFile(), m_Last);
	}

	// ---- The saved ones ----

	const std::vector<EditorView>& SceneViews::Saved() const {
		static const std::vector<EditorView> none;
		const auto found = m_Saved.find(m_Key);
		return m_Key.empty() || found == m_Saved.end() ? none : found->second;
	}

	void SceneViews::Save(size_t index, const EditorCamera& camera, const std::string& name) {
		if (!CanSave()) return;
		std::vector<EditorView>& views = m_Saved[m_Key];
		if (index >= views.size()) {
			index = views.size();
			views.push_back({ "View " + std::to_string(index + 1) });
		}
		views[index] = EditorView::Of(camera, name.empty() ? views[index].Name : name);
		Write(SavedFile(), m_Saved);
	}

	void SceneViews::Remove(size_t index) {
		const auto found = m_Saved.find(m_Key);
		if (found == m_Saved.end() || index >= found->second.size()) return;
		found->second.erase(found->second.begin() + static_cast<std::ptrdiff_t>(index));
		if (found->second.empty()) m_Saved.erase(found);
		Write(SavedFile(), m_Saved);
	}

	bool SceneViews::Go(size_t index, EditorCamera& camera) const {
		const std::vector<EditorView>& views = Saved();
		if (index >= views.size()) return false;
		views[index].ApplyTo(camera);
		return true;
	}

	// ---- Files ----

	void SceneViews::Load(const std::filesystem::path& project) {
		Flush();
		m_Project = project;
		m_Scene.clear();
		m_Key.clear();
		m_Saved = project.empty() ? Views() : Read(SavedFile());
		m_Last = project.empty() ? Views() : Read(LastFile());
	}

	// A line `Scene <path>` and, under it, one per view: `View x y z  forward  distance  name`
	SceneViews::Views SceneViews::Read(const std::filesystem::path& file) {
		Views views;
		std::ifstream in(file);
		std::vector<EditorView>* list = nullptr;
		for (std::string line; std::getline(in, line);) {
			std::istringstream words(line);
			std::string kind;
			words >> kind;
			if (kind == "Scene") {
				std::string scene;
				std::getline(words >> std::ws, scene);
				list = scene.empty() ? nullptr : &views[scene];
			}
			else if (kind == "View" && list) {
				EditorView view;
				words >> view.Position.x >> view.Position.y >> view.Position.z >> view.Forward.x >> view.Forward.y >> view.Forward.z >> view.Distance;
				if (!words) continue;
				std::getline(words >> std::ws, view.Name);
				list->push_back(view);
			}
		}
		return views;
	}

	void SceneViews::Write(const std::filesystem::path& file, const Views& views) {
		std::error_code error;
		std::filesystem::create_directories(file.parent_path(), error);
		std::ofstream out(file);
		if (!out) {
			LNX_LOG_WARN("Views of the editor: {0} could not be written", file.string());
			return;
		}
		for (const auto& [scene, list] : views) {
			out << "Scene " << scene << "\n";
			for (const EditorView& view : list)
				out << "View " << view.Position.x << " " << view.Position.y << " " << view.Position.z << " " << view.Forward.x << " " << view.Forward.y << " "
					<< view.Forward.z << " " << view.Distance << " " << view.Name << "\n";
		}
	}

}
