#pragma once

/**
 * @file Metarig.h
 * @brief Skeletons made in the engine (Rigify's metarigs): bones as head, tail and roll, as an
 * armature is edited in Blender. A Human metarig with Rigify's names fits a model by its size;
 * a skeleton can also be copied from another model. They give a static mesh a skeleton (the
 * Armature component) that automatic weights then bind it to.
 */

#include "Animation/Skin/AutoWeights.h"
#include "Resources/Animation/Animation.h"

#include <glm/glm.hpp>

#include <string>
#include <vector>

namespace Lunex::Anim {

	struct ArmatureBone {
		std::string Name;
		std::string Parent;           // empty: a root
		glm::vec3 Head{ 0.0f };       // model space (where the mesh's vertices are)
		glm::vec3 Tail{ 0.0f, 0.1f, 0.0f };
		float Roll = 0.0f;            // radians around the bone
		bool Deform = true;           // gets a vertex group
	};

	// Rigify's human metarig (spine.xxx, upper_arm.L, f_index.01.L...), 1.75 m tall, feet at
	// y = 0, facing +Z with its left side on +X (Blender's -Y facing, imported Y-up)
	std::vector<ArmatureBone> HumanMetarig();

	// Every template by name: Human, Human (No Fingers), Quadruped, Bird, Fish, Spider, Chain.
	// Same axes as the human: up +Y, facing +Z, left on +X
	const std::vector<std::string>& MetarigNames();
	std::vector<ArmatureBone> MakeMetarig(const std::string& name);

	// The roll that turns the bone's Z axis as near to `direction` (model space) as it can be
	float RollToward(const ArmatureBone& bone, const glm::vec3& direction);

	// The bones of an existing skeleton (an imported model's), with tails at their children
	std::vector<ArmatureBone> BonesFromSkeleton(const Skeleton& skeleton);

	// Scaled (evenly) so the bones span the box along their longest side (the height of a human, the
	// length of a quadruped), standing on its floor in its middle
	void FitToBounds(std::vector<ArmatureBone>& bones, const glm::vec3& lo, const glm::vec3& hi);

	// The rest matrix of a bone: Y along head -> tail, turned by the roll (model space)
	glm::mat4 BoneRest(const ArmatureBone& bone);

	// A skeleton for the bones: nodes parents first, deform bones in the palette
	Ref<Skeleton> BuildSkeleton(const std::vector<ArmatureBone>& bones);

	// The deform bones as segments (automatic weights)
	std::vector<BoneSegment> DeformSegments(const std::vector<ArmatureBone>& bones);

	int FindBone(const std::vector<ArmatureBone>& bones, const std::string& name);
}
