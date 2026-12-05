#pragma once

/**
 * @file SceneTracker.h
 * @brief Watches the edited scene: snapshots it entity by entity (a few milliseconds per frame)
 * and turns a difference into an entry that restores only the entities that changed.
 */

#include "Editor/Undo/UndoTracker.h"
#include "Scene/SceneSnapshot.h"

#include <memory>

namespace Lunex {

	class Scene;

	class SceneTracker : public UndoTracker, public std::enable_shared_from_this<SceneTracker> {
	public:
		// True when it is another scene (its current state becomes the starting point)
		bool SetScene(const Ref<Scene>& scene);
		void Forget();

		bool IsAlive() const override { return true; }
		bool Check(UndoHistory& history) override;
		void Cancel() override;
		void Rebase() override;

	private:
		void Commit(UndoHistory& history, const Ref<SceneSnapshot>& now);

		std::weak_ptr<Scene> m_Scene;
		Ref<SceneSnapshot> m_Last;
		SceneSnapshot::Progress m_Progress;
		bool m_Capturing = false;
		static constexpr double kBudgetMs = 3.0;   // per frame: big scenes do not hitch
	};

}
