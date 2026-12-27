#pragma once

/**
 * @file TextureStreaming.h
 * @brief How much of every scene texture is in video memory: whole while there is room, and when
 * there is not, without the levels nobody would see (textures of what is far away, or of what is
 * hidden: the weapons that are not in the hands). They come back from the project cache when they
 * are needed. A scene that fits in the card is never touched.
 *
 * Who draws says how big each texture is seen (Texture2D::NotePixels); a texture that is used by
 * something that does not say it (skies, thumbnails) counts as seen whole. Vulkan only: OpenGL
 * keeps every texture whole. Main thread, except the reading of files.
 */

#include "Core/Core.h"
#include "TexturePlan.h"

#include <cstdint>
#include <filesystem>
#include <string>

namespace Lunex {
	class Texture2D;
}

namespace Lunex::TextureStreaming {

	// ---- The textures of the scene ----
	// `cache`: where its compressed file is (TextureDiskCache), `bytes`: of the whole texture
	void Add(const Ref<Texture2D>& texture, const std::string& path, bool color, const std::filesystem::path& cache, uint64_t bytes);
	void Remove(const Texture2D& texture);
	// Levels to leave out of a texture that is loaded now: none unless the memory is nearly full
	uint32_t LevelsToSkip(uint32_t width, uint32_t height);
	// Once a frame, before anything is drawn
	void Update();
	// Forgets everything (the device goes away)
	void Shutdown();

	struct Report { uint32_t Textures = 0, Reduced = 0; uint64_t Bytes = 0, WholeBytes = 0; };
	Report GetReport();

}
