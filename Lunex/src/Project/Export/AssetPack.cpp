#include "stpch.h"
#include "AssetPack.h"

#include "stb_image.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <mutex>
#include <thread>
#include <unordered_set>

#ifdef _WIN32
	#include <Windows.h>
#else
	#include <fcntl.h>
	#include <sys/file.h>
	#include <unistd.h>
#endif

// stb_image_write.cpp builds it; the header only declares it inside the implementation
extern "C" unsigned char* stbi_zlib_compress(unsigned char* data, int data_len, int* out_len, int quality);

namespace Lunex::AssetPack {

	namespace fs = std::filesystem;

	namespace {
		constexpr char kMagic[8] = { 'L', 'N', 'X', 'P', 'A', 'K', '0', '1' };
		constexpr uint32_t kVersion = 2;   // 2: write times. Version 1 is still read (plugin packages)
		constexpr const char* kBuildStamp = ".lnxpak-build";
		constexpr const char* kLockName = ".lnxpak-lock";
		constexpr const char* kOpenName = ".lnxpak-open";   // the games that run from this folder
		constexpr uint64_t kMaxCompressed = 1ull << 30;   // stb works with int sizes

		// A file that one process has for itself, or several share: the system lets go of it when they end, however they do
		class FolderLock {
		public:
			FolderLock(const fs::path& file, bool shared) : m_Path(file), m_Shared(shared) {}
			FolderLock(const FolderLock&) = delete;
			FolderLock& operator=(const FolderLock&) = delete;
#ifdef _WIN32
			~FolderLock() { if (m_File != INVALID_HANDLE_VALUE) CloseHandle(m_File); }
			// False: another one has it. (Any other trouble is not told here: what is written next will)
			bool Take() {
				m_File = CreateFileW(m_Path.c_str(), m_Shared ? GENERIC_READ : GENERIC_WRITE, m_Shared ? FILE_SHARE_READ : 0, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
				return m_File != INVALID_HANDLE_VALUE || GetLastError() != ERROR_SHARING_VIOLATION;
			}
		private:
			fs::path m_Path;
			bool m_Shared;
			HANDLE m_File = INVALID_HANDLE_VALUE;
#else
			~FolderLock() { if (m_File >= 0) close(m_File); }
			bool Take() {
				if (m_File < 0) m_File = open(m_Path.c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0644);
				return m_File < 0 || flock(m_File, (m_Shared ? LOCK_SH : LOCK_EX) | LOCK_NB) == 0 || errno != EWOULDBLOCK;
			}
		private:
			fs::path m_Path;
			bool m_Shared;
			int m_File = -1;
#endif
		};

		// Already compressed: zlib would only spend time
		bool IsCompressedFormat(const fs::path& path) {
			static const std::unordered_set<std::string> formats = {
				".png", ".jpg", ".jpeg", ".ktx", ".ktx2", ".dds", ".mp3", ".ogg", ".flac", ".zip", ".lnxpak"
			};
			std::string ext = path.extension().string();
			std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			return formats.count(ext) != 0;
		}

		bool IsBinaryFormat(const fs::path& path) {
			static const std::unordered_set<std::string> formats = {
				".png", ".jpg", ".jpeg", ".tga", ".bmp", ".hdr", ".exr", ".ktx", ".ktx2", ".dds", ".wav", ".mp3", ".ogg",
				".flac", ".dll", ".exe", ".fbx", ".glb", ".bin", ".ttf", ".otf", ".spv", ".psd"
			};
			std::string ext = path.extension().string();
			std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			return formats.count(ext) != 0;
		}

		bool ReadFile(const fs::path& path, std::string& data) {
			std::ifstream in(path, std::ios::binary);
			if (!in) return false;
			in.seekg(0, std::ios::end);
			const std::streamoff size = in.tellg();
			if (size < 0) return false;
			in.seekg(0);
			data.resize(static_cast<size_t>(size));
			if (size > 0) in.read(data.data(), size);
			return static_cast<bool>(in) || size == 0;
		}

		bool WriteFile(const fs::path& path, const std::string& data) {
			std::error_code ec;
			fs::create_directories(path.parent_path(), ec);
			std::ofstream out(path, std::ios::binary | std::ios::trunc);
			if (!out) return false;
			out.write(data.data(), static_cast<std::streamsize>(data.size()));
			out.close();   // (a full disk may only be told here)
			return !out.fail();
		}

