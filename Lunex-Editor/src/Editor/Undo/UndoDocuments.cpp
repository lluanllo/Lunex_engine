#include "stpch.h"
#include "UndoDocuments.h"

#include "UndoHistory.h"
#include "Graph/NodeGraph.h"
#include "Audio/AudioAsset.h"
#include "Assets/Animation/AnimationAsset.h"

namespace Lunex::UndoDocuments {

	void TrackGraph(const std::string& name, const std::shared_ptr<Graph::NodeGraph>& graph, std::function<void()> onRestored) {
		UndoHistory::Get().TrackDocument<Graph::NodeGraph>(graph, "Nodes: " + name,
			[](const Graph::NodeGraph& g) { return g.ToText(); },
			[](Graph::NodeGraph& g, const std::string& state) { g.FromText(state); },
			std::move(onRestored));
	}

	void TrackAudio(const Ref<AudioAsset>& asset, std::function<void()> onRestored) {
		if (!asset) return;
		UndoHistory::Get().TrackDocument<AudioAsset>(asset, "Audio: " + asset->Name,
			[](const AudioAsset& a) { return a.ToText(); },
			[](AudioAsset& a, const std::string& state) { a.FromText(state); },
			std::move(onRestored));
	}

	void TrackAnimation(const Ref<AnimationAsset>& asset, std::function<void()> onRestored) {
		if (!asset) return;
		UndoHistory::Get().TrackDocument<AnimationAsset>(asset, "Animation: " + asset->GetName(),
			[](const AnimationAsset& a) { return a.ToText(); },
			[](AnimationAsset& a, const std::string& state) { a.FromText(state); },
			std::move(onRestored));
	}

}
