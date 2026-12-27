#include "stpch.h"
#include "UnsavedWork.h"

#include "SceneSession.h"
#include "Core/Input.h"
#include "Project/Project.h"
#include "Panels/ContentBrowser/AssetFileTypes.h"
#include "UI/Components/MessageDialog.h"
#include "UI/Controls/UIInput.h"
#include "UI/Controls/UIText.h"

#include <imgui.h>

namespace Lunex {

	namespace fs = std::filesystem;

	namespace {
		constexpr const char* kUnsavedDialog = "Unsaved changes";
		constexpr const char* kRecoveryDialog = "Recover autosave";
		constexpr const char* kDocumentsDialog = "Recover documents";

		std::string SceneName(const fs::path& scene) {
			return scene.empty() ? std::string("Untitled") : scene.stem().string();
		}

		ImU32 SceneColor() { return AssetFileTypes::TypeOf("scene.lunex").Color.ToImU32(); }

		std::string LastSaved(const fs::path& scene) {
			std::error_code error;
			const auto time = scene.empty() ? fs::file_time_type{} : fs::last_write_time(scene, error);
			if (scene.empty() || error) return "Never saved";
			return "Last saved " + UI::TimeAgo(time);
		}

		DocumentRecovery Copies() {
			const auto project = Project::GetActive();
			if (!project || project->GetProjectPath().empty()) return { {}, {} };
			return { project->GetProjectDirectory(), project->GetAssetDirectory() };
		}

