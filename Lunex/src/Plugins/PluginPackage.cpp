#include "stpch.h"
#include "PluginPackage.h"

#include "PluginDescriptor.h"
#include "Project/Export/AssetPack.h"
#include "Log/Log.h"

#include <cctype>
#include <fstream>
#include <iterator>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace Lunex::Plugins {

	namespace fs = std::filesystem;

	namespace {

		constexpr uint64_t kMaxFile = 512ull << 20;
		constexpr uint64_t kMaxTotal = 2ull << 30;
		constexpr uint64_t kMaxDescriptor = 1ull << 20;
		constexpr size_t kMaxFiles = 20000;

		std::string Lower(std::string s) {
			std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			return s;
		}

		bool IsCompiled(const std::string& name) {
			static const std::unordered_set<std::string> extensions = {
				".dll", ".exe", ".pdb", ".obj", ".lib", ".exp", ".ilk", ".idb", ".sys", ".scr", ".com", ".msi", ".so", ".dylib", ".o", ".a"
			};
			return extensions.count(Lower(fs::path(name).extension().string())) != 0;
		}

		bool IsBuildFolder(const std::string& name) {
			const std::string lower = Lower(name);
			return lower == "bin" || lower == "bin-int";
		}

		bool IsTemporary(const std::string& name) {
			const std::string lower = Lower(name);
			const std::string extension = fs::path(lower).extension().string();
			return extension == ".tmp" || extension == ".temp" || extension == ".swp" || extension == ".bak" || extension == kPackageExtension
				|| lower.back() == '~' || lower.rfind("~$", 0) == 0 || lower == "thumbs.db" || lower == "desktop.ini";
		}

		bool IsHidden(const fs::path& path) {
			const auto name = path.filename().native();
			if (!name.empty() && name[0] == '.') return true;
#ifdef _WIN32
			const DWORD attributes = GetFileAttributesW(path.c_str());
			return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_HIDDEN) != 0;
#else
			return false;
#endif
		}

		// One part of a path that any system can create. ASCII: a pack stores names as they are
		// given and reads them as UTF-8. No leading dot: hidden, "." and ".."
		bool IsPlainName(const std::string& name) {
			if (name.empty() || name.front() == '.' || name.back() == '.' || name.back() == ' ') return false;
			for (unsigned char c : name)
				if (c < 32 || c > 126 || std::strchr("<>:\"/\\|?*", c)) return false;
			std::string stem = Lower(name.substr(0, name.find('.')));
			while (!stem.empty() && stem.back() == ' ') stem.pop_back();
			if (stem == "con" || stem == "prn" || stem == "aux" || stem == "nul" || stem == "conin$" || stem == "conout$") return false;
			return !(stem.size() == 4 && (stem.rfind("com", 0) == 0 || stem.rfind("lpt", 0) == 0) && std::isdigit(static_cast<unsigned char>(stem[3])));
		}

		// Forward slashes, below the folder it is relative to
		bool IsSafeRelative(const std::string& path) {
			size_t start = 0;
			while (true) {
				const size_t slash = path.find('/', start);
				if (!IsPlainName(path.substr(start, slash == std::string::npos ? std::string::npos : slash - start))) return false;
				if (slash == std::string::npos) return true;
				start = slash + 1;
			}
		}

		bool ReadText(const fs::path& path, std::string& text) {
			std::ifstream in(path, std::ios::binary);
			if (!in) return false;
			text.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
			return !in.bad();
		}

		bool WriteBytes(const fs::path& path, const std::string& data) {
			std::ofstream out(path, std::ios::binary | std::ios::trunc);
			out.write(data.data(), static_cast<std::streamsize>(data.size()));
			out.close();
			return !out.fail();
		}

		struct Package {
			PackageInfo Info;
			AssetPack::Contents Contents;
			size_t Descriptor = 0;     // index in Contents.Entries
		};

		// Reads the table and the descriptor, and refuses what must not be installed
		bool Open(const fs::path& file, Package& package, std::string& error) {
			std::error_code ec;
			const uint64_t fileSize = fs::file_size(file, ec);
			if (ec) { error = "Could not open " + file.string(); return false; }
			AssetPack::Contents& contents = package.Contents;
			if (!AssetPack::ReadTable(file, contents, error)) return false;
			if (contents.Mounts.size() != 1) { error = "Not a plugin package: " + file.string(); return false; }
			PackageInfo& info = package.Info;
			info.Folder = contents.Mounts[0];
			if (!IsPlainName(info.Folder)) { error = "The package has a folder name that is not allowed: " + info.Folder; return false; }
			if (contents.Entries.size() > kMaxFiles) { error = "The package has too many files"; return false; }

			const std::string prefix = info.Folder + "/";
			std::unordered_set<std::string> seen;
			size_t descriptors = 0;
			for (size_t i = 0; i < contents.Entries.size(); ++i) {
				const AssetPack::Entry& entry = contents.Entries[i];
				if (entry.Path.compare(0, prefix.size(), prefix) != 0) { error = "The package has a file outside the plugin: " + entry.Path; return false; }
				const std::string relative = entry.Path.substr(prefix.size());
				if (!IsSafeRelative(relative)) { error = "The package has a path that is not allowed: " + entry.Path; return false; }
				if (IsCompiled(relative)) { error = "The package has a compiled binary: " + relative; return false; }
				for (const fs::path& part : fs::path(relative).parent_path())
					if (IsBuildFolder(part.string())) { error = "The package has compiled output: " + relative; return false; }
				if (!seen.insert(Lower(relative)).second) { error = "The package has a file twice: " + relative; return false; }
				const bool compressed = (entry.Flags & AssetPack::Compressed) != 0;
				if (entry.Offset > fileSize || entry.PackedSize > fileSize - entry.Offset || (!compressed && entry.Size != entry.PackedSize)) {
					error = "Damaged plugin package: " + file.string();
					return false;
				}
				if (entry.Size > kMaxFile || info.TotalSize + entry.Size > kMaxTotal) { error = "The package is too large: " + relative; return false; }
				info.TotalSize += entry.Size;
				info.Files.push_back({ relative, entry.Size });
				const std::string extension = Lower(fs::path(relative).extension().string());
				if (extension == ".cpp") info.HasCode = true;
				if (extension == ".luplugin") {
					++descriptors;
					package.Descriptor = i;
				}
			}
			if (descriptors != 1) { error = descriptors ? "The package has more than one plugin descriptor" : "The package has no plugin descriptor"; return false; }

			const AssetPack::Entry& entry = contents.Entries[package.Descriptor];
			const fs::path name = entry.Path.substr(prefix.size());
			// The manager only finds a descriptor at the top of the folder, with this extension
			if (name.has_parent_path() || name.extension() != ".luplugin") { error = "The plugin descriptor is not at the top of the plugin: " + name.generic_string(); return false; }
			if (entry.Size > kMaxDescriptor) { error = "The plugin descriptor is too large"; return false; }
			std::string text, problem;
			if (!AssetPack::ReadEntry(file, entry, text, error)) return false;
			PluginInfo plugin;
			if (!ParseDescriptor(text, name, plugin, problem)) { error = "Could not read the plugin descriptor: " + problem; return false; }
			std::string module = plugin.Module.generic_string();
			std::replace(module.begin(), module.end(), '\\', '/');
			if (!IsSafeRelative(module)) { error = "The plugin's module is not a file of the plugin: " + module; return false; }
			info.Name = plugin.Name;
			info.Version = plugin.Version;
			info.Description = plugin.Description;
			info.Author = plugin.Author;
			info.EditorOnly = plugin.EditorOnly;
			if (info.Name.empty()) { error = "The plugin has no name"; return false; }
			return true;
		}

		// The descriptor of an installed plugin folder
		bool Installed(const fs::path& folder, PluginInfo& out) {
			std::error_code ec;
			for (fs::directory_iterator it(folder, ec), end; it != end && !ec; it.increment(ec)) {
				if (it->path().extension() != ".luplugin") continue;
				std::string text, problem;
				return ReadText(it->path(), text) && ParseDescriptor(text, it->path(), out, problem);
			}
			return false;
		}

		// A folder next to the plugin that is not there yet. The dot: the manager skips it
		fs::path Aside(const fs::path& plugins, const std::string& folder, const char* what) {
			std::error_code ec;
			for (int i = 0;; ++i) {
				const fs::path path = plugins / ("." + folder + "." + what + std::to_string(i));
				if (!fs::exists(path, ec)) return path;
			}
		}

		bool Unpack(const fs::path& file, const Package& package, const fs::path& staging, const fs::path& target,
			bool enabled, std::string& error) {
			std::error_code ec;
			const std::string folder = target.lexically_normal().generic_string();
			const std::string token = AssetPack::MountToken(0);
			const size_t prefix = package.Info.Folder.size() + 1;
			for (size_t i = 0; i < package.Contents.Entries.size(); ++i) {
				const AssetPack::Entry& entry = package.Contents.Entries[i];
				std::string data;
				if (!AssetPack::ReadEntry(file, entry, data, error)) return false;
				if (entry.Flags & AssetPack::HasMountTokens)
					for (size_t at = data.find(token); at != std::string::npos; at = data.find(token, at + folder.size()))
						data.replace(at, token.size(), folder);
				if (i == package.Descriptor && !SetDescriptorEnabled(data, enabled)) { error = "Could not read the plugin descriptor"; return false; }
				const fs::path out = staging / entry.Path.substr(prefix);
				fs::create_directories(out.parent_path(), ec);
				if (!WriteBytes(out, data)) { error = "Could not write " + out.string(); return false; }
			}
			return true;
		}

	}

	bool ExportPackage(const fs::path& pluginFolder, const fs::path& output, std::string& error) {
		try {
			std::error_code ec;
			const fs::path folder = fs::absolute(pluginFolder, ec).lexically_normal();
			if (!fs::is_directory(folder, ec)) { error = "No plugin folder: " + pluginFolder.string(); return false; }
			const std::string name = (folder.has_filename() ? folder : folder.parent_path()).filename().string();
			if (!IsPlainName(name)) { error = "Rename the plugin folder, its name is not allowed in a package: " + name; return false; }

			AssetPack::Writer writer;
			const size_t mount = writer.AddMount(name, folder);
			fs::recursive_directory_iterator it(folder, ec), end;
			for (; !ec && it != end; it.increment(ec)) {
				const fs::path& path = it->path();
				const std::string file = path.filename().string();
				if (it->is_directory(ec)) {
					if (IsHidden(path) || IsBuildFolder(file)) it.disable_recursion_pending();
					continue;
				}
				if (it->is_symlink(ec) || !it->is_regular_file(ec) || IsHidden(path) || IsCompiled(file) || IsTemporary(file)) continue;
				const std::string relative = path.lexically_relative(folder).generic_string();
				if (!IsSafeRelative(relative)) { error = "Rename this file, its name is not allowed in a package (plain ASCII names): " + relative; return false; }
				writer.AddFile(mount, path);
			}
			if (ec) { error = "Could not list " + folder.string() + ": " + ec.message(); return false; }

			// Written aside and checked like an import, so the output is whole and installable
			const fs::path temp = output.string() + ".part.tmp";
			Package package;
			if (!writer.Write(temp, 0, error)) return false;
			if (!Open(temp, package, error)) { fs::remove(temp, ec); return false; }
			fs::rename(temp, output, ec);
			if (ec) {
				error = "Could not write " + output.string() + ": " + ec.message();
				fs::remove(temp, ec);
				return false;
			}
			return true;
		}
		catch (const std::exception& e) { error = std::string("Could not export the plugin: ") + e.what(); return false; }
	}

	bool ReadPackage(const fs::path& file, PackageInfo& info, std::string& error) {
		try {
			Package package;
			if (!Open(file, package, error)) return false;
			info = std::move(package.Info);
			return true;
		}
		catch (const std::exception& e) { error = std::string("Could not read the package: ") + e.what(); return false; }
	}

	bool InstallPackage(const fs::path& file, const fs::path& assetsDirectory, bool replace, std::string& error) {
		std::error_code ec;
		fs::path staging;
		try {
			Package package;
			if (!Open(file, package, error)) return false;
			if (assetsDirectory.empty()) { error = "No project open"; return false; }
			const fs::path plugins = fs::absolute(assetsDirectory) / "Plugins";
			const fs::path target = plugins / package.Info.Folder;
			const bool exists = fs::exists(target, ec);
			PluginInfo current;
			const bool readable = exists && Installed(target, current);
			if (exists && !replace) {
				error = "Plugins/" + package.Info.Folder + " already exists" + (readable ? " (version " + current.Version + ")" : "") + ": replace it to install this one";
				return false;
			}
			// The manager finds plugins by name
			for (fs::directory_iterator it(plugins, ec), end; it != end && !ec; it.increment(ec)) {
				if (!it->is_directory(ec) || it->path().filename().string().front() == '.' || (exists && fs::equivalent(it->path(), target, ec))) continue;
				PluginInfo other;
				if (Installed(it->path(), other) && other.Name == package.Info.Name) {
					error = "Another plugin is already called " + other.Name + " (Plugins/" + it->path().filename().string() + ")";
					return false;
				}
			}

			fs::create_directories(plugins, ec);
			staging = Aside(plugins, package.Info.Folder, "installing");
			fs::create_directory(staging, ec);
			if (ec) { error = "Could not write " + staging.string() + ": " + ec.message(); return false; }
			if (!Unpack(file, package, staging, target, readable && current.Enabled, error)) { fs::remove_all(staging, ec); return false; }

			fs::path old;
			if (exists) {
				old = Aside(plugins, package.Info.Folder, "old");
				fs::rename(target, old, ec);
				if (ec) { error = "Could not replace " + target.string() + " (in use?): " + ec.message(); fs::remove_all(staging, ec); return false; }
			}
			fs::rename(staging, target, ec);
			if (ec) {
				error = "Could not write " + target.string() + ": " + ec.message();
				if (exists) {
					fs::rename(old, target, ec);
					if (ec) error += ". The previous version is in " + old.string();
				}
				fs::remove_all(staging, ec);
				return false;
			}
			if (exists) {
				fs::remove_all(old, ec);
				if (ec) LNX_LOG_WARN("Plugins: could not remove {0}: {1}", old.string(), ec.message());
			}
			LNX_LOG_INFO("Plugin {0} {1} installed in Plugins/{2}", package.Info.Name, package.Info.Version, package.Info.Folder);
			return true;
		}
		catch (const std::exception& e) {
			error = std::string("Could not install the plugin: ") + e.what();
			if (!staging.empty()) fs::remove_all(staging, ec);
			return false;
		}
	}

}
