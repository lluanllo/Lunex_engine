#include "stpch.h"
#include "Scan.h"

#include <yaml-cpp/yaml.h>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <mutex>
#include <unordered_map>

namespace Lunex::Nature {

	namespace {
		constexpr const char* kFolder = "assets/nature";
		constexpr int kMost = 1 << 16;     // of anything a file may ask for

		struct Shelf {
			std::mutex Lock;
			std::unordered_map<std::string, std::shared_ptr<const Scan>> Scans;   // null: it was not there
		};
		Shelf& TheShelf() { static Shelf shelf; return shelf; }

		bool ReadCuts(const std::filesystem::path& file, Scan& scan) {
			std::ifstream in(file);
			std::string word;
			int count = 0;
			if (!(in >> word >> count) || word != "cuts" || count < 1 || count > kMost) return false;
			float wide = 0.0f;
			for (int c = 0; c < count; c++) {
				Cut cut;
				float ratio = 0.0f;
				int levels = 0;
				if (!(in >> word >> ratio >> levels) || word != "cut" || levels < 0 || levels > 16) return false;
				for (int l = 0; l < levels; l++) {
					Cut::Level level;
					int points = 0, triangles = 0;
					if (!(in >> word >> points >> triangles) || word != "level" || points < 3 || triangles < 1 || points > kMost || triangles > kMost) return false;
					level.Points.resize(points);
					level.Indices.resize(static_cast<size_t>(triangles) * 3);
					for (glm::vec4& p : level.Points) in >> p.x >> p.y >> p.z >> p.w;
					for (uint32_t& i : level.Indices) { in >> i; if (!in || i >= level.Points.size()) return false; }
					cut.Levels.push_back(std::move(level));
				}
				if (cut.Levels.empty()) continue;
				const auto& points = cut.Levels.front().Points;
				const auto [left, right] = std::minmax_element(points.begin(), points.end(), [](const glm::vec4& a, const glm::vec4& b) { return a.x < b.x; });
				const auto [low, high] = std::minmax_element(points.begin(), points.end(), [](const glm::vec4& a, const glm::vec4& b) { return a.y < b.y; });
				cut.Left = left->x; cut.Right = right->x;
				cut.Map.y = (right->z - left->z) / std::max(right->x - left->x, 1e-5f);
				cut.Map.x = left->z - left->x * cut.Map.y;
				cut.Map.w = (high->w - low->w) / std::max(high->y - low->y, 1e-5f);
				cut.Map.z = low->w - low->y * cut.Map.w;
				wide += cut.Right - cut.Left;
				scan.Cuts.push_back(std::move(cut));
			}
			if (scan.Cuts.empty()) return false;
			scan.Wide = std::max(wide / static_cast<float>(scan.Cuts.size()), 1e-3f);
			return true;
		}

		void ReadRelief(const std::filesystem::path& file, Scan& scan) {
			std::ifstream in(file, std::ios::binary);
			std::string word;
			int width = 0, height = 0, most = 0;
			if (!(in >> word >> width >> height >> most) || word != "P5" || most != 255 || width < 1 || height < 1 || width > 8192 || height > 8192) return;
			in.get();
			std::vector<uint8_t> values(static_cast<size_t>(width) * height);
			if (!in.read(reinterpret_cast<char*>(values.data()), static_cast<std::streamsize>(values.size()))) return;
			scan.Width = width; scan.Height = height;
			scan.Relief = std::move(values);
		}

		std::shared_ptr<const Scan> Load(const std::string& folder, const std::filesystem::path& at) {
			std::error_code ec;
			if (!std::filesystem::is_regular_file(at / "scan.yaml", ec)) return nullptr;
			auto scan = std::make_shared<Scan>();
			scan->Folder = folder;
			try {
				std::ifstream in(at / "scan.yaml");
				const YAML::Node node = YAML::Load(in);
				scan->Skin = node["Scan"].as<std::string>("") == "Skin";
				scan->Mask = node["Mask"].as<bool>(false);
				scan->Cover = node["Cover"].as<float>(1.0f);
				scan->Depth = std::clamp(node["Depth"].as<float>(0.0f), 0.0f, 1.0f);
				if (const YAML::Node m = node["Meters"]; m && m.IsSequence() && m.size() == 2) scan->Meters = glm::clamp(glm::vec2(m[0].as<float>(1.0f), m[1].as<float>(1.0f)), 0.01f, 100.0f);
				if (const YAML::Node m = node["Mean"]; m && m.IsSequence() && m.size() == 3) scan->Mean = glm::clamp(glm::vec3(m[0].as<float>(0.5f), m[1].as<float>(0.5f), m[2].as<float>(0.5f)), 0.001f, 1.0f);
			}
			catch (const YAML::Exception&) { return nullptr; }
			if (scan->Skin) ReadRelief(at / "relief.pgm", *scan);
			else if (!ReadCuts(at / "cuts.txt", *scan)) return nullptr;
			return scan;
		}
	}

	float Scan::ReliefAt(glm::vec2 uv) const {
		if (Relief.empty()) return 0.0f;
		const float x = (uv.x - std::floor(uv.x)) * Width - 0.5f, y = (uv.y - std::floor(uv.y)) * Height - 0.5f;
		const int x0 = static_cast<int>(std::floor(x)), y0 = static_cast<int>(std::floor(y));
		const auto at = [&](int i, int j) { return static_cast<float>(Relief[static_cast<size_t>((j % Height + Height) % Height) * Width + (i % Width + Width) % Width]); };
		const float fx = x - x0, fy = y - y0;
		return glm::mix(glm::mix(at(x0, y0), at(x0 + 1, y0), fx), glm::mix(at(x0, y0 + 1), at(x0 + 1, y0 + 1), fx), fy) / 255.0f - 0.5f;
	}

	std::shared_ptr<const Scan> OpenScan(const std::string& folder, const std::filesystem::path& at) {
		if (folder.empty()) return nullptr;
		Shelf& shelf = TheShelf();
		std::scoped_lock lock(shelf.Lock);
		if (const auto found = shelf.Scans.find(folder); found != shelf.Scans.end() && found->second) return found->second;
		return shelf.Scans[folder] = Load(folder, at);
	}

	std::shared_ptr<const Scan> FindScan(const std::string& folder) {
		if (folder.empty()) return nullptr;
		{
			Shelf& shelf = TheShelf();
			std::scoped_lock lock(shelf.Lock);
			if (const auto found = shelf.Scans.find(folder); found != shelf.Scans.end()) return found->second;
		}
		return OpenScan(folder, folder);
	}

	std::vector<std::string> EngineScans(bool skins) {
		std::vector<std::string> names;
		std::error_code ec;
		for (const auto& entry : std::filesystem::directory_iterator(kFolder, ec)) {
			if (!entry.is_directory(ec)) continue;
			const std::string folder = std::string(kFolder) + '/' + entry.path().filename().string();
			if (const auto scan = FindScan(folder); scan && scan->Skin == skins) names.push_back(folder);
		}
		std::sort(names.begin(), names.end());
		return names;
	}

}
