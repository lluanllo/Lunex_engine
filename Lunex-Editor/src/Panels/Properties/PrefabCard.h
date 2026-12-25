#pragma once

/**
 * @file PrefabCard.h
 * @brief The top of the Properties panel for an entity of a linked prefab copy: the file,
 * Apply / Revert / Unlink, and what this entity changed. Undo needs nothing here: the scene
 * changes of a button are one step (the prefab file is not undone).
 */

#include "Scene/Entity.h"
#include "Asset/PrefabLinks.h"

#include <filesystem>
#include <functional>

namespace Lunex {

	class PrefabCard {
	public:
		std::function<void(const std::filesystem::path&)> OnReveal;   // the file, in the content browser

		// True: a button changed the scene (the entity may be gone: draw nothing else this frame)
		bool Draw(Entity entity);

	private:
		uint64_t m_Entity = 0;
		double m_Time = 0.0;
		std::string m_State;          // what m_Changes was found with
		PrefabLinks::Paths m_Changes;
	};

}
