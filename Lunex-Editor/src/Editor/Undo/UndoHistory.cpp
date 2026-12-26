#include "stpch.h"
#include "UndoHistory.h"

#include "Trackers/SceneTracker.h"
#include "Trackers/RenderSettingsTracker.h"
#include "Trackers/DocumentTracker.h"
#include "Scene/Scene.h"

#include <algorithm>

namespace Lunex {

	namespace {
		// Keys of the trackers that always exist
		const int kRenderSettingsKey = 0;
	}

	UndoHistory& UndoHistory::Get() { static UndoHistory instance; return instance; }

	UndoHistory::UndoHistory() : m_SceneTracker(std::make_shared<SceneTracker>()) {
		m_Trackers[&kRenderSettingsKey] = std::make_shared<RenderSettingsTracker>();
	}

	void UndoHistory::Reset() {
		m_SceneTracker->Forget();
		for (auto it = m_Trackers.begin(); it != m_Trackers.end();)
			it = it->first == &kRenderSettingsKey ? std::next(it) : m_Trackers.erase(it);
		StartOver();
	}

	void UndoHistory::StartOver() {
		m_Entries.clear();
		m_Position = 0;
		m_BaseRevision = ++m_LastRevision;
		m_Pending.clear();
		for (auto& [key, tracker] : m_Trackers) tracker->Rebase();
		m_SceneTracker->Rebase();
		m_Activity = true;
	}

	void UndoHistory::CancelChecks() {
		for (const auto& tracker : m_Pending) tracker->Cancel();
		m_Pending.clear();
	}

	// ============================================================================
	// TRACKERS
	// ============================================================================

	void UndoHistory::Track(const void* key, std::shared_ptr<UndoTracker> tracker) {
		m_Trackers[key] = std::move(tracker);
	}

	UndoTracker* UndoHistory::Find(const void* key) const {
		auto it = m_Trackers.find(key);
		return it != m_Trackers.end() ? it->second.get() : nullptr;
	}

	void UndoHistory::TrackDocumentText(const void* key, const std::string& name, std::function<bool()> alive,
		std::function<std::string()> save, std::function<void(const std::string&)> load, std::function<void()> onRestored) {
		DocumentTracker::Access access{ std::move(alive), std::move(save), std::move(load), std::move(onRestored) };
		auto it = m_Trackers.find(key);
		// The same document as last frame (a new one may reuse the address of a closed one)
		if (it != m_Trackers.end() && it->second->IsAlive())
			if (auto document = std::dynamic_pointer_cast<DocumentTracker>(it->second)) {
				document->Refresh(name, std::move(access));
				return;
			}
		m_Trackers[key] = std::make_shared<DocumentTracker>(name, std::move(access));
	}

	// ============================================================================
	// WATCH
	// ============================================================================

	void UndoHistory::Update(const Ref<Scene>& scene, bool idle) {
		if (!scene) return;
		if (m_SceneTracker->SetScene(scene)) StartOver();   // another scene: its state is the start
		if (!idle) { CancelChecks(); return; }               // mid-drag states are not history
		if (!m_Activity && m_Pending.empty()) return;

		if (m_Activity) {
			m_Activity = false;
			CancelChecks();
			for (auto it = m_Trackers.begin(); it != m_Trackers.end();)
				it = it->second->IsAlive() ? std::next(it) : m_Trackers.erase(it);
			for (const auto& [key, tracker] : m_Trackers) m_Pending.push_back(tracker);
			m_Pending.push_back(m_SceneTracker);
		}
		// Copied: a check pushes entries, which never touches m_Pending
		m_Pending.erase(std::remove_if(m_Pending.begin(), m_Pending.end(),
			[this](const std::shared_ptr<UndoTracker>& tracker) {
				m_PushingScene = tracker == m_SceneTracker;
				const bool done = tracker->Check(*this);
				m_PushingScene = false;
				return done;
			}), m_Pending.end());
	}

	// ============================================================================
	// SCENE STATE
	// ============================================================================

	uint64_t UndoHistory::SceneRevision() const {
		for (size_t i = m_Position; i > 0; i--)
			if (m_Entries[i - 1].SceneRevision) return m_Entries[i - 1].SceneRevision;
		return m_BaseRevision;
	}

	void UndoHistory::Adopt(const Ref<Scene>& scene) {
		if (m_SceneTracker->SetScene(scene)) StartOver();
	}

	void UndoHistory::Flush(const Ref<Scene>& scene) {
		if (!scene) return;
		Adopt(scene);
		m_SceneTracker->Cancel();
		m_Pending.erase(std::remove(m_Pending.begin(), m_Pending.end(), std::static_pointer_cast<UndoTracker>(m_SceneTracker)), m_Pending.end());
		m_PushingScene = true;
		while (!m_SceneTracker->Check(*this)) {}
		m_PushingScene = false;
	}

	// ============================================================================
	// STACK
	// ============================================================================

	void UndoHistory::Push(Entry entry) {
		m_Entries.resize(m_Position);   // a new change drops what had been undone
		if (m_PushingScene) entry.SceneRevision = ++m_LastRevision;
		m_Entries.push_back(std::move(entry));
		while (m_Entries.size() > kMaxEntries) {
			if (m_Entries.front().SceneRevision) m_BaseRevision = m_Entries.front().SceneRevision;
			m_Entries.pop_front();
		}
		m_Position = m_Entries.size();
	}

	void UndoHistory::Undo() {
		if (!CanUndo()) return;
		CancelChecks();
		m_Position--;
		if (m_Entries[m_Position].Undo) m_Entries[m_Position].Undo();
	}

	void UndoHistory::Redo() {
		if (!CanRedo()) return;
		CancelChecks();
		if (m_Entries[m_Position].Redo) m_Entries[m_Position].Redo();
		m_Position++;
	}

	void UndoHistory::JumpTo(size_t position) {
		position = std::min(position, m_Entries.size());
		while (m_Position > position) Undo();
		while (m_Position < position) Redo();
	}

}
