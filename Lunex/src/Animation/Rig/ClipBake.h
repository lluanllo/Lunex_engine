#pragma once

/**
 * @file ClipBake.h
 * @brief Imported clips (assimp node keys) as Blender actions, and actions played back on an
 * imported skeleton.
 *
 * Baking keeps every source key: each bone gets location, rotation_quaternion and scale
 * F-curves keyed at the times its node is keyed, with the channel values Blender would show
 * for that pose (relative to the bone's rest). Curves that never leave the rest value are left
 * out, so a bone without animation has no curves, as after Blender's FBX import + clean.
 */

#include "SkeletonRig.h"
#include "Animation/Curves/Action.h"

#include <string>
#include <vector>

namespace Lunex::Anim {

	struct BakeOptions {
		float FrameRate = 30.0f;        // frames per second of the action
		float Tolerance = 1e-5f;        // a curve whose values all stay this close to rest is dropped
		bool BezierKeys = false;        // false: linear keys (the clip plays back as imported)
	};

	// The action for one clip; its frame range is the clip's length at FrameRate
	Action BakeClip(const SkeletonRig& rig, const Skeleton& skeleton, const AnimationClip& clip, const BakeOptions& options = {});

	// Plays an action on a skeleton: the local node pose at `frame`. Bones without curves stay
	// at rest. `scratch` keeps its allocations between calls.
	void SampleAction(const SkeletonRig& rig, const Skeleton& skeleton, const Action& action, float frame,
		std::vector<NodeTRS>& outLocal, Pose& scratch);

	// Data paths as Blender writes them
	std::string BonePath(const std::string& bone, const char* property);
}
