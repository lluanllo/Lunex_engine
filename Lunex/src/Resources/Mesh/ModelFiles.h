#pragma once

/**
 * @file ModelFiles.h
 * @brief The files a model is made of (itself, .bin buffers, .mtl, its images) and their copy to
 * another folder, so a model from anywhere on the disk ends whole inside a project. Any thread.
 */

#include <filesystem>
#include <string>

namespace Lunex {

	struct ModelSummary;

	namespace ModelFiles {

		// Copies `source` and what it uses to `folder`; each file keeps its place below the model, and those
		// that are elsewhere go next to it (TextureReference finds them there). A file that is already there
		// and is another one is never written over: `folder` gets a number then ("Chair_2").
		// Returns the copy of `source`; empty and `error` when it fails
		std::filesystem::path Copy(const std::filesystem::path& source, const ModelSummary& summary,
			const std::filesystem::path& folder, std::string& error);

	}

}
