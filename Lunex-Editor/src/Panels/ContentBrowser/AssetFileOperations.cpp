#include "stpch.h"
#include "AssetFileOperations.h"
#include "AssetFileTypes.h"
#include "AssetTemplates.h"
#include "RecycleBin.h"
#include "ContentBrowserPayload.h"

#include "Assets/Core/AssetIdentity.h"
#include "Assets/Materials/MaterialRegistry.h"
#include "Assets/Materials/MaterialGraph.h"
#include "Assets/Materials/MaterialExpressionNodes.h"
#include "UI/Controls/PropertyFields.h"
#include "Assets/Mesh/MeshAsset.h"
#include "Audio/AudioAsset.h"
#include "Audio/AudioEngine.h"
#include "Scripting/Blueprint/Blueprint.h"
#include "Geometry/Asset/GeometryNodesAsset.h"
#include "Editor/Code/VisualStudio.h"
#include "Project/ProjectManager.h"
#include "Core/UUID.h"
#include "Editor/Scene/SceneSession.h"
#include "Scene/World/World.h"
#include "Scene/SceneSerializer.h"

#include <algorithm>
#include <fstream>

#include <Windows.h>
#include <shellapi.h>

namespace Lunex::AssetFiles {

	namespace fs = std::filesystem;

	namespace {
		bool WriteText(const fs::path& path, const std::string& text) {
			std::ofstream file(path);
			if (!file) {
				LNX_LOG_ERROR("Failed to write {0}", path.string());
				return false;
			}
			file << text;
			return true;
		}

		// Stem and extension of a file or folder ("a.tar" -> "a", ".tar"; folder -> name, "")
		void SplitName(const fs::path& path, std::string& stem, std::string& extension) {
			if (fs::is_directory(path)) {
				stem = path.filename().string();
				extension.clear();
			}
			else {
				stem = path.stem().string();
				extension = path.extension().string();
			}
		}

		// A copy is another asset: those that store an ID get a new one
		void CopyItem(const fs::path& from, const fs::path& to) {
			if (fs::is_directory(from)) fs::copy(from, to, fs::copy_options::recursive);
			else fs::copy_file(from, to);
			GiveNewAssetIDs(to);
		}
	}

	fs::path UniquePath(const fs::path& folder, const std::string& stem, const std::string& extension, NumberStyle style) {
		fs::path path = folder / (stem + extension);
		for (int n = 2; fs::exists(path); n++) {
			const std::string number = style == NumberStyle::Appended ? std::to_string(n) : " (" + std::to_string(n) + ")";
			path = folder / (stem + number + extension);
		}
		return path;
	}

	// ------------------------------------------------------------------------
	// Create
	// ------------------------------------------------------------------------

	fs::path CreateFolder(const fs::path& parent, const std::string& name) {
		if (name.empty()) return {};
		const fs::path path = parent / name;
		std::error_code error;
		if (fs::exists(path) || !fs::create_directory(path, error)) {
			LNX_LOG_WARN("Could not create folder {0}", path.string());
			return {};
		}
		LNX_LOG_INFO("Created folder: {0}", path.string());
		return path;
	}

	fs::path CreateScene(const fs::path& folder) {
		const fs::path path = UniquePath(folder, "NewScene", ".lunex");
		// A scene file holds the World: the one of the open scene comes back after writing the starter's
		World& world = World::Get();
		const std::string open = world.GetGraph()->ToText();
		const bool shown = world.IsEnabled();
		world.SetStarterSky();
		const bool written = SceneSerializer(SceneSession::MakeStarter()).Serialize(path.string());
		world.GetGraph()->FromText(open);
		world.SetEnabled(shown);
		if (!written) return {};
		LNX_LOG_INFO("Created new scene: {0}", path.string());
		return path;
	}

	fs::path CreateScript(const fs::path& folder) {
		const fs::path path = UniquePath(folder, "NewScript", ".cpp");
		if (!WriteText(path, AssetTemplates::Script(path.stem().string()))) return {};
		LNX_LOG_INFO("Created new script: {0}", path.string());
		return path;
	}

	fs::path CreateMaterial(const fs::path& folder) {
		const fs::path path = UniquePath(folder, "NewMaterial", ".lumat");
		if (!WriteText(path, AssetTemplates::Material(path.stem().string(), static_cast<uint64_t>(UUID())))) return {};
		LNX_LOG_INFO("Created new material: {0}", path.string());
		return path;
	}

	fs::path CreateMaterialFromShader(const fs::path& shader) {
		const fs::path path = UniquePath(shader.parent_path(), shader.stem().string(), ".lumat");
		auto material = CreateRef<MaterialAsset>(path.stem().string());
		auto graph = std::make_shared<Graph::NodeGraph>(&MaterialGraph::GetRegistry());
		const Graph::ID output = graph->AddNode(MaterialGraph::MaterialOutput, { 380.0f, 0.0f })->NodeID;
		Graph::Node* file = graph->AddNode(MaterialGraph::ShaderFileNode, { 60.0f, 0.0f });
		file->Properties["Path"] = UI::StoredAssetPath(shader);
		graph->SyncSockets(*file);
		graph->Connect(file->FindOutput("BSDF")->PinID, graph->FindNode(output)->FindInput("Surface")->PinID);
		material->SetNodeGraph(graph);
		material->SetUseNodeGraph(true);
		if (!material->SaveToFile(path)) return {};
		LNX_LOG_INFO("Created new material: {0}", path.string());
		return path;
	}

