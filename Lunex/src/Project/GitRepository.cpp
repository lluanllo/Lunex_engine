#include "stpch.h"
#include "GitRepository.h"
#include "ProjectThumbnail.h"

#include "Log/Log.h"
#include "Core/Platform.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#endif

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <thread>

namespace Lunex {

	// ============================================================================
	// PROCESS
	// ============================================================================

	namespace {
		const char* kCover = ".lunex/cover.png";

		std::vector<std::string> Split(const std::string& text, char by) {
			std::vector<std::string> out;
			size_t at = 0;
			while (at <= text.size()) {
				const size_t next = text.find(by, at);
				if (next == std::string::npos) { out.push_back(text.substr(at)); break; }
				out.push_back(text.substr(at, next - at));
				at = next + 1;
			}
			return out;
		}

		std::string Trim(std::string s) {
			while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ')) s.pop_back();
			size_t a = 0;
			while (a < s.size() && (s[a] == '\n' || s[a] == '\r' || s[a] == ' ')) a++;
			return s.substr(a);
		}

#ifdef _WIN32
		std::wstring Wide(const std::string& s) {
			if (s.empty()) return {};
			const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
			std::wstring w(static_cast<size_t>(n), L'\0');
			MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), w.data(), n);
			return w;
		}

		// Quoting rules of CommandLineToArgvW
		std::wstring Quote(const std::wstring& a) {
			if (!a.empty() && a.find_first_of(L" \t\n\v\"") == std::wstring::npos) return a;
			std::wstring out = L"\"";
			size_t slashes = 0;
			for (wchar_t c : a) {
				if (c == L'\\') { slashes++; continue; }
				out.append(c == L'"' ? slashes * 2 + 1 : slashes, L'\\');
				slashes = 0;
				out += c;
			}
			out.append(slashes * 2, L'\\');
			return out + L"\"";
		}

		GitResult Execute(std::wstring command, const std::string& input, GitProgress* progress) {
			GitResult result;
			SECURITY_ATTRIBUTES sa{ sizeof(sa), nullptr, TRUE };
			HANDLE outR = nullptr, outW = nullptr, errR = nullptr, errW = nullptr, inR = nullptr, inW = nullptr;
			if (!CreatePipe(&outR, &outW, &sa, 1 << 16) || !CreatePipe(&errR, &errW, &sa, 1 << 16) || !CreatePipe(&inR, &inW, &sa, 1 << 16)) {
				for (HANDLE h : { outR, outW, errR, errW, inR, inW }) if (h) CloseHandle(h);
				result.Error = "no pipes";
				return result;
			}
			SetHandleInformation(outR, HANDLE_FLAG_INHERIT, 0);
			SetHandleInformation(errR, HANDLE_FLAG_INHERIT, 0);
			SetHandleInformation(inW, HANDLE_FLAG_INHERIT, 0);

			STARTUPINFOEXW si{};
			si.StartupInfo.cb = sizeof(si);
			si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
			si.StartupInfo.hStdOutput = outW;
			si.StartupInfo.hStdError = errW;
			si.StartupInfo.hStdInput = inR;
			// Only these handles are inherited: several git processes run at once, and one that kept the
			// pipe of another open would leave it waiting forever
			SIZE_T size = 0;
			InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
			std::vector<uint8_t> list(size);
			si.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(list.data());
			HANDLE inherit[3] = { inR, outW, errW };
			InitializeProcThreadAttributeList(si.lpAttributeList, 1, 0, &size);
			UpdateProcThreadAttribute(si.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherit, sizeof(inherit), nullptr, nullptr);

			PROCESS_INFORMATION pi{};
			const BOOL ok = CreateProcessW(nullptr, command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT | (progress ? CREATE_SUSPENDED : 0), nullptr, nullptr, &si.StartupInfo, &pi);
			DeleteProcThreadAttributeList(si.lpAttributeList);
			CloseHandle(outW); CloseHandle(errW); CloseHandle(inR);
			if (!ok) {
				CloseHandle(outR); CloseHandle(errR); CloseHandle(inW);
				result.Error = "git is not installed";
				return result;
			}
			// One that can be canceled runs in a job: git starts other processes, and all of them stop
			HANDLE job = nullptr;
			std::atomic<bool> finished{ false };
			std::thread watcher;
			if (progress) {
				job = CreateJobObjectW(nullptr, nullptr);
				if (job) AssignProcessToJobObject(job, pi.hProcess);
				ResumeThread(pi.hThread);
				watcher = std::thread([&] {
					while (!finished) {
						if (progress->Cancel) { if (job) TerminateJobObject(job, 1); else TerminateProcess(pi.hProcess, 1); return; }
						std::this_thread::sleep_for(std::chrono::milliseconds(50));
					}
				});
			}
			auto read = [](HANDLE h, std::string& into, GitProgress* progress) {
				char buffer[16384];
				DWORD n = 0;
				size_t line = 0;   // where the one that is being written begins
				while (ReadFile(h, buffer, sizeof(buffer), &n, nullptr) && n > 0) {
					into.append(buffer, n);
					if (!progress) continue;
					for (size_t end = into.find_first_of("\r\n", line); end != std::string::npos; end = into.find_first_of("\r\n", line)) {
						if (end > line) progress->Read(into.substr(line, end - line));
						line = end + 1;
					}
				}
			};
			std::thread errors([&] { read(errR, result.Error, progress); });
			std::thread writer([&] {
				DWORD n = 0;
				size_t at = 0;
				while (at < input.size() && WriteFile(inW, input.data() + at, static_cast<DWORD>(std::min<size_t>(input.size() - at, 1 << 16)), &n, nullptr)) at += n;
				CloseHandle(inW);
			});
			read(outR, result.Out, nullptr);
			errors.join();
			writer.join();
			WaitForSingleObject(pi.hProcess, INFINITE);
			finished = true;
			if (watcher.joinable()) watcher.join();
			if (job) CloseHandle(job);
			DWORD code = 1;
			GetExitCodeProcess(pi.hProcess, &code);
			CloseHandle(pi.hProcess);
			CloseHandle(pi.hThread);
			CloseHandle(outR);
			CloseHandle(errR);
			result.Code = static_cast<int>(code);
			result.Error = Trim(result.Error);
			return result;
		}
