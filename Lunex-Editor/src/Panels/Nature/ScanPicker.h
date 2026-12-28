#pragma once

/**
 * @file ScanPicker.h
 * @brief Chooses the photograph a part of a plant or a rock is made of (Nature/Scan.h) by looking at them: those the
 * engine comes with, and the folders of the project that have a scan.yaml.
 */

#include "Core/Core.h"
#include "Renderer/Texture.h"

#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace Lunex {

	class ScanPicker {
	public:
		// "New From Texture..." was chosen; `skins`: bark or stone
		std::function<void(bool skins)> OnNew;

		// A row of properties. True: `scan` is another one (empty: drawn by the engine)
		bool Row(const char* label, std::string& scan, bool skins, const char* help);

	private:
		Ref<Texture2D> PictureOf(const std::string& scan);   // null: not read yet, or there is none
		void Look(bool skins);

		std::vector<std::string> m_Names;      // of what the grid shows
		std::unordered_map<std::string, Ref<Texture2D>> m_Pictures;
		bool m_Read = false;                   // one in this frame
		int m_Frame = -1;
	};

}
