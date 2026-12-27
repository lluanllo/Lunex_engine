#pragma once

/**
 * @file SceneChange.h
 * @brief A running game goes to another scene, or to its first one, behind its loading screen.
 *
 * GameSession and the editor's SceneSession own one each. They tell it what the game asked for (Begin),
 * call Update once per frame and change the scene when it says so:
 *
 *   the game holds still, the screen comes in    SceneLoader makes the scene ready, a little per frame
 *   Take: the session changes the scene          (Taken says whether there was one)
 *   the new scene holds still, drawn             its shaders are compiled
 *   the screen goes away                         the game plays
 *
 * A scene that is ready before the screen is seen (small, or preloaded) is changed without one.
 * In a multiplayer game nothing holds still: the connection has to go on.
 */

#include "Interface/LoadingView.h"

#include <string>

namespace Lunex {

	class SceneChange {
	public:
		// False: change to it at once (the project has no loading screen, it is ready already, or there is no such scene).
		// `slot`: of the saved game to restore in it. `first`: there is nothing to see behind the screen
		bool Begin(const std::string& scene, const std::string& slot = {}, bool first = false);
		// True: change to GetScene() now, then call Taken
		bool Update(float seconds);
		void Taken(bool changed);
		void Cancel();

		const std::string& GetScene() const { return m_Scene; }
		const std::string& GetSlot() const { return m_Slot; }
		// The scene that plays is paused while it has to wait, and goes on afterwards. Once per frame
		void HoldStill(Scene& scene);
		bool Holds() const { return !m_Online && IsLoading(); }
		// Until the screen begins to go away
		bool IsLoading() const { return m_State != State::None && m_State != State::Leaving; }
		// Nothing of the game is seen, and nobody needs it drawn
		bool Covers() const { return !m_Online && m_State == State::Loading && m_Alpha >= 1.0f; }

		bool HidesGame() const { return m_State != State::None && m_Alpha >= 1.0f; }

		// Over the image of the game
		void Draw(ImDrawList* dl, const glm::vec2& min, const glm::vec2& size);

	private:
		enum class State { None, Loading, Shaders, Waiting, Leaving };
		void Go(State state);
		void Leave();
		bool UpdateShaders();   // true: they are compiled

		State m_State = State::None;
		LoadingView m_View;
		LoadingView::State m_Shown;
		std::string m_Scene, m_Slot;
		float m_Target = 0.0f;               // of the bar, that follows it smoothly
		float m_Alpha = 0.0f, m_Time = 0.0f, m_StateTime = 0.0f;
		uint32_t m_Frames = 0, m_MostShaders = 0;
		bool m_Online = false;
		const Scene* m_Held = nullptr;       // the scene paused by HoldStill (only compared)
	};

}
