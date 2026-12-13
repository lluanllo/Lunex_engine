#include "stpch.h"
#include "SelectionHierarchy.h"
#include "EntitySelection.h"

#include "Scene/Scene.h"

namespace Lunex {

	std::vector<Entity> SelectedWithDescendants(Scene& scene, const EntitySelection& selection, size_t limit) {
		std::vector<Entity> result;
		std::vector<Entity> pending(selection.GetAll().begin(), selection.GetAll().end());
		while (!pending.empty() && result.size() < limit) {
			Entity entity = pending.back();
			pending.pop_back();
			if (!entity) continue;
			result.push_back(entity);
			for (Entity child : scene.GetChildren(entity)) pending.push_back(child);
		}
		return result;
	}

}
