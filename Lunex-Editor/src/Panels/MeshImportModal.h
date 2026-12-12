/**
 * @file MeshImportModal.h
 * @brief The dialog that turns a model file (.fbx, .gltf, .obj...) into a mesh asset (.lumesh),
 * or imports a mesh asset again with other settings.
 *
 * It shows what the file holds before anything is imported (meshes, triangles, size, materials,
 * images that are missing, animations, skeleton) and the settings that are applied: transform
 * (scale with unit presets, rotation, offset), geometry processing, materials and physics. The
 * asset goes to a folder of the project; an asset already there is replaced and keeps its ID.
 */

#pragma once

#include "Core/Core.h"
#include "Assets/Mesh/MeshAsset.h"
#include "Assets/Mesh/MeshImporter.h"
#include "Resources/Mesh/ModelSummary.h"

#include <filesystem>
#include <functional>
#include <string>

namespace Lunex {

	class MeshImportModal {
	public:
		// `placeInScene`: the user wants an entity with the new mesh in the edited scene
		using OnImportCallback = std::function<void(const MeshImportResult& result, bool placeInScene)>;

		// A model file, with default settings. `assetDirectory`: the project's assets folder
		void Open(const std::filesystem::path& sourcePath, const std::filesystem::path& assetDirectory, bool placeInScene);
		// A mesh asset (.lumesh): its source again, starting from the settings it was imported with
		void OpenReimport(const std::filesystem::path& meshAssetPath);
		void Close();
		bool IsOpen() const { return m_IsOpen; }

		void OnImGuiRender();

		void SetOnImportCallback(OnImportCallback callback) { m_OnImportCallback = std::move(callback); }

	private:
		void OpenWith(const std::filesystem::path& sourcePath, const std::filesystem::path& outputPath);

		void DrawSummary();
		void DrawDestination();
		void DrawTransform();
		void DrawGeometry();
		void DrawMaterialsAndPhysics();
		void DrawFooter();

		std::filesystem::path OutputPath() const;
		void Import();

	private:
		bool m_IsOpen = false;
		bool m_Reimport = false;

		std::filesystem::path m_SourcePath;
		std::filesystem::path m_AssetDirectory;
		std::filesystem::path m_Folder;     // where the .lumesh goes
		std::string m_Name;                 // its file name, without extension
		bool m_PlaceInScene = true;

		MeshImportSettings m_Settings;
		ModelSummary m_Summary;

		int m_ImportCountdown = 0;          // frames until the import runs: the dialog shows "Importing" first
		std::string m_Error;

		OnImportCallback m_OnImportCallback;
	};

} // namespace Lunex
