#pragma once

/**
 * @file ShaderTemplates.h
 * @brief The shaders that come with the engine (assets/shaders/templates): looks that are ready to use and files to
 * start from. They are copied into the project, where they are changed.
 */

#include "Renderer/Style/ShaderCode.h"

#include <filesystem>
#include <span>
#include <string>
#include <vector>

namespace Lunex::ShaderTemplates {

	struct Template {
		const char* Name;
		const char* Help;
		const char* File;
		ShaderKind Kind;
		bool Blank;         // to start from, instead of a look
	};

	std::span<const Template> All();

	// A new file in the folder. Empty on failure
	std::filesystem::path CreateIn(const std::filesystem::path& folder, const Template& from);
	// The one of the project, in Shaders/: copied the first time. As components keep it (relative to the assets)
	std::string OfProject(const Template& from);

	struct InProject { std::string Path; ShaderKind Kind; };
	// Every .lushader of the project. Reads them: for when a menu opens
	std::vector<InProject> Find();

}
