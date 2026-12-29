// Copies of unsaved documents and what is recovered from them (Lunex-Editor, Editor/Scene/DocumentRecovery)

#include "../Suite.h"
#include "../../../Lunex-Editor/src/Editor/Scene/DocumentRecovery.h"

#include <chrono>
#include <cstdio>
#include <fstream>
#include <sstream>

using namespace Lunex;
namespace fs = std::filesystem;

namespace Suite_DocumentRecovery {

	static int g_Pass = 0, g_Fail = 0;
	static void Check(bool ok, const char* what) { if (ok) g_Pass++; else { g_Fail++; printf("FAIL %s\n", what); } }

	static void Write(const fs::path& file, const std::string& text) {
		fs::create_directories(file.parent_path());
		std::ofstream(file, std::ios::binary) << text;
	}
	static std::string Read(const fs::path& file) {
		std::ifstream in(file, std::ios::binary);
		std::stringstream text;
		text << in.rdbuf();
		return text.str();
	}
	static void Age(const fs::path& file, int seconds) { fs::last_write_time(file, fs::file_time_type::clock::now() - std::chrono::seconds(seconds)); }

	static int Run() {
		g_Pass = g_Fail = 0;
		const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
		const fs::path project = fs::temp_directory_path() / ("LunexDocumentRecovery" + std::to_string(stamp));
		const fs::path assets = project / "Assets";
		const DocumentRecovery copies(project, assets);

		const fs::path door = assets / "Blueprints/Door one.lublueprint", rock = assets / "Rock.lumat", tree = assets / "AI/Guard.lubehavior";
		Write(door, "door 1");
		Write(rock, "rock 1");
		Write(tree, "tree 1");
		Age(door, 60); Age(rock, 60); Age(tree, 60);
		Check(copies.Find().empty(), "nothing was kept: nothing is lost");

		Check(copies.Keep(door, "door 2") && copies.Keep(rock, "rock 2") && copies.Keep(tree, "tree 2"), "three copies");
		Check(Read(door) == "door 1", "a copy does not touch its document");
		Check(copies.Find().size() == 3, "three to recover");
		Check(copies.Keep(door, "door 3") && Read(copies.CopyOf(door)) == "door 3", "a newer copy takes the place of the older one");

		// Saved after its copy
		Write(tree, "tree saved");
		Age(copies.CopyOf(tree), 30);
		const auto lost = copies.Find();
		Check(lost.size() == 2 && !fs::exists(copies.CopyOf(tree)), "a document saved later is not lost, and its copy goes");

		// Half a copy: the program ended while it was written
		fs::path half = copies.CopyOf(rock);
		half += ".writing";
		Write(half, "ro");
		Check(copies.Find().size() == 2 && !fs::exists(half), "half a copy is never offered");

		for (const auto& l : lost) if (l.File.filename() == door.filename()) Check(copies.Restore(l), "restored");
		Check(Read(door) == "door 3" && Read(copies.ReplacedOf(door)) == "door 1", "what it had stays aside");
		Check(!fs::exists(copies.CopyOf(door)) && copies.Find().size() == 1, "once recovered it is not offered again");
		Check(fs::file_time_type::clock::now() - fs::last_write_time(door) < std::chrono::seconds(20), "its time is of now: who read it reads it again");

		copies.Drop(rock);
		Check(copies.Find().empty() && Read(rock) == "rock 1", "thrown away: the document stays as it was");

		// Its document was deleted
		copies.Keep(rock, "rock 3");
		fs::remove(rock);
		const auto gone = copies.Find();
		Check(gone.size() == 1 && copies.Restore(gone[0]) && Read(rock) == "rock 3", "a document that is not there comes back");

		Check(copies.CopyOf(project / "Other/a.lumat").empty() && !copies.Keep(project / "Other/a.lumat", "x"), "outside the assets: nothing is kept");
		Check(!DocumentRecovery({}, {}).Keep(rock, "x") && DocumentRecovery({}, {}).Find().empty(), "without a project nothing is done");
		Check(!copies.Keep(rock, ""), "an empty text is not a copy");

		std::error_code error;
		fs::remove_all(project, error);
		printf("%d passed, %d failed\n", g_Pass, g_Fail);
		return g_Fail;
	}

	static LunexTests::Registrar s_Registrar("DocumentRecovery", Run);
}
