// PluginPackage: what is exported is what is installed, compiled output stays out, a new plugin
// arrives disabled, a replaced one keeps Enabled, and a damaged or malicious package changes nothing
#include "../Suite.h"
#include "stpch.h"
#include "Plugins/PluginDescriptor.h"
#include "Plugins/PluginPackage.h"
#include "Project/Export/AssetPack.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>

namespace Suite_PluginPackage {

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

	std::string Get(const fs::path& path) {
		std::ifstream file(path, std::ios::binary);
		return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
	}

	std::string Descriptor(const std::string& version, bool enabled, const std::string& name = "Hello") {
		return "Plugin:\n  Name: " + name + "\n  Version: " + version + "\n  Author: Someone\n  Enabled: " + (enabled ? "true" : "false") + "\n";
	}

	bool EnabledIn(const fs::path& descriptor) {
		Plugins::PluginInfo info;
		std::string error;
		Check(Plugins::ParseDescriptor(Get(descriptor), descriptor, info, error), "installed descriptor reads");
		return info.Enabled;
	}

	// Every file under a folder with its contents, to see that nothing changed
	std::map<std::string, std::string> Snapshot(const fs::path& folder) {
		std::map<std::string, std::string> files;
		if (fs::exists(folder))
			for (const auto& e : fs::recursive_directory_iterator(folder))
				files[e.path().lexically_relative(folder).generic_string()] = e.is_regular_file() ? Get(e.path()) : "";
		return files;
	}

	fs::path MakePlugin(const fs::path& root, const std::string& version) {
		const fs::path folder = root / "Hello";
		Put(folder / "Hello.luplugin", Descriptor(version, true));
		Put(folder / "Hello.cpp", "// " + std::string(500, 'x') + " " + version);
		Put(folder / "data" / "table.txt", "path: " + folder.generic_string() + "/data/x.png");
		return folder;
	}

	void RoundTrip() {
		const fs::path source = fs::absolute("pp_source");
		const fs::path folder = MakePlugin(source, "1.0");
		for (const char* left : { "bin/Release/Hello.dll", "bin-int/x.txt", "stray.DLL", "stray.pdb", "stray.obj", "stray.lib", "stray.exp",
			"notes.tmp", "Hello.cpp~", ".git/config", ".hidden", "old.lxplugin" })
			Put(folder / left, "no");

		const fs::path package = fs::absolute("pp_hello.lxplugin");
		std::string error;
		Check(Plugins::ExportPackage(folder, package, error), "export");

		Plugins::PackageInfo info;
		Check(Plugins::ReadPackage(package, info, error), "read");
		Check(info.Name == "Hello" && info.Version == "1.0" && info.Author == "Someone" && info.Folder == "Hello" && info.HasCode && !info.EditorOnly, "info");
		Check(info.Files.size() == 3, "compiled, temporary and hidden files left out");
		uint64_t total = 0;
		for (const auto& f : info.Files) total += f.Size;
		Check(total == info.TotalSize && total > 500, "sizes");

		const fs::path assets = fs::absolute("pp_project/Assets");
		Check(Plugins::InstallPackage(package, assets, false, error), "install");
		const fs::path installed = assets / "Plugins" / "Hello";
		Check(Get(installed / "Hello.cpp") == Get(folder / "Hello.cpp"), "same source");
		Check(Get(installed / "data" / "table.txt") == "path: " + installed.generic_string() + "/data/x.png", "paths follow the plugin");
		Check(!EnabledIn(installed / "Hello.luplugin"), "a new plugin is disabled");
		Check(Snapshot(assets / "Plugins").size() == 5, "nothing else written");

		// Enabled by the user, then replaced
		std::string text = Get(installed / "Hello.luplugin");
		Check(Plugins::SetDescriptorEnabled(text, true), "enable");
		Put(installed / "Hello.luplugin", text);
		Put(installed / "mine.txt", "of the old version");
		MakePlugin(source, "2.0");
		const fs::path next = fs::absolute("pp_hello2.lxplugin");
		Check(Plugins::ExportPackage(folder, next, error), "export again");

		const auto before = Snapshot(assets);
		Check(!Plugins::InstallPackage(next, assets, false, error), "existing plugin needs replace");
		Check(error.find("1.0") != std::string::npos, "the error says the installed version");
		Check(Snapshot(assets) == before, "a refused install changes nothing");

		Check(Plugins::InstallPackage(next, assets, true, error), "replace");
		Check(Get(installed / "Hello.cpp") == Get(folder / "Hello.cpp"), "new source");
		Check(!fs::exists(installed / "mine.txt"), "the old folder is gone");
		Check(EnabledIn(installed / "Hello.luplugin"), "replace keeps Enabled");
		Check(Snapshot(assets / "Plugins").size() == 5, "no folders left aside");

		// The same name in another folder
		const fs::path other = fs::absolute("pp_other/Assets");
		Put(other / "Plugins" / "Else" / "Else.luplugin", Descriptor("1.0", false));
		Check(!Plugins::InstallPackage(package, other, false, error), "a name already taken is refused");
	}

