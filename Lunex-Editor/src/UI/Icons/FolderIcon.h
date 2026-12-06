#pragma once

/**
 * @file FolderIcon.h
 * @brief The folder of the content browser and the directory tree: a back panel with its tab,
 * the papers inside when it holds something, a shaded front (lowered when open) and the emblem
 * of what it holds (textures, materials...). Vector, crisp at any size.
 */

#include "Icons.h"

namespace Lunex::UI {

	struct FolderIconStyle {
		ImU32 Color = IM_COL32(219, 168, 77, 255);
		Icon Emblem = Icon::Folder;   // Icon::Folder: no emblem
		bool HasContents = false;     // papers peek out
		bool Open = false;            // front lowered (hovered, drop target, expanded)
	};

	// Draws the folder in the square [pos, pos + size]; small sizes drop the details
	void DrawFolderIcon(ImDrawList* drawList, ImVec2 pos, float size, const FolderIconStyle& style);

}
