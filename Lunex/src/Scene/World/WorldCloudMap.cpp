#include "stpch.h"
#include "World.h"

#include "Assets/Materials/NodeTypes/WorldNodeTypes.h"
#include "Log/Log.h"
#include "Project/Project.h"
#include "Renderer/Texture.h"

#include <stb_image_write.h>

#include <algorithm>
#include <filesystem>

// The painted map of the Volumetric Clouds: a PNG of the project, red how much cloud and green how tall (CloudMap)

namespace Lunex {

	namespace {
		// Any image: an equal mix of the pixels that fall on each one of the map. A grey image says both things at once
		std::shared_ptr<const CloudMap> Read(const std::string& path) {
			const Texture2D::DecodedImage image = Texture2D::DecodeFromFile(path);
			if (!image.IsValid() || image.HighDynamicRange) return nullptr;
			auto map = std::make_shared<CloudMap>();
			constexpr int N = CloudMap::kSize;
			for (int y = 0; y < N; y++) {
				const int y0 = y * image.Height / N, y1 = std::max((y + 1) * image.Height / N, y0 + 1);
				for (int x = 0; x < N; x++) {
					const int x0 = x * image.Width / N, x1 = std::max((x + 1) * image.Width / N, x0 + 1);
					glm::uvec2 sum(0u);
					for (int v = y0; v < y1; v++)
						for (int u = x0; u < x1; u++) {
							// (decoded from the bottom up)
							const uint8_t* p = &image.Pixels[(static_cast<size_t>(image.Height - 1 - v) * image.Width + u) * image.Channels];
							sum += glm::uvec2(p[0], image.Channels > 1 ? p[1] : p[0]);
						}
					const uint32_t count = static_cast<uint32_t>((y1 - y0) * (x1 - x0));
					map->Pixels[static_cast<size_t>(y) * N + x] = glm::u8vec2((sum + count / 2u) / count);
				}
			}
			return map;
		}

		bool Write(const std::string& stored, const CloudMap& map) {
			const std::filesystem::path path = Project::ResolveAssetPath(stored);
			std::error_code ec;
			std::filesystem::create_directories(path.parent_path(), ec);
			std::vector<uint8_t> rgb(map.Pixels.size() * 3, CloudMap::kAutomatic);
			for (size_t i = 0; i < map.Pixels.size(); i++) { rgb[i * 3] = map.Pixels[i].r; rgb[i * 3 + 1] = map.Pixels[i].g; }
			// Beside it first: a file that cannot be written whole does not take the place of the good one
			std::filesystem::path aside = path;
			aside += ".tmp";
			ec.clear();
			if (stbi_write_png(aside.string().c_str(), CloudMap::kSize, CloudMap::kSize, 3, rgb.data(), CloudMap::kSize * 3)) std::filesystem::rename(aside, path, ec);
			else ec = std::make_error_code(std::errc::io_error);
			if (ec) LNX_LOG_ERROR("Clouds: cannot write their map {0}: {1}", path.string(), ec.message());
			return !ec;
		}
	}

	std::string World::GetCloudMapPath() const {
		const Graph::Node* clouds = const_cast<World&>(*this).FindClouds();
		if (!clouds) return {};
		const auto image = clouds->Properties.find(WorldNodes::ImageProperty);
		return image != clouds->Properties.end() ? image->second : std::string();
	}

	void World::SetCloudMapPath(const std::string& path) {
		Graph::Node* clouds = FindClouds();
		if (!clouds) return;
		clouds->Properties[WorldNodes::ImageProperty] = path;
		m_Graph->Touch();
	}

	void World::PaintCloudMap(std::shared_ptr<const CloudMap> map) { WorldClouds::Get().Map = std::move(map); }

	bool World::CreateCloudMap(const std::string& path) {
		if (!FindClouds() || !Write(path, CloudMap{})) return false;
		SetCloudMapPath(path);
		return true;
	}

	bool World::SaveCloudMap() {
		const std::shared_ptr<const CloudMap> map = WorldClouds::Get().Map;
		if (!map || m_CloudMapPath.empty() || !Write(m_CloudMapPath, *map)) return false;
		m_CloudMapFile = map;
		return true;
	}

	bool World::LoadCloudMap(bool again) {
		WorldClouds::State& clouds = WorldClouds::Get();
		const std::string path = GetCloudMapPath();
		if (!again && path == m_CloudMapPath) return false;
		m_CloudMapPath = path;
		if (path.empty()) { clouds.Map = m_CloudMapFile = nullptr; return true; }
		std::shared_ptr<const CloudMap> map = Read(Project::ResolveAssetPath(path).string());
		if (!map) {
			LNX_LOG_WARN("Clouds: cannot read their map {0}", path);
			if (!again) clouds.Map = m_CloudMapFile = nullptr;
			return false;
		}
		// Written by the editor itself: what is being painted now is newer
		if (again && m_CloudMapFile && m_CloudMapFile->Pixels == map->Pixels) return false;
		clouds.Map = m_CloudMapFile = std::move(map);
		return true;
	}

}
