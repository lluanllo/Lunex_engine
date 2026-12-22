#pragma once

/**
 * @file AnimatorClips.h
 * @brief The clips an Animator can play, in order: the model's own clips, then its
 * AnimationAssets (.luanim keyframe clips and .luaction Blender-style actions).
 */

#include "Core/Core.h"
#include "Resources/Animation/Animation.h"

#include <filesystem>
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

	namespace Anim { struct RetargetOptions; }

	namespace AnimatorClips {
		int Count(const Model& model, const AnimatorComponent& animator);
		AnimatorClip Resolve(const Model& model, const AnimatorComponent& animator, int index);
		bool IsAction(const std::string& storedPath);
		// A clip by name: a model clip, one of AnimationAssets (by file name or as stored), or an asset path
		AnimatorClip ResolveName(const Model& model, const AnimatorComponent& animator, const std::string& name);

		// A path as the Animator stores it: relative to the project's assets when it is inside them
		std::string StoredPath(const std::filesystem::path& path);

		// The clip at `index` as an action that can be edited (posed and keyed):
		//  - an action is returned as it is;
		//  - an imported clip (or .luanim) is converted and written to Assets/Animations/<stem>_<clip>.luaction;
		//  - with no clip at all, a new empty action <stem>_Action.luaction is made.
		// The new file is added to the Animator and becomes its clip. Returns the clip index (-1 on failure).
		int EditableAction(const Model& model, AnimatorComponent& animator, int index, const std::string& stem,
			Ref<ActionAsset>& outAction, std::filesystem::path& outFile);

		// A clip of another humanoid (any model, any naming: Mixamo, Rigify, Unreal...) retargeted
		// onto this one and written as Assets/Animations/<stem>_<clip>.luaction, added to the
		// Animator and made its clip. Returns the clip index (-1: see `message`)
		int Retarget(const Model& source, const AnimatorComponent* sourceAnimator, int sourceClip,
			const Model& target, AnimatorComponent& animator, const std::string& stem, const Anim::RetargetOptions& options,
			std::filesystem::path& outFile, std::string& message);
	}
}
