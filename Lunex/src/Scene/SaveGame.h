#pragma once

/**
 * @file SaveGame.h
 * @brief Save slots: the running scene plus the values stored by scripts
 *
 * A slot is a YAML file in %APPDATA%/Lunex/Saves/<project>. It holds every entity of the scene,
 * the velocities of the rigid bodies, the current scene path and a key / value store that scripts
 * fill with whatever they need (score, inventory...).
 */

#include <glm/glm.hpp>

#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

namespace Lunex {

	class Scene;

	class SaveGame {
	public:
		struct SlotInfo { std::string Name; std::string Scene; std::string Date; };

		// ---- Slots ----
		static bool Save(Scene& scene, const std::string& slot);
		static bool Exists(const std::string& slot);
		static bool Delete(const std::string& slot);
		static std::vector<SlotInfo> List();
		// Values now, scene at the end of the frame (see ConsumePendingLoad)
		static bool RequestLoad(const std::string& slot);
		static bool ConsumePendingLoad(std::string& outSlot, std::string& outScenePath);
		// Puts the saved values and entities into a scene that is about to start
		static bool Restore(Scene& scene, const std::string& slot);
		// Velocities of the bodies, once the scene is running
		static void RestoreVelocities(Scene& scene, const std::string& slot);

		// ---- Values (kept between scenes while playing) ----
		static void SetNumber(const std::string& key, double value);
		static double GetNumber(const std::string& key, double fallback);
		static void SetString(const std::string& key, const std::string& value);
		static std::string GetString(const std::string& key, const std::string& fallback);
		static bool HasKey(const std::string& key);
		static void RemoveKey(const std::string& key);
		static void ClearValues();

		// Scene file being played (relative to the assets): restored with the slot
		static void SetCurrentScene(const std::string& path);
		static const std::string& GetCurrentScene();

		static std::filesystem::path GetFolder();
	};

}