	void Damage() {
		const fs::path folder = MakePlugin(fs::absolute("pp_damage"), "1.0");
		const fs::path package = fs::absolute("pp_damage.lxplugin");
		std::string error;
		Check(Plugins::ExportPackage(folder, package, error), "export");
		const std::string good = Get(package);
		const fs::path assets = fs::absolute("pp_damage_project/Assets");
		const fs::path bad = fs::absolute("pp_bad.lxplugin");
		for (const size_t size : { size_t(0), size_t(5), size_t(30), good.size() / 2, good.size() - 3 }) {
			Put(bad, good.substr(0, size));
			Plugins::PackageInfo info;
			Check(!Plugins::ReadPackage(bad, info, error) && !Plugins::InstallPackage(bad, assets, false, error), "a cut package is refused");
		}
		Put(bad, "not a package at all, only some text in a file");
		Check(!Plugins::InstallPackage(bad, assets, false, error), "another file is refused");
		Check(!fs::exists(assets / "Plugins"), "nothing written");
		Check(!Plugins::ExportPackage(folder / "nothing", bad, error), "no folder, no export");
		fs::remove(folder / "Hello.luplugin");
		Put(bad, "before");
		Check(!Plugins::ExportPackage(folder, bad, error) && Get(bad) == "before", "a failed export keeps the old file");
	}

	// A package written by hand: the paths as given
	bool Refused(const std::vector<std::pair<std::string, std::string>>& files, const std::string& mount = "Evil", int mounts = 1) {
		AssetPack::Writer writer;
		for (int i = 0; i < mounts; ++i) writer.AddMount(mount, fs::absolute("pp_nowhere"));
		for (const auto& [path, text] : files) writer.AddText(path, text);
		const fs::path package = fs::absolute("pp_evil.lxplugin");
		const fs::path assets = fs::absolute("pp_evil_project/Assets");
		std::string error;
		if (!writer.Write(package, 0, error)) return false;
		Plugins::PackageInfo info;
		return !Plugins::ReadPackage(package, info, error) && !Plugins::InstallPackage(package, assets, true, error) && !fs::exists(assets);
	}

	void Malicious() {
		const std::pair<std::string, std::string> ok{ "Evil/Evil.luplugin", Descriptor("1.0", true, "Evil") };
		Check(!Refused({ ok }), "a good hand written package installs");
		fs::remove_all("pp_evil_project");

		for (const char* path : { "Evil/../out.txt", "Evil/..\\out.txt", "Evil\\x.txt", "/Evil/x.txt", "C:/x.txt", "Evil/C:/x.txt", "Evil/C:x.txt",
			"Other/x.txt", "x.txt", "Evil/", "Evil//x.txt", "Evil/./x.txt", "Evil/CON", "Evil/nul.txt", "Evil/com1.cpp", "Evil/a./x.txt",
			"Evil/x.txt ", "Evil/a*b.txt", "Evil/x.txt:stream", "Evil/.git/config", "Evil/x.dll", "Evil/x.EXE", "Evil/bin/x.txt", "Evil/evil.LUPLUGIN" })
			Check(Refused({ ok, { path, "x" } }), path);
		Check(Refused({ ok, { "Evil/A.txt", "1" }, { "Evil/a.txt", "2" } }), "the same file twice");
		Check(Refused({ { "Evil/x.cpp", "x" } }), "no descriptor");
		Check(Refused({ ok, { "Evil/Two.luplugin", ok.second } }), "two descriptors");
		Check(Refused({ { "Evil/sub/Evil.luplugin", ok.second } }), "descriptor below the top");
		Check(Refused({ { "Evil/Evil.luplugin", "not: a plugin" } }), "not a descriptor");
		for (const char* module : { "../x.cpp", "C:/x.cpp", "/x.cpp" })
			Check(Refused({ { "Evil/Evil.luplugin", ok.second + "  Module: " + module + "\n" } }), module);
		for (const char* mount : { "..", ".", "", "a/b", "C:", "CON", "a." })
			Check(Refused({ { std::string(mount) + "/x.luplugin", ok.second } }, mount), "folder name");
		Check(Refused({ ok }, "Evil", 2), "two mounts");
	}

	int RunSuite() {
		g_Pass = g_Fail = 0;
		RoundTrip();
		Damage();
		Malicious();
		printf("%d passed, %d failed\n", g_Pass, g_Fail);
		return g_Fail;
	}

	static LunexTests::Registrar s_Registrar("PluginPackage", RunSuite);
}
