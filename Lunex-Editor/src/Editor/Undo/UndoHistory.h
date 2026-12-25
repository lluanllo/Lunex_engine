#pragma once

/**
 * @file UndoHistory.h
 * @brief Undo / redo of everything the editor changes, with a browsable history.
 *
 * Nothing has to be registered per operation: when an interaction ends (mouse or key released,
 * no widget being edited) every tracker compares what it watches with its last known state and a
 * difference becomes one entry (UndoTracker.h). The edited scene and the render settings are
 * always watched; editors add what they show while they show it (TrackDocument: node graphs,
 * audio assets, animation clips...).
 */

#include "Core/Core.h"
#include "UndoTracker.h"

#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace Lunex {

	class Scene;
	class SceneTracker;

	class UndoHistory {
	public:
		static UndoHistory& Get();

		// Once per frame in Edit mode. `idle`: no interaction is in progress
		void Update(const Ref<Scene>& scene, bool idle);
		// Something may have changed (input events)
		void MarkActivity() { m_Activity = true; }
		// Everything is forgotten (another project)
		void Reset();

		// ---- What is watched ----
		// A tracker of the given key (replaced when one exists)
		void Track(const void* key, std::shared_ptr<UndoTracker> tracker);
		UndoTracker* Find(const void* key) const;

		// A document saved as text: call every frame it is shown. `save` / `load` convert it,
		// `onRestored` runs after undo / redo put it back in a state (mark dirty, refresh...)
		template<typename T>
		void TrackDocument(const std::shared_ptr<T>& document, const std::string& name,
			std::function<std::string(const T&)> save, std::function<void(T&, const std::string&)> load,
			std::function<void()> onRestored = {});

		// ---- Entries ----
		struct Entry {
			std::string Name;
			std::function<void()> Undo, Redo;
			uint64_t SceneRevision = 0;   // set by Push when the entry changes the edited scene
		};
		void Push(Entry entry);

		bool CanUndo() const { return m_Position > 0; }
		bool CanRedo() const { return m_Position < m_Entries.size(); }
		void Undo();
		void Redo();
		// Number of entries applied after the jump
		void JumpTo(size_t position);

		// ---- State of the edited scene (unsaved changes) ----
		// Equal revisions: same scene content. Undoing back to a revision returns to it
		uint64_t SceneRevision() const;
		// The edited scene was replaced: the history starts over at its state, now
		void Adopt(const Ref<Scene>& scene);
		// Records, now, a change of the scene that was not compared yet (before save or discard)
		void Flush(const Ref<Scene>& scene);

		const std::deque<Entry>& GetEntries() const { return m_Entries; }
		size_t GetPosition() const { return m_Position; }

	private:
		UndoHistory();
		void TrackDocumentText(const void* key, const std::string& name, std::function<bool()> alive,
			std::function<std::string()> save, std::function<void(const std::string&)> load, std::function<void()> onRestored);
		void StartOver();
		void CancelChecks();

		std::deque<Entry> m_Entries;
		size_t m_Position = 0;
		static constexpr size_t kMaxEntries = 200;
		uint64_t m_BaseRevision = 0;   // of the state before the first entry
		uint64_t m_LastRevision = 0;
		bool m_PushingScene = false;   // the scene tracker is the one pushing

		bool m_Activity = true;
		std::shared_ptr<SceneTracker> m_SceneTracker;
		std::unordered_map<const void*, std::shared_ptr<UndoTracker>> m_Trackers;
		std::vector<std::shared_ptr<UndoTracker>> m_Pending;   // checks of this interaction still running
	};

	template<typename T>
	void UndoHistory::TrackDocument(const std::shared_ptr<T>& document, const std::string& name,
		std::function<std::string(const T&)> save, std::function<void(T&, const std::string&)> load,
		std::function<void()> onRestored) {
		if (!document) return;
		std::weak_ptr<T> weak = document;
		TrackDocumentText(document.get(), name,
			[weak] { return !weak.expired(); },
			[weak, save] { const auto d = weak.lock(); return d ? save(*d) : std::string(); },
			[weak, load](const std::string& state) { if (const auto d = weak.lock()) load(*d, state); },
			std::move(onRestored));
	}

}
