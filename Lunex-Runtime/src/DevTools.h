#pragma once

/**
 * @file DevTools.h
 * @brief What a Development build of a game has on top of the game (Shipping builds don't):
 *
 *   Console (F1 or `)   the log and a command line:
 *                       help, get <setting>, set <setting> <value>, scene <scene>,
 *                       timescale <x>, pause, resume, debugdraw [on|off], stats, clear, quit
 *   Stats (F3)          frame rate, frame time, resolution, graphics API, renderer, build
 *
 * --exec "<command>; <command>" runs commands once the game started (automated tests).
 */

#include "Core/Core.h"
#include "Core/KeyCodes.h"

#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

namespace Lunex {

	class GameSession;

	class DevTools {
	public:
		struct Context {
			GameSession* Session = nullptr;
			bool* DebugDraw = nullptr;
			std::function<void()> Quit;
		};

		~DevTools() { Shutdown(); }   // layers are deleted at exit without OnDetach: the log callback must not outlive this

		void Init(const Context& context, bool console, bool stats);
		void Shutdown();

		// F1, ` and F3; true when the key was for the tools
		bool OnKey(KeyCode key);
		// After the game UI, over it
		void Draw();

		// One line or several separated by ';'
		void Execute(const std::string& commands);

		bool IsConsoleOpen() const { return m_Console; }
		bool IsStatsOpen() const { return m_Stats; }

	private:
		void Run(const std::string& line);
		void Print(const std::string& text, int level = 2);
		void DrawConsole();
		void DrawStats();

		struct Line { std::string Text; int Level = 2; };

		Context m_Context;
		bool m_Active = false;
		bool m_Console = false, m_Stats = false;
		bool m_FocusInput = false;
		bool m_ScrollToEnd = false;
		char m_Input[256] = {};
		std::vector<std::string> m_History;
		int m_HistoryAt = -1;

		std::mutex m_Lock;              // the log arrives from any thread
		std::deque<Line> m_Lines;
		float m_FrameMs = 0.0f;         // smoothed
	};

}
