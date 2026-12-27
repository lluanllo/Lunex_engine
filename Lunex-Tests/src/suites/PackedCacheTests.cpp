// An exported game takes what was already made from its textures and models: the pack keeps the write
// times and the entries are named from the project folder, so they are good in the folder of the player
#include "../Suite.h"
#include "stpch.h"
#include "Project/Export/AssetPack.h"
#include "Renderer/Textures/TextureDiskCache.h"
#include "Resources/Mesh/ModelCache.h"

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>

namespace Suite_PackedCache {

	namespace fs = std::filesystem;
	using namespace Lunex;
	int g_Pass = 0, g_Fail = 0;

	void Check(bool ok, const char* what) {
		if (ok) { g_Pass++; return; }
		g_Fail++;
		printf("FAIL %s\n", what);
	}

	void Put(const fs::path& path, const std::string& text) {
		fs::create_directories(path.parent_path());
		std::ofstream(path, std::ios::binary) << text;
	}

	BlockCompression::Image Picture() {
		BlockCompression::Image image;
		image.Width = image.Height = 4;
		image.Format = static_cast<RHI::TextureFormat>(1);
		image.Levels = { { 4, 4, 0, 8 }, { 2, 2, 8, 8 }, { 1, 1, 16, 8 } };
		for (int i = 0; i < 24; i++) image.Data.push_back(static_cast<uint8_t>(i * 7));
		return image;
	}

	struct Made {
		fs::path Root = fs::absolute("packed/made"), Image = Root / "Assets" / "Wall.png", Model = Root / "Assets" / "Wall.fbx";
		fs::path Textures = Root / "Cache" / "Textures", Models = Root / "Cache" / "Models";
		Made() {
			fs::remove_all("packed");
			Put(Image, "an image"); Put(Model, "a model");
			// Written an hour ago: what is extracted now would have another time
			for (const fs::path& file : { Image, Model }) fs::last_write_time(file, fs::last_write_time(file) - std::chrono::hours(1));
			TextureDiskCache::Write(Textures, Image, true, Picture());
			ModelCache::Write(Models, Root, Model, {}, 1, ModelCache::Stamp(Model), ModelData());
		}
	};

	void Entries() {
		Made m;
		Check(!TextureDiskCache::Find(m.Textures, m.Image, true).empty(), "the entry of a texture is found");
		Check(TextureDiskCache::Find(m.Textures, m.Image, false).empty(), "and not the one for data, which was not made");
		const auto models = ModelCache::Current(m.Models, m.Root);
		Check(models.size() == 1 && fs::equivalent(models[0].Source, m.Model), "the entry of a model names its source");
		Put(m.Image, "another image"); Put(m.Model, "another model");
		Check(TextureDiskCache::Find(m.Textures, m.Image, true).empty(), "a changed image has no entry");
		Check(ModelCache::Current(m.Models, m.Root).empty(), "nor a changed model");
	}

	void Extracted() {
		Made m;
		AssetPack::Writer writer;
		const size_t mount = writer.AddMount("Project", m.Root);
		for (const fs::path& file : { m.Image, m.Model, TextureDiskCache::Find(m.Textures, m.Image, true), ModelCache::Current(m.Models, m.Root)[0].File }) writer.AddFile(mount, file);
		std::string error;
		Check(writer.Write("packed/game.lnxpak", 7, error), "the pack is written");
		Check(AssetPack::Extract("packed/game.lnxpak", fs::absolute("packed/player"), error), "and extracted elsewhere");
		const fs::path there = fs::absolute("packed/player/Project");
		Check(fs::last_write_time(there / "Assets/Wall.png") == fs::last_write_time(m.Image), "a file keeps its write time");
		BlockCompression::Image image;
		Check(TextureDiskCache::Read(there / "Cache/Textures", there / "Assets/Wall.png", true, image) && image.Data == Picture().Data, "the game reads the compressed texture");
		ModelData data;
		Check(ModelCache::Read(there / "Cache/Models", there, there / "Assets/Wall.fbx", {}, 1, data), "and the imported model");
	}

	// Entries named after the absolute path (before the exported games took them)
	void OldNames() {
		Made m;
		const fs::path entry = TextureDiskCache::Find(m.Textures, m.Image, true);
		std::string key = m.Image.lexically_normal().generic_string();
		for (char& c : key) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
		key += "|srgb";
		uint64_t hash = 1469598103934665603ull;
		for (unsigned char c : key) { hash ^= c; hash *= 1099511628211ull; }
		char name[32];
		std::snprintf(name, sizeof(name), "%016llx.lxbc", static_cast<unsigned long long>(hash));
		fs::rename(entry, m.Textures / name);
		Check(TextureDiskCache::Find(m.Textures, m.Image, true) == entry, "an entry with the old name is still good");
		Check(fs::exists(entry) && !fs::exists(m.Textures / name), "and takes the new one");
	}

	int RunSuite() {
		g_Pass = g_Fail = 0;
		Entries();
		Extracted();
		OldNames();
		printf("%d passed, %d failed\n", g_Pass, g_Fail);
		return g_Fail;
	}

	static LunexTests::Registrar s_Registrar("PackedCache", RunSuite);
}
