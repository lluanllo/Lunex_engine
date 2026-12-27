#pragma once

/**
 * @file MultiplayerPanel.h
 * @brief The multiplayer session while it runs: who is in it, what goes and comes every second, which objects
 * cost the most, and a worse network than the real one to try the game with. Without a session, how many
 * players the next Play has.
 */

#include "Scene/Entity.h"

#include <functional>
#include <vector>

namespace Lunex {

	class MultiplayerPanel {
	public:
		void OnImGuiRender();

		void Toggle() { m_IsOpen = !m_IsOpen; }
		bool IsOpen() const { return m_IsOpen; }

		std::function<void(Entity)> OnSelect;

	private:
		void DrawBeforePlay();
		void DrawTraffic();
		void DrawPlayers();
		void DrawObjects();
		void DrawNetwork();

		std::vector<float> m_Sent, m_Received;   // KB/s, one a second
		double m_LastMoment = 0.0;
		bool m_IsOpen = false;
	};

}
