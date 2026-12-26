#pragma once

/**
 * @file NavGeometry.h
 * @brief What a navigation mesh is made from: the ground and walls of the scene inside the Nav
 * Mesh Volumes (static meshes, terrains, box colliders without a mesh), its modifiers and links.
 *
 * Not used: what moves (dynamic or kinematic bodies, characters, agents), obstacles (they make
 * holes while the game runs), triggers and skinned meshes.
 */

#include "Navigation/NavMesh.h"
#include "Scene/Entity.h"

#include <functional>
#include <vector>

namespace Lunex {
	class Scene;
}

namespace Lunex::Navigation {

	// The settings of the first volume. False when the scene has none
	bool GatherSettings(Scene& scene, NavSettings& settings);
	// `links` gets the entity of each link (ID - 1)
	NavInput GatherInput(Scene& scene, std::vector<Entity>* links = nullptr);
	// The same in two halves: what has to look at the scene now, and the rest (every triangle), on any thread
	std::function<NavInput()> GatherInputLater(Scene& scene, std::vector<Entity>* links = nullptr);
	// Changes when what the mesh is made from does: what there is, where, and how big (not every vertex)
	uint64_t InputSignature(Scene& scene);
	// Is the entity part of the ground the mesh is made from?
	bool IsStaticGeometry(Entity entity);
	// The same ground without any volume, inside a box: three corners for each triangle (WaterSystem). What is returned runs
	// on any thread. And a number that changes when that ground does
	std::function<std::vector<glm::vec3>()> GroundLater(Scene& scene, const glm::vec3& min, const glm::vec3& max);
	uint64_t GroundSignature(Scene& scene, const glm::vec3& min, const glm::vec3& max);
	// The box of an obstacle in the world
	NavBox ObstacleBox(Scene& scene, Entity entity);

}
