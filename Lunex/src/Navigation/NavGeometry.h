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

#include <vector>

namespace Lunex {
	class Scene;
}

namespace Lunex::Navigation {

	// The settings of the first volume. False when the scene has none
	bool GatherSettings(Scene& scene, NavSettings& settings);
	// `links` gets the entity of each link (ID - 1)
	NavInput GatherInput(Scene& scene, std::vector<Entity>* links = nullptr);
	// Is the entity part of the ground the mesh is made from?
	bool IsStaticGeometry(Entity entity);
	// The box of an obstacle in the world
	NavBox ObstacleBox(Scene& scene, Entity entity);

}
