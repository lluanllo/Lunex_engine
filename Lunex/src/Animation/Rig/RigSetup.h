#pragma once

/**
 * @file RigSetup.h
 * @brief What a rig adds on top of a skeleton, as authored: per-bone rotation mode,
 * constraints and IK limits, drivers and custom properties. The Rig component holds one and
 * a .lurig asset stores one, so many entities can share it.
 */

#include "Animation/Curves/Driver.h"
#include "Animation/Rig/Constraints.h"

#include <string>
#include <vector>

namespace Lunex::Anim {

	struct RigSetup {
		struct BoneSetup {
			std::string Bone;
			RotationMode Mode = RotationMode::Quaternion;
			std::vector<Constraint> Constraints;
			IKLimits IK;
		};
		std::vector<BoneSetup> Bones;              // only bones with something set
		std::vector<DrivenProperty> Drivers;

		struct Property {
			std::string Bone;                      // empty: on the object
			std::string Name;
			float Value = 0.0f;
			float Min = 0.0f, Max = 1.0f;
		};
		std::vector<Property> Properties;

		BoneSetup* FindBone(const std::string& bone) {
			for (auto& b : Bones) if (b.Bone == bone) return &b;
			return nullptr;
		}
		BoneSetup& GetOrAddBone(const std::string& bone) {
			if (BoneSetup* b = FindBone(bone)) return *b;
			Bones.push_back({ bone });
			return Bones.back();
		}
		void CopySetup(const RigSetup& o) { Bones = o.Bones; Drivers = o.Drivers; Properties = o.Properties; }
	};
}
