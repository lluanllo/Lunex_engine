#pragma once

/**
 * @file EditorSessionState.h
 * @brief What survives the relaunch of a graphics API switch: the unsaved scene (written next
 * to the state file), the editor camera, the selection, the window and the path of the
 * user's scene. Lives in a temp folder; the user's files are not touched.
 */

#include "Utils/PlatformUtils.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <filesystem>
#include <optional>
#include <vector>

namespace Lunex {

	struct EditorSessionState {
		glm::vec3 CameraPosition{ 0.0f };
		glm::vec3 CameraForward{ 0.0f, 0.0f, -1.0f };
		float CameraDistance = 10.0f;
		bool Orthographic = false;
		std::vector<uint64_t> Selected;          // entity UUIDs
		std::optional<WindowPlacement> Window;
		std::filesystem::path ScenePath;         // the user's scene file (empty: never saved)

		static std::filesystem::path Directory();
		static std::filesystem::path StateFile() { return Directory() / "State.txt"; }
		static std::filesystem::path SceneFile() { return Directory() / "Scene.lunex"; }

		// Command line flag that points the relaunched editor at the state file
		static constexpr const char* RestoreFlag = "--restore-session";
		// The state file given on the command line, empty when not relaunched
		static std::filesystem::path FromCommandLine();

		bool Write(const std::filesystem::path& file) const;
		static std::optional<EditorSessionState> Read(const std::filesystem::path& file);
		// Removes the state file and the scene next to it
		static void Discard(const std::filesystem::path& file);
	};

}
