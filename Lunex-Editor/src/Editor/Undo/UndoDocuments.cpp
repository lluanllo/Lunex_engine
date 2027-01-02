#include "stpch.h"
#include "UndoDocuments.h"

#include "UndoHistory.h"
#include "AI/BehaviorTree.h"
#include "Nature/NatureAsset.h"
#include "Scene/Components/HairAsset.h"
#include "Assets/Data/DataTableAsset.h"
#include "Cinematics/Sequence.h"
#include "Graph/NodeGraph.h"
#include "Audio/AudioAsset.h"
#include "Audio/AudioMusic.h"
#include "Assets/Animation/AnimationAsset.h"

namespace Lunex::UndoDocuments {

	void TrackGraph(const std::string& name, const std::shared_ptr<Graph::NodeGraph>& graph, std::function<void()> onRestored) {
		UndoHistory::Get().TrackDocument<Graph::NodeGraph>(graph, "Nodes: " + name,
			[](const Graph::NodeGraph& g) { return g.ToText(); },
			[](Graph::NodeGraph& g, const std::string& state) { g.FromText(state); },
			std::move(onRestored));
	}

	void TrackBehavior(const Ref<AI::BehaviorTree>& tree, std::function<void()> onRestored) {
		if (!tree) return;
		UndoHistory::Get().TrackDocument<AI::BehaviorTree>(tree, "Behavior: " + tree->Name,
			[](const AI::BehaviorTree& t) { return t.ToText(); },
			[](AI::BehaviorTree& t, const std::string& state) { t.FromText(state); },
			std::move(onRestored));
	}

	void TrackNature(const Ref<Nature::NatureAsset>& asset, std::function<void()> onRestored) {
		if (!asset) return;
		UndoHistory::Get().TrackDocument<Nature::NatureAsset>(asset, "Nature: " + asset->Name,
			[](const Nature::NatureAsset& a) { return a.ToText(); },
			[](Nature::NatureAsset& a, const std::string& state) { a.FromText(state); },
			std::move(onRestored));
	}

	void TrackHair(const Ref<HairAsset>& asset, std::function<void()> onRestored) {
		if (!asset) return;
		UndoHistory::Get().TrackDocument<HairAsset>(asset, "Hairstyle: " + asset->Name,
			[](const HairAsset& a) { return a.ToText(); },
			[](HairAsset& a, const std::string& state) { a.FromText(state); },
			std::move(onRestored));
	}

	void TrackTable(const Ref<DataTableAsset>& table) {
		if (!table) return;
		UndoHistory::Get().TrackDocument<DataTableAsset>(table, "Table: " + table->Path.stem().string(),
			[](const DataTableAsset& t) { return t.ToText(); },
			[](DataTableAsset& t, const std::string& state) { t.FromText(state); }, {});
	}

	void TrackSequence(const Ref<Cinematics::Sequence>& sequence, std::function<void()> onRestored) {
		if (!sequence) return;
		UndoHistory::Get().TrackDocument<Cinematics::Sequence>(sequence, "Sequence: " + sequence->Path.stem().string(),
			[](const Cinematics::Sequence& s) { return s.ToText(); },
			[](Cinematics::Sequence& s, const std::string& state) { s.FromText(state); },
			std::move(onRestored));
	}

	void TrackAudio(const Ref<AudioAsset>& asset, std::function<void()> onRestored) {
		if (!asset) return;
		UndoHistory::Get().TrackDocument<AudioAsset>(asset, "Audio: " + asset->Name,
			[](const AudioAsset& a) { return a.ToText(); },
			[](AudioAsset& a, const std::string& state) { a.FromText(state); },
			std::move(onRestored));
	}

	void TrackMusic(const Ref<MusicAsset>& asset, std::function<void()> onRestored) {
		if (!asset) return;
		UndoHistory::Get().TrackDocument<MusicAsset>(asset, "Music: " + asset->Name,
			[](const MusicAsset& a) { return a.ToText(); },
			[](MusicAsset& a, const std::string& state) { a.FromText(state); },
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
