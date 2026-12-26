#include "stpch.h"
#include "ModelFiles.h"

#include "ModelCache.h"
#include "ModelSummary.h"
#include "TextureReference.h"

#include <map>

namespace Lunex::ModelFiles {

	namespace {

		namespace fs = std::filesystem;

		bool Same(const fs::path& a, const fs::path& b) {
			std::error_code ec;
			return fs::file_size(a, ec) == fs::file_size(b, ec) && !ec && fs::last_write_time(a, ec) == fs::last_write_time(b, ec) && !ec;
		}

		// Where a file goes in the copy's folder
		fs::path PlaceOf(const fs::path& file, const fs::path& directory) {
			const fs::path relative = file.lexically_normal().lexically_relative(directory.lexically_normal());
			return relative.empty() || relative.is_absolute() || *relative.begin() == ".." ? file.filename() : relative;
		}

	}

	fs::path Copy(const fs::path& source, const ModelSummary& summary, const fs::path& folder, std::string& error) {
		const fs::path directory = source.parent_path();
		std::map<fs::path, fs::path> files;   // place in the copy -> file
		files.emplace(source.filename(), source);
		for (const ModelCache::FileStamp& stamp : ModelCache::Stamp(source))
			if (!stamp.Path.empty() && stamp.Time != 0) files.emplace(PlaceOf(directory / stamp.Path, directory), directory / stamp.Path);
		for (const ModelSummary::Image& image : summary.Images) {
			if (image.Embedded) continue;
			const std::string found = TextureReference::Find(directory.generic_string(), image.Reference);
			if (!found.empty()) files.emplace(PlaceOf(found, directory), found);
		}

		std::error_code ec;
		fs::path target = folder;
		auto taken = [&] {
			for (const auto& [place, file] : files)
				if (fs::exists(target / place, ec) && !Same(file, target / place)) return true;
			return false;
		};
		for (int i = 2; taken(); i++) target = fs::path(folder) += "_" + std::to_string(i);

		for (const auto& [place, file] : files) {
			const fs::path to = target / place;
			if (fs::exists(to, ec)) continue;
			fs::create_directories(to.parent_path(), ec);
			if (!fs::copy_file(file, to, ec)) {
				error = "Could not copy " + file.string() + " to " + to.string() + ": " + ec.message();
				return {};
			}
			std::error_code ignored;
			fs::last_write_time(to, fs::last_write_time(file, ignored), ignored);   // the same file when it is imported again
		}
		return target / source.filename();
	}

}
