#pragma once

/**
 * @file AnimGraphAsset.h
 * @brief An animation graph as a file (.luanimgraph): parameters, layers, states with their
 * motions, transitions with conditions and blends. Animators that point to it run it.
 */

#include "Assets/Core/Asset.h"
#include "Animation/Graph/AnimGraph.h"

#include <memory>

namespace Lunex {

	class AnimGraphAsset : public Asset {
	public:
		AnimGraphAsset();
		explicit AnimGraphAsset(const std::string& name);

		AssetType GetType() const override { return AssetType::AnimGraph; }
		static AssetType StaticType() { return AssetType::AnimGraph; }

		// Shared with the running instances: edit a copy and Set() it
		std::shared_ptr<const Anim::AnimGraph> Get() const { return m_Graph; }
		void Set(Anim::AnimGraph graph);
		uint64_t GetVersion() const { return m_Version; }

		bool SaveToFile(const std::filesystem::path& path) override;
		static Ref<AnimGraphAsset> LoadFromFile(const std::filesystem::path& path);
		std::string ToText() const;
		bool FromText(const std::string& text);

		static Ref<AnimGraphAsset> GetOrLoad(const std::filesystem::path& path);

		// A starting graph: one state per clip, an Int parameter "clip" that picks it
		static Anim::AnimGraph FromClips(const std::vector<std::string>& clips);

	private:
		std::shared_ptr<const Anim::AnimGraph> m_Graph = std::make_shared<Anim::AnimGraph>();
		uint64_t m_Version = 1;
	};

}
