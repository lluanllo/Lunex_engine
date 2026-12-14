#include "stpch.h"
#include "AnimatorClips.h"

#include "Assets/Animation/ActionAsset.h"
#include "Assets/Animation/AnimationAsset.h"
#include "Project/Project.h"
#include "Resources/Mesh/Model.h"
#include "Scene/Components.h"

#include <algorithm>
#include <cctype>
#include <filesystem>

namespace Lunex {

	void AnimatorClip::Sample(const Skeleton& skeleton, float seconds, bool loop, std::vector<NodeTRS>& outLocal) const {
		if (Action) Action->Sample(skeleton, seconds, loop, outLocal);
		else AnimationSampler::SampleLocalPose(skeleton, Clip, seconds, loop, outLocal);
	}

	namespace AnimatorClips {

		bool IsAction(const std::string& stored) {
			std::string ext = std::filesystem::path(stored).extension().string();
			std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return char(std::tolower(c)); });
			return ext == ".luaction";
		}

		int Count(const Model& model, const AnimatorComponent& animator) {
			return int(model.GetAnimations().size() + animator.AnimationAssets.size());
		}

		AnimatorClip Resolve(const Model& model, const AnimatorComponent& animator, int index) {
			AnimatorClip out;
			if (index < 0) return out;
			const auto& clips = model.GetAnimations();
			if (index < int(clips.size())) {
				out.Name = clips[index]->Name;
				out.Clip = clips[index].get();
				out.Duration = out.Clip->GetDurationSeconds();
				return out;
			}
			const int asset = index - int(clips.size());
			if (asset >= int(animator.AnimationAssets.size()) || !model.GetSkeleton()) return out;
			const std::string& stored = animator.AnimationAssets[asset];
			out.Name = std::filesystem::path(stored).stem().string();
			const auto path = Project::ResolveAssetPath(stored);
			if (IsAction(stored)) {
				out.Action = ActionAsset::GetOrLoad(path);
				if (out.Action) out.Duration = out.Action->GetDurationSeconds();
			}
			else {
				out.Authored = AnimationAsset::GetOrLoad(path);
				if (out.Authored) {
					out.Clip = out.Authored->GetClip(*model.GetSkeleton());
					out.Duration = out.Authored->Duration;
				}
			}
			return out;
		}
	}
}