		template<typename T> void Put(std::string& out, T value) {
			out.append(reinterpret_cast<const char*>(&value), sizeof(T));
		}

		void PutString(std::string& out, const std::string& s) {
			Put<uint32_t>(out, static_cast<uint32_t>(s.size()));
			out += s;
		}

		struct Cursor {
			const std::string& Data;
			size_t At = 0;
			bool Ok = true;
			template<typename T> T Get() {
				T value{};
				if (At + sizeof(T) > Data.size()) { Ok = false; return value; }
				std::memcpy(&value, Data.data() + At, sizeof(T));
				At += sizeof(T);
				return value;
			}
			std::string GetString() {
				const uint32_t n = Get<uint32_t>();
				if (!Ok || At + n > Data.size()) { Ok = false; return {}; }
				std::string s = Data.substr(At, n);
				At += n;
				return s;
			}
		};

		std::string LowerGeneric(const fs::path& path) {
			std::string s = path.lexically_normal().generic_string();
			while (s.size() > 3 && s.back() == '/') s.pop_back();
			std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			return s;
		}

		bool IsSeparator(char c) { return c == '/' || c == '\\'; }

		// Length of the text at `at` that spells `prefix` (lowercase, / separators), or 0
		size_t MatchPrefix(const std::string& text, size_t at, const std::string& prefix) {
			size_t i = at;
			for (char p : prefix) {
				if (i >= text.size()) return 0;
				if (p == '/') {
					if (!IsSeparator(text[i])) return 0;
					++i;
					if (i < text.size() && text[i] == '\\' && text[i - 1] == '\\') ++i;   // "\\" in a quoted string
					continue;
				}
				if (std::tolower(static_cast<unsigned char>(text[i])) != static_cast<unsigned char>(p)) return 0;
				++i;
			}
			// The whole folder name, not the start of a longer one
			if (i < text.size()) {
				const char next = text[i];
				if (!(IsSeparator(next) || next == '"' || next == '\'' || next == '\n' || next == '\r' || next == ' ' || next == ',' || next == ']' || next == '}'))
					return 0;
			}
			return i - at;
		}

		// Run body(i) for i in [0, count) on every core
		template<typename F> void ParallelFor(size_t count, F&& body) {
			const size_t workers = std::max<size_t>(1, std::min<size_t>(std::thread::hardware_concurrency(), count));
			std::atomic<size_t> next{ 0 };
			std::vector<std::thread> threads;
			for (size_t w = 0; w < workers; ++w)
				threads.emplace_back([&] { for (size_t i = next++; i < count; i = next++) body(i); });
			for (auto& t : threads) t.join();
		}

		std::string ToHex(uint64_t value) {
			char buf[17];
			std::snprintf(buf, sizeof(buf), "%016llx", static_cast<unsigned long long>(value));
			return buf;
		}
	}

	std::string MountToken(size_t mount) {
		return "$<LNX:" + std::to_string(mount) + ">$";
	}

	size_t ReplacePaths(std::string& text, const std::vector<fs::path>& folders, const std::vector<std::string>& replacements) {
		// Longest first: a folder inside another one wins
		std::vector<std::pair<std::string, size_t>> prefixes;
		for (size_t i = 0; i < folders.size(); ++i) prefixes.push_back({ LowerGeneric(folders[i]), i });
		std::sort(prefixes.begin(), prefixes.end(), [](const auto& a, const auto& b) { return a.first.size() > b.first.size(); });

		size_t replaced = 0;
		std::string out;
		out.reserve(text.size());
		size_t i = 0;
		while (i < text.size()) {
			const bool drive = i + 2 < text.size() && std::isalpha(static_cast<unsigned char>(text[i])) && text[i + 1] == ':' && IsSeparator(text[i + 2])
				&& (i == 0 || !std::isalnum(static_cast<unsigned char>(text[i - 1])));
			size_t length = 0, which = 0;
			if (drive) {
				for (const auto& [prefix, index] : prefixes) {
					length = MatchPrefix(text, i, prefix);
					if (length) { which = index; break; }
				}
			}
			if (length) {
				out += replacements[which];
				i += length;
				++replaced;
			}
			else out += text[i++];
		}
		if (replaced) text.swap(out);
		return replaced;
	}

