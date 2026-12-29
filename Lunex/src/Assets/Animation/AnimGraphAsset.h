#pragma once

/**
 * @file AnimGraphAsset.h
 * @brief An animation graph as a file (.luanimgraph): the parameters game code sets and the node
 * graph (state machines, blends, bone controllers...). Animators that point to it run it; the
 * Animation Graph editor edits the same document, so characters follow every change.
 *
 * Files of the first (layered) format load as nodes: each layer becomes a state machine.
 */

#include "Assets/Core/Asset.h"
#include "Animation/Graph/AnimNodes.h"

#include <memory>

namespace Lunex {

	class AnimGraphAsset : public Asset {
	public:
		AnimGraphAsset();
		explicit AnimGraphAsset(const std::string& name);

		AssetType GetType() const override { return AssetType::AnimGraph; }
		static AssetType StaticType() { return AssetType::AnimGraph; }

		// The document the editor changes in place: call Changed() after editing the parameters
		// (graph edits are seen through the graph's version)
		Anim::AnimGraphDocument& Document() { return *m_Doc; }
		const Anim::AnimGraphDocument& Document() const { return *m_Doc; }
		void Set(Anim::AnimGraphDocument document);
		void Changed() { m_ParamVersion++; MarkDirty(); }

		// A copy of the document as it is now, shared by the running instances (rebuilt after edits)
		std::shared_ptr<const Anim::AnimGraphDocument> Get() const;
		// Changes with every edit of the parameters or the graph
		uint64_t GetVersion() const;

		bool SaveToFile(const std::filesystem::path& path) override;
		static Ref<AnimGraphAsset> LoadFromFile(const std::filesystem::path& path);
		std::string ToText() const;
		bool FromText(const std::string& text);
		bool WasLegacy() const { return m_Legacy; }   // loaded from the layered format

		static Ref<AnimGraphAsset> GetOrLoad(const std::filesystem::path& path);
		// The changes made here are thrown away: the next GetOrLoad reads the file
		static void Forget(const std::filesystem::path& path);
		// Saves and keeps this object as the cached one (so editors and animators keep sharing it)
		static bool Save(const Ref<AnimGraphAsset>& asset);

		// A starting graph: one state per clip, an Int parameter "clip" that picks it
		static Anim::AnimGraphDocument FromClips(const std::vector<std::string>& clips) { return Anim::FromClips(clips); }

	private:
		void Refresh() const;

		std::shared_ptr<Anim::AnimGraphDocument> m_Doc = std::make_shared<Anim::AnimGraphDocument>();
		uint64_t m_ParamVersion = 1;
		bool m_Legacy = false;
		// Snapshot
		mutable std::shared_ptr<const Anim::AnimGraphDocument> m_Snapshot;
		mutable uint64_t m_SnapRoot = 0, m_SnapParams = 0, m_Version = 0;
	};

}
