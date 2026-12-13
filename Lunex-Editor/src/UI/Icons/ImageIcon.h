#pragma once

/**
 * @file ImageIcon.h
 * @brief Icons drawn from image files of Resources/Icons (the toolbar and gizmo settings
 * buttons). A missing file is logged once and the panel falls back to its own drawing.
 */

#include "Core/Core.h"

#include <filesystem>

namespace Lunex {
	class Texture2D;
}

namespace Lunex::UI {

	// path: relative to Resources/Icons; null when the file cannot be loaded
	Ref<Texture2D> LoadImageIcon(const std::filesystem::path& path);

}
