#pragma once

/**
 * @file ActionAsset.h
 * @brief A Blender-style action as a file (.luaction): F-curves on bone channels, the object
 * and custom properties. Imported clips convert to it (BakeClip), and the Animator plays it
 * like any clip on any skeleton with the same bone names.
 */

#include "Assets/Core/Asset.h"
#include "Animation/Curves/Action.h"
#include "Animation/Rig/ClipBake.h"

#include <memory>
#include <vector>

namespace Lunex {

	class ActionAsset : public Asset {
	public:
		ActionAsset();
		explicit ActionAsset(const std::string& name);

		AssetType GetType() const override { return AssetType::Action; }
		static AssetType StaticType() { return AssetType::Action; }

		Anim::Action Data;
		float FrameRate = 30.0f;   // frames per second of playback
		bool Loop = true;

		float GetDurationSeconds() const;
		// Frame of the action at a playback time (wrapped into its range when looping)
		float FrameAt(float seconds, bool loop) const;

		// Local node pose of a skeleton at a playback time
		void Sample(const Skeleton& skeleton, float seconds, bool loop, std::vector<NodeTRS>& outLocal) const;

		// Call after editing Data
		void MarkEdited() { m_Version++; Data.InvalidateBindings(); MarkDirty(); }
		uint64_t GetVersion() const { return m_Version; }

		bool SaveToFile(const std::filesystem::path& path) override;
		static Ref<ActionAsset> LoadFromFile(const std::filesystem::path& path);
		std::string ToText() const;
		bool FromText(const std::string& text);

		// Shared cache (reloads when the file changes on disk)
		static Ref<ActionAsset> GetOrLoad(const std::filesystem::path& path);

		// An imported clip as an action asset (not saved)
		static Ref<ActionAsset> FromClip(const Skeleton& skeleton, const AnimationClip& clip, float frameRate = 30.0f);

	private:
		uint64_t m_Version = 1;
		struct Binding {
			const Skeleton* SkeletonPtr = nullptr;
			std::shared_ptr<Anim::SkeletonRig> Rig;
			Anim::Pose Scratch;
		};
		mutable std::vector<Binding> m_Bindings;
	};

}
