#include "stpch.h"
#include "CloneView.h"

#include "UI/UIComponents.h"
#include "UI/UILayout.h"
#include "UI/UIWidgets.h"
#include "Utils/PlatformUtils.h"

#include <imgui.h>

#include <chrono>

namespace Lunex::UI {

	namespace {

		// The project files of a folder and of the folders in it: a repository may keep several, or the project in a subfolder
		std::vector<std::filesystem::path> FindProjects(const std::filesystem::path& folder) {
			std::vector<std::filesystem::path> found;
			std::error_code ec;
			for (std::filesystem::recursive_directory_iterator it(folder, std::filesystem::directory_options::skip_permission_denied, ec), end; it != end && !ec; it.increment(ec)) {
				const std::string name = it->path().filename().string();
				if (it->is_directory(ec) && (it.depth() >= 2 || name == ".git" || name == "Assets")) it.disable_recursion_pending();
				else if (name == "project.lunex") found.push_back(it->path());
			}
			return found;
		}

		bool Field(const char* id, std::string& value, float width, const char* hint = "") {
			char buffer[1024];
			strncpy_s(buffer, value.c_str(), sizeof(buffer) - 1);
			ImGui::SetNextItemWidth(width);
			if (!ImGui::InputTextWithHint(id, hint, buffer, sizeof(buffer))) return false;
			value = buffer;
			return true;
		}

		std::string Trimmed(const std::string& text) {
			const size_t first = text.find_first_not_of(" \t\r\n"), last = text.find_last_not_of(" \t\r\n");
			return first == std::string::npos ? std::string() : text.substr(first, last - first + 1);
		}

	}

	CloneView::~CloneView() {
		if (m_Work) m_Work->Progress.Cancel = true;   // the future waits for it
	}

	void CloneView::Start(const std::filesystem::path& target) {
		m_Error.clear();
		m_Found.clear();
		m_Work = std::make_unique<Work>();
		m_Work->Target = target;
		m_Work->Result = std::async(std::launch::async, [url = Trimmed(m_Url), target, progress = &m_Work->Progress] { return GitRepository::Clone(url, target, progress); });
	}

	void CloneView::Finish() {
		const GitResult result = m_Work->Result.get();
		const std::filesystem::path target = m_Work->Target;
		const bool canceled = m_Work->Progress.Cancel;
		m_Work.reset();
		if (canceled) return;
		if (!result.Ok()) { m_Error = result.Message().empty() ? "git could not clone it" : result.Message(); return; }
		m_Found = FindProjects(target);
		if (m_Found.empty()) m_Error = "Cloned to " + target.string() + ", but there is no Lunex project (project.lunex) in it";
		else if (m_Found.size() == 1) {
			const std::filesystem::path project = m_Found.front();
			m_Found.clear();
			m_Url.clear(); m_Name.clear(); m_NameTyped = false;
			if (OnCloned) OnCloned(project);
		}
	}

	void CloneView::Draw(float width) {
		if (m_Work && m_Work->Result.wait_for(std::chrono::seconds(0)) == std::future_status::ready) Finish();

		if (!GitRepository::IsAvailable()) {
			TextStyled("Git is not installed. Get it from git-scm.com and start Lunex again.", TextVariant::Warning);
			return;
		}

		ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width);
		ImGui::BeginDisabled(m_Work != nullptr);
		TextStyled("ADDRESS", TextVariant::Secondary);
		if (Field("##CloneUrl", m_Url, width, "https://github.com/name/project.git") && !m_NameTyped) m_Name = GitRepository::FolderOf(Trimmed(m_Url));
		AddSpacing();
		TextStyled("LOCATION", TextVariant::Secondary);
		const float browse = 90.0f;
		Field("##CloneLocation", m_Location, width - browse - ImGui::GetStyle().ItemSpacing.x);
		ImGui::SameLine();
		if (ImGui::Button("Browse...##Clone", ImVec2(browse, 0))) {
			const std::string folder = FileDialogs::SelectFolder();
			if (!folder.empty()) m_Location = folder;
		}
		AddSpacing();
		TextStyled("FOLDER", TextVariant::Secondary);
		if (Field("##CloneName", m_Name, width)) m_NameTyped = !m_Name.empty();
		ImGui::EndDisabled();

		const std::string url = Trimmed(m_Url);
		const std::filesystem::path target = std::filesystem::path(m_Location) / m_Name;
		std::error_code ec;
		std::string problem;
		if (url.empty()) problem = "Paste the address of the repository. For a private one git asks for your account.";
		else if (m_Location.empty()) problem = "Choose where it goes.";
		else if (m_Name.empty() || m_Name.find_first_of("\\/:*?\"<>|") != std::string::npos || m_Name == "." || m_Name == "..") problem = "The folder needs a valid name.";
		else if (std::filesystem::exists(target, ec) && !std::filesystem::is_empty(target, ec)) problem = "There is already something in " + target.string();

		AddSpacing();
		if (m_Work) {
			std::string what;
			float fraction = 0.0f;
			m_Work->Progress.Get(what, fraction);
			ProgressBar(std::max(fraction, 0.0f), Size(width, 6.0f), "");
			TextStyled(m_Work->Progress.Cancel ? std::string("Canceling...") : what.empty() ? std::string("Connecting...") : what, TextVariant::Secondary);
			ImGui::BeginDisabled(m_Work->Progress.Cancel);
			if (ImGui::Button("Cancel##Clone", ImVec2(120.0f, 34.0f))) m_Work->Progress.Cancel = true;
			ImGui::EndDisabled();
		}
		else {
			ImGui::BeginDisabled(!problem.empty());
			if (Button("Clone##Start", ButtonVariant::Primary, ButtonSize::Medium, Size(180.0f, 36.0f))) Start(target);
			ImGui::EndDisabled();
			if (!problem.empty()) TextStyled(problem, TextVariant::Muted);
			if (!m_Error.empty()) TextStyled(m_Error, TextVariant::Danger);
			if (!m_Found.empty()) {
				TextStyled("There are several projects in it. Which one?", TextVariant::Primary);
				std::filesystem::path chosen;
				for (const auto& project : m_Found)
					if (ImGui::Selectable(project.lexically_relative(target).generic_string().c_str(), false, 0, ImVec2(width, 0))) chosen = project;
				if (!chosen.empty()) { m_Found.clear(); if (OnCloned) OnCloned(chosen); }
			}
		}
		ImGui::PopTextWrapPos();
	}

}
