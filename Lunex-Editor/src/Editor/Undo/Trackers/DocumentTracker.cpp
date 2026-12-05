#include "stpch.h"
#include "DocumentTracker.h"

#include "Editor/Undo/UndoHistory.h"

namespace Lunex {

	DocumentTracker::DocumentTracker(std::string name, Access access)
		: m_Name(std::move(name)), m_Access(std::move(access)) {
		m_State = m_Access.Save();
	}

	void DocumentTracker::Refresh(std::string name, Access access) {
		m_Name = std::move(name);
		m_Access = std::move(access);
	}

	bool DocumentTracker::Check(UndoHistory& history) {
		if (!IsAlive()) return true;
		std::string now = m_Access.Save();
		if (now == m_State) return true;
		std::string before = std::move(m_State);
		m_State = now;
		std::weak_ptr<DocumentTracker> self = weak_from_this();
		auto apply = [self](const std::string& state) { if (const auto t = self.lock()) t->Restore(state); };
		history.Push({ m_Name, [apply, before] { apply(before); }, [apply, now] { apply(now); } });
		return true;
	}

	void DocumentTracker::Restore(const std::string& state) {
		if (!IsAlive()) return;
		m_Access.Load(state);
		m_State = m_Access.Save();   // as the document writes it back
		if (m_Access.OnRestored) m_Access.OnRestored();
	}

}
