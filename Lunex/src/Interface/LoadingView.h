#pragma once

/**
 * @file LoadingView.h
 * @brief The loading screen of a game: how the project wants it (Settings > Project > Loading Screen,
 * section "LoadingScreen" of the project file) and its drawing.
 *
 * Its texts are those of the interface: {variables} and "#keys" of the translations. While it is shown
 * the variables loading.progress (0..1), loading.percent, loading.stage, loading.detail, loading.scene and
 * loading.tip have what happens; that is all an interface of one's own (LoadingScreenConfig::Interface) needs.
 * The names of the stages are translated with keys such as "loading.compiling_shaders".
 */

#include "Core/Core.h"

#include <glm/glm.hpp>

#include <string>
#include <vector>

struct ImDrawList;

namespace Lunex {

	class Scene;
	class Texture2D;

	struct LoadingScreenConfig {
		enum class Layout { Corner, Center, Minimal };

		bool Enabled = true;                          // false: the last frame of the old scene stays meanwhile
		Layout Style = Layout::Corner;
		std::string Picture;                          // over the background, covering the screen
		float PictureBrightness = 0.75f;
		bool PictureMoves = true;                     // comes slowly closer
		std::string Title = "{loading.scene}";
		std::string Tips;                             // one per line, in turns
		float TipSeconds = 6.0f;
		bool ShowStage = true, ShowPercent = true;
		bool ShowDetail = false;                      // the names of the files, how many are left
		glm::vec3 Background{ 0.02f, 0.022f, 0.03f }, TextColor{ 1.0f }, BarColor{ 0.95f, 0.55f, 0.18f };

		float MinimumSeconds = 0.0f;                  // a screen with something to read
		float FadeSeconds = 0.35f;
		bool WaitForKey = false;
		std::string WaitText = "Press any key";

		std::string Interface;                        // a scene whose canvases are the loading screen, instead of the above

		static LoadingScreenConfig& Get();
	};

	class LoadingView {
	public:
		struct State {
			std::string Scene, Stage, Detail;
			float Progress = 0.0f;                    // 0..1
			bool Waiting = false;                     // for a key
		};

		// "Scenes/old_town.lunex" -> "Old Town", "OldTown.lunex" too
		static std::string NameOf(const std::string& scene);

		// Reads the picture and the interface again: when a loading screen begins
		void Reset();
		// `seconds`: since it began. `running`: false for a picture of it (the settings)
		void Draw(ImDrawList* dl, const glm::vec2& min, const glm::vec2& size, const State& state, float seconds, float alpha, bool running);

	private:
		void Publish(const State& state, const std::string& tip) const;
		void Prepare(const LoadingScreenConfig& config);

		std::string m_PicturePath, m_InterfacePath;
		Ref<Texture2D> m_Picture;
		Ref<Scene> m_Interface;
	};

}
