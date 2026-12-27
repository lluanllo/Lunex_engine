#include "stpch.h"
#include "TextureLibrary.h"

#include "BlockCompression.h"
#include "TextureDiskCache.h"
#include "TextureStreaming.h"
#include "Core/JobSystem/JobSystem.h"
#include "Project/Project.h"
#include "Log/Log.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <array>
#include <cmath>
#include <filesystem>
#include <thread>
#include <unordered_map>

namespace Lunex::TextureLibrary {

	namespace {

		constexpr const char* kColorKey = "|srgb";   // after the key of a file, for its color texture

		// A file ready to go to the GPU: compressed, or decoded when it is HDR
		struct Prepared {
			BlockCompression::Image Encoded;
			Texture2D::DecodedImage Decoded;
			bool FromCache = false;
		};

		std::unordered_map<std::string, std::weak_ptr<Texture2D>>& Loaded() {
			static std::unordered_map<std::string, std::weak_ptr<Texture2D>> s_Loaded;
			return s_Loaded;
		}

		std::vector<std::weak_ptr<Texture2D>>& Tracked() {
			static std::vector<std::weak_ptr<Texture2D>> s_Tracked;
			return s_Tracked;
		}

		// One key per file, however the path is written
		std::string KeyOf(const std::string& path) {
			std::error_code error;
			std::filesystem::path absolute = std::filesystem::weakly_canonical(path, error);
			if (error) absolute = std::filesystem::absolute(path, error);
			std::string key = absolute.lexically_normal().generic_string();
			std::transform(key.begin(), key.end(), key.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			return key;
		}

		Prepared Prepare(const std::string& path, bool color, const std::filesystem::path& cacheDirectory) {
			Prepared result;
			if (!cacheDirectory.empty() && TextureDiskCache::Read(cacheDirectory, path, color, result.Encoded)) {
				result.FromCache = true;
				return result;
			}
			Texture2D::DecodedImage image = Texture2D::DecodeFromFile(path);
			if (!image.IsValid()) return result;
			if (image.HighDynamicRange) {
				result.Decoded = std::move(image);
				return result;
			}
			result.Encoded = BlockCompression::Encode(image.Pixels.data(), image.Width, image.Height, image.Channels, color);
			if (!cacheDirectory.empty() && result.Encoded.IsValid())
				TextureDiskCache::Write(cacheDirectory, path, color, result.Encoded);
			return result;
		}

		Ref<Texture2D> Upload(const std::string& path, const Prepared& prepared, bool cached) {
			// (what is left out now comes back from the cache)
			if (prepared.Encoded.IsValid()) return Texture2D::CreateFromEncoded(prepared.Encoded, path, cached ? TextureStreaming::LevelsToSkip(prepared.Encoded.Width, prepared.Encoded.Height) : 0);
			if (prepared.Decoded.IsValid()) return Texture2D::CreateFromDecoded(prepared.Decoded);
			LNX_LOG_ERROR("Texture not loaded: {0}", path);
			return CreateRef<Texture2D>();
		}

	}

	std::filesystem::path CacheDirectory() {
		if (!Project::GetActive()) return {};
		return Project::GetActiveProjectDirectory() / "Cache" / "Textures";
	}

	std::vector<float> LinearPixels(const std::string& path, bool topFirst, int& width, int& height) {
		std::vector<float> pixels;
		const Texture2D::DecodedImage image = Texture2D::DecodeFromFile(path);
		if (!image.IsValid() || image.HighDynamicRange) return pixels;
		width = static_cast<int>(image.Width);
		height = static_cast<int>(image.Height);
		static const std::array<float, 256> kLinear = [] { std::array<float, 256> t{}; for (int i = 0; i < 256; i++) t[i] = std::pow(static_cast<float>(i) / 255.0f, 2.2f); return t; }();
		pixels.resize(static_cast<size_t>(image.Width) * image.Height * 4);
		for (uint32_t y = 0; y < image.Height; y++)
			for (uint32_t x = 0; x < image.Width; x++) {
				const uint8_t* from = image.Pixels.data() + (static_cast<size_t>(topFirst ? image.Height - 1 - y : y) * image.Width + x) * image.Channels;
				float* to = pixels.data() + (static_cast<size_t>(y) * image.Width + x) * 4;
				for (int k = 0; k < 3; k++) to[k] = kLinear[from[image.Channels == 1 ? 0 : k]];
				to[3] = image.Channels == 4 ? from[3] / 255.0f : 1.0f;
			}
		return pixels;
	}