	std::vector<std::string> FindAbsolutePaths(const std::string& text) {
		std::vector<std::string> paths;
		for (size_t i = 0; i + 2 < text.size(); ++i) {
			if (!std::isalpha(static_cast<unsigned char>(text[i])) || text[i + 1] != ':' || !IsSeparator(text[i + 2])) continue;
			if (i > 0 && std::isalnum(static_cast<unsigned char>(text[i - 1]))) continue;
			size_t end = i;
			while (end < text.size() && std::strchr("\"'\n\r\t,]}|<>*?", text[end]) == nullptr) ++end;
			std::string path = text.substr(i, end - i);
			while (!path.empty() && path.back() == ' ') path.pop_back();
			// "\\" of a double-quoted string is one backslash
			std::string unescaped;
			for (size_t c = 0; c < path.size(); ++c) {
				unescaped += path[c];
				if (path[c] == '\\' && c + 1 < path.size() && path[c + 1] == '\\') ++c;
			}
			paths.push_back(unescaped);
			i = end;
		}
		return paths;
	}

	bool IsTextFile(const fs::path& path, const std::string& contents) {
		if (IsBinaryFormat(path)) return false;
		return std::memchr(contents.data(), 0, contents.size()) == nullptr;
	}

	// ------------------------------------------------------------------------
	// Writer
	// ------------------------------------------------------------------------

	size_t Writer::AddMount(const std::string& name, const fs::path& source) {
		m_Names.push_back(name);
		m_Sources.push_back(source);
		return m_Names.size() - 1;
	}

	void Writer::AddFile(size_t mount, const fs::path& file, const std::string& instead) {
		m_Files.push_back({ mount, file, instead });
	}

	void Writer::AddText(const std::string& packPath, const std::string& text) {
		m_Texts.push_back({ packPath, text });
	}

