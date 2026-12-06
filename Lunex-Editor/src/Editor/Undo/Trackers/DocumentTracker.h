#pragma once

/**
 * @file DocumentTracker.h
 * @brief Watches a document through its text form (what it saves): node graphs, audio assets,
 * animation clips... An undo loads the old text back.
 */

#include "Editor/Undo/UndoTracker.h"

#include <functional>
#include <memory>
#include <string>

namespace Lunex {

	class DocumentTracker : public UndoTracker, public std::enable_shared_from_this<DocumentTracker> {
	public:
		struct Access {
			std::function<bool()> Alive;
			std::function<std::string()> Save;
			std::function<void(const std::string&)> Load;
			std::function<void()> OnRestored;   // optional
		};

		DocumentTracker(std::string name, Access access);
		// The editor shows it again: same document, maybe a new name or callbacks
		void Refresh(std::string name, Access access);

		bool IsAlive() const override { return m_Access.Alive && m_Access.Alive(); }
		bool Check(UndoHistory& history) override;
		void Rebase() override { m_State = m_Access.Save(); }

	private:
		void Restore(const std::string& state);

		std::string m_Name, m_State;
		Access m_Access;
	};

}
