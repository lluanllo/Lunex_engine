#pragma once

/**
 * @file LoadingScreenSection.h
 * @brief The card "Loading Screen" of the Project page: what the game shows while it goes to another scene
 * (LoadingScreenConfig), with a picture of it that moves as in the game.
 */

#include "Interface/LoadingView.h"

#include <filesystem>
#include <functional>

namespace Lunex {

	class LoadingScreenSection {
	public:
		void Draw(const std::function<void(const std::filesystem::path&)>& openScene);

	private:
		void DrawPreview();

		LoadingView m_Preview;
		float m_Time = 0.0f;
	};

	// A scene with a canvas for the loading screen: a picture, the name of the scene, a bar and the tips, bound to
	// the variables of LoadingView. False: it could not be written
	bool WriteLoadingInterface(const std::filesystem::path& file, const LoadingScreenConfig& like);

}
