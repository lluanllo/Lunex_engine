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
 * Color images (albedo, emission, image nodes in sRGB) are loaded with `color`: sRGB texture
 * formats, so shaders sample linear light already filtered right, and mips made in linear light.
 * Without it the bytes are data (normals, roughness, masks). A file used both ways has two textures.
 *
 * Editor icons, sprites and UI images keep using Texture2D::Create: they are small and not shared.
 * Load runs on the main thread, with the files prepared on the job workers; PrepareFiles, on any.
 */

#include "Core/Core.h"
#include "Renderer/Texture.h"

#include <filesystem>
#include <string>
#include <vector>

namespace Lunex::TextureLibrary {

	// The texture of a file (relative paths are of the project's Assets); a texture that is not loaded when the file is missing or unreadable
	Ref<Texture2D> Load(const std::string& path, bool color = false);

	// Same as Load for each path, with the files prepared in parallel. Results follow `paths`
	std::vector<Ref<Texture2D>> Load(const std::vector<std::string>& paths, bool color = false);

	// One `color` flag per path (missing flags: data)
	std::vector<Ref<Texture2D>> Load(const std::vector<std::string>& paths, const std::vector<uint8_t>& color);

	// The files of the textures that something holds (one that is used both ways is there twice)
	struct LoadedFile { std::string Path; bool Color = false; };
	std::vector<LoadedFile> LoadedFiles();

	// The file has changed: the textures of it take what it has now, and who holds them sees it. False when nothing
	// holds it or it cannot be read (they stay as they were). Before anything of the frame is drawn
	bool Reload(const std::string& path);

	// Textures of a file that whoever made them keeps (sprites, particles, the interface: Texture2D::Create), so they can
	// be read again too. ReloadTracked: those of this image take it; false when nothing holds one. Main thread
	void Track(const Ref<Texture2D>& texture);
	std::vector<std::string> TrackedFiles();
	bool ReloadTracked(const Texture2D::DecodedImage& image);

	// The pixels of an 8 bit image as linear light (RGBA), also when an exported game has only its prepared
	// texture. Rows from the top or from the bottom. Empty when it cannot be read
	std::vector<float> LinearPixels(const std::string& path, bool topFirst, int& width, int& height);

	// Where the compressed files of the open project are kept (empty: no project). Main thread
	std::filesystem::path CacheDirectory();

	// Compresses into `cache` the files that are not there yet, so the Load that comes after does not stop the
	// main thread. Absolute paths, one `color` flag each. For a background thread: it returns when all are ready, and
	// uses threads of its own (a frame that waits for its jobs must not get one of these, that take long)
	void PrepareFiles(const std::vector<std::string>& paths, const std::vector<uint8_t>& color, const std::filesystem::path& cache);

}