	void PrepareFiles(const std::vector<std::string>& paths, const std::vector<uint8_t>& colors, const std::filesystem::path& cache) {
		if (cache.empty() || paths.empty()) return;
		std::atomic<size_t> next{ 0 };
		auto work = [&] {
			for (size_t i = next++; i < paths.size(); i = next++)
				if (!paths[i].empty()) Prepare(paths[i], i < colors.size() && colors[i] != 0, cache);
		};
		// Half of the machine: the editor goes on meanwhile
		std::vector<std::thread> helpers(std::min<size_t>(paths.size(), std::max(2u, std::thread::hardware_concurrency() / 2)) - 1);
		for (std::thread& helper : helpers) helper = std::thread(work);
		work();
		for (std::thread& helper : helpers) helper.join();
	}

	std::vector<LoadedFile> LoadedFiles() {
		std::vector<LoadedFile> files;
		for (const auto& [key, held] : Loaded())
			if (const Ref<Texture2D> texture = held.lock()) files.push_back({ texture->GetPath(), key.ends_with(kColorKey) });
		return files;
	}

	bool Reload(const std::string& path) {
		const std::filesystem::path cache = CacheDirectory();
		bool changed = false;
		for (const bool color : { false, true }) {
			const auto it = Loaded().find(KeyOf(path) + (color ? kColorKey : ""));
			const Ref<Texture2D> texture = it != Loaded().end() ? it->second.lock() : nullptr;
			if (!texture) continue;
			const Prepared prepared = Prepare(path, color, cache);
			if (!prepared.Encoded.IsValid() && !prepared.Decoded.IsValid()) continue;
			const Ref<Texture2D> now = Upload(path, prepared, !cache.empty());
			if (!now->IsLoaded()) continue;
			TextureStreaming::Remove(*texture);
			texture->TakeFrom(*now);
			if (prepared.Encoded.IsValid()) TextureStreaming::Add(texture, path, color, cache, prepared.Encoded.Data.size());
			changed = true;
		}
		return changed;
	}

	void Track(const Ref<Texture2D>& texture) {
		static size_t s_CleanAt = 64;
		auto& tracked = Tracked();
		if (tracked.size() >= s_CleanAt) {
			std::erase_if(tracked, [](const std::weak_ptr<Texture2D>& held) { return held.expired(); });
			s_CleanAt = std::max<size_t>(64, tracked.size() * 2);
		}
		tracked.push_back(texture);
	}

	std::vector<std::string> TrackedFiles() {
		std::vector<std::string> files;
		for (const auto& held : Tracked())
			if (const Ref<Texture2D> texture = held.lock()) files.push_back(texture->GetPath());
		return files;
	}

	bool ReloadTracked(const Texture2D::DecodedImage& image) {
		if (!image.IsValid()) return false;
		const std::string key = KeyOf(image.Path);
		Ref<Texture2D> now;   // one image for all of them
		for (const auto& held : Tracked()) {
			const Ref<Texture2D> texture = held.lock();
			if (!texture || KeyOf(texture->GetPath()) != key) continue;
			if (!now) now = Texture2D::CreateFromDecoded(image);
			if (!now->IsLoaded()) return false;
			texture->TakeFrom(*now);
		}
		return now != nullptr;
	}

