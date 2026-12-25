// What the launcher reads of git: how far a clone is, the folder of an address, a clone that is
// canceled or fails, and the little a project card shows. With the git of the system
#include "../Suite.h"
#include "stpch.h"
#include "Project/GitRepository.h"

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>

// The real one reads the picture back from the GPU: here a project has no cover
namespace Lunex::ProjectThumbnail {
	std::filesystem::path GetPath(const std::filesystem::path& projectDir) { return projectDir / ".lunex" / "thumbnail.png"; }
}

namespace Suite_Git {

	namespace fs = std::filesystem;
	int g_Pass = 0, g_Fail = 0;

	void Check(bool ok, const char* what) {
		if (ok) { g_Pass++; return; }
		g_Fail++;
		printf("FAIL %s\n", what);
	}

	void Progress() {
		Lunex::GitProgress progress;
		std::string what;
		float fraction = 0.0f;
		progress.Read("Cloning into 'game'...");
		progress.Get(what, fraction);
		Check(what.empty() && fraction < 0.0f, "a line without a percentage says nothing");
		progress.Read("remote: Counting objects:  50% (5/10)");
		progress.Get(what, fraction);
		Check(what.empty(), "the counting of the server is not the progress");
		progress.Read("Receiving objects:  50% (500/1000), 1.20 MiB | 1.10 MiB/s");
		progress.Get(what, fraction);
		Check(what == "Receiving objects, 1.20 MiB | 1.10 MiB/s" && std::abs(fraction - 0.4f) < 1e-4f, "receiving is most of the bar");
		progress.Read("Resolving deltas: 100% (20/20), done.");
		progress.Get(what, fraction);
		Check(std::abs(fraction - 0.9f) < 1e-4f, "then the deltas");
		progress.Read("Updating files: 100% (9/9), done.");
		progress.Get(what, fraction);
		Check(std::abs(fraction - 1.0f) < 1e-4f, "then the files");
	}

	void Folders() {
		using Lunex::GitRepository;
		Check(GitRepository::FolderOf("https://github.com/me/game.git") == "game", "folder of an https address");
		Check(GitRepository::FolderOf("git@github.com:game.git\n") == "game", "folder of an ssh address");
		Check(GitRepository::FolderOf("C:\\work\\game\\") == "game", "folder of a local one");
		Check(GitRepository::FolderOf("").empty(), "folder of nothing");
	}

	void Clone() {
		using namespace Lunex;
		if (!GitRepository::IsAvailable()) { printf("(no git: clone not tested)\n"); return; }
		const fs::path root = fs::absolute("git");
		std::error_code ec;
		fs::remove_all(root, ec);
		fs::create_directories(root / "origin");
		std::ofstream(root / "origin" / "project.lunex") << "Project:\n";
		GitRepository origin(root / "origin");
		Check(origin.Init(false).Ok(), "repository made");

		GitProgress progress;
		const GitResult r = GitRepository::Clone((root / "origin").generic_string(), root / "with space" / "copy", &progress);
		Check(r.Ok() && fs::exists(root / "with space" / "copy" / "project.lunex"), "cloned to a path with spaces");
		GitRepository copy(root / "with space" / "copy");
		GitSummary s = copy.ReadSummary();
		Check(s.Repository && s.Branch == "main" && s.Changes == 0 && s.Ahead == 0, "a clean copy");
		std::ofstream(root / "with space" / "copy" / "new.txt") << "x";
		s = copy.ReadSummary();
		Check(s.Changes == 1, "a new file is a change");
		copy.Run({ "config", "user.name", "Lunex" });
		copy.Run({ "config", "user.email", "lunex@localhost" });
		copy.Commit("One more");
		s = copy.ReadSummary();
		Check(s.Changes == 0 && s.Ahead == 1 && s.Behind == 0, "a commit to push");

		Check(!GitRepository::Clone((root / "origin").generic_string(), root / "with space" / "copy").Ok()
			&& fs::exists(root / "with space" / "copy" / "new.txt"), "never over something that is there");
		const GitResult missing = GitRepository::Clone((root / "nothing").generic_string(), root / "failed");
		Check(!missing.Ok() && missing.Error.rfind("fatal:", 0) == 0 && !fs::exists(root / "failed"), "one that fails says why and leaves nothing");
		GitProgress canceled;
		canceled.Cancel = true;
		Check(!GitRepository::Clone((root / "origin").generic_string(), root / "canceled", &canceled).Ok() && !fs::exists(root / "canceled"), "a canceled one leaves nothing");
		Check(!GitRepository(root / "origin" / "none").ReadSummary().Repository, "a folder without repository");
	}

	int RunSuite() {
		g_Pass = g_Fail = 0;
		Progress();
		Folders();
		Clone();
		printf("%d passed, %d failed\n", g_Pass, g_Fail);
		return g_Fail;
	}

	static LunexTests::Registrar s_Registrar("Git", RunSuite);
}
