#pragma once

/**
 * @file UndoTracker.h
 * @brief Something the undo history watches: a scene, the render settings, a document being
 * edited (node graph, audio asset, animation clip...).
 *
 * After every interaction the history asks each tracker to compare what it watches with the last
 * state it knew; a difference becomes one history entry (UndoHistory::Push) whose undo / redo put
 * the thing back in a state and tell the tracker that is now its last known state.
 */

namespace Lunex {

	class UndoHistory;

	class UndoTracker {
	public:
		virtual ~UndoTracker() = default;

		// What it watches still exists (else the history forgets the tracker)
		virtual bool IsAlive() const = 0;
		// Compares with the last known state and pushes an entry when it changed. False while it
		// needs more frames to finish (big scenes are compared a few milliseconds per frame)
		virtual bool Check(UndoHistory& history) = 0;
		// A comparison in progress is dropped (an undo changed the state under it)
		virtual void Cancel() {}
		// The current state becomes the starting point, without an entry (the history started over)
		virtual void Rebase() = 0;
	};

}
