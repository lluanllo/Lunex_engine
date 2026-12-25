#pragma once

/**
 * @file UIPreload.h
 * @brief The images and fonts of an interface, there before it is drawn for the first time (a scene that
 * loads in the background). The files are read on the IO workers and go to the GPU one a step. Elements with
 * the same image share it.
 */

#include "Renderer/Texture.h"
#include "Scene/Core/ISceneSystem.h"

#include <entt.hpp>

#include <vector>

namespace Lunex {

	class JobCounter;

	class UIPreload {
	public:
		// Main thread, until it says Done
		PreloadStep Step(entt::registry& registry);

	private:
		struct Image {
			std::string Path;                    // as the elements have it
			std::vector<entt::entity> Users;
			Ref<Texture2D::DecodedImage> Data;   // the worker's, until the counter says so
			Ref<JobCounter> Pending;
		};

		void Begin(entt::registry& registry);

		std::vector<Image> m_Images;
		std::vector<entt::entity> m_Fonts;
		bool m_Begun = false;
	};

}
