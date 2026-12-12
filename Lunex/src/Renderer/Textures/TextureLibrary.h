#pragma once

/**
 * @file TextureLibrary.h
 * @brief The textures of scenes: model maps, material graph images and their previews.
 *
 * One GPU texture per file while anything holds it, so a model, its materials and the material
 * previews share one copy instead of loading the file each. Images are block compressed (BC1,
 * BC3 or BC4, with their mips) and the compressed result is kept in the project cache, so a file
 * is compressed once. HDR images stay uncompressed half floats.
 *
 * Editor icons, sprites and UI images keep using Texture2D::Create: they are small and not shared.
 * Everything here runs on the main thread; the files are prepared on the job workers.
 */

#include "Core/Core.h"
#include "Renderer/Texture.h"

#include <string>
#include <vector>

namespace Lunex::TextureLibrary {

	// The texture of a file; a texture that is not loaded when the file is missing or unreadable
	Ref<Texture2D> Load(const std::string& path);

	// Same as Load for each path, with the files prepared in parallel. Results follow `paths`
	std::vector<Ref<Texture2D>> Load(const std::vector<std::string>& paths);

}