	fs::path CreateBlueprint(const fs::path& folder) {
		const fs::path path = UniquePath(folder, "NewBlueprint", ".lublueprint");
		Blueprint::BlueprintAsset::CreateNew(path);
		return path;
	}

	fs::path CreateGeometryNodes(const fs::path& folder) {
		const fs::path path = UniquePath(folder, "NewGeometryNodes", GeometryNodes::kAssetExtension);
		GeometryNodes::GeometryNodesAsset::CreateNew(path);
		return path;
	}

	fs::path CreateAudioAsset(const fs::path& folder) {
		const fs::path path = UniquePath(folder, "NewAudio", ".luaudio");
		AudioAsset::CreateNew(path);
		AudioEngine::RefreshEvents();
		return path;
	}

	fs::path CreatePrefabFromMesh(const fs::path& meshAssetPath, const fs::path& prefabFolder) {
		auto meshAsset = MeshAsset::LoadFromFile(meshAssetPath);
		if (!meshAsset) {
			LNX_LOG_ERROR("Failed to load mesh asset: {0}", meshAssetPath.string());
			return {};
		}

		std::error_code error;
		fs::create_directories(prefabFolder, error);

		AssetTemplates::PrefabFromMesh prefab;
		prefab.MeshName = meshAssetPath.stem().string();
		const fs::path path = UniquePath(prefabFolder, prefab.MeshName, ".luprefab");
		prefab.Name = path.stem().string();
		prefab.MeshID = static_cast<uint64_t>(meshAsset->GetID());
		prefab.PrefabID = static_cast<uint64_t>(UUID());
		prefab.EntityID = static_cast<uint64_t>(UUID());
		// Prefab loading resolves mesh paths against g_AssetPath
		prefab.MeshPath = fs::relative(meshAssetPath, g_AssetPath).string();
		std::replace(prefab.MeshPath.begin(), prefab.MeshPath.end(), '\\', '/');

		if (!WriteText(path, AssetTemplates::Prefab(prefab))) return {};
		LNX_LOG_INFO("Created prefab '{0}' from mesh '{1}'", prefab.Name, prefab.MeshName);
		return path;
	}

	// ------------------------------------------------------------------------
	// Edit
	// ------------------------------------------------------------------------

	bool Delete(const fs::path& path) {
		std::string error;
		if (!RecycleBin::Move(path, error)) {
			LNX_LOG_ERROR("Not deleted: {0}: {1}", path.string(), error);
			return false;
		}
		LNX_LOG_INFO("Moved to the recycle bin: {0}", path.string());
		ProjectManager::RefreshAssetDatabase();
		return true;
	}

	fs::path Rename(const fs::path& path, const std::string& newName) {
		if (newName.empty()) return {};
		const fs::path newPath = path.parent_path() / newName;
		if (newPath == path) return {};
		std::error_code same;
		if (fs::exists(newPath) && !fs::equivalent(path, newPath, same)) {   // (only its capitals change)
			LNX_LOG_WARN("Item with name {0} already exists", newName);
			return {};
		}
		try {
			if (AssetFileTypes::Extension(path) == ".lumat") {
				// The material keeps its ID; its name and file follow the new name
				auto material = MaterialRegistry::Get().LoadMaterial(path);
				if (!material) {
					LNX_LOG_ERROR("Failed to load material for renaming: {0}", path.string());
					return {};
				}
				material->SetName(newPath.stem().string());
				material->SetPath(newPath);
				if (!material->SaveToFile(newPath)) {
					LNX_LOG_ERROR("Failed to save material with new name: {0}", newName);
					return {};
				}
				fs::remove(path);
				MaterialRegistry::Get().ReloadMaterial(material->GetID());
			}
			else {
				fs::rename(path, newPath);
			}
			LNX_LOG_INFO("Renamed {0} to {1}", path.filename().string(), newName);
			ProjectManager::RefreshAssetDatabase();
			return newPath;
		}
		catch (const std::exception& e) {
			LNX_LOG_ERROR("Failed to rename {0}: {1}", path.string(), e.what());
			return {};
		}
	}

	fs::path NameNew(const fs::path& path, const std::string& newName) {
		const fs::path named = Rename(path, newName);
		if (named.empty()) return {};
		const std::string extension = AssetFileTypes::Extension(named);
		if (extension == ".cpp") WriteText(named, AssetTemplates::Script(named.stem().string()));   // its class
		else if (extension == ".luaudio") AudioEngine::RefreshEvents();
		return named;
	}

