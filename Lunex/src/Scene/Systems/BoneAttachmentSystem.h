#pragma once

/**
 * @file BoneAttachmentSystem.h
 * @brief Puts the entities with a Bone Attachment on the bone they go with (a sword in a hand, a helmet), once
 * the pose of the frame is final: after the animation, the rig and the ragdoll.
 */

#include "Scene/Core/ISceneSystem.h"

#include <glm/glm.hpp>
#include <entt.hpp>

#include <string>
#include <vector>

namespace Lunex {

	class Entity;
	struct BoneAttachmentComponent;

	class BoneAttachmentSystem : public ISceneSystem {
	public:
		void OnAttach(SceneContext& context) override { m_Context = &context; }
		void OnDetach() override { m_Context = nullptr; }
		void OnUpdate(Timestep ts, SceneMode mode) override;
		void OnSceneEvent(const SceneSystemEvent&) override {}

		const std::string& GetName() const override { return s_Name; }
		// After the ragdolls (350), before the steps and the sounds
		SceneSystemPriority GetPriority() const override { return static_cast<SceneSystemPriority>(360); }

		// Whose skeleton it goes with: the one it says, else the nearest of its parents that has one
		static Entity TargetOf(Entity entity, const BoneAttachmentComponent& attachment);
		// A bone in the world, without its scale: in the pose of the frame, or in the one of the model when nothing moves it
		static bool BoneInWorld(Entity target, const std::string& bone, glm::mat4& out);
		static std::vector<std::string> BonesOf(Entity target);
		// Offset and Rotation such that the entity stays where it is now. False: it has no bone to go with
		static bool KeepPlace(Entity entity);

	private:
		void Place(entt::entity entity, bool editing, int depth);

		SceneContext* m_Context = nullptr;
		std::vector<entt::entity> m_Placed;
		static inline std::string s_Name = "BoneAttachmentSystem";
	};

}
