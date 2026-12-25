#include "stpch.h"
#include "AnimatorClips.h"
#include "Animation/Retarget/Retarget.h"

#include "Assets/Animation/ActionAsset.h"
#include "Assets/Animation/AnimationAsset.h"
#include "Project/Project.h"
#include "Resources/Mesh/Model.h"
#include "Scene/Components.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <string_view>

namespace Lunex {

	void AnimatorClip::Sample(const Skeleton& skeleton, float seconds, bool loop, std::vector<NodeTRS>& outLocal) const {
		if (Action) Action->Sample(skeleton, seconds, loop, outLocal);
		else AnimationSampler::SampleLocalPose(skeleton, Clip, seconds, loop, outLocal);
	}

	namespace AnimatorClips {

		// The name of a file without folders nor extension (a graph looks its clips up among hundreds of them)
		static std::string_view Stem(std::string_view stored) {
			if (const size_t slash = stored.find_last_of("/\\"); slash != std::string_view::npos) stored.remove_prefix(slash + 1);
			if (const size_t dot = stored.rfind('.'); dot != std::string_view::npos && dot > 0) stored = stored.substr(0, dot);
			return stored;
		}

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
	
		AnimatorClip ResolveName(const Model& model, const AnimatorComponent& animator, const std::string& name) {
			const auto& clips = model.GetAnimations();
			for (size_t i = 0; i < clips.size(); i++) if (clips[i]->Name == name) return Resolve(model, animator, int(i));
			for (size_t i = 0; i < animator.AnimationAssets.size(); i++) {
				const std::string& stored = animator.AnimationAssets[i];
				if (stored == name || Stem(stored) == name) return Resolve(model, animator, int(clips.size() + i));
			}
			// A path that isn't in the list
			AnimatorClip out;
			out.Name = std::filesystem::path(name).stem().string();
			const auto path = Project::ResolveAssetPath(name);
			if (IsAction(name)) {
				if ((out.Action = ActionAsset::GetOrLoad(path))) out.Duration = out.Action->GetDurationSeconds();
			}
			else if (std::filesystem::path(name).extension() == ".luanim" && model.GetSkeleton()) {
				if ((out.Authored = AnimationAsset::GetOrLoad(path))) { out.Clip = out.Authored->GetClip(*model.GetSkeleton()); out.Duration = out.Authored->Duration; }
			}
			return out;
		}

		std::string StoredPath(const std::filesystem::path& p) {
			std::error_code ec;
			const auto& assets = Project::GetActiveAssetDirectory();
			if (!assets.empty()) {
				auto rel = std::filesystem::relative(p, assets, ec);
				if (!ec && !rel.empty() && rel.string().rfind("..", 0) != 0) return rel.generic_string();
			}
			return p.generic_string();
		}