	bool Writer::Write(const fs::path& output, uint64_t buildId, std::string& error, const Progress& progress) const {
		std::vector<std::string> tokens;
		for (size_t i = 0; i < m_Names.size(); ++i) tokens.push_back(MountToken(i));

		const fs::path temp = output.string() + ".tmp";
		std::error_code ec;
		fs::create_directories(output.parent_path(), ec);
		std::ofstream out(temp, std::ios::binary | std::ios::trunc);
		if (!out) { error = "Could not write " + temp.string(); return false; }

		std::string header(kMagic, sizeof(kMagic));
		Put<uint32_t>(header, kVersion);
		Put<uint64_t>(header, buildId);
		Put<uint64_t>(header, 0);   // table offset, written at the end
		out.write(header.data(), static_cast<std::streamsize>(header.size()));
		uint64_t offset = header.size();

		struct Packed { Entry Info; std::string Data; std::string Error; };
		const size_t total = m_Files.size() + m_Texts.size();
		std::vector<Entry> entries;
		entries.reserve(total);

		// In batches: every core compresses, the file is written in order
		const size_t batch = std::max<size_t>(8, std::thread::hardware_concurrency() * 2);
		for (size_t start = 0; start < total; start += batch) {
			const size_t count = std::min(batch, total - start);
			std::vector<Packed> packed(count);
			ParallelFor(count, [&](size_t k) {
				const size_t index = start + k;
				Packed& p = packed[k];
				std::string data;
				fs::path source;
				if (index < m_Files.size()) {
					const File& file = m_Files[index];
					source = file.Source;
					std::error_code timeError;
					const auto time = fs::last_write_time(file.Source, timeError);
					if (!timeError) p.Info.Time = time.time_since_epoch().count();
					if (!file.Instead.empty()) data = file.Instead;
					else if (!ReadFile(file.Source, data)) { p.Error = "Could not read " + file.Source.string(); return; }
					// By the text of the paths first: fs::relative follows linked folders, which may lead out of the mount
					fs::path relative = file.Source.lexically_relative(m_Sources[file.Mount]);
					std::error_code relativeError;
					if (relative.empty() || *relative.begin() == "..") relative = fs::relative(file.Source, m_Sources[file.Mount], relativeError);
					if (relative.empty() || *relative.begin() == "..") { p.Error = "Outside the folder it is packed from: " + file.Source.string(); return; }
					p.Info.Path = m_Names[file.Mount] + "/" + relative.generic_string();
					if (file.Instead.empty() && IsTextFile(file.Source, data) && ReplacePaths(data, m_Sources, tokens) > 0)
						p.Info.Flags |= HasMountTokens;
				}
				else {
					const auto& [packPath, text] = m_Texts[index - m_Files.size()];
					p.Info.Path = packPath;
					source = packPath;
					data = text;
				}
				p.Info.Size = data.size();
				if (data.size() > 64 && data.size() < kMaxCompressed && !IsCompressedFormat(source)) {
					int length = 0;
					unsigned char* zipped = stbi_zlib_compress(reinterpret_cast<unsigned char*>(data.data()), static_cast<int>(data.size()), &length, 6);
					if (zipped && static_cast<size_t>(length) < data.size() - data.size() / 20) {
						p.Data.assign(reinterpret_cast<const char*>(zipped), static_cast<size_t>(length));
						p.Info.Flags |= Compressed;
					}
					free(zipped);
				}
				if (!(p.Info.Flags & Compressed)) p.Data.swap(data);
				p.Info.PackedSize = p.Data.size();
			});

			for (Packed& p : packed) {
				if (!p.Error.empty()) { error = p.Error; out.close(); fs::remove(temp, ec); return false; }
				p.Info.Offset = offset;
				out.write(p.Data.data(), static_cast<std::streamsize>(p.Data.size()));
				offset += p.Data.size();
				entries.push_back(p.Info);
			}
			if (progress) progress(static_cast<float>(start + count) / static_cast<float>(total),
				entries.empty() ? std::string() : entries.back().Path);
		}

		std::string table;
		Put<uint32_t>(table, static_cast<uint32_t>(m_Names.size()));
		for (const std::string& name : m_Names) PutString(table, name);
		Put<uint32_t>(table, static_cast<uint32_t>(entries.size()));
		for (const Entry& e : entries) {
			PutString(table, e.Path);
			Put<uint64_t>(table, e.Offset);
			Put<uint64_t>(table, e.PackedSize);
			Put<uint64_t>(table, e.Size);
			Put<uint32_t>(table, e.Flags);
			Put<int64_t>(table, e.Time);
		}
		out.write(table.data(), static_cast<std::streamsize>(table.size()));
		out.seekp(sizeof(kMagic) + sizeof(uint32_t) + sizeof(uint64_t));
		out.write(reinterpret_cast<const char*>(&offset), sizeof(offset));
		out.close();
		if (!out) { error = "Could not write " + temp.string(); fs::remove(temp, ec); return false; }

		fs::remove(output, ec);
		fs::rename(temp, output, ec);
		if (ec) { error = "Could not write " + output.string() + ": " + ec.message(); return false; }
		return true;
	}

	// ------------------------------------------------------------------------
	// Reader
	// ------------------------------------------------------------------------

