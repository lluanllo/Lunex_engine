/**
 * @file MeshImportModal.h
 * @brief The dialog that turns model files (.fbx, .gltf, .obj...) into mesh assets (.lumesh), or
 * imports a mesh asset again with other settings.
 *
 * It shows what each file holds before anything is imported: the model in 3D with its size, counts,
 * materials, images that are missing, animations. Each file has its own settings: transform (units,
 * rotation, offset), geometry, materials and physics. The asset goes to a folder of the project; an
 * asset already there is replaced and keeps its ID.
 *
 * Files are read on a worker, one at a time. "Import" closes the dialog: the editor goes on while a
 * note in the corner says how far it is.
 */

#pragma once

#include "Core/Core.h"
#include "Core/JobSystem/JobSystem.h"
#include "Assets/Mesh/MeshAsset.h"
#include "Assets/Mesh/MeshImporter.h"
#include "ModelPreview.h"
#include "Resources/Mesh/ModelData.h"
#include "Resources/Mesh/ModelSummary.h"

#include <deque>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace Lunex {

	class MeshImportModal {
	public:
		// `placeInScene`: the user wants an entity with the new mesh in the edited scene
		using OnImportCallback = std::function<void(const MeshImportResult& result, bool placeInScene)>;

		// Model files, with default settings. `assetDirectory`: the project's assets folder
		void Open(const std::vector<std::filesystem::path>& sources, const std::filesystem::path& assetDirectory, bool placeInScene);
		void Open(const std::filesystem::path& source, const std::filesystem::path& assetDirectory, bool placeInScene) {
			Open(std::vector<std::filesystem::path>{ source }, assetDirectory, placeInScene);
		}
		// A mesh asset (.lumesh): its source again, starting from the settings it was imported with
		void OpenReimport(const std::filesystem::path& meshAssetPath);
		void Close();
		bool IsOpen() const { return m_IsOpen; }
		// Models made since the queue was empty, with the one of the callback
		size_t GetImportedCount() const { return m_Imported; }
		bool IsImporting() const { return !m_Queue.empty(); }

		void OnImGuiRender();

		void SetOnImportCallback(OnImportCallback callback) { m_OnImportCallback = std::move(callback); }

	private:
		struct File {
			std::filesystem::path Source;
			std::filesystem::path Folder;   // where the .lumesh goes
			std::string Name;               // its file name, without extension
			bool Chosen = true;             // to be imported
			bool Place = true;
			bool Outside = false;           // the model file is not in the project
			bool Copy = false;              // copied into it first
			MeshImportSettings Settings;
			ModelSummary Summary;
			bool Known = false;             // Summary is read
			std::string Error;

			std::filesystem::path Output() const { return Folder / (Name + ".lumesh"); }
			bool Ready() const;
			bool CopyPending() const { return Outside && Copy; }
		};
		struct Copied { std::filesystem::path Source; std::string Error; };
		// What the worker is doing
		struct Reading {
			enum class Kind { Summary, Preview, Copy, Import };
			Kind What = Kind::Summary;
			Ref<File> Of;
			Ref<ModelSummary> Summary;
			Ref<Ref<ModelData>> Data;
			Ref<Copied> Moved;
			std::filesystem::path Shown;   // preview: a copy it was read from
			MeshImportSettings Settings;
			Ref<JobCounter> Pending;
		};

		Ref<File> Current() const { return m_Selected < m_Files.size() ? m_Files[m_Selected] : nullptr; }
		void Add(const std::filesystem::path& source, const std::filesystem::path& output);
		void Select(size_t index);

		// The worker: one file at a time (two readers of a model at once are not allowed)
		void UpdateReading();
		void FinishReading();
		void StartReading(Reading::Kind what, const Ref<File>& file, const MeshImportSettings& settings);
		void ShowPreview(const Ref<File>& file, const std::filesystem::path& source, Ref<ModelData> data);

		void DrawFiles();
		void DrawModel(const ImVec2& size);
		void DrawContents();
		void DrawSettings();
		void DrawUnitHint(File& file);
		void DrawFooter();
		void DrawProgress();

		void Import();
		void FinishImport(File& file, Ref<ModelData> data, const std::string& error);

	private:
		bool m_IsOpen = false;
		bool m_Reimport = false;
		std::filesystem::path m_AssetDirectory;
		std::vector<Ref<File>> m_Files;
		size_t m_Selected = 0;

		Reading m_Reading;                     // Of: null when nothing is being read
		ModelPreview m_Preview;
		Ref<File> m_Previewed;                 // the file in m_Preview (or that could not be shown)
		MeshImportSettings m_PreviewSettings;  // it was read with these

		std::deque<Ref<File>> m_Queue;         // being imported, the first one now
		size_t m_QueueSize = 0;                // when it started
		size_t m_Imported = 0;
		std::vector<std::string> m_Failures;
		float m_NoteTime = 0.0f;               // seconds the last note stays

		OnImportCallback m_OnImportCallback;
	};

} // namespace Lunex
