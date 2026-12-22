#pragma once

/**
 * @file IKSolver.h
 * @brief Inverse kinematics for a bone chain, like Blender's IK constraint: the chain tip
 * (tail or head of the owner bone) reaches a goal position and, optionally, its rotation;
 * a pole target turns the chain's bending plane with a pole angle measured the way Blender
 * measures it; bones can stretch, lock axes, have rotation limits and stiffness.
 *
 * It is a damped least squares Jacobian solver working on the evaluated pose, so the
 * result starts from (and stays close to) the animated pose.
 */

#include "Armature.h"
#include "Constraints.h"
#include "Pose.h"

#include <vector>

namespace Lunex::Anim {

	struct IKChainInput {
		std::vector<int> Bones;      // root first, tip last
		glm::mat4 Goal{ 1.0f };      // armature space
		bool HasPole = false;
		glm::vec3 Pole{ 0.0f };      // armature space
		const Constraint* Settings = nullptr;
	};

	// Solves the chain and writes the bones' PoseMatrix/PoseHead/PoseTail
	void SolveIKChain(const Armature& armature, Pose& pose, const std::vector<BoneConstraints>& constraints, const IKChainInput& in);
}
