#pragma once

/**
 * @file PhysicsLayers.h
 * @brief The collision layers of the project: a name for each and which ones collide with which
 * (Project Settings > Physics). Bodies and characters say the layer they are in; raycasts and the
 * other queries can ask for some of them only.
 *
 * In the Bullet world a layer is one bit of the filter group, and the row of the matrix is the mask.
 */

#include <array>
#include <cstdint>
#include <string>
#include <vector>

class btDiscreteDynamicsWorld;
class btRigidBody;

namespace Lunex {

	class Entity;
	class SettingsFieldVisitor;

	namespace PhysicsLayers {

		constexpr int kCount = 16;
		constexpr uint32_t kAll = 0xFFFFFFFFu;

		struct Config {
			std::array<std::string, kCount> Names;      // empty: not used
			std::array<uint32_t, kCount> Collides;      // bit j of [i]: i and j collide (kept symmetric)
			Config();
		};
		Config& Get();
		void Fields(Config& config, SettingsFieldVisitor& visitor);

		// -1 when there is none with that name (upper and lower case are the same)
		int Find(const std::string& name);
		std::string Name(int layer);
		bool Collide(int a, int b);
		void SetCollide(int a, int b, bool collide);

		// "Enemy, Player": the bits of those layers; empty: all of them. Names that do not exist give none
		uint32_t MaskOf(const std::string& names);

		// The layer an entity collides in: its rigidbody's or its character's, else that of what it hangs from
		int Of(Entity entity);
		// Moves it (its body or its character) to another one, running or not
		bool Set(Entity entity, int layer);

		// Bullet's filter of a layer
		inline int Group(int layer) { return 1 << layer; }
		int Mask(int layer);
		void Add(btDiscreteDynamicsWorld& world, btRigidBody& body, int layer);
	}

}