	bool ReadTable(const fs::path& pack, Contents& contents, std::string& error) {
		std::ifstream in(pack, std::ios::binary);
		if (!in) { error = "Could not open " + pack.string(); return false; }
		std::string header(sizeof(kMagic) + sizeof(uint32_t) + 2 * sizeof(uint64_t), '\0');
		in.read(header.data(), static_cast<std::streamsize>(header.size()));
		if (!in || std::memcmp(header.data(), kMagic, sizeof(kMagic)) != 0) { error = pack.string() + " is not a Lunex asset pack"; return false; }
		Cursor h{ header, sizeof(kMagic) };
		const uint32_t version = h.Get<uint32_t>();
		contents.BuildId = h.Get<uint64_t>();
		const uint64_t tableOffset = h.Get<uint64_t>();
		if (version < 1 || version > kVersion) { error = "Asset pack version " + std::to_string(version) + " is not supported"; return false; }

		in.seekg(0, std::ios::end);
		const uint64_t size = static_cast<uint64_t>(in.tellg());
		if (tableOffset < header.size() || tableOffset > size) { error = "Damaged asset pack: " + pack.string(); return false; }
		std::string table(static_cast<size_t>(size - tableOffset), '\0');
		in.seekg(static_cast<std::streamoff>(tableOffset));
		in.read(table.data(), static_cast<std::streamsize>(table.size()));

		Cursor t{ table };
		const uint32_t mounts = t.Get<uint32_t>();
		for (uint32_t i = 0; i < mounts && t.Ok; ++i) contents.Mounts.push_back(t.GetString());
		const uint32_t count = t.Get<uint32_t>();
		for (uint32_t i = 0; i < count && t.Ok; ++i) {
			Entry e;
			e.Path = t.GetString();
			e.Offset = t.Get<uint64_t>();
			e.PackedSize = t.Get<uint64_t>();
			e.Size = t.Get<uint64_t>();
			e.Flags = t.Get<uint32_t>();
			if (version >= 2) e.Time = t.Get<int64_t>();
			if (e.Offset + e.PackedSize > tableOffset) t.Ok = false;
			// Only paths below the destination folder
			const fs::path relative = fs::u8path(e.Path);
			if (e.Path.empty() || relative.is_absolute() || relative.has_root_name() || relative.has_root_directory()) t.Ok = false;
			for (const auto& part : relative) if (part == "..") t.Ok = false;
			contents.Entries.push_back(std::move(e));
		}
		if (!t.Ok) { error = "Damaged asset pack table: " + pack.string(); return false; }
		return true;
	}

	namespace {
		bool ReadEntryFrom(std::ifstream& in, const Entry& entry, std::string& data, std::string& error) {
			std::string packed(static_cast<size_t>(entry.PackedSize), '\0');
			in.seekg(static_cast<std::streamoff>(entry.Offset));
			if (!packed.empty()) in.read(packed.data(), static_cast<std::streamsize>(packed.size()));
			if (!in) { error = "Could not read " + entry.Path; return false; }
			if (!(entry.Flags & Compressed)) { data.swap(packed); return true; }
			data.assign(static_cast<size_t>(entry.Size), '\0');
			const int length = stbi_zlib_decode_buffer(data.data(), static_cast<int>(data.size()), packed.data(), static_cast<int>(packed.size()));
			if (length != static_cast<int>(entry.Size)) { error = "Damaged data in " + entry.Path; return false; }
			return true;
		}
	}

	bool ReadEntry(const fs::path& pack, const Entry& entry, std::string& data, std::string& error) {
		std::ifstream in(pack, std::ios::binary);
		if (!in) { error = "Could not open " + pack.string(); return false; }
		return ReadEntryFrom(in, entry, data, error);
	}

	bool Extract(const fs::path& pack, const fs::path& destination, std::string& error, const Progress& progress, std::shared_ptr<void>* inUse) {
		Contents contents;
		if (!ReadTable(pack, contents, error)) return false;

		const fs::path stamp = destination / kBuildStamp;
		const auto isThere = [&] {
			std::string current;
			if (!ReadFile(stamp, current) || current != ToHex(contents.BuildId)) return false;
			return std::all_of(contents.Mounts.begin(), contents.Mounts.end(), [&](const std::string& mount) { return fs::exists(destination / mount); });
		};
		const auto use = [&] {
			if (!inUse) return true;
			auto open = std::make_shared<FolderLock>(destination / kOpenName, true);
			if (!open->Take()) return false;
			*inUse = std::move(open);
			return true;
		};
		if (isThere() && use()) {
			if (isThere()) return true;   // (nobody took it away in between)
			inUse->reset();
		}

		// The game opened twice: the second one waits for what the first unpacks, they would delete each other's files
		std::error_code ec;
		fs::create_directories(destination, ec);
		FolderLock lock(destination / kLockName, false);
		while (!lock.Take()) {
			if (progress) progress(0.0f, "Waiting");
			std::this_thread::sleep_for(std::chrono::milliseconds(100));
		}
		if (isThere()) { use(); return true; }
		// Another build of it that is running keeps its files
		{
			FolderLock open(destination / kOpenName, false);
			if (!open.Take()) { error = "Another version of this game is open: close it and try again"; return false; }
		}
		if (progress) progress(0.0f, "Unpacking");

		// Room on the disk, counting what the old build frees: a full disk otherwise fails half way
		uint64_t needed = 0, freed = 0;
		for (const Entry& entry : contents.Entries) needed += entry.Size;
		for (const std::string& mount : contents.Mounts) {
			const fs::path folder = destination / mount;
			if (!fs::exists(folder, ec)) continue;
			for (fs::recursive_directory_iterator it(folder, fs::directory_options::skip_permission_denied, ec), end; it != end && !ec; it.increment(ec))
				if (it->is_regular_file(ec)) freed += it->file_size(ec);
		}
		fs::path existing = destination;
		while (!existing.empty() && !fs::exists(existing, ec) && existing.has_relative_path()) existing = existing.parent_path();
		const fs::space_info space = fs::space(existing, ec);
		constexpr uint64_t kMargin = 256ull << 20;
		if (!ec && space.available + freed < needed + kMargin) {
			auto gb = [](uint64_t bytes) { char text[32]; std::snprintf(text, sizeof(text), "%.1f GB", static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0)); return std::string(text); };
			error = "Not enough free disk space to unpack the game in " + destination.string() + ": it needs " + gb(needed) +
				" and the disk has " + gb(space.available + freed) + " free";
			return false;
		}