		int EditableAction(const Model& model, AnimatorComponent& animator, int index, const std::string& stem,
			Ref<ActionAsset>& outAction, std::filesystem::path& outFile)
		{
			outAction = nullptr;
			const Skeleton* skeleton = model.GetSkeleton().get();
			if (!skeleton) return -1;
			const int modelClips = int(model.GetAnimations().size());
			const AnimatorClip clip = Resolve(model, animator, index);
			if (clip.Action) {
				outAction = clip.Action;
				outFile = Project::ResolveAssetPath(animator.AnimationAssets[index - modelClips]);
				return index;
			}

			auto safe = [](std::string text) {
				for (char& c : text) if (!std::isalnum(static_cast<unsigned char>(c)) && c != '_' && c != '-') c = '_';
				return text;
			};
			Ref<ActionAsset> action;
			std::string name;
			if (clip.Clip) {
				action = ActionAsset::FromClip(*skeleton, *clip.Clip, 30.0f);
				name = stem + "_" + safe(clip.Name.empty() ? "Clip" : clip.Name);
			}
			else {
				action = CreateRef<ActionAsset>();
				action->Data.ManualFrameRange = true;
				action->Data.FrameRange = { 0.0f, 60.0f };
				name = stem + "_Action";
			}
			const auto dir = Project::GetActiveAssetDirectory().empty() ? std::filesystem::path("Animations") : Project::GetActiveAssetDirectory() / "Animations";
			std::error_code ec;
			std::filesystem::create_directories(dir, ec);
			auto file = dir / (name + ".luaction");
			for (int n = 2; std::filesystem::exists(file); n++) file = dir / (name + "_" + std::to_string(n) + ".luaction");
			action->Data.Name = file.stem().string();
			if (!action->SaveToFile(file)) return -1;

			animator.AnimationAssets.push_back(StoredPath(file));
			const int newIndex = modelClips + int(animator.AnimationAssets.size()) - 1;
			const AnimatorClip loaded = Resolve(model, animator, newIndex);   // the shared copy the Animator plays
			outAction = loaded.Action ? loaded.Action : action;
			outFile = file;
			return newIndex;
		}
		int Retarget(const Model& source, const AnimatorComponent* sourceAnimator, int sourceClip,
			const Model& target, AnimatorComponent& animator, const std::string& stem, const Anim::RetargetOptions& options,
			std::filesystem::path& outFile, std::string& message)
		{
			const Skeleton* from = source.GetSkeleton().get();
			const Skeleton* to = target.GetSkeleton().get();
			if (!from || !to) { message = "Both models need a skeleton"; return -1; }
			const AnimatorComponent none;
			const AnimatorClip clip = Resolve(source, sourceAnimator ? *sourceAnimator : none, sourceClip);
			if (!clip || clip.Duration <= 0.0f) { message = "The source has no such clip"; return -1; }

			const Anim::HumanoidMap fromMap = Anim::DetectHumanoid(*from), toMap = Anim::DetectHumanoid(*to);
			Anim::Retargeter retargeter;
			if (!retargeter.Init(*from, fromMap, *to, toMap, options)) { message = retargeter.Error(); return -1; }
			const float fps = 30.0f;
			const AnimationClip baked = Anim::RetargetClip(retargeter, *to, clip.Duration, fps,
				[&](float seconds, std::vector<NodeTRS>& local) { clip.Sample(*from, seconds, false, local); }, clip.Name);
			Ref<ActionAsset> action = ActionAsset::FromClip(*to, baked, fps);
			if (!action) { message = "Could not bake the action"; return -1; }

			auto safe = [](std::string text) {
				for (char& c : text) if (!std::isalnum(static_cast<unsigned char>(c)) && c != '_' && c != '-') c = '_';
				return text;
			};
			const auto dir = Project::GetActiveAssetDirectory().empty() ? std::filesystem::path("Animations") : Project::GetActiveAssetDirectory() / "Animations";
			std::error_code ec;
			std::filesystem::create_directories(dir, ec);
			const std::string name = stem + "_" + safe(clip.Name.empty() ? "Clip" : clip.Name);
			auto file = dir / (name + ".luaction");
			for (int n = 2; std::filesystem::exists(file); n++) file = dir / (name + "_" + std::to_string(n) + ".luaction");
			action->Data.Name = file.stem().string();
			action->Loop = true;
			if (!action->SaveToFile(file)) { message = "Could not write " + file.string(); return -1; }

			animator.AnimationAssets.push_back(StoredPath(file));
			const int index = int(target.GetAnimations().size() + animator.AnimationAssets.size()) - 1;
			animator.ClipIndex = index;
			animator.Time = 0.0f;
			outFile = file;
			message = "Retargeted \"" + clip.Name + "\": " + std::to_string(retargeter.MappedBones()) + " bones, " +
				std::to_string(static_cast<int>(std::lround(clip.Duration * fps))) + " frames, hips x" + std::to_string(retargeter.HipsScale()).substr(0, 5);
			return index;
		}
	}
}
