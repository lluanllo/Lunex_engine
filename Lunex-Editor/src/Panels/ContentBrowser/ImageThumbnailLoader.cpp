#include "stpch.h"
#include "ImageThumbnailLoader.h"

#include "Core/JobSystem/JobSystem.h"

#include <algorithm>

namespace Lunex {

	namespace {
		// Box filter, so large textures stay clean at thumbnail size
		void Downscale(Texture2D::DecodedImage& img, int maxSize) {
			const int w = img.Width, h = img.Height, c = img.Channels;
			const int factor = (std::max(w, h) + maxSize - 1) / maxSize;
			if (factor <= 1) return;

			const int nw = std::max(1, w / factor), nh = std::max(1, h / factor);
			std::vector<uint8_t> out(static_cast<size_t>(nw) * nh * c);
			for (int y = 0; y < nh; y++) {
				for (int x = 0; x < nw; x++) {
					for (int ch = 0; ch < c; ch++) {
						uint32_t sum = 0;
						for (int dy = 0; dy < factor; dy++) {
							const uint8_t* row = img.Pixels.data() + (static_cast<size_t>(y * factor + dy) * w + x * factor) * c;
							for (int dx = 0; dx < factor; dx++) sum += row[dx * c + ch];
						}
						out[(static_cast<size_t>(y) * nw + x) * c + ch] = static_cast<uint8_t>(sum / (factor * factor));
					}
				}
			}
			img.Width = nw;
			img.Height = nh;
			img.Pixels = std::move(out);
		}
	}

	Ref<Texture2D> ImageThumbnailLoader::Get(const std::string& path) {
		if (auto cached = m_Textures.find(path); cached != m_Textures.end() && cached->second) return cached->second;
		if (m_Failed.count(path)) return nullptr;

		auto pending = m_Pending.find(path);
		if (pending == m_Pending.end()) {
			Schedule(path);
			return nullptr;
		}
		if (!pending->second->Done.load(std::memory_order_acquire)) return nullptr;

		Ref<Texture2D> texture;
		if (pending->second->Image.IsValid()) texture = Texture2D::CreateFromDecoded(pending->second->Image);
		m_Pending.erase(pending);

		if (texture && texture->IsLoaded()) {
			m_Textures[path] = texture;
			return texture;
		}
		m_Failed.insert(path);
		return nullptr;
	}

	void ImageThumbnailLoader::Schedule(const std::string& path) {
		auto job = std::make_shared<Pending>();
		m_Pending[path] = job;
		auto decode = [job, path]() {
			job->Image = Texture2D::DecodeFromFile(path);
			if (job->Image.IsValid()) Downscale(job->Image, MaxSize);
			job->Done.store(true, std::memory_order_release);
		};
		if (JobSystem::IsInitialized()) JobSystem::Get().Schedule(decode, nullptr, nullptr, JobPriority::Low);
		else decode();
	}

	void ImageThumbnailLoader::Forget(const std::string& path) {
		m_Textures.erase(path);
		m_Failed.erase(path);
	}

	void ImageThumbnailLoader::Clear() {
		// Pending jobs keep their shared state alive; their result is just dropped
		m_Textures.clear();
		m_Pending.clear();
		m_Failed.clear();
	}

}
