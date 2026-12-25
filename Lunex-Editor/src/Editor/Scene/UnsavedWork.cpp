#include "stpch.h"
#include "UnsavedWork.h"

#include "SceneSession.h"
#include "Core/Input.h"
#include "Project/Project.h"

#include <imgui.h>

namespace Lunex {

	namespace fs = std::filesystem;

	namespace {
		constexpr const char* kUnsavedDialog = "Unsaved changes";
		constexpr const char* kRecoveryDialog = "Recover autosave";

		std::string SceneName(const fs::path& scene) {
			return scene.empty() ? std::string("Untitled") : scene.stem().string();
		}

		void CenterNextDialog() {
			ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
		}
	}

	fs::path UnsavedWork::AutosaveFile(const fs::path& scene) {
		const auto project = Project::GetActive();
		if (!project || project->GetProjectPath().empty()) return {};
		// Cache: generated data, outside the assets (not listed, not exported, ignored by git)
		const fs::path folder = project->GetProjectDirectory() / "Cache" / "Autosave";
		if (scene.empty()) return folder / "Untitled.lunex";
		std::error_code error;
		const fs::path relative = fs::relative(scene, project->GetAssetDirectory(), error);
		if (!error && !relative.empty() && *relative.begin() != "..") return folder / relative;
		// A scene outside the assets: its whole path tells it apart
		const size_t hash = std::hash<std::string>{}(fs::absolute(scene, error).lexically_normal().generic_string());
		return folder / "External" / (std::to_string(hash) + "_" + scene.filename().string());
	}

	void UnsavedWork::RemoveAutosave(const fs::path& scene) const {
		if (!m_Recovers) return;
		const fs::path autosave = AutosaveFile(scene);
		std::error_code error;
		if (!autosave.empty()) fs::remove(autosave, error);
	}

	// ------------------------------------------------------------------------
	// Before the scene is thrown away
	// ------------------------------------------------------------------------

	void UnsavedWork::Guard(std::function<void()> discard, std::function<void()> cancelled) {
		if (m_Discard) {   // one question at a time
			if (cancelled) cancelled();
			return;
		}
		if (m_Asks) m_Scenes.FlushChanges();
		if (!m_Asks || !m_Scenes.IsModified()) {
			discard();
			return;
		}
		m_Discard = std::move(discard);
		m_Cancelled = std::move(cancelled);
		Input::SetCursorLocked(false);   // a running game may hold it
	}

	void UnsavedWork::DrawUnsavedDialog() {
		if (!m_Discard) return;
		if (!ImGui::IsPopupOpen(kUnsavedDialog)) ImGui::OpenPopup(kUnsavedDialog);
		CenterNextDialog();
		if (!ImGui::BeginPopupModal(kUnsavedDialog, nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) return;

		ImGui::Text("The scene \"%s\" has unsaved changes.", SceneName(m_Scenes.Path()).c_str());
		ImGui::Spacing();
		const ImVec2 size(110.0f, 0.0f);
		const bool save = ImGui::Button("Save", size);
		ImGui::SameLine();
		const bool discard = ImGui::Button("Don't save", size);
		ImGui::SameLine();
		const bool cancel = ImGui::Button("Cancel", size) || ImGui::IsKeyPressed(ImGuiKey_Escape);
		if (save || discard || cancel) ImGui::CloseCurrentPopup();
		ImGui::EndPopup();
		if (!save && !discard && !cancel) return;

		// Taken out first: what they do may ask again
		const std::function<void()> run = std::move(m_Discard), cancelled = std::move(m_Cancelled);
		m_Discard = {};
		m_Cancelled = {};
		// Not saved (Save As cancelled, the file could not be written): nothing is discarded
		if (cancel || (save && !m_Scenes.Save())) {
			if (cancelled) cancelled();
			return;
		}
		if (discard) RemoveAutosave(m_Scenes.Path());
		run();
	}

	// ------------------------------------------------------------------------
	// Autosave and recovery
	// ------------------------------------------------------------------------

	void UnsavedWork::OnSceneSaved(const fs::path& previous) {
		RemoveAutosave(previous);
		RemoveAutosave(m_Scenes.Path());
		m_Timer = 0.0f;
	}

	void UnsavedWork::Update(float deltaSeconds, bool idle) {
		if (!m_Recovers) return;
		m_Timer += deltaSeconds;
		if (m_Timer < m_AutosaveSeconds || !idle || IsAsking() || !m_Scenes.IsEditing()) return;
		m_Timer = 0.0f;
		m_Scenes.FlushChanges();
		if (!m_Scenes.IsModified()) return;
		const fs::path autosave = AutosaveFile(m_Scenes.Path());
		if (autosave.empty()) return;
		std::error_code error;
		fs::create_directories(autosave.parent_path(), error);
		if (error || !m_Scenes.SaveTo(autosave)) LNX_LOG_WARN("Autosave failed: {0}", autosave.string());
		else LNX_LOG_INFO("Autosaved to {0}", autosave.string());
	}

	void UnsavedWork::OfferRecovery() {
		const bool scene = m_CheckScene, untitled = m_CheckUntitled;
		m_CheckScene = m_CheckUntitled = false;
		if (!m_Recovers) return;

		// The autosave of the opened scene, if the scene was not written after it
		const fs::path& path = m_Scenes.Path();
		std::error_code error;
		if (scene && !path.empty()) {
			const fs::path autosave = AutosaveFile(path);
			if (!autosave.empty() && fs::exists(autosave, error)) {
				const auto saved = fs::last_write_time(path, error);
				if (error || fs::last_write_time(autosave, error) > saved) {
					m_Autosave = autosave;
					m_Original = path;
					return;
				}
			}
		}
		// A scene that never had a file
		if (untitled) {
			const fs::path autosave = AutosaveFile({});
			if (!autosave.empty() && fs::exists(autosave, error)) {
				m_Autosave = autosave;
				m_Original.clear();
			}
		}
	}

	void UnsavedWork::DrawRecoveryDialog() {
		if (m_Autosave.empty()) return;
		if (!ImGui::IsPopupOpen(kRecoveryDialog)) ImGui::OpenPopup(kRecoveryDialog);
		CenterNextDialog();
		if (!ImGui::BeginPopupModal(kRecoveryDialog, nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) return;

		ImGui::Text("There is an autosave of \"%s\" with changes that were never saved.", SceneName(m_Original).c_str());
		ImGui::TextDisabled("Recovering does not write the scene until you save it.");
		ImGui::Spacing();
		const ImVec2 size(110.0f, 0.0f);
		const bool recover = ImGui::Button("Recover", size);
		ImGui::SameLine();
		const bool discard = ImGui::Button("Discard", size);
		if (recover || discard) ImGui::CloseCurrentPopup();
		ImGui::EndPopup();
		if (!recover && !discard) return;

		const fs::path autosave = std::move(m_Autosave), original = std::move(m_Original);
		m_Autosave.clear();
		m_Original.clear();
		std::error_code error;
		if (discard) {
			fs::remove(autosave, error);
			return;
		}
		// Kept until the scene is saved
		if (!m_Scenes.Open(autosave)) return;
		m_Scenes.SetPath(original);
		m_Scenes.MarkModified();
		m_CheckScene = false;   // Open asked for it again
	}

	void UnsavedWork::OnImGuiRender() {
		if (!IsAsking() && (m_CheckScene || m_CheckUntitled)) OfferRecovery();
		DrawUnsavedDialog();
		DrawRecoveryDialog();
	}

}
