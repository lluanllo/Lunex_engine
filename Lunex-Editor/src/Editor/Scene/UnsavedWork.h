#pragma once

/**
 * @file UnsavedWork.h
 * @brief Keeps the user from losing the edited scene and the documents of the asset editors: the Save /
 * Don't save / Cancel question before they are thrown away, a periodic autosave of what is modified into the project's
 * Cache folder (Autosave, AutosaveDocuments), and the offer to recover it. The user's files are only written
 * when the user says so.
 */

#include "DocumentRecovery.h"
#include "OpenDocument.h"

#include <filesystem>
#include <functional>
#include <string>

namespace Lunex {

	class SceneSession;

	class UnsavedWork {
	public:
		explicit UnsavedWork(SceneSession& scenes) : m_Scenes(scenes) {}

		// Benchmark and soak runs: nothing is ever asked
		void SetAsks(bool asks) { m_Asks = asks; }
		// Automated runs (also UI tests): no autosave and no recovery offer
		void SetRecovers(bool recovers, float autosaveSeconds = 120.0f) { m_Recovers = recovers; m_AutosaveSeconds = autosaveSeconds; }

		// The documents of the asset editors
		std::function<OpenDocuments()> Documents;
		// Files that were written with what was recovered: who has them in memory reads them again
		std::function<void(const std::vector<std::filesystem::path>&)> OnRecovered;
		// What is lost: a scene is replaced, or the project (or the editor) closes, with its documents
		enum class Scope { Scene, Everything };
		// Runs `discard` now, or after the user chose Save or Don't save. Cancel: `cancelled`
		void Guard(std::function<void()> discard, std::function<void()> cancelled = {}, Scope scope = Scope::Everything);
		// The scene and every document that has changes
		void SaveAll();
		// Another project: the documents of the one before go away, except what was not saved
		void CloseDocuments();
		// A question is on screen: editor shortcuts wait
		bool IsAsking() const { return m_Discard || m_Saving || !m_Autosave.empty() || !m_Lost.empty(); }

		// ---- What happened to the scene ----
		void OnSceneOpened() { m_CheckScene = true; }
		void OnProjectLoaded() { m_CheckScene = m_CheckUntitled = m_CheckDocuments = true; }
		void OnSceneSaved(const std::filesystem::path& previous);

		// Once per frame. `idle`: no interaction is in progress
		void Update(float deltaSeconds, bool idle);
		// The dialogs; call inside the ImGui frame, after everything else
		void OnImGuiRender();

		// Where the autosave of a scene goes (empty scene path: never saved). Empty: no project
		static std::filesystem::path AutosaveFile(const std::filesystem::path& scene);

	private:
		void OfferRecovery();
		void DrawUnsavedDialog();
		void DrawFiles();
		// Saves the ones chosen; true when all of them could be written
		bool SaveDocuments();
		void DrawRecoveryDialog();
		void DrawLostDocumentsDialog();
		void KeepDocuments();
		void RemoveAutosave(const std::filesystem::path& scene) const;

		SceneSession& m_Scenes;
		bool m_Asks = true;
		bool m_Recovers = true;

		std::function<void()> m_Discard, m_Cancelled;   // the question being asked
		struct File { OpenDocument Document; bool Chosen = true; };
		std::vector<File> m_Files;                      // of the question, besides the scene
		bool m_AboutScene = false, m_SaveScene = true;
		bool m_Saving = false;                          // Save chosen, the file is being asked for

		bool m_CheckScene = false, m_CheckUntitled = false;
		std::filesystem::path m_Autosave, m_Original;   // the recovery being offered

		bool m_CheckDocuments = false;
		struct LostFile { DocumentRecovery::Lost Document; bool Chosen = true; };
		std::vector<LostFile> m_Lost;                   // of the question about the documents of last time

		float m_Timer = 0.0f, m_DocumentsTimer = 0.0f;
		float m_AutosaveSeconds = 120.0f;
	};

}