		// A list of files with a box each. `rows` draws them with FileRow
		void FileList(size_t count, const std::function<void()>& rows) {
			const float line = ImGui::GetFrameHeight() + 2.0f;
			const float height = line * static_cast<float>(std::min<size_t>(count, 8)) + 10.0f;
			ImGui::PushStyleColor(ImGuiCol_ChildBg, UI::Colors::BgDark().ToImVec4());
			ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 5.0f);
			ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f, 6.0f));
			ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.0f, 2.0f));
			ImGui::BeginChild("##Files", ImVec2(0.0f, height), ImGuiChildFlags_AlwaysUseWindowPadding);
			rows();
			ImGui::EndChild();
			ImGui::PopStyleVar(3);
			ImGui::PopStyleColor();
		}

		// `note`: at the right (empty: what kind of file it is)
		void FileRow(int id, const fs::path& file, const std::string& name, bool& chosen, const std::string& note = {}) {
			const AssetFileTypes::AssetType& type = AssetFileTypes::TypeOf(file.empty() ? fs::path("scene.lunex") : file);
			ImGui::PushID(id);
			UI::Checkbox("##chosen", chosen);
			ImGui::SameLine(0.0f, 10.0f);
			const float size = ImGui::GetTextLineHeight();
			const ImVec2 at = ImGui::GetCursorScreenPos();
			UI::DrawIcon(ImGui::GetWindowDrawList(), type.Icon, ImVec2(at.x, at.y + (ImGui::GetFrameHeight() - size) * 0.5f), size, type.Color.ToImU32());
			ImGui::Dummy(ImVec2(size, size));
			ImGui::SameLine(0.0f, 8.0f);
			ImGui::AlignTextToFramePadding();
			if (ImGui::Selectable(name.c_str(), false, ImGuiSelectableFlags_NoAutoClosePopups)) chosen = !chosen;
			if (ImGui::IsItemHovered() && !file.empty()) ImGui::SetTooltip("%s", file.string().c_str());
			const std::string right = note.empty() ? std::string(type.Label) : note;
			ImGui::SameLine(ImGui::GetWindowContentRegionMax().x - ImGui::CalcTextSize(right.c_str()).x);
			ImGui::TextDisabled("%s", right.c_str());
			ImGui::PopID();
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

	void UnsavedWork::Guard(std::function<void()> discard, std::function<void()> cancelled, Scope scope) {
		if (m_Discard || m_Saving) {   // one question at a time
			if (cancelled) cancelled();
			return;
		}
		m_Files.clear();
		if (m_Asks) {
			m_Scenes.FlushChanges();
			if (scope == Scope::Everything && Documents)
				for (OpenDocument& document : Documents()) if (document.Changed) m_Files.push_back({ std::move(document) });
		}
		m_AboutScene = m_SaveScene = m_Asks && m_Scenes.IsModified();
		if (!m_AboutScene && m_Files.empty()) {
			discard();
			return;
		}
		m_Discard = std::move(discard);
		m_Cancelled = std::move(cancelled);
		Input::SetCursorLocked(false);   // a running game may hold it
	}

	void UnsavedWork::SaveAll() {
		if (Documents)
			for (const OpenDocument& document : Documents())
				if (document.Changed && !document.Save()) LNX_LOG_ERROR("Could not save {0}", document.File.string());
		m_Scenes.FlushChanges();
		if (m_Scenes.IsModified()) m_Scenes.Save();
	}

	void UnsavedWork::CloseDocuments() {
		if (!Documents) return;
		for (const OpenDocument& document : Documents())
			if (!document.Changed) document.Close();
	}

	bool UnsavedWork::SaveDocuments() {
		bool saved = true;
		for (const File& file : m_Files) {
			if (!file.Chosen || file.Document.Save()) continue;
			LNX_LOG_ERROR("Could not save {0}", file.Document.File.string());
			saved = false;
		}
		return saved;
	}

	// A row for each file, with a box: what is written if the answer is Save
	void UnsavedWork::DrawFiles() {
		FileList(m_Files.size() + (m_AboutScene ? 1 : 0), [this] {
			if (m_AboutScene) FileRow(-1, m_Scenes.Path(), SceneName(m_Scenes.Path()), m_SaveScene);
			for (size_t i = 0; i < m_Files.size(); i++)
				FileRow(static_cast<int>(i), m_Files[i].Document.File, m_Files[i].Document.File.stem().string(), m_Files[i].Chosen);
		});
	}

	void UnsavedWork::DrawUnsavedDialog() {
		if (!m_Discard) return;
		static constexpr UI::DialogButton kButtons[] = {
			{ "Save", UI::DialogButton::Primary }, { "Don't save", UI::DialogButton::Danger }, { "Cancel", UI::DialogButton::Plain } };
		int pressed = -1;
		if (m_Files.empty())
			pressed = UI::DrawMessageDialog(kUnsavedDialog, UI::Icon::AssetScene, SceneColor(), kUnsavedDialog,
				"The scene \"" + SceneName(m_Scenes.Path()) + "\" has unsaved changes.", LastSaved(m_Scenes.Path()), kButtons);
		else {
			const size_t count = m_Files.size() + (m_AboutScene ? 1 : 0);
			pressed = UI::DrawMessageDialog(kUnsavedDialog, UI::Icon::Save, UI::Colors::Primary().ToImU32(), kUnsavedDialog,
				count == 1 ? "A file has changes that are not saved." : std::to_string(count) + " files have changes that are not saved.",
				"Save writes the ones with a mark. The changes of the others are lost.", kButtons, [this] { DrawFiles(); });
		}
		if (pressed < 0) return;
		const bool save = pressed == 0, cancel = pressed == 2;

		// Taken out first: what they do may ask again
		const std::function<void()> run = std::move(m_Discard), cancelled = std::move(m_Cancelled);
		m_Discard = {};
		m_Cancelled = {};
		// Not saved (Save As cancelled, a file could not be written): nothing is discarded
		if (cancel || (save && !SaveDocuments())) {
			m_Files.clear();
			if (cancelled) cancelled();
			return;
		}
		if (!save) for (File& file : m_Files) file.Chosen = false;
		const auto finish = [this, run](bool sceneSaved) {
			for (const File& file : m_Files) {   // saved or thrown away: there is nothing to recover
				if (m_Recovers) Copies().Drop(file.Document.File);
				if (!file.Chosen) file.Document.Close();
			}
			m_Files.clear();
			if (m_AboutScene && !sceneSaved) RemoveAutosave(m_Scenes.Path());
			run();
		};
		if (save && m_AboutScene && m_SaveScene) {
			// A scene without a file asks for one first: nothing else is asked meanwhile
			m_Saving = true;
			m_Scenes.Save([this, finish, cancelled](bool saved) {
				m_Saving = false;
				if (saved) finish(true);
				else { m_Files.clear(); if (cancelled) cancelled(); }
			});
			return;
		}
		finish(false);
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
		m_DocumentsTimer += deltaSeconds;
		if (m_DocumentsTimer >= m_AutosaveSeconds && idle && !IsAsking()) {   // (also while the game plays)
			m_DocumentsTimer = 0.0f;
			KeepDocuments();
		}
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

	void UnsavedWork::KeepDocuments() {
		if (!Documents) return;
		const DocumentRecovery copies = Copies();
		for (const OpenDocument& document : Documents()) {
			if (!document.Changed) copies.Drop(document.File);
			else if (copies.CopyOf(document.File).empty()) continue;   // outside the assets
			else if (!copies.Keep(document.File, document.Text())) LNX_LOG_WARN("Autosave failed: {0}", document.File.string());
			else LNX_LOG_INFO("Autosaved a copy of {0}", document.File.filename().string());
		}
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
		static constexpr UI::DialogButton kButtons[] = { { "Recover", UI::DialogButton::Primary }, { "Discard", UI::DialogButton::Danger } };
		const int pressed = UI::DrawMessageDialog(kRecoveryDialog, UI::Icon::AssetScene, SceneColor(), kRecoveryDialog,
			"There is an autosave of \"" + SceneName(m_Original) + "\" with changes that were never saved.",
			"Recovering does not write the scene until you save it.", kButtons);
		if (pressed < 0) return;
		const bool discard = pressed == 1;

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

	void UnsavedWork::DrawLostDocumentsDialog() {
		if (m_Lost.empty()) return;
		static constexpr UI::DialogButton kButtons[] = { { "Recover", UI::DialogButton::Primary }, { "Discard", UI::DialogButton::Danger } };
		const int pressed = UI::DrawMessageDialog(kDocumentsDialog, UI::Icon::Save, UI::Colors::Primary().ToImU32(), kDocumentsDialog,
			m_Lost.size() == 1 ? "A file was being edited when the editor closed, and it was not saved." :
				std::to_string(m_Lost.size()) + " files were being edited when the editor closed, and they were not saved.",
			"Recover writes the changes of the ones with a mark into their files, and forgets the others. "
			"What those files had stays in Cache/AutosaveDocuments/Replaced.", kButtons, [this] {
				FileList(m_Lost.size(), [this] {
					for (size_t i = 0; i < m_Lost.size(); i++) {
						std::error_code error;
						const auto time = fs::last_write_time(m_Lost[i].Document.Copy, error);
						FileRow(static_cast<int>(i), m_Lost[i].Document.File, m_Lost[i].Document.File.stem().string(), m_Lost[i].Chosen,
							error ? std::string() : UI::TimeAgo(time));
					}
				});
			});
		if (pressed < 0) return;
		const std::vector<LostFile> lost = std::move(m_Lost);
		m_Lost.clear();
		const DocumentRecovery copies = Copies();
		std::vector<fs::path> written;
		for (const LostFile& file : lost) {
			if (pressed != 0 || !file.Chosen) copies.Drop(file.Document.File);
			else if (copies.Restore(file.Document)) {
				written.push_back(file.Document.File);
				LNX_LOG_INFO("Recovered {0}", file.Document.File.string());
			}
			else LNX_LOG_ERROR("Could not recover {0}: its copy is still in {1}", file.Document.File.string(), file.Document.Copy.string());
		}
		if (!written.empty() && OnRecovered) OnRecovered(written);
	}

	void UnsavedWork::OnImGuiRender() {
		if (!IsAsking() && m_CheckDocuments) {   // first: what is recovered may be in the scene
			m_CheckDocuments = false;
			if (m_Recovers) for (DocumentRecovery::Lost& lost : Copies().Find()) m_Lost.push_back({ std::move(lost) });
		}
		if (!IsAsking() && (m_CheckScene || m_CheckUntitled)) OfferRecovery();
		DrawUnsavedDialog();
		DrawRecoveryDialog();
		DrawLostDocumentsDialog();
	}

}
