#include "stpch.h"
#include "ImageSampler.h"

#include "Project/Project.h"
#include "Renderer/Textures/TextureDiskCache.h"
#include "Renderer/Textures/TextureLibrary.h"

#include <stb_image.h>

#include <cstring>
#include <filesystem>
#include <map>
#include <mutex>

namespace Lunex::Graph::ImageSampler {

	namespace {
		struct Entry {
			std::filesystem::file_time_type Time;
			std::shared_ptr<const Image> Data;
		};
		std::mutex s_Mutex;
		std::map<std::string, Entry>& Cache() {
			static std::map<std::string, Entry> s_Cache;
			return s_Cache;
		}

		// Texel (x, y) with the extension mode; y counted from the bottom (UV space)
		bool Texel(const Image& image, int x, int y, Extension extension, glm::vec4& out) {
			const int w = image.Width, h = image.Height;
			auto wrap = [extension](int v, int size, bool& inside) {
				switch (extension) {
					case Extension::Extend: return std::clamp(v, 0, size - 1);
					case Extension::Clip: inside &= v >= 0 && v < size; return std::clamp(v, 0, size - 1);
					case Extension::Mirror: {
						const int period = size * 2;
						int m = ((v % period) + period) % period;
						return m < size ? m : period - 1 - m;
					}
					default: return ((v % size) + size) % size;
				}
			};
			bool inside = true;
			x = wrap(x, w, inside);
			y = wrap(y, h, inside);
			if (!inside) { out = glm::vec4(0.0f); return false; }
			out = image.Pixels[static_cast<size_t>(h - 1 - y) * w + x];
			return true;
		}
	}

	std::shared_ptr<const Image> Load(const std::string& stored) {
		if (stored.empty()) return nullptr;
		const std::filesystem::path path = Project::ResolveAssetPath(stored);
		std::error_code error;
		const auto time = std::filesystem::last_write_time(path, error);
		if (error) return nullptr;

		std::lock_guard lock(s_Mutex);
		auto& cache = Cache();
		const std::string key = path.generic_string();
		if (auto it = cache.find(key); it != cache.end() && it->second.Time == time) return it->second.Data;

		int w = 0, h = 0, channels = 0;
		if (TextureDiskCache::IsStandIn(path)) {
			const std::vector<float> pixels = TextureLibrary::LinearPixels(key, true, w, h);
			if (pixels.empty()) return nullptr;
			auto image = std::make_shared<Image>();
			image->Width = w;
			image->Height = h;
			image->Pixels.resize(pixels.size() / 4);
			std::memcpy(image->Pixels.data(), pixels.data(), pixels.size() * sizeof(float));
			cache[key] = { time, image };
			return image;
		}
		// stbi_loadf gives linear light: LDR files are converted from sRGB-like gamma 2.2
		stbi_set_flip_vertically_on_load_thread(0);   // (Texel counts the rows from the top)
		float* data = stbi_loadf(key.c_str(), &w, &h, &channels, 4);
		stbi_set_flip_vertically_on_load_thread(1);
		if (!data) return nullptr;
		auto image = std::make_shared<Image>();
		image->Width = w;
		image->Height = h;
		image->Pixels.resize(static_cast<size_t>(w) * h);
		for (size_t i = 0; i < image->Pixels.size(); i++)
			image->Pixels[i] = { data[i * 4], data[i * 4 + 1], data[i * 4 + 2], data[i * 4 + 3] };
		stbi_image_free(data);
		cache[key] = { time, image };
		return image;
	}

	std::vector<std::string> LoadedFiles() {
		std::lock_guard lock(s_Mutex);
		std::vector<std::string> files;
		for (const auto& [path, entry] : Cache()) files.push_back(path);
		return files;
	}

	glm::vec4 Sample(const Image& image, const glm::vec2& uv, Interpolation interpolation, Extension extension) {
		if (image.Width <= 0 || image.Height <= 0) return glm::vec4(0.0f);
		const glm::vec2 p = uv * glm::vec2(image.Width, image.Height);
		glm::vec4 a;
		if (interpolation == Interpolation::Closest) {
			Texel(image, static_cast<int>(std::floor(p.x)), static_cast<int>(std::floor(p.y)), extension, a);
			return a;
		}
		const glm::vec2 q = p - 0.5f, f = q - glm::floor(q);
		const int x = static_cast<int>(std::floor(q.x)), y = static_cast<int>(std::floor(q.y));
		glm::vec4 b, c, d;
		Texel(image, x, y, extension, a);
		Texel(image, x + 1, y, extension, b);
		Texel(image, x, y + 1, extension, c);
		Texel(image, x + 1, y + 1, extension, d);
		return glm::mix(glm::mix(a, b, f.x), glm::mix(c, d, f.x), f.y);
	}

}
