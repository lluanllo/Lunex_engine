#pragma once

/**
 * @file Humanoid.h
 * @brief The bones of a humanoid skeleton by role (hips, spine, arms, legs, fingers), found by
 * name in the usual conventions: Mixamo (mixamorig:LeftForeArm), Rigify (forearm.L, spine.004),
 * Unreal (lowerarm_l, spine_03), Blender / generic (upper_arm.L, Thigh_R...). The spine and neck
 * chains are taken from the hierarchy between the hips, the neck and the head.
 */

#include "Resources/Animation/Animation.h"

#include <array>
#include <string>

namespace Lunex::Anim {

	enum class HumanBone : uint8_t {
		Hips, Spine, Chest, UpperChest, Neck, Head,
		LeftShoulder, LeftUpperArm, LeftLowerArm, LeftHand,
		RightShoulder, RightUpperArm, RightLowerArm, RightHand,
		LeftUpperLeg, LeftLowerLeg, LeftFoot, LeftToes,
		RightUpperLeg, RightLowerLeg, RightFoot, RightToes,
		LeftThumb1, LeftThumb2, LeftThumb3, LeftIndex1, LeftIndex2, LeftIndex3, LeftMiddle1, LeftMiddle2, LeftMiddle3,
		LeftRing1, LeftRing2, LeftRing3, LeftLittle1, LeftLittle2, LeftLittle3,
		RightThumb1, RightThumb2, RightThumb3, RightIndex1, RightIndex2, RightIndex3, RightMiddle1, RightMiddle2, RightMiddle3,
		RightRing1, RightRing2, RightRing3, RightLittle1, RightLittle2, RightLittle3,
		Count
	};
	constexpr size_t kHumanBoneCount = static_cast<size_t>(HumanBone::Count);

	const char* HumanBoneName(HumanBone bone);

	// Skeleton node of each role (-1: the skeleton has none)
	struct HumanoidMap {
		std::array<int, kHumanBoneCount> Node;
		HumanoidMap() { Node.fill(-1); }
		int& operator[](HumanBone b) { return Node[static_cast<size_t>(b)]; }
		int operator[](HumanBone b) const { return Node[static_cast<size_t>(b)]; }
		int Count() const { int n = 0; for (int v : Node) n += v >= 0; return n; }
		// Hips, a spine bone, head, both upper arms and upper legs: enough to retarget a body
		bool IsBody() const;
	};

	HumanoidMap DetectHumanoid(const Skeleton& skeleton);
}
