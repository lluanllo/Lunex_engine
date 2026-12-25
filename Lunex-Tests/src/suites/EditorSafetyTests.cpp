// What the editor relies on to not lose or break work: the headers a script is rebuilt for, copied
// entities (new IDs, references among them, hierarchy, world transform) and copied asset files
#include "../Suite.h"
#include "stpch.h"
#include "Assets/Core/AssetIdentity.h"
#include "Scene/EntityClipboardData.h"
#include "Scripting/ScriptDependencies.h"

#include <glm/gtc/matrix_transform.hpp>

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace Suite_EditorSafety {

	namespace fs = std::filesystem;
	int g_Pass = 0, g_Fail = 0;

	void Check(bool ok, const char* what) {
		if (ok) { g_Pass++; return; }
		g_Fail++;
		printf("FAIL %s\n", what);
	}

	void Write(const fs::path& path, const std::string& text) {
		fs::create_directories(path.parent_path());
		std::ofstream(path) << text;
	}

	std::string Read(const fs::path& path) {
		std::ostringstream all;
		all << std::ifstream(path).rdbuf();
		return all.str();
	}

	void ScriptHeaders() {
		const fs::path root = fs::absolute("deps") / "Scripts";
		const fs::path script = root / "Enemy" / "Enemy.cpp";
		Write(script, "#include \"Enemy.h\"\n  #  include \"Shared/Weapon.h\"\n#include \"LunexScriptingAPI.h\"\n#include <vector>\n");
		Write(root / "Enemy" / "Enemy.h", "#include \"Stats.h\"\n");
		Write(root / "Enemy" / "Stats.h", "#include \"Enemy.h\"\n");   // a cycle
		Write(root / "Shared" / "Weapon.h", "int damage;\n");           // from the Scripts folder
		Write(root / "Enemy" / "Unused.h", "int unused;\n");

		const auto base = fs::file_time_type::clock::now();
		const auto at = [&](const fs::path& file, int seconds) { fs::last_write_time(file, base + std::chrono::seconds(seconds)); };
		for (const auto& entry : fs::recursive_directory_iterator(root))
			if (entry.is_regular_file()) at(entry.path(), 0);
		const auto newest = [&] { return Lunex::ScriptBuild::NewestSourceTime(script); };
		const auto unchanged = newest();

		at(root / "Enemy" / "Unused.h", 100);
		Check(newest() == unchanged, "a header nothing includes does not count");
		at(root / "Enemy" / "Stats.h", 200);
		Check(newest() > unchanged, "a header included by a header counts");
		const auto stats = newest();
		at(root / "Shared" / "Weapon.h", 300);
		Check(newest() > stats, "a header found from the Scripts folder counts");

		// A file that changed is read again
		Write(root / "Enemy" / "Enemy.h", "#include \"Unused.h\"\n");
		at(root / "Enemy" / "Enemy.h", 50);
		at(root / "Shared" / "Weapon.h", 0);
		at(root / "Enemy" / "Unused.h", 400);
		Check(newest() == fs::last_write_time(root / "Enemy" / "Unused.h"), "new includes of a changed header are followed");
	}

	void EntityCopy() {
		using Lunex::ClipboardEntity;
		const uint64_t root = 11111111111111111ull, child = 22222222222222222ull, outside = 33333333333333333ull;
		ClipboardEntity a, b;
		a.ID = root;
		a.OriginalParent = outside;
		a.World = glm::translate(glm::mat4(1.0f), glm::vec3(4, 5, 6));
		a.Name = "Turret";
		a.Text = "Entity: " + std::to_string(root) + "\nRelationshipComponent: {ParentID: " + std::to_string(outside) +
			", ChildrenIDs: [" + std::to_string(child) + "]}\n";
		b.ID = child;
		b.Parent = 0;
		b.Name = "Barrel";
		b.Text = "Entity: " + std::to_string(child) + "\nScriptComponent: {Target: " + std::to_string(root) + ", Self: " +
			std::to_string(child) + ", Other: " + std::to_string(outside) + ", Longer: 9" + std::to_string(root) + "}\n";

		uint64_t next = 44444444444444444ull;
		const auto copies = Lunex::WithNewIDs({ a, b }, [&] { return next++; });
		const uint64_t newRoot = 44444444444444444ull, newChild = 44444444444444445ull;
		Check(copies.size() == 2 && copies[0].ID == newRoot && copies[1].ID == newChild, "new IDs, same order");
		Check(copies[1].Parent == 0 && copies[0].OriginalParent == outside, "hierarchy kept");
		Check(copies[0].World == a.World && copies[0].Name == "Turret", "world transform and name kept");
		Check(copies[0].Text.find("Entity: " + std::to_string(newRoot)) == 0, "own ID in the text");
		Check(copies[0].Text.find("[" + std::to_string(newChild) + "]") != std::string::npos, "the child list follows");
		Check(copies[1].Text.find("Target: " + std::to_string(newRoot) + ",") != std::string::npos, "a reference to a copied entity follows");
		Check(copies[1].Text.find("Self: " + std::to_string(newChild) + ",") != std::string::npos, "a reference to itself follows");
		Check(copies[1].Text.find("Other: " + std::to_string(outside)) != std::string::npos, "a reference outside the copy stays");
		Check(copies[1].Text.find("Longer: 9" + std::to_string(root)) != std::string::npos, "a longer number is not an ID");

		// Small IDs (hand written scenes): the own line changes, other numbers stay
		const std::string small = Lunex::RemapEntityIDs("Entity: 7\nSpeed: 7\n", 7, { { 7, newRoot } });
		Check(small == "Entity: " + std::to_string(newRoot) + "\nSpeed: 7\n", "a small ID replaces only the entity's line");
	}

	void AssetCopies() {
		const fs::path folder = "assets_copy";
		const std::string material = "Material:\n  ID: 1234567890123\n  Name: Steel\nProperties:\n  ID: 1234567890123\n";
		Write(folder / "Steel.lumat", material);
		Write(folder / "nested" / "Crate.luprefab", "Prefab:\n  Name: Crate\n  UUID: 99999999999999\nEntities: []\n");
		Write(folder / "notes.txt", "ID: 1\n");

		Check(Lunex::GiveNewAssetIDs(folder) == 2, "the assets of a copied folder get new IDs");
		const std::string copy = Read(folder / "Steel.lumat");
		Check(copy.find("Material:\n  ID: 1234567890123\n") == std::string::npos, "the material has another ID");
		Check(copy.find("Properties:\n  ID: 1234567890123\n") != std::string::npos && copy.find("Name: Steel") != std::string::npos,
			"the rest of the file stays");
		Check(Read(folder / "nested" / "Crate.luprefab").find("99999999999999") == std::string::npos, "the prefab has another ID");
		Check(Read(folder / "notes.txt") == "ID: 1\n", "other files are not touched");
	}

	int RunSuite() {
		ScriptHeaders();
		EntityCopy();
		AssetCopies();
		printf("%d passed, %d failed\n", g_Pass, g_Fail);
		return g_Fail;
	}

	const LunexTests::Registrar g_Registrar("EditorSafety", RunSuite);

}
