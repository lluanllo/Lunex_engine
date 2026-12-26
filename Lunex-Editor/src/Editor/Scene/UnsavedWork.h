#pragma once

/**
 * @file UnsavedWork.h
 * @brief Keeps the user from losing the edited scene: the Save / Don't save / Cancel question
 * before it is thrown away, a periodic autosave of a modified scene into the project's
 * Cache/Autosave folder, and the offer to recover it. The user's scene file is only written
 * when the user says so.
 */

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

		// Runs `discard` now, or after the user chose Save or Don't save. Cancel: `cancelled`
		void Guard(std::function<void()> discard, std::function<void()> cancelled = {});
		// A question is on screen: editor shortcuts wait
		bool IsAsking() const { return m_Discard || m_Saving || !m_Autosave.empty(); }

		// ---- What happened to the scene ----
		void OnSceneOpened() { m_CheckScene = true; }
		void OnProjectLoaded() { m_CheckScene = m_CheckUntitled = true; }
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
		void DrawRecoveryDialog();
		void RemoveAutosave(const std::filesystem::path& scene) const;

		SceneSession& m_Scenes;
		bool m_Asks = true;
		bool m_Recovers = true;

		std::function<void()> m_Discard, m_Cancelled;   // the question being asked
		bool m_Saving = false;                          // Save chosen, the file is being asked for

		bool m_CheckScene = false, m_CheckUntitled = false;
		std::filesystem::path m_Autosave, m_Original;   // the recovery being offered

		float m_Timer = 0.0f;
		float m_AutosaveSeconds = 120.0f;
	};

}
