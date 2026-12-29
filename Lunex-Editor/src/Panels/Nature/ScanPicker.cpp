#include "stpch.h"
#include "ScanPicker.h"

#include "Nature/Scan.h"
#include "Project/Project.h"
#include "UI/Controls/PropertyFields.h"
#include "UI/LunexUI.h"

#include <imgui.h>

#include <algorithm>
#include <filesystem>

namespace Lunex {

	namespace {
		std::string NameOf(const std::string& scan) {
			std::string name = std::filesystem::path(scan).filename().string(), out;
			for (size_t i = 0; i < name.size(); i++) { if (i && std::isupper(static_cast<unsigned char>(name[i])) && std::islower(static_cast<unsigned char>(name[i - 1]))) out += ' '; out += name[i]; }
			return out;
		}
	}

	void ScanPicker::Look(bool skins) {
		m_Names = Nature::EngineScans(skins);
		if (!Project::GetActive()) return;
		const std::filesystem::path assets = Project::GetActive()->GetAssetDirectory();
		std::error_code ec;
		std::vector<std::string> own;
		for (auto it = std::filesystem::recursive_directory_iterator(assets, std::filesystem::directory_options::skip_permission_denied, ec); !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
			if (it->path().filename() != "scan.yaml") continue;
			const std::filesystem::path folder = it->path().parent_path();
			const std::string stored = UI::StoredAssetPath(folder);
			if (const auto scan = Nature::OpenScan(stored, folder); scan && scan->Skin == skins) own.push_back(stored);
		}
		std::sort(own.begin(), own.end());
		m_Names.insert(m_Names.begin(), own.begin(), own.end());
	}

	Ref<Texture2D> ScanPicker::PictureOf(const std::string& scan) {
		if (const auto it = m_Pictures.find(scan); it != m_Pictures.end()) return it->second;
		if (m_Frame != ImGui::GetFrameCount()) { m_Frame = ImGui::GetFrameCount(); m_Read = false; }
		if (m_Read) return nullptr;
		m_Read = true;
		const std::filesystem::path folder = Project::ResolveAssetPath(scan);
		Ref<Texture2D>& picture = m_Pictures[scan];
		std::error_code ec;
		for (const char* file : { "thumb.jpg", "color.jpg" })
			if (std::filesystem::exists(folder / file, ec)) { picture = Texture2D::Create((folder / file).string()); break; }
		if (picture && !picture->IsLoaded()) picture = nullptr;
		return picture;
	}

	bool ScanPicker::Row(const char* label, std::string& scan, bool skins, const char* help) {
		bool changed = false;
		ImGui::PushID(label);
		UI::BeginPropertyRow(label, help);
		const float height = 46.0f, width = ImGui::GetContentRegionAvail().x;
		const ImVec2 at = ImGui::GetCursorScreenPos(), end(at.x + width, at.y + height);
		if (ImGui::InvisibleButton("##photo", ImVec2(std::max(width, 1.0f), height))) { Look(skins); ImGui::OpenPopup("##photos"); }
		ImDrawList* dl = ImGui::GetWindowDrawList();
		const auto picture = [](ImDrawList* to, const Ref<Texture2D>& p, const ImVec2& a, const ImVec2& b) {
			if (p) to->AddImageRounded((ImTextureID)(intptr_t)p->GetRendererID(), a, b, ImVec2(0, 1), ImVec2(1, 0), IM_COL32_WHITE, 4.0f);
			else to->AddRectFilled(a, b, IM_COL32(38, 38, 41, 255), 4.0f);
		};
		dl->AddRectFilled(at, end, ImGui::GetColorU32(ImGui::IsItemHovered() ? ImGuiCol_FrameBgHovered : ImGuiCol_FrameBg), 4.0f);
		if (!scan.empty()) picture(dl, PictureOf(scan), ImVec2(at.x + 3, at.y + 3), ImVec2(at.x + height - 3, at.y + height - 3));
		const std::string name = scan.empty() ? "None: drawn" : NameOf(scan);
		dl->AddText(ImVec2(at.x + (scan.empty() ? 10.0f : height + 6.0f), at.y + (height - ImGui::GetTextLineHeight()) * 0.5f), ImGui::GetColorU32(scan.empty() ? ImGuiCol_TextDisabled : ImGuiCol_Text), name.c_str());

		constexpr float kSide = 92.0f, kGap = 6.0f;
		constexpr int kColumns = 5;
		ImGui::SetNextWindowSizeConstraints(ImVec2(0, 0), ImVec2(FLT_MAX, 560.0f));
		if (ImGui::BeginPopup("##photos")) {
			ImGui::TextDisabled(skins ? "Bark and stone" : "Leaves, needles and petals");
			ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(kGap, kGap));
			for (int i = -1; i < static_cast<int>(m_Names.size()); i++) {
				const std::string one = i < 0 ? std::string() : m_Names[i];
				if ((i + 1) % kColumns) ImGui::SameLine();
				ImGui::PushID(i);
				const ImVec2 p = ImGui::GetCursorScreenPos(), q(p.x + kSide, p.y + kSide);
				if (ImGui::InvisibleButton("##one", ImVec2(kSide, kSide))) { if (scan != one) { scan = one; changed = true; } ImGui::CloseCurrentPopup(); }
				ImDrawList* over = ImGui::GetWindowDrawList();
				if (i < 0) { over->AddRectFilled(p, q, IM_COL32(38, 38, 41, 255), 4.0f); over->AddText(ImVec2(p.x + 30.0f, p.y + 38.0f), IM_COL32(190, 190, 194, 255), "None"); }
				else if (ImGui::IsRectVisible(p, q)) picture(over, PictureOf(one), p, q);
				if (one == scan || ImGui::IsItemHovered()) over->AddRect(p, q, UI::Colors::Primary().ToImU32(), 4.0f, 0, one == scan ? 2.5f : 1.5f);
				if (i >= 0 && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", NameOf(one).c_str());
				ImGui::PopID();
			}
			ImGui::PopStyleVar();
			ImGui::Separator();
			if (OnNew && ImGui::Selectable("New From Texture...")) { OnNew(skins); ImGui::CloseCurrentPopup(); }
			ImGui::EndPopup();
		}
		UI::EndPropertyRow();
		ImGui::PopID();
		return changed;
	}

}
