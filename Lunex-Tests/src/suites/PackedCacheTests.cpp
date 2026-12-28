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
#include <string>
#include <thread>
#include <vector>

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

	// The game opened twice at once, over an older build: both find it whole
	void Together() {
		Made m;
		std::string error;
		for (const uint64_t build : { 20, 21 }) {
			AssetPack::Writer writer;
			const size_t mount = writer.AddMount("Project", m.Root);
			for (const fs::path& file : { m.Image, m.Model }) writer.AddFile(mount, file);
			Check(writer.Write("packed/twice.lnxpak", build, error), "a pack to open twice");
			bool ok[4]{};
			std::string errors[4];
			std::vector<std::thread> games;
			for (int i = 0; i < 4; i++) games.emplace_back([&, i] { ok[i] = AssetPack::Extract("packed/twice.lnxpak", fs::absolute("packed/twice"), errors[i], [](float, const std::string&) {}) && fs::exists("packed/twice/Project/Assets/Wall.png") && fs::exists("packed/twice/Project/Assets/Wall.fbx"); });
			for (std::thread& t : games) t.join();
			Check(ok[0] && ok[1] && ok[2] && ok[3], "opened four times at once, all of them find it whole");
		}
	}

	// Another build does not take the files of a game that is running
	void Running() {
		Made m;
		std::string error;
		const auto pack = [&](uint64_t build) {
			AssetPack::Writer writer;
			writer.AddFile(writer.AddMount("Project", m.Root), m.Image);
			return writer.Write("packed/open.lnxpak", build, error);
		};
		const fs::path there = fs::absolute("packed/open");
		std::shared_ptr<void> first, second;
		Check(pack(30) && AssetPack::Extract("packed/open.lnxpak", there, error, {}, &first) && first, "a game runs from its folder");
		Check(AssetPack::Extract("packed/open.lnxpak", there, error, {}, &second) && second, "and the same one again");
		Check(pack(31) && !AssetPack::Extract("packed/open.lnxpak", there, error) && !error.empty() && fs::exists(there / "Project/Assets/Wall.png"), "another build leaves its files alone and says why");
		first.reset();
		second.reset();
		Check(AssetPack::Extract("packed/open.lnxpak", there, error), "and comes in once it is closed");
	}

	// The pixels of a block come back as they went in, up to what the format loses
	void Decoded() {
		const uint32_t w = 10, h = 6;   // (not whole blocks)
		std::vector<uint8_t> opaque, clear, gray;
		for (uint32_t y = 0; y < h; y++)
			for (uint32_t x = 0; x < w; x++) {
				const uint8_t v = static_cast<uint8_t>(x * 20 + y * 4);
				for (uint8_t c : { v, static_cast<uint8_t>(v / 2), static_cast<uint8_t>(40) }) { opaque.push_back(c); clear.push_back(c); }
				opaque.push_back(255); clear.push_back(static_cast<uint8_t>(y * 40)); gray.push_back(v);
			}
		auto apart = [](const std::vector<uint8_t>& a, const std::vector<uint8_t>& b) {
			if (a.size() != b.size()) return 255;
			int most = 0;
			for (size_t i = 0; i < a.size(); i++) most = std::max(most, std::abs(int(a[i]) - int(b[i])));
			return most;
		};
		using namespace BlockCompression;
		Check(apart(Decode(Encode(opaque.data(), w, h, 4)), opaque) <= 12, "an opaque image (BC1)");
		Check(apart(Decode(Encode(clear.data(), w, h, 4, true)), clear) <= 12, "one with transparency (BC3)");
		Check(apart(Decode(Encode(gray.data(), w, h, 1)), gray) <= 6, "one of a channel (BC4)");
		Check(Decode(Image()).empty(), "and nothing of none");
	}

	// The pack without the images whose prepared texture goes
	void StandIns() {
		Made m;
		Put(m.Image, std::string(5000, 'x'));
		TextureDiskCache::Write(m.Textures, m.Image, true, Picture());
		const std::string standIn = TextureDiskCache::StandInFor(m.Image);
		AssetPack::Writer writer;
		const size_t mount = writer.AddMount("Project", m.Root);
		writer.AddFile(mount, m.Image, standIn);
		writer.AddFile(mount, TextureDiskCache::Find(m.Textures, m.Image, true));
		std::string error;
		Check(writer.Write("packed/small.lnxpak", 8, error) && AssetPack::Extract("packed/small.lnxpak", fs::absolute("packed/small"), error), "a pack with a stand-in");
		const fs::path there = fs::absolute("packed/small/Project"), image = there / "Assets/Wall.png";
		Check(fs::file_size(image) < 64 && TextureDiskCache::IsStandIn(image) && !TextureDiskCache::IsStandIn(m.Image), "the image is not in it");
		Check(fs::last_write_time(image) == fs::last_write_time(m.Image), "but its time is");
		BlockCompression::Image read;
		Check(TextureDiskCache::Read(there / "Cache/Textures", image, true, read) && read.Data == Picture().Data, "its texture is read");
		Check(TextureDiskCache::Read(there / "Cache/Textures", image, false, read) && read.Data == Picture().Data, "also asked for as data");
		Check(!TextureDiskCache::Read(m.Textures, m.Image, false, read), "which with the image there is another entry");
		Check(TextureDiskCache::StandInFor(image) == standIn, "a stand-in of a stand-in is the same");
		fs::remove(TextureDiskCache::Find(there / "Cache/Textures", image, true));
		Check(!TextureDiskCache::Read(there / "Cache/Textures", image, true, read), "without the entry there is nothing");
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
		Together();
		Running();
		Decoded();
		StandIns();
		OldNames();
		printf("%d passed, %d failed\n", g_Pass, g_Fail);
		return g_Fail;
	}

	static LunexTests::Registrar s_Registrar("PackedCache", RunSuite);
}