	Ref<Texture2D> Load(const std::string& path, bool color) {
		return Load(std::vector<std::string>{ path }, color).front();
	}

	std::vector<Ref<Texture2D>> Load(const std::vector<std::string>& paths, bool color) {
		return Load(paths, std::vector<uint8_t>(paths.size(), color ? 1 : 0));
	}

	std::vector<Ref<Texture2D>> Load(const std::vector<std::string>& stored, const std::vector<uint8_t>& colors) {
		std::vector<std::string> paths;
		paths.reserve(stored.size());
		for (const std::string& path : stored) paths.push_back(Project::ResolveAssetPath(path).string());

		std::vector<Ref<Texture2D>> result(paths.size());
		auto& loaded = Loaded();
		auto isColor = [&](size_t i) { return i < colors.size() && colors[i] != 0; };

		// Files without a live texture, each once (per encoding)
		struct Missing { std::string Path, Key; bool Color; };
		std::vector<Missing> missing;
		std::unordered_map<std::string, std::vector<size_t>> waiting;
		for (size_t i = 0; i < paths.size(); i++) {
			if (paths[i].empty()) { result[i] = CreateRef<Texture2D>(); continue; }
			const std::string key = KeyOf(paths[i]) + (isColor(i) ? kColorKey : "");
			if (auto it = loaded.find(key); it != loaded.end())
				if (Ref<Texture2D> texture = it->second.lock()) { result[i] = texture; continue; }
			auto& indices = waiting[key];
			if (indices.empty()) missing.push_back({ paths[i], key, isColor(i) });
			indices.push_back(i);
		}
		if (missing.empty()) return result;

		const auto start = std::chrono::steady_clock::now();
		const std::filesystem::path cacheDirectory = CacheDirectory();
		const bool parallel = JobSystem::IsInitialized() && missing.size() > 1;
		// Batches keep a few decoded images in memory at a time, not the whole model
		const size_t batchSize = parallel ? std::max<size_t>(4, std::thread::hardware_concurrency()) : 1;
		size_t fromCache = 0, uploaded = 0;
		for (size_t first = 0; first < missing.size(); first += batchSize) {
			const size_t count = std::min(batchSize, missing.size() - first);
			std::vector<Prepared> prepared(count);
			if (parallel) {
				auto counter = JobSystem::Get().ParallelFor(0, static_cast<uint32_t>(count),
					[&](uint32_t i) { prepared[i] = Prepare(missing[first + i].Path, missing[first + i].Color, cacheDirectory); }, 1);
				JobSystem::Get().Wait(counter);
			}
			else {
				for (size_t i = 0; i < count; i++) prepared[i] = Prepare(missing[first + i].Path, missing[first + i].Color, cacheDirectory);
			}
			for (size_t i = 0; i < count; i++) {
				const std::string& path = missing[first + i].Path;
				Ref<Texture2D> texture = Upload(path, prepared[i], !cacheDirectory.empty());
				fromCache += prepared[i].FromCache ? 1 : 0;
				const std::string& key = missing[first + i].Key;
				if (texture->IsLoaded()) { loaded[key] = texture; uploaded++; }
				if (texture->IsLoaded() && prepared[i].Encoded.IsValid()) TextureStreaming::Add(texture, path, missing[first + i].Color, cacheDirectory, prepared[i].Encoded.Data.size());
				for (size_t index : waiting[key]) result[index] = texture;
			}
		}

		// Entries of textures nobody holds any more
		std::erase_if(loaded, [](const auto& entry) { return entry.second.expired(); });

		if (missing.size() > 1) {
			const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
			constexpr const char* text = "Textures: {0} of {1} loaded ({2} from the cache) in {3:.0f} ms";
			if (ms > 100.0) LNX_LOG_INFO(text, uploaded, missing.size(), fromCache, ms);
			else LNX_LOG_TRACE(text, uploaded, missing.size(), fromCache, ms);
		}
		return result;
	}

}
