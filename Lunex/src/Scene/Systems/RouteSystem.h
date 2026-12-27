#pragma once

/**
 * @file RouteSystem.h
 * @brief Walks the entities with a Route along their curve (Gameplay/RouteFollower.h). A behavior
 * tree on the same entity that is moving it (Move To) wins: the route holds until it ends. What is Held on
 * a curve is kept in its place while editing too.
 */

#include "Scene/Core/ISceneSystem.h"
#include "Scene/Core/SceneContext.h"
#include "Scene/Entity.h"
#include "Math/Spline.h"

#include <glm/glm.hpp>

#include <unordered_map>
#include <vector>

namespace Lunex {

	class Scene;
	struct RouteComponent;

	class RouteSystem : public ISceneSystem {
	public:
		void OnAttach(SceneContext& context) override { m_Context = &context; }
		void OnDetach() override { m_Context = nullptr; }
		void OnRuntimePrepare(SceneMode mode) override;
		void OnRuntimeStop() override { m_Curves.clear(); m_Goals.clear(); }
		void OnUpdate(Timestep ts, SceneMode mode) override;

		bool IsActiveInMode(SceneMode) const override { return true; }
		const std::string& GetName() const override { return s_Name; }
		// After the scripts (they may pause it), before navigation and the characters
		SceneSystemPriority GetPriority() const override { return static_cast<SceneSystemPriority>(160); }

		// The curve of an entity in the world; empty when it has no Curve
		static Math::Spline CurveOf(Scene& scene, Entity curve);
		// The entity whose curve a route follows
		static Entity CurveEntity(Scene& scene, Entity entity);
		// Where and which way it stands when its route starts, or where it is Held; false: no curve. One that walks
		// (character or body) keeps its own height
		static bool StartOf(Scene& scene, Entity entity, glm::mat4& world);
		// Somebody used it (Interaction::Use)
		static void OnInteract(Scene& scene, Entity target, Entity who);

	private:
		struct Cached { std::vector<Math::SplinePoint> Points; glm::mat4 World{ 0.0f }; int Kind = -1; bool Closed = false; Math::Spline Curve; };
		const Math::Spline* Curve(Entity curve);
		void Update(Entity entity, float dt);
		void Hold(Entity entity);
		void Halt(Entity entity);

		SceneContext* m_Context = nullptr;
		std::unordered_map<uint32_t, Cached> m_Curves;    // by curve entity, rebuilt when it changes
		std::unordered_map<uint32_t, glm::vec3> m_Goals;  // what the route is driving, and where to
		static inline std::string s_Name = "RouteSystem";
	};

}
