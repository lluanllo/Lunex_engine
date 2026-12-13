#include "stpch.h"
#include "EditorSessionState.h"

#include "Core/Application.h"

#include <fstream>

namespace Lunex {

	std::filesystem::path EditorSessionState::Directory() {
		return std::filesystem::temp_directory_path() / "Lunex" / "APISwitch";
	}

	std::filesystem::path EditorSessionState::FromCommandLine() {
		const auto args = Application::Get().GetCommandLineArgs();
		for (int i = 1; i + 1 < args.Count; i++)
			if (std::string(args[i]) == RestoreFlag) return args[i + 1];
		return {};
	}

	bool EditorSessionState::Write(const std::filesystem::path& file) const {
		std::error_code error;
		std::filesystem::create_directories(file.parent_path(), error);
		std::ofstream out(file);
		if (!out) return false;
		out << "Position " << CameraPosition.x << " " << CameraPosition.y << " " << CameraPosition.z << "\n";
		out << "Forward " << CameraForward.x << " " << CameraForward.y << " " << CameraForward.z << "\n";
		out << "Distance " << CameraDistance << "\n";
		out << "Ortho " << (Orthographic ? 1 : 0) << "\n";
		for (uint64_t id : Selected) out << "Selected " << id << "\n";
		if (Window) out << "Window " << Window->X << " " << Window->Y << " " << Window->Width << " " << Window->Height << " " << (Window->Maximized ? 1 : 0) << "\n";
		out << "ScenePath " << ScenePath.string() << "\n";
		return static_cast<bool>(out);
	}

	std::optional<EditorSessionState> EditorSessionState::Read(const std::filesystem::path& file) {
		std::ifstream in(file);
		if (!in) return std::nullopt;
		EditorSessionState state;
		std::string key;
		while (in >> key) {
			if (key == "Position") in >> state.CameraPosition.x >> state.CameraPosition.y >> state.CameraPosition.z;
			else if (key == "Forward") in >> state.CameraForward.x >> state.CameraForward.y >> state.CameraForward.z;
			else if (key == "Distance") in >> state.CameraDistance;
			else if (key == "Ortho") { int ortho = 0; in >> ortho; state.Orthographic = ortho != 0; }
			else if (key == "Selected") { uint64_t id = 0; in >> id; state.Selected.push_back(id); }
			else if (key == "Window") {
				WindowPlacement window;
				int maximized = 0;
				in >> window.X >> window.Y >> window.Width >> window.Height >> maximized;
				window.Maximized = maximized != 0;
				state.Window = window;
			}
			else if (key == "ScenePath") {
				std::string rest;
				std::getline(in, rest);
				if (!rest.empty() && rest[0] == ' ') rest.erase(0, 1);
				state.ScenePath = rest;
			}
		}
		return state;
	}

	void EditorSessionState::Discard(const std::filesystem::path& file) {
		std::error_code error;
		std::filesystem::remove(file.parent_path() / SceneFile().filename(), error);
		std::filesystem::remove(file, error);
	}

}
