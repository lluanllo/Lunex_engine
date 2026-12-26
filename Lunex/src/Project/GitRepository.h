#pragma once

/**
 * @file GitRepository.h
 * @brief Version control of a project with real git (git.exe): the repository is a normal one, usable
 *        from any git client.
 *
 * Every commit made here also stores the project cover (.lunex/cover.png, the last capture of the
 * project before the commit), so the history can be shown with pictures.
 *
 * Calls run git and wait for it: use them from a worker thread.
 */

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <string>
#include <vector>

namespace Lunex {

	struct GitResult {
		int Code = -1;
		std::string Out, Error;
		bool Ok() const { return Code == 0; }
		// What to tell the user when it failed
		std::string Message() const { return !Error.empty() ? Error : Out; }
	};

	struct GitCommit {
		std::string Hash;
		std::vector<std::string> Parents;
		std::string Author;
		int64_t Time = 0;
		std::string Subject, Body;
		std::vector<std::string> Branches;       // local branches that point here
		std::vector<std::string> RemoteBranches;
		std::vector<std::string> Tags;
		bool Head = false;
	};

	struct GitFile {
		std::string Path;
		std::string OldPath;     // renames
		char Status = 'M';       // A, M, D, R, ? (untracked), U (conflict)
	};

	struct GitState {
		bool Repository = false;
		std::string Branch;              // empty when detached
		std::string Head;
		std::vector<GitCommit> Commits;  // newest first, every branch
		std::vector<GitFile> Changes;
		std::vector<std::string> Branches;
		std::string Remote;              // url of origin
		int Ahead = 0, Behind = 0;
		bool Merging = false;            // a merge / revert / cherry-pick stopped on conflicts
	};

	// The little that the card of a project shows
	struct GitSummary {
		bool Repository = false;
		std::string Branch;      // empty when detached
		int Changes = 0;         // files
		int Ahead = 0, Behind = 0;
	};

	// How far a command that runs on another thread is, and how to stop it
	class GitProgress {
	public:
		std::atomic<bool> Cancel{ false };

		void Get(std::string& what, float& fraction) const { std::scoped_lock lock(m_Mutex); what = m_What; fraction = m_Fraction; }
		// A line of git --progress: "Receiving objects:  45% (450/1000), 1.20 MiB | 1.10 MiB/s"
		void Read(const std::string& line);

	private:
		mutable std::mutex m_Mutex;
		std::string m_What;
		float m_Fraction = -1.0f;
	};

	class GitRepository {
	public:
		explicit GitRepository(std::filesystem::path projectDirectory) : m_Dir(std::move(projectDirectory)) {}

		static bool IsAvailable(std::string* version = nullptr);
		static bool HasLFS();
		// Into a folder that does not exist or is empty. What it left is deleted when it is canceled or fails
		static GitResult Clone(const std::string& url, const std::filesystem::path& folder, GitProgress* progress = nullptr);
		// The name git gives to the folder of an address: "https://github.com/me/game.git" -> "game"
		static std::string FolderOf(const std::string& url);

		const std::filesystem::path& GetDirectory() const { return m_Dir; }
		bool Exists() const;                       // the project folder is itself a repository
		GitResult Init(bool lfs);
		GitState Read(int maxCommits = 2000) const;
		GitSummary ReadSummary() const;            // one git call

		GitResult Commit(const std::string& message, const std::vector<std::string>& exclude = {});
		GitResult CreateBranch(const std::string& name, const std::string& from, bool checkout);
		GitResult DeleteBranch(const std::string& name);
		GitResult RenameBranch(const std::string& from, const std::string& to);
		// Changes that are not committed are committed first ("Work in progress"), never lost
		GitResult Checkout(const std::string& branch);
		GitResult Merge(const std::string& branch);
		GitResult Revert(const std::string& hash);
		GitResult CherryPick(const std::string& hash);
		GitResult AbortMerge();
		GitResult Resolve(const std::string& path, bool mine);   // a file in conflict
		GitResult FinishMerge();
		// The whole project as it was in a commit: files are put back and committed on top, so the
		// history keeps everything
		GitResult RestoreProject(const std::string& hash, const std::string& subject);
		GitResult RestoreFile(const std::string& hash, const std::string& path);
		GitResult Discard(const std::vector<std::string>& paths);
		GitResult Tag(const std::string& name, const std::string& hash);
		GitResult DeleteTag(const std::string& name);

		GitResult SetRemote(const std::string& url);
		GitResult Fetch();
		GitResult Pull();
		GitResult Push();

		std::vector<GitFile> FilesOf(const std::string& hash) const;
		// Cover stored in a commit, extracted to a cache. Empty path = the commit has none
		std::filesystem::path Cover(const std::string& hash) const;

		GitResult Run(const std::vector<std::string>& args, const std::string& input = {}) const;

	private:
		GitResult SaveWork(const char* why);
		void StoreCover() const;
		std::filesystem::path m_Dir;
	};

}