	bool IsValidName(const std::string& name) {
		return !name.empty() && name.find_first_of("\\/:*?\"<>|") == std::string::npos && name.back() != '.' && name.back() != ' ' && name.front() != ' ';
	}

	fs::path Duplicate(const fs::path& path) {
		try {
			std::string stem, extension;
			SplitName(path, stem, extension);
			const fs::path copy = UniquePath(path.parent_path(), stem + " - Copy", extension, NumberStyle::Parenthesized);
			CopyItem(path, copy);
			LNX_LOG_INFO("Duplicated {0} as {1}", path.filename().string(), copy.filename().string());
			ProjectManager::RefreshAssetDatabase();
			return copy;
		}
		catch (const std::exception& e) {
			LNX_LOG_ERROR("Failed to duplicate {0}: {1}", path.filename().string(), e.what());
			return {};
		}
	}

	// ------------------------------------------------------------------------
	// Transfer
	// ------------------------------------------------------------------------

	std::vector<fs::path> Import(const std::vector<std::string>& files, const fs::path& folder) {
		std::vector<fs::path> copied;
		for (const auto& file : files) {
			try {
				const fs::path source(file);
				const fs::path target = folder / source.filename();
				if (fs::exists(target)) {
					LNX_LOG_WARN("File {0} already exists in {1}", source.filename().string(), folder.filename().string());
					continue;
				}
				fs::copy(source, target, fs::copy_options::recursive);
				copied.push_back(target);
				LNX_LOG_INFO("Imported {0} to {1}", source.filename().string(), folder.filename().string());
			}
			catch (const std::exception& e) {
				LNX_LOG_ERROR("Failed to import {0}: {1}", file, e.what());
			}
		}
		ProjectManager::RefreshAssetDatabase();
		return copied;
	}

	void MoveInto(const fs::path& folder, const std::vector<fs::path>& items) {
		bool moved = false;
		for (const auto& item : items) {
			const fs::path target = folder / item.filename();
			// A folder into itself or into one of its children
			std::error_code error;
			const fs::path rel = fs::relative(folder, item, error);
			const bool intoItself = !rel.empty() && *rel.begin() != "..";
			if (item == target || intoItself || fs::exists(target)) continue;
			try {
				fs::rename(item, target);
				moved = true;
				LNX_LOG_INFO("Moved {0} to {1}", item.filename().string(), folder.filename().string());
			}
			catch (const std::exception& e) {
				LNX_LOG_ERROR("Failed to move {0}: {1}", item.filename().string(), e.what());
			}
		}
		if (moved) ProjectManager::RefreshAssetDatabase();
	}

	void PasteInto(const fs::path& folder, const std::vector<fs::path>& items, bool move) {
		for (const auto& item : items) {
			try {
				std::string stem, extension;
				SplitName(item, stem, extension);
				const fs::path target = UniquePath(folder, stem, extension, NumberStyle::Parenthesized);
				if (move) fs::rename(item, target);
				else CopyItem(item, target);
				LNX_LOG_INFO("{0} {1} to {2}", move ? "Moved" : "Copied", item.filename().string(), target.filename().string());
			}
			catch (const std::exception& e) {
				LNX_LOG_ERROR("Failed to paste {0}: {1}", item.filename().string(), e.what());
			}
		}
		ProjectManager::RefreshAssetDatabase();
	}

	// ------------------------------------------------------------------------
	// System
	// ------------------------------------------------------------------------

	void ShowInExplorer(const fs::path& path, bool selectFile) {
		std::wstring native = path.wstring();
		std::replace(native.begin(), native.end(), L'/', L'\\');
		if (selectFile) ShellExecuteW(nullptr, L"open", L"explorer.exe", (L"/select,\"" + native + L"\"").c_str(), nullptr, SW_SHOWNORMAL);
		else ShellExecuteW(nullptr, L"open", native.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
	}

	void OpenSource(const std::string& file, int line) {
		fs::path path = file;
		std::error_code error;
		if (!path.is_absolute() || !fs::exists(path, error)) {
			// Only its name is known: the one of the project
			const fs::path name = path.filename();
			path.clear();
			for (auto it = fs::recursive_directory_iterator(Project::GetActiveAssetDirectory(), fs::directory_options::skip_permission_denied, error); it != fs::recursive_directory_iterator(); it.increment(error)) {
				if (error) break;
				if (it->path().filename() == name) { path = it->path(); break; }
			}
			if (path.empty()) { LNX_LOG_WARN("{0} is not in the project", file); return; }
		}
		OpenCode(path, line);
	}

	void OpenCode(const fs::path& path, int line) {
		if (!VisualStudio::Open(path, line)) OpenWithSystem(path);
	}

	void OpenWithSystem(const fs::path& path) {
		if (reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", path.wstring().c_str(), nullptr, nullptr, SW_SHOWNORMAL)) <= 32)
			LNX_LOG_WARN("Nothing on this computer opens {0}", path.filename().string());
	}

}
