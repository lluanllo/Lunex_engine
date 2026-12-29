#pragma once

/**
 * @file HairSystem.h
 * @brief Grows the HairComponents on the mesh of their parent, on workers, and grows them again when their style, the mesh or
 * its vertex groups change. On a skinned mesh the hair has the bones of the skin under it. The wind comes from NatureSystem.
 */

#include "Scene/Core/ISceneSystem.h"
#include "Scene/Entity.h"

#include <entt.hpp>

#include <string>

namespace Lunex {

	class Model;

	class HairSystem : public ISceneSystem {
	public:
		void OnAttach(SceneContext& context) override;
		void OnDetach() override;
		PreloadStep OnPreload() override;
		void OnRuntimePrepare(SceneMode mode) override;
		void OnUpdate(Timestep ts, SceneMode mode) override;

		const std::string& GetName() const override { return s_Name; }
		// (after the animations: it goes with the pose of this frame)
		SceneSystemPriority GetPriority() const override { return static_cast<SceneSystemPriority>(static_cast<uint32_t>(SceneSystemPriority::Transform) + 60); }

		// The mesh hair grows on: that of the entity, not what a modifier or a simulation shows in its place
		static Ref<Model> SkinOf(Entity host);

	private:
		bool Show(bool wait);   // true while something grows
		void OnRemoved(entt::registry& registry, entt::entity e);

		SceneContext* m_Context = nullptr;
		bool m_First = true;
		static inline std::string s_Name = "HairSystem";
	};

}
