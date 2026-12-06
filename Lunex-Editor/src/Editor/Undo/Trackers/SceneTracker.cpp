#include "stpch.h"
#include "SceneTracker.h"

#include "Editor/Undo/UndoHistory.h"
#include "Scene/Scene.h"

namespace Lunex {

	bool SceneTracker::SetScene(const Ref<Scene>& scene) {
		if (m_Scene.lock() == scene) return false;
		m_Scene = scene;
		Rebase();
		return true;
	}

	void SceneTracker::Forget() {
		m_Scene.reset();
		Rebase();
	}

	void SceneTracker::Cancel() {
		m_Capturing = false;
		m_Progress = {};
	}

	void SceneTracker::Rebase() {
		Cancel();
		m_Last.reset();
	}

	bool SceneTracker::Check(UndoHistory& history) {
		const Ref<Scene> scene = m_Scene.lock();
		if (!scene) return true;
		if (!m_Capturing) { m_Progress = {}; m_Capturing = true; }
		if (!SceneSnapshot::CaptureStep(*scene, m_Last.get(), m_Progress, kBudgetMs)) return false;
		m_Capturing = false;
		Commit(history, m_Progress.Result);
		m_Progress = {};
		return true;
	}

	void SceneTracker::Commit(UndoHistory& history, const Ref<SceneSnapshot>& now) {
		if (!m_Last) { m_Last = now; return; }   // starting point of this scene
		if (now->SameAs(*m_Last)) return;
		const Ref<SceneSnapshot> before = m_Last, after = now;
		m_Last = now;
		std::weak_ptr<SceneTracker> self = weak_from_this();
		auto apply = [self](const Ref<SceneSnapshot>& to, const Ref<SceneSnapshot>& from) {
			const auto tracker = self.lock();
			if (!tracker) return;
			if (const Ref<Scene> scene = tracker->m_Scene.lock()) { to->Apply(*scene, *from); tracker->m_Last = to; }
		};
		history.Push({ after->DescribeChange(*before), [apply, before, after] { apply(before, after); }, [apply, before, after] { apply(after, before); } });
	}

}
