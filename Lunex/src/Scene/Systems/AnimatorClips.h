#pragma once

/**
 * @file AnimatorClips.h
 * @brief The clips an Animator can play, in order: the model's own clips, then its
 * AnimationAssets (.luanim keyframe clips and .luaction Blender-style actions).
 */

#include "Core/Core.h"
#include "Resources/Animation/Animation.h"

#include <string>
#include <vector>

namespace Lunex {

	class Model;
	class AnimationAsset;
	class ActionAsset;
	struct AnimatorComponent;

	struct AnimatorClip {
		std::string Name;
		const AnimationClip* Clip = nullptr;   // a model clip or a .luanim
		Ref<AnimationAsset> Authored;          // the .luanim (editable in the Animation Editor)
		Ref<ActionAsset> Action;               // a .luaction
		float Duration = 0.0f;                 // seconds

		explicit operator bool() const { return Clip || Action; }
		// Local node pose at a playback time (bind pose when there is no clip)
		void Sample(const Skeleton& skeleton, float seconds, bool loop, std::vector<NodeTRS>& outLocal) const;
	};

	namespace AnimatorClips {
		int Count(const Model& model, const AnimatorComponent& animator);
		AnimatorClip Resolve(const Model& model, const AnimatorComponent& animator, int index);
		bool IsAction(const std::string& storedPath);
		// A clip by name: a model clip, one of AnimationAssets (by file name or as stored), or an asset path
		AnimatorClip ResolveName(const Model& model, const AnimatorComponent& animator, const std::string& name);
	}
}