#else
		GitResult Execute(const std::wstring&, const std::string&, GitProgress*) { GitResult r; r.Error = "not supported on this system"; return r; }
		std::wstring Wide(const std::string& s) { return std::wstring(s.begin(), s.end()); }
		std::wstring Quote(const std::wstring& a) { return a; }
#endif

		GitResult RunGit(const std::filesystem::path& dir, const std::vector<std::string>& args, const std::string& input, GitProgress* progress = nullptr) {
			std::wstring command = L"git";
			if (!dir.empty()) command += L" -C " + Quote(dir.wstring());
			// Paths as they are, no pager, no editor, no prompts on a terminal that nobody sees
			command += L" -c core.quotepath=false -c core.pager=cat -c core.editor=true -c core.longpaths=true -c advice.detachedHead=false -c color.ui=false";
			for (const std::string& a : args) command += L" " + Quote(Wide(a));
			return Execute(std::move(command), input, progress);
		}
	}

	GitResult GitRepository::Run(const std::vector<std::string>& args, const std::string& input) const {
		// Without its own repository git would work on the one of a folder above
		if (!Exists() && (args.empty() || args[0] != "init")) { GitResult r; r.Error = "this project has no repository"; return r; }
		return RunGit(m_Dir, args, input);
	}

	bool GitRepository::IsAvailable(std::string* version) {
		static const GitResult r = RunGit({}, { "--version" }, {});
		if (version) *version = Trim(r.Out);
		return r.Ok();
	}

	bool GitRepository::HasLFS() {
		static const bool has = RunGit({}, { "lfs", "version" }, {}).Ok();
		return has;
	}

	// ============================================================================
	// CLONE
	// ============================================================================

	void GitProgress::Read(const std::string& line) {
		const size_t colon = line.find(':'), percent = line.find('%');
		if (colon == std::string::npos || percent == std::string::npos || percent < colon) return;
		std::string name = line.substr(0, colon);
		if (name.rfind("remote", 0) == 0) return;   // the server's own counting, before anything comes
		const float part = static_cast<float>(std::atof(line.c_str() + colon + 1)) / 100.0f;
		// What takes the time is receiving; the others are the ends of the bar
		const float from = name == "Receiving objects" ? 0.0f : name == "Resolving deltas" ? 0.8f : 0.9f;
		const float to = name == "Receiving objects" ? 0.8f : name == "Resolving deltas" ? 0.9f : 1.0f;
		const size_t size = line.find("), ");
		if (size != std::string::npos) name += ", " + line.substr(size + 3);
		std::scoped_lock lock(m_Mutex);
		m_What = Trim(name);
		m_Fraction = from + (to - from) * std::clamp(part, 0.0f, 1.0f);
	}

	std::string GitRepository::FolderOf(const std::string& url) {
		std::string name = Trim(url);
		while (!name.empty() && (name.back() == '/' || name.back() == '\\')) name.pop_back();
		if (name.size() > 4 && name.compare(name.size() - 4, 4, ".git") == 0) name.resize(name.size() - 4);
		const size_t cut = name.find_last_of("/\\:");
		return cut == std::string::npos ? name : name.substr(cut + 1);
	}

	GitResult GitRepository::Clone(const std::string& url, const std::filesystem::path& folder, GitProgress* progress) {
		GitResult r;
		std::error_code ec;
		const bool existed = std::filesystem::exists(folder, ec);
		if (existed && !std::filesystem::is_empty(folder, ec)) { r.Error = "There is already something in " + folder.string(); return r; }
		std::filesystem::create_directories(folder.parent_path(), ec);
		const std::u8string target = folder.generic_u8string();
		r = RunGit({}, { "clone", "--progress", "--config", "core.autocrlf=false", "--", url, std::string(target.begin(), target.end()) }, {}, progress);
		const bool canceled = progress && progress->Cancel;
		if (r.Ok() && !canceled) return r;

		// Only what this clone made: the folder was not there, or was empty
		std::filesystem::remove_all(folder, ec);
		if (existed) std::filesystem::create_directories(folder, ec);
		if (canceled) { r.Code = -1; r.Error = "Canceled"; return r; }
		// Among the progress, why it failed
		std::string why;
		for (const std::string& line : Split(r.Error, '\n'))
			if (line.rfind("fatal:", 0) == 0 || line.rfind("error:", 0) == 0 || line.rfind("remote:", 0) == 0) why += (why.empty() ? "" : "\n") + Trim(line);
		if (!why.empty()) r.Error = why;
		return r;
	}

	// ============================================================================
	// SETUP
	// ============================================================================

	bool GitRepository::Exists() const {
		std::error_code ec;
		return std::filesystem::exists(m_Dir / ".git", ec);
	}

	GitResult GitRepository::Init(bool lfs) {
		GitResult r = Run({ "init", "-b", "main" });
		if (!r.Ok()) return r;
		Run({ "config", "core.autocrlf", "false" });    // files come back byte by byte
		if (Trim(Run({ "config", "user.name" }).Out).empty()) {
			const std::string user = Platform::UserName();
			Run({ "config", "user.name", user.empty() ? std::string("Lunex") : user });
		}
		if (Trim(Run({ "config", "user.email" }).Out).empty()) Run({ "config", "user.email", "lunex@localhost" });

		std::error_code ec;
		if (!std::filesystem::exists(m_Dir / ".gitignore", ec))
			std::ofstream(m_Dir / ".gitignore", std::ios::binary) <<
				"# Lunex: generated files, they are made again when the project opens\n"
				"/.lunex/*\n!/.lunex/cover.png\n/Cache/\n/Crashes/\n*.log\n.vs/\n/*.sln\n/*.vcxproj\n/*.vcxproj.*\n"
				"/Assets/Scripts/**/bin/\n/Assets/Scripts/**/obj/\n/Assets/Scripts/**/*.dll\n/Assets/Scripts/**/*.pdb\n/Assets/Scripts/**/*.obj\n/Assets/Scripts/**/*.ilk\n/Assets/Scripts/**/*.exp\n/Assets/Scripts/**/*.lib\n"
				"/Assets/Plugins/**/bin/\n/Assets/Plugins/**/bin-int/\n";
		if (!std::filesystem::exists(m_Dir / ".gitattributes", ec)) {
			std::ofstream out(m_Dir / ".gitattributes", std::ios::binary);
			out << "* -text\n";
			static const char* binary[] = { "png", "jpg", "jpeg", "tga", "hdr", "exr", "ktx2", "fbx", "glb", "gltf", "obj", "blend", "lumesh", "wav", "mp3", "ogg", "flac", "opus", "m4a", "aif", "aiff", "mp4", "bnk", "wem" };
			for (const char* e : binary) out << "*." << e << (lfs ? " filter=lfs diff=lfs merge=lfs -text\n" : " binary\n");
		}
		if (lfs) {
			const GitResult l = Run({ "lfs", "install", "--local" });
			if (!l.Ok()) return l;
		}
		return Commit("Project created");
	}

	void GitRepository::StoreCover() const {
		const auto thumbnail = ProjectThumbnail::GetPath(m_Dir);
		std::error_code ec;
		if (std::filesystem::exists(thumbnail, ec)) std::filesystem::copy_file(thumbnail, m_Dir / kCover, std::filesystem::copy_options::overwrite_existing, ec);
	}

	// ============================================================================
	// READ
	// ============================================================================

	GitState GitRepository::Read(int maxCommits) const {
		GitState s;
		s.Repository = Exists();
		if (!s.Repository) return s;
		s.Branch = Trim(Run({ "branch", "--show-current" }).Out);
		s.Head = Trim(Run({ "rev-parse", "--verify", "-q", "HEAD" }).Out);

		for (const std::string& line : Split(Trim(Run({ "for-each-ref", "--format=%(refname:short)", "refs/heads" }).Out), '\n')) if (!Trim(line).empty()) s.Branches.push_back(Trim(line));

		// Commits: fields split by 0x1f, records by 0x1e
		const GitResult log = Run({ "log", "--branches", "--tags", "--remotes", "HEAD", "--date-order", "-n", std::to_string(maxCommits), "--decorate=full",
			"--format=%H%x1f%P%x1f%an%x1f%at%x1f%s%x1f%b%x1f%D%x1e" });
		for (const std::string& record : Split(log.Out, '\x1e')) {
			const auto f = Split(Trim(record), '\x1f');
			if (f.size() < 7) continue;
			GitCommit c;
			c.Hash = f[0];
			for (const std::string& p : Split(f[1], ' ')) if (!p.empty()) c.Parents.push_back(p);
			c.Author = f[2];
			c.Time = std::strtoll(f[3].c_str(), nullptr, 10);
			c.Subject = f[4];
			c.Body = Trim(f[5]);
			c.Head = c.Hash == s.Head;
			for (std::string ref : Split(f[6], ',')) {
				ref = Trim(ref);
				if (ref.rfind("HEAD -> ", 0) == 0) ref = ref.substr(8);
				if (ref.rfind("refs/heads/", 0) == 0) c.Branches.push_back(ref.substr(11));
				else if (ref.rfind("refs/remotes/", 0) == 0) { if (ref.find("/HEAD") == std::string::npos) c.RemoteBranches.push_back(ref.substr(13)); }
				else if (ref.rfind("tag: refs/tags/", 0) == 0) c.Tags.push_back(ref.substr(15));
			}
			s.Commits.push_back(std::move(c));
		}

		// Changes
		const auto entries = Split(Run({ "status", "--porcelain=v1", "-z", "--untracked-files=all" }).Out, '\0');
		for (size_t i = 0; i < entries.size(); i++) {
			const std::string& e = entries[i];
			if (e.size() < 4) continue;
			GitFile f;
			const char x = e[0], y = e[1];
			f.Path = e.substr(3);
			if (x == 'R' || x == 'C') { f.Status = 'R'; if (i + 1 < entries.size()) f.OldPath = entries[++i]; }
			else if (x == '?' ) f.Status = '?';
			else if (x == 'U' || y == 'U' || (x == 'A' && y == 'A') || (x == 'D' && y == 'D')) f.Status = 'U';
			else if (x == 'D' || y == 'D') f.Status = 'D';
			else if (x == 'A') f.Status = 'A';
			else f.Status = 'M';
			s.Changes.push_back(std::move(f));
		}
		s.Remote = Trim(Run({ "config", "--get", "remote.origin.url" }).Out);
		if (!s.Remote.empty()) {
			const auto n = Split(Trim(Run({ "rev-list", "--left-right", "--count", "HEAD...@{upstream}" }).Out), '\t');
			if (n.size() == 2) { s.Ahead = std::atoi(n[0].c_str()); s.Behind = std::atoi(n[1].c_str()); }
		}
		std::error_code ec;
		for (const char* f : { "MERGE_HEAD", "REVERT_HEAD", "CHERRY_PICK_HEAD" }) s.Merging |= std::filesystem::exists(m_Dir / ".git" / f, ec);
		return s;
	}

	GitSummary GitRepository::ReadSummary() const {
		GitSummary s;
		s.Repository = Exists();
		if (!s.Repository) return s;
		for (const std::string& line : Split(Run({ "status", "--porcelain=v2", "--branch" }).Out, '\n')) {
			if (line.rfind("# branch.head ", 0) == 0) { s.Branch = Trim(line.substr(14)); if (s.Branch == "(detached)") s.Branch.clear(); }
			else if (line.rfind("# branch.ab ", 0) == 0) std::sscanf(line.c_str() + 12, "+%d -%d", &s.Ahead, &s.Behind);
			else if (!line.empty() && line[0] != '#') s.Changes++;
		}
		return s;
	}

	std::vector<GitFile> GitRepository::FilesOf(const std::string& hash) const {
		std::vector<GitFile> files;
		const auto e = Split(Run({ "show", "--first-parent", "-m", "--root", "--name-status", "-z", "-M", "--format=", hash }).Out, '\0');
		for (size_t i = 0; i + 1 < e.size(); i++) {
			const std::string status = Trim(e[i]);
			if (status.empty()) continue;
			GitFile f;
			f.Status = status[0];
			if ((status[0] == 'R' || status[0] == 'C') && i + 2 < e.size()) { f.OldPath = e[++i]; f.Path = e[++i]; f.Status = 'R'; }
			else f.Path = e[++i];
			if (f.Path != kCover) files.push_back(std::move(f));
		}
		return files;
	}

	std::filesystem::path GitRepository::Cover(const std::string& hash) const {
		const std::string blob = Trim(Run({ "rev-parse", "--verify", "-q", hash + ":" + kCover }).Out);
		if (blob.size() < 20) return {};
		const std::filesystem::path file = m_Dir / ".lunex" / "covers" / (blob + ".png");
		std::error_code ec;
		if (std::filesystem::exists(file, ec)) return file;
		const GitResult r = Run({ "cat-file", "blob", blob });
		if (!r.Ok() || r.Out.empty()) return {};
		std::filesystem::create_directories(file.parent_path(), ec);
		const std::filesystem::path partial = file.string() + ".part";
		{ std::ofstream out(partial, std::ios::binary); out.write(r.Out.data(), static_cast<std::streamsize>(r.Out.size())); }
		std::filesystem::rename(partial, file, ec);
		return ec ? std::filesystem::path() : file;
	}

	// ============================================================================
	// WRITE
	// ============================================================================

	GitResult GitRepository::Commit(const std::string& message, const std::vector<std::string>& exclude) {
		StoreCover();
		GitResult r = Run({ "add", "-A" });
		if (!r.Ok()) return r;
		std::error_code ec;
		if (std::filesystem::exists(m_Dir / kCover, ec)) Run({ "add", "-f", "--", kCover });   // repositories made elsewhere may ignore .lunex
		for (const std::string& path : exclude) Run({ "reset", "-q", "--", path });
		return Run({ "commit", "-F", "-", "--allow-empty-message" }, message);
	}

	GitResult GitRepository::SaveWork(const char* why) {
		GitResult clean;
		clean.Code = 0;
		if (Trim(Run({ "status", "--porcelain" }).Out).empty()) return clean;
		return Commit(std::string("Work in progress (") + why + ")");
	}

	GitResult GitRepository::CreateBranch(const std::string& name, const std::string& from, bool checkout) {
		if (const GitResult valid = Run({ "check-ref-format", "--branch", name }); !valid.Ok()) { GitResult r; r.Error = "'" + name + "' is not a valid branch name"; return r; }
		if (!checkout) return Run({ "branch", name, from });
		const std::string head = Trim(Run({ "rev-parse", "HEAD" }).Out);
		// From where we are: what is not committed yet comes along
		if (from == head || from.empty()) return Run({ "switch", "-c", name });
		if (const GitResult saved = SaveWork("before a new branch"); !saved.Ok()) return saved;
		return Run({ "switch", "-c", name, from });
	}

	GitResult GitRepository::DeleteBranch(const std::string& name) {
		GitResult r = Run({ "branch", "-d", name });
		if (!r.Ok() && r.Error.find("not fully merged") != std::string::npos) r.Error = "'" + name + "' has commits that are nowhere else: merge it first";
		return r;
	}
	GitResult GitRepository::RenameBranch(const std::string& from, const std::string& to) { return Run({ "branch", "-m", from, to }); }

	GitResult GitRepository::Checkout(const std::string& branch) {
		if (const GitResult saved = SaveWork("before changing branch"); !saved.Ok()) return saved;
		return Run({ "switch", branch });
	}

	GitResult GitRepository::Merge(const std::string& branch) {
		if (const GitResult saved = SaveWork("before a merge"); !saved.Ok()) return saved;
		GitResult r = Run({ "merge", "--no-ff", "--no-edit", branch });
		if (!r.Ok()) {
			// The cover is a picture of each side: ours is as good as theirs
			if (Run({ "checkout", "--ours", "--", kCover }).Ok()) Run({ "add", "--", kCover });
			if (Trim(Run({ "diff", "--name-only", "--diff-filter=U" }).Out).empty()) r = Run({ "commit", "--no-edit" });
		}
		return r;
	}

	GitResult GitRepository::Revert(const std::string& hash) {
		if (const GitResult saved = SaveWork("before a revert"); !saved.Ok()) return saved;
		const auto parents = Split(Trim(Run({ "show", "-s", "--format=%P", hash }).Out), ' ');
		return parents.size() > 1 ? Run({ "revert", "--no-edit", "-m", "1", hash }) : Run({ "revert", "--no-edit", hash });
	}

	GitResult GitRepository::CherryPick(const std::string& hash) {
		if (const GitResult saved = SaveWork("before a cherry-pick"); !saved.Ok()) return saved;
		return Run({ "cherry-pick", hash });
	}

	GitResult GitRepository::AbortMerge() {
		std::error_code ec;
		if (std::filesystem::exists(m_Dir / ".git" / "REVERT_HEAD", ec)) return Run({ "revert", "--abort" });
		if (std::filesystem::exists(m_Dir / ".git" / "CHERRY_PICK_HEAD", ec)) return Run({ "cherry-pick", "--abort" });
		return Run({ "merge", "--abort" });
	}

	GitResult GitRepository::Resolve(const std::string& path, bool mine) {
		GitResult r = Run({ "checkout", mine ? "--ours" : "--theirs", "--", path });
		// Deleted on that side
		if (!r.Ok()) return Run({ "rm", "-f", "--", path });
		return Run({ "add", "--", path });
	}

	GitResult GitRepository::FinishMerge() { return Run({ "commit", "--no-edit" }); }

	GitResult GitRepository::RestoreProject(const std::string& hash, const std::string& subject) {
		if (const GitResult saved = SaveWork("before a restore"); !saved.Ok()) return saved;
		GitResult r = Run({ "read-tree", "-u", "--reset", hash });     // index and files exactly as in that commit
		if (!r.Ok()) return r;
		if (Trim(Run({ "status", "--porcelain" }).Out).empty()) { r.Out = "The project is already like that"; return r; }
		// Its cover is the one of that commit
		std::error_code ec;
		if (std::filesystem::exists(m_Dir / kCover, ec)) std::filesystem::copy_file(m_Dir / kCover, ProjectThumbnail::GetPath(m_Dir), std::filesystem::copy_options::overwrite_existing, ec);
		return Run({ "commit", "-F", "-" }, "Restore: " + subject + "\n\nProject as in " + hash.substr(0, 10));
	}

	GitResult GitRepository::RestoreFile(const std::string& hash, const std::string& path) { return Run({ "restore", "--source", hash, "--worktree", "--", path }); }

	GitResult GitRepository::Discard(const std::vector<std::string>& paths) {
		GitResult r;
		r.Code = 0;
		for (const std::string& p : paths) {
			Run({ "reset", "-q", "--", p });
			GitResult one = Run({ "restore", "--", p });
			if (!one.Ok()) one = Run({ "clean", "-f", "--", p });   // not tracked yet
			if (!one.Ok()) r = one;
		}
		return r;
	}

	GitResult GitRepository::Tag(const std::string& name, const std::string& hash) { return Run({ "tag", name, hash }); }
	GitResult GitRepository::DeleteTag(const std::string& name) { return Run({ "tag", "-d", name }); }

	// ============================================================================
	// REMOTE
	// ============================================================================

	GitResult GitRepository::SetRemote(const std::string& url) {
		if (url.empty()) return Run({ "remote", "remove", "origin" });
		return Run({ "remote" }).Out.find("origin") != std::string::npos ? Run({ "remote", "set-url", "origin", url }) : Run({ "remote", "add", "origin", url });
	}
	GitResult GitRepository::Fetch() { return Run({ "fetch", "--all", "--prune" }); }
	GitResult GitRepository::Pull() {
		if (const GitResult saved = SaveWork("before a pull"); !saved.Ok()) return saved;
		return Run({ "pull", "--no-rebase", "--no-edit" });
	}
	GitResult GitRepository::Push() {
		const std::string branch = Trim(Run({ "branch", "--show-current" }).Out);
		if (branch.empty()) { GitResult r; r.Error = "not on a branch"; return r; }
		return Run({ "push", "-u", "origin", branch, "--follow-tags" });
	}

}
