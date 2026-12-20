#include "stpch.h"
#include "PhysicsLayers.h"

#include "Physics/Physics.h"
#include "Project/Settings/SettingsFieldVisitor.h"
#include "Scene/Components.h"
#include "Scene/Entity.h"
#include "Scene/Systems/CharacterSystem3D.h"
#include "Utils/TextUtils.h"

#include <algorithm>
#include <set>

namespace Lunex::PhysicsLayers {

	Config::Config() {
		Names[0] = "Default";
		Names[1] = "Player";
		Names[2] = "Enemy";
		Names[3] = "Projectile";
		Names[4] = "Item";
		Collides.fill(kAll);
	}

	Config& Get() {
		static Config config;
		return config;
	}

	void Fields(Config& c, SettingsFieldVisitor& v) {
		for (int i = 0; i < kCount; i++) {
			const std::string key = "Layer" + std::to_string(i);
			v.Field(key.c_str(), c.Names[i]);
			v.Field((key + "Collides").c_str(), c.Collides[i]);
		}
		if (c.Names[0].empty()) c.Names[0] = "Default";
	}

	int Find(const std::string& name) {
		const Config& c = Get();
		for (int i = 0; i < kCount; i++) if (!c.Names[i].empty() && TextUtils::SameNoCase(c.Names[i], name)) return i;
		return -1;
	}

	std::string Name(int layer) {
		if (layer < 0 || layer >= kCount) return {};
		const std::string& name = Get().Names[layer];
		return name.empty() ? "Layer " + std::to_string(layer) : name;
	}

	bool Collide(int a, int b) { return (Get().Collides[a] >> b) & 1u; }

	void SetCollide(int a, int b, bool collide) {
		auto set = [&](int i, int j) { uint32_t& row = Get().Collides[i]; row = collide ? row | (1u << j) : row & ~(1u << j); };
		set(a, b);
		set(b, a);
	}

	uint32_t MaskOf(const std::string& names) {
		const auto list = TextUtils::SplitList(names);
		if (list.empty()) return kAll;
		uint32_t mask = 0;
		for (const std::string& name : list) {
			const int layer = Find(name);
			if (layer >= 0) { mask |= 1u << layer; continue; }
			static std::set<std::string> s_Told;
			if (s_Told.insert(name).second) LNX_LOG_WARN("Physics: there is no collision layer called '{0}' (Project Settings > Physics)", name);
		}
		return mask;
	}

	int Of(Entity entity) {
		for (int depth = 0; entity && depth < 64; depth++) {
			if (entity.HasComponent<Rigidbody3DComponent>()) return std::clamp(entity.GetComponent<Rigidbody3DComponent>().Layer, 0, kCount - 1);
			if (entity.HasComponent<CharacterController3DComponent>()) return std::clamp(entity.GetComponent<CharacterController3DComponent>().Layer, 0, kCount - 1);
			entity = entity.GetScene()->GetParent(entity);
		}
		return 0;
	}

	bool Set(Entity entity, int layer) {
		if (!entity || layer < 0 || layer >= kCount) return false;
		btRigidBody* body = nullptr;
		bool found = false;
		if (entity.HasComponent<Rigidbody3DComponent>()) {
			auto& rb = entity.GetComponent<Rigidbody3DComponent>();
			rb.Layer = layer;
			found = true;
			if (rb.RuntimeBody) body = static_cast<RigidBodyComponent*>(rb.RuntimeBody)->GetRigidBody();
		}
		else if (entity.HasComponent<CharacterController3DComponent>()) {
			auto& c = entity.GetComponent<CharacterController3DComponent>();
			c.Layer = layer;
			found = true;
			body = CharacterSystem3D::BodyOf(c);
		}
		PhysicsWorld* world = PhysicsCore::Get().GetWorld();
		if (body && body->isInWorld() && world && world->GetDynamicsWorld()) {
			// (Bullet takes the filter when a body is added; gravity and the state of the body are kept)
			const btVector3 gravity = body->getGravity();
			const int state = body->getActivationState();
			world->GetDynamicsWorld()->removeRigidBody(body);
			Add(*world->GetDynamicsWorld(), *body, layer);
			body->setGravity(gravity);
			if (!body->isStaticObject()) body->forceActivationState(state);
		}
		return found;
	}

	int Mask(int layer) { return static_cast<int>(Get().Collides[layer] | 0xFFFF0000u); }

	void Add(btDiscreteDynamicsWorld& world, btRigidBody& body, int layer) { world.addRigidBody(&body, Group(layer), Mask(layer)); }

}
