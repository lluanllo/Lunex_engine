#include "stpch.h"
#include "ShaderTemplates.h"

#include "AssetFileOperations.h"
#include "Log/Log.h"
#include "Project/Project.h"
#include "Project/ProjectManager.h"

#include <fstream>
#include <sstream>

namespace Lunex::ShaderTemplates {

	namespace fs = std::filesystem;

	namespace {
		constexpr Template kAll[] = {
			{ "Cartoon", "Flat tones, coloured shadows and lines in the shade", "cartoon", ShaderKind::Lighting, false },
			{ "Soft Light", "Light that goes round things: skin, clay, felt", "soft_light", ShaderKind::Lighting, false },
			{ "New Lighting", "How the light looks on everything, from the start", "lighting", ShaderKind::Lighting, true },
			{ "Outline", "Ink round things and along their edges", "outline", ShaderKind::Post, false },
			{ "Watercolour", "Patches of colour with soft borders, on paper", "watercolour", ShaderKind::Post, false },
			{ "Pixel Art", "Big pixels and few colours", "pixel_art", ShaderKind::Post, false },
			{ "Comic Dots", "Shadows printed with dots", "comic_dots", ShaderKind::Post, false },
			{ "Old Screen", "A curved tube with lines", "old_screen", ShaderKind::Post, false },
			{ "New Effect", "Over the finished image, from the start", "post", ShaderKind::Post, true },
			{ "Hologram", "Light without matter, with lines that climb", "hologram", ShaderKind::Surface, false },
			{ "Dissolve", "It burns away in holes with a glowing edge", "dissolve", ShaderKind::Surface, false },
			{ "New Surface", "What each point of a material is like, from the start", "surface", ShaderKind::Surface, true },
		};

		bool Copy(const Template& from, const fs::path& to) {
			std::error_code error;
			fs::create_directories(to.parent_path(), error);
			if (fs::copy_file(fs::path("assets/shaders/templates") / (std::string(from.File) + ".lushader"), to, error)) return true;
			LNX_LOG_ERROR("Could not create {0}: {1}", to.filename().string(), error.message());
			return false;
		}
	}

	std::span<const Template> All() { return kAll; }

	fs::path CreateIn(const fs::path& folder, const Template& from) {
		std::string name = from.Name;
		std::erase(name, ' ');
		const fs::path path = AssetFiles::UniquePath(folder, name, ".lushader");
		return Copy(from, path) ? path : fs::path();
	}

	std::string OfProject(const Template& from) {
		const fs::path assets = Project::GetActiveAssetDirectory();
		if (from.Blank) {
			const fs::path made = CreateIn((fs::create_directories(assets / "Shaders"), assets / "Shaders"), from);
			ProjectManager::RefreshAssetDatabase();
			return made.empty() ? std::string() : "Shaders/" + made.filename().string();
		}
		const std::string stored = std::string("Shaders/") + from.Name + ".lushader";
		if (!fs::exists(assets / stored)) {
			if (!Copy(from, assets / stored)) return {};
			ProjectManager::RefreshAssetDatabase();
		}
		return stored;
	}

	std::vector<InProject> Find() {
		std::vector<InProject> out;
		if (!Project::GetActive()) return out;
		const fs::path assets = Project::GetActiveAssetDirectory();
		std::error_code error;
		for (fs::recursive_directory_iterator it(assets, fs::directory_options::skip_permission_denied, error), end; !error && it != end; it.increment(error)) {
			if (it->path().extension() != ".lushader") continue;
			std::ifstream in(it->path(), std::ios::binary);
			std::ostringstream text;
			text << in.rdbuf();
			out.push_back({ fs::relative(it->path(), assets, error).generic_string(), ShaderCode::Read(text.str()).Kind });
		}
		std::sort(out.begin(), out.end(), [](const InProject& a, const InProject& b) { return a.Path < b.Path; });
		return out;
	}

}