		// Another build: its folders go, the new ones come (saved games live elsewhere)
		fs::remove(stamp, ec);
		std::atomic<bool> removed{ false };
		std::thread removing([&] {   // (thousands of files: whoever shows the progress stays awake)
			std::error_code ignored;
			for (const std::string& mount : contents.Mounts) fs::remove_all(destination / mount, ignored);
			removed = true;
		});
		while (progress && !removed) {
			progress(0.0f, "Unpacking");
			std::this_thread::sleep_for(std::chrono::milliseconds(50));
		}
		removing.join();

		std::vector<std::string> folders;
		for (const std::string& mount : contents.Mounts) folders.push_back((destination / mount).lexically_normal().generic_string());

		std::atomic<size_t> done{ 0 };
		std::atomic<bool> failed{ false };
		std::mutex errorLock;
		const size_t total = contents.Entries.size();
		const size_t workers = std::max<size_t>(1, std::min<size_t>(std::thread::hardware_concurrency(), total));
		std::atomic<size_t> next{ 0 };
		std::vector<std::thread> threads;
		for (size_t w = 0; w < workers; ++w) {
			threads.emplace_back([&] {
				std::ifstream in(pack, std::ios::binary);
				for (size_t i = next++; i < total && !failed; i = next++) {
					const Entry& entry = contents.Entries[i];
					std::string data, problem;
					bool ok = in && ReadEntryFrom(in, entry, data, problem);
					if (ok && (entry.Flags & HasMountTokens)) {
						for (size_t m = 0; m < folders.size(); ++m) {
							const std::string token = MountToken(m);
							for (size_t at = data.find(token); at != std::string::npos; at = data.find(token, at + folders[m].size()))
								data.replace(at, token.size(), folders[m]);
						}
					}
					const fs::path target = destination / fs::u8path(entry.Path);
					if (ok && !WriteFile(target, data)) { ok = false; problem = "Could not write " + target.string(); }
					if (ok && entry.Time != 0) {
						std::error_code timeError;   // (without its time what was made from it is only made again)
						fs::last_write_time(target, fs::file_time_type(fs::file_time_type::duration(entry.Time)), timeError);
					}
					if (!ok) {
						std::scoped_lock lock(errorLock);
						if (!failed.exchange(true)) error = problem.empty() ? "Could not read " + pack.string() : problem;
					}
					++done;
				}
			});
		}
		if (progress) {
			while (done < total && !failed) {
				progress(static_cast<float>(done) / static_cast<float>(std::max<size_t>(total, 1)), "Unpacking");
				std::this_thread::sleep_for(std::chrono::milliseconds(50));
			}
		}
		for (auto& t : threads) t.join();
		// Half a game is no use and only fills the disk: the next start unpacks it again
		auto discard = [&] { for (const std::string& mount : contents.Mounts) fs::remove_all(destination / mount, ec); };
		if (failed) { discard(); return false; }
		if (!WriteFile(stamp, ToHex(contents.BuildId))) { discard(); error = "Could not write " + stamp.string(); return false; }
		use();
		if (progress) progress(1.0f, "Unpacking");
		return true;
	}

}
