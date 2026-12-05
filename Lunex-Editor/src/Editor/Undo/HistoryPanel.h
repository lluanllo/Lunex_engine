#pragma once

/**
 * @file HistoryPanel.h
 * @brief The History window: every entry of the UndoHistory, click one to go to that state.
 */

namespace Lunex {

	class UndoHistory;

	namespace HistoryPanel {

		void Draw(UndoHistory& history, bool* open);

	}

}
