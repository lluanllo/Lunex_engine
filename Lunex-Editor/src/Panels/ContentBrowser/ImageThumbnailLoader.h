#pragma once

/**
 * @file ImageThumbnailLoader.h
 * @brief Thumbnails of image files. The file is decoded and downscaled on a job worker;
 * the texture is created on the main thread the first frame the result is asked for.
 */

#include "Renderer/Texture.h"

#include <atomic>
#include <memory>
#include <set>
#include <string>
#include <unordered_map>

namespace Lunex {

	class ImageThumbnailLoader {
	public:
		// The thumbnail, or nullptr while it decodes (or when the file can't be read)
		Ref<Texture2D> Get(const std::string& path);

		void Forget(const std::string& path);
		void Clear();

		static constexpr int MaxSize = 256;

	private:
		struct Pending {
			std::atomic<bool> Done{ false };
			Texture2D::DecodedImage Image;
		};

		void Schedule(const std::string& path);

		std::unordered_map<std::string, Ref<Texture2D>> m_Textures;
		std::unordered_map<std::string, std::shared_ptr<Pending>> m_Pending;
		std::set<std::string> m_Failed;   // not retried every frame
	};

}
