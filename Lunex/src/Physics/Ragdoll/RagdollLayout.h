#pragma once

/**
 * @file RagdollLayout.h
 * @brief Where the bodies of a ragdoll go.
 *
 * One capsule for every bone long enough to matter, fitted to the skin of the mesh that bone moves,
 * and the part each one hangs from. Shorter bones (fingers, toes, end nodes) ride on the part above
 * them. Only geometry: RagdollSystem turns the layout into bodies and joints.
 */

#include "Resources/Animation/Animation.h"

#include <glm/glm.hpp>

#include <string>
#include <utility>
#include <vector>

namespace Lunex {

	class Model;

	// How a part turns on the one it hangs from
	enum class RagdollJoint {
		Auto = 0,   // a hinge if the animation always bent it the same way (knees, elbows), a ball otherwise
		Ball,       // swings in a cone and twists
		Hinge       // bends one way only
	};

	// A bone chosen to have a body of its own, with what it changes of the ragdoll's defaults
	struct RagdollBone {
		std::string Name;
		float Radius = 0.0f;        // 0: fitted to the skin
		float SwingLimit = -1.0f;   // degrees, < 0: the ragdoll's
		float TwistLimit = -1.0f;
		RagdollJoint Joint = RagdollJoint::Auto;
	};

	struct RagdollFit {
		float MinBoneLength = 0.04f;        // share of the height: shorter bones ride on their parent
		float SwingLimit = 45.0f;           // degrees
		float TwistLimit = 20.0f;
		std::vector<RagdollBone> Bones;     // empty: chosen from the skeleton
	};

	struct RagdollPart {
		int Node = -1;                      // skeleton node it carries
		int Parent = -1;                    // part it hangs from (-1: none)
		glm::vec3 A{ 0.0f }, B{ 0.0f };     // ends of its axis in the world; the capsule reaches them
		float Radius = 0.05f;
		float Swing = 0.0f, Twist = 0.0f;   // radians
		RagdollJoint Joint = RagdollJoint::Auto;

		float Length() const;
		float Volume() const;
	};

	struct RagdollLayout {
		std::vector<RagdollPart> Parts;             // parents before children
		std::vector<int> PartOfNode;                // per skeleton node: the part it is, -1 if it rides on another
		std::vector<std::pair<int, int>> Overlaps;  // parts that touch at the fitted pose (they never collide)
		float Height = 1.0f;
	};

	namespace Ragdoll {

		// nodeWorld: every node of the skeleton in the world at the pose to fit. palette: the skinning
		// matrices of that pose and modelToWorld the transform of the entity (to place the skin). skin may be
		// null: the parts are then sized from the bones alone.
		RagdollLayout Fit(const Skeleton& skeleton, const std::vector<glm::mat4>& nodeWorld, const Model* skin,
			const std::vector<glm::mat4>& palette, const glm::mat4& modelToWorld, const RagdollFit& fit);

	}

}
