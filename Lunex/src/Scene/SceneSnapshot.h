#pragma once

/**
 * @file SceneSnapshot.h
 * @brief State of a scene as text, component by component (undo history, save games)
 *
 * Applying a snapshot only touches what differs: entities keep their identity and the components
 * that did not change keep their runtime state (loaded meshes, textures...).
 */

#include "Core/Core.h"

#include <cstdint>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

namespace Lunex {

	class Scene;

	class SceneSnapshot {
	public:
		struct EntityState {
			std::string Tag;
			std::string Text;                                 // serialized entity
			std::map<std::string, std::string> Components;    // component name -> YAML
		};

		std::vector<uint64_t> Order;
		std::unordered_map<uint64_t, Ref<const EntityState>> Entities;

		// Entities whose text equals `previous` share its state (cheap for big scenes)
		static Ref<SceneSnapshot> Capture(Scene& scene, const SceneSnapshot* previous = nullptr);
		// Incremental capture: a few entities per call. Returns true when the capture is complete.
		struct Progress { Ref<SceneSnapshot> Result; std::vector<uint64_t> Pending; size_t Next = 0; };
		static bool CaptureStep(Scene& scene, const SceneSnapshot* previous, Progress& progress, double budgetMs);

		bool SameAs(const SceneSnapshot& other) const;
		// Short description of what changed from `from` to this ("Move Cube", "Delete 3 entities"...)
		std::string DescribeChange(const SceneSnapshot& from) const;

		// Turns the scene (currently in state `from`) into this state
		void Apply(Scene& scene, const SceneSnapshot& from) const;
		// Turns the scene, whatever its state, into this state
		void Apply(Scene& scene) const;

		std::string ToText() const;
		static Ref<SceneSnapshot> FromText(const std::string& yaml);

		static Ref<const EntityState> ParseEntity(const std::string& text, uint64_t& outID);
	};

}
