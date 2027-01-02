#pragma once

/**
 * @file UndoDocuments.h
 * @brief The documents editors put under undo while they show them (call every frame): node
 * graphs (materials, blueprints), audio assets, animation clips. Each one is watched through the
 * text it saves (UndoHistory::TrackDocument).
 */

#include "Core/Core.h"

#include <functional>
#include <memory>
#include <string>

namespace Lunex {

	namespace Graph { class NodeGraph; }
	class AudioAsset;
	class MusicAsset;
	class AnimationAsset;
	namespace AI { class BehaviorTree; }
	namespace Nature { class NatureAsset; }
	class DataTableAsset;
	class HairAsset;
	namespace Cinematics { class Sequence; }

	namespace UndoDocuments {

		void TrackGraph(const std::string& name, const std::shared_ptr<Graph::NodeGraph>& graph, std::function<void()> onRestored);
		void TrackTable(const Ref<DataTableAsset>& table);
		void TrackBehavior(const Ref<AI::BehaviorTree>& tree, std::function<void()> onRestored);
		void TrackNature(const Ref<Nature::NatureAsset>& asset, std::function<void()> onRestored);
		void TrackHair(const Ref<HairAsset>& asset, std::function<void()> onRestored);
		void TrackSequence(const Ref<Cinematics::Sequence>& sequence, std::function<void()> onRestored);
		void TrackAudio(const Ref<AudioAsset>& asset, std::function<void()> onRestored);
		void TrackMusic(const Ref<MusicAsset>& asset, std::function<void()> onRestored);
		void TrackAnimation(const Ref<AnimationAsset>& asset, std::function<void()> onRestored);

	}

}
