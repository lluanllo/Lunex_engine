#pragma once

/**
 * @file AssetFileOperations.h
 * @brief Everything the browser does to the files on disk. No UI here: every function logs
 * its result, never throws, and refreshes the asset database when the folder changed.
 */

#include <filesystem>
#include <string>
#include <vector>

namespace Lunex::AssetFiles {

	enum class NumberStyle {
		Appended,       // Name, Name2, Name3 (stays a valid C++ identifier)
		Parenthesized   // Name, Name (2), Name (3)
	};

	// First free "<stem><number><extension>" in the folder
	std::filesystem::path UniquePath(const std::filesystem::path& folder, const std::string& stem,
		const std::string& extension, NumberStyle style = NumberStyle::Appended);

	// Create: each returns the new file, empty on failure
	std::filesystem::path CreateFolder(const std::filesystem::path& parent, const std::string& name);
	std::filesystem::path CreateScene(const std::filesystem::path& folder);
	std::filesystem::path CreateScript(const std::filesystem::path& folder);
	std::filesystem::path CreateMaterial(const std::filesystem::path& folder);
	// Next to a surface shader of the project: a material whose node runs it
	std::filesystem::path CreateMaterialFromShader(const std::filesystem::path& shader);
	std::filesystem::path CreateBlueprint(const std::filesystem::path& folder);
	std::filesystem::path CreateGeometryNodes(const std::filesystem::path& folder);
	std::filesystem::path CreateAudioAsset(const std::filesystem::path& folder);
	std::filesystem::path CreatePrefabFromMesh(const std::filesystem::path& meshAsset, const std::filesystem::path& prefabFolder);

	bool Delete(const std::filesystem::path& path);
	// Renames inside the same folder; a material is saved under its new name
	std::filesystem::path Rename(const std::filesystem::path& path, const std::string& newName);
	// The first name of one just created: like Rename, and what was written with the old name follows it
	std::filesystem::path NameNew(const std::filesystem::path& path, const std::string& newName);
	// Whether the system takes it as the name of a file
	bool IsValidName(const std::string& name);
	std::filesystem::path Duplicate(const std::filesystem::path& path);

	// Copies files from outside the project into the folder (OS drag and drop). Returns the copies made
	std::vector<std::filesystem::path> Import(const std::vector<std::string>& files, const std::filesystem::path& folder);
	// Moves assets into another folder of the project (drag and drop inside the browser)
	void MoveInto(const std::filesystem::path& folder, const std::vector<std::filesystem::path>& items);
	// Copies (or moves) items into the folder, renaming them when the name is taken
	void PasteInto(const std::filesystem::path& folder, const std::vector<std::filesystem::path>& items, bool move);

	// Opens the system file explorer on a folder, or with a file selected
	void ShowInExplorer(const std::filesystem::path& path, bool selectFile);
	// Opens a file with the application the system has for it
	void OpenWithSystem(const std::filesystem::path& path);
	// A file that a message names (its path, or only its name if it is in the project), at its line
	void OpenSource(const std::string& file, int line);
	// Scripts, plugins and shaders: in Visual Studio with the solution of the project, else with the application that
	// the system has for them
	void OpenCode(const std::filesystem::path& path, int line = 0);

}
