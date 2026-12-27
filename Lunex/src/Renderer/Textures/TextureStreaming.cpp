#include "stpch.h"
#include "TextureStreaming.h"

#include "TextureDiskCache.h"
#include "Core/FrameProfiler.h"
#include "Log/Log.h"
#include "Renderer/RenderOptions.h"
#include "Renderer/Texture.h"
#include "RHI/RHI.h"

#include <algorithm>
#include <chrono>
#include <future>
#include <limits>

namespace Lunex::TextureStreaming {

	namespace {
		constexpr uint32_t kFirstSize = 1024;     // of what is loaded with the memory nearly full
		constexpr uint32_t kPeriod = 15;          // frames between two looks at the memory
		constexpr uint32_t kIdlePeriods = 8;      // out of use for this long: nobody needs it
		constexpr size_t kMostReads = 3;

		struct Entry {
			std::weak_ptr<Texture2D> Texture;
			std::string Path;
			std::filesystem::path Cache;
			bool Color = false;
			uint64_t Bytes = 0;
			float Pixels = std::numeric_limits<float>::max();   // (until it has been seen: whole)
			uint32_t Idle = 0;
			std::future<BlockCompression::Image> Reading;
			uint32_t ReadingDropped = 0;
		};

		struct State {
			std::vector<Entry> Entries;
			uint32_t Frame = 0, Bias = 0;
			bool Told = false;
		};
		State& Get() {
			static State& s = *new State();
			return s;
		}

		uint64_t Limit(uint64_t budget) {
			return static_cast<uint64_t>(static_cast<double>(budget) * std::clamp(RenderOptions::Get().VideoMemoryLimit, 0.3f, 1.0f));
		}

		bool IsOn() { return RenderOptions::Get().TextureStreaming && RHI::GetCurrentAPI() == RHI::GraphicsAPI::Vulkan; }

		// One texture a frame at most: the upload is a copy of several megabytes
		void TakeRead(State& s) {
			for (Entry& entry : s.Entries) {
				if (!entry.Reading.valid() || entry.Reading.wait_for(std::chrono::seconds(0)) != std::future_status::ready) continue;
				const BlockCompression::Image image = entry.Reading.get();
				if (const Ref<Texture2D> texture = entry.Texture.lock(); texture && image.IsValid()) {
					texture->Restore(image, entry.ReadingDropped);
					return;
				}
			}
		}

		void Look(State& s) {
			std::erase_if(s.Entries, [](const Entry& entry) { return entry.Texture.expired() && !entry.Reading.valid(); });
			std::vector<Item> items;
			items.reserve(s.Entries.size());
			for (Entry& entry : s.Entries) {
				const Ref<Texture2D> texture = entry.Texture.lock();
				if (!texture) { items.push_back({ kSmallest, 0, 0, 0.0f, true }); continue; }
				// (it does not shrink at once with a glance away, nor when something passes in front)
				const float pixels = texture->TakePixels();
				if (pixels > 0.0f) { entry.Pixels = entry.Idle == 0 && entry.Pixels < std::numeric_limits<float>::max() ? std::max(pixels, entry.Pixels * 0.7f) : pixels; entry.Idle = 0; }
				else if (++entry.Idle >= kIdlePeriods) entry.Pixels = 0.0f;
				items.push_back({ std::max(texture->GetWidth(), texture->GetHeight()), entry.Bytes, texture->GetDroppedLevels(), entry.Pixels, entry.Reading.valid() });
			}

			uint64_t budget = 0, left = 0;
			if (!FrameProfiler::GetVideoMemory(budget, left) || budget == 0) return;
			size_t reads = std::count_if(s.Entries.begin(), s.Entries.end(), [](const Entry& entry) { return entry.Reading.valid(); });
			for (const Step& step : Plan(items, budget - left, Limit(budget), s.Bias)) {
				Entry& entry = s.Entries[step.Item];
				const Ref<Texture2D> texture = entry.Texture.lock();
				if (!texture) continue;
				if (step.Dropped > texture->GetDroppedLevels()) {
					if (!s.Told) { s.Told = true; LNX_LOG_INFO("Video memory is nearly full ({0} of {1} MB): textures that are far away or hidden are kept smaller", (budget - left) >> 20, budget >> 20); }
					texture->DropLevels(step.Dropped - texture->GetDroppedLevels());
				}
				else if (reads < kMostReads) {
					reads++;
					entry.ReadingDropped = step.Dropped;
					entry.Reading = std::async(std::launch::async, [cache = entry.Cache, path = entry.Path, color = entry.Color, dropped = step.Dropped] {
						BlockCompression::Image image;
						if (!TextureDiskCache::Read(cache, path, color, image)) return BlockCompression::Image{};
						return dropped > 0 ? BlockCompression::DropLevels(image, dropped) : std::move(image);
					});
				}
			}
		}
	}

	// ============================================================================
	// THE TEXTURES OF THE SCENE
	// ============================================================================

	void Add(const Ref<Texture2D>& texture, const std::string& path, bool color, const std::filesystem::path& cache, uint64_t bytes) {
		if (!texture || cache.empty() || RHI::GetCurrentAPI() != RHI::GraphicsAPI::Vulkan) return;
		if (std::max(texture->GetWidth(), texture->GetHeight()) < kSmallest * 2) return;
		Entry entry;
		entry.Texture = texture;
		entry.Path = path;
		entry.Cache = cache;
		entry.Color = color;
		entry.Bytes = bytes;
		Get().Entries.push_back(std::move(entry));
	}

	void Remove(const Texture2D& texture) {
		std::erase_if(Get().Entries, [&](const Entry& entry) { return entry.Texture.lock().get() == &texture; });
	}

	uint32_t LevelsToSkip(uint32_t width, uint32_t height) {
		if (!IsOn()) return 0;
		uint64_t budget = 0, left = 0;
		if (!FrameProfiler::GetVideoMemory(budget, left) || budget == 0 || budget - left < Limit(budget) / 100 * 92) return 0;
		uint32_t skip = 0;
		while ((std::max(width, height) >> skip) > kFirstSize) skip++;
		return skip;
	}

	void Update() {
		State& s = Get();
		if (s.Entries.empty()) return;
		TakeRead(s);
		if (++s.Frame % kPeriod != 0 || !IsOn()) return;
		Look(s);
	}

	void Shutdown() { Get().Entries.clear(); }

	Report GetReport() {
		Report report;
		for (const Entry& entry : Get().Entries) {
			const Ref<Texture2D> texture = entry.Texture.lock();
			if (!texture) continue;
			const uint32_t dropped = texture->GetDroppedLevels();
			report.Textures++;
			report.Reduced += dropped > 0 ? 1 : 0;
			report.WholeBytes += entry.Bytes;
			report.Bytes += entry.Bytes >> (2 * dropped);
		}
		return report;
	}

}
