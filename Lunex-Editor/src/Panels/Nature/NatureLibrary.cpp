#include "stpch.h"
#include "NatureLibrary.h"

#include "NatureCommon.h"
#include "Assets/Materials/MaterialAsset.h"
#include "Nature/NatureAsset.h"
#include "Renderer/MaterialPreviewRenderer.h"
#include "Resources/Mesh/Model.h"
#include "UI/Controls/ContextMenu.h"

#include <imgui.h>

#include <algorithm>
#include <cctype>
#include <fstream>

namespace Lunex {

	using namespace Nature;

	namespace {
		std::string Slug(const std::string& name) {
			std::string out;
			for (const char c : name) out += std::isalnum(static_cast<unsigned char>(c)) ? static_cast<char>(std::tolower(static_cast<unsigned char>(c))) : '-';
			return out;
		}
		std::string Lower(std::string s) {
			for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
			return s;
		}
	}

	NatureThumbs::NatureThumbs() = default;
	NatureThumbs::~NatureThumbs() { if (m_Job) m_Job->Stop(); }

	Ref<Texture2D> NatureThumbs::Get(const std::string& key, const std::function<Recipe()>& make) {
		if (m_Frame != ImGui::GetFrameCount()) { m_Frame = ImGui::GetFrameCount(); m_Looked = false; Step(); }
		if (const auto it = m_Entries.find(key); it != m_Entries.end()) return it->second.Picture;
		if (m_Looked) return nullptr;
		m_Looked = true;
		if (!m_Painter) {
			m_Painter = CreateScope<MaterialPreviewRenderer>();
			m_Painter->SetAutoRotate(false);
			m_Painter->SetResolution(192, 192);
			m_Painter->SetBackgroundColor(NatureUI::kThumbBack);
			m_Painter->SetLightIntensity(3.5f);
		}
		Entry& entry = m_Entries[key];
		const std::string slug = Slug(key);
		std::error_code ec;
		if (const std::filesystem::path shipped = "assets/nature/previews/" + slug + ".jpg"; std::filesystem::exists(shipped, ec)) {
			entry.Picture = Texture2D::Create(shipped.string());
			if (entry.Picture && entry.Picture->IsLoaded()) return entry.Picture;
			entry.Picture = nullptr;
		}
		entry.Of = make();
		NatureAsset text;   // (its file says all of it: another recipe, another picture)
		text.Of = entry.Of;
		char hash[20];
		std::snprintf(hash, sizeof(hash), "%016llx", static_cast<unsigned long long>(std::hash<std::string>{}(text.FileText())));
		entry.Marker = std::filesystem::path("Cache/Nature") / (slug + "-2-" + hash);
		std::filesystem::create_directories(entry.Marker.parent_path(), ec);
		if (!std::filesystem::exists(entry.Marker, ec)) std::ofstream(entry.Marker).put('\n');
		entry.Picture = m_Painter->LoadCachedThumbnail(entry.Marker);
		if (!entry.Picture) m_Waiting.push_back(key);
		return entry.Picture;
	}

	void NatureThumbs::Step() {
		if (m_Job) {
			if (!m_Job->IsDone()) return;
			Entry& entry = m_Entries[m_Making];
			if (const Ref<Grown> grown = Finish(m_Job->Of(), std::move(m_Job->Result())); grown->Shown) {
				Ref<MaterialAsset> any;
				for (const auto& material : grown->Materials) if (material) { any = material; break; }
				if (!any) any = CreateRef<MaterialAsset>("Thumbnail");
				m_Painter->SetPreviewModel(grown->Shown);
				m_Painter->SetSubmeshMaterials(grown->Materials);
				m_Painter->FrameBounds(grown->Min, grown->Max);
				entry.Picture = m_Painter->RenderToTexture(any);
				if (entry.Picture) m_Painter->CacheThumbnail(entry.Marker, entry.Picture);
			}
			m_Job = nullptr;
			return;
		}
		if (m_Waiting.empty()) return;
		m_Making = m_Waiting.front();
		m_Waiting.erase(m_Waiting.begin());
		Recipe light = m_Entries[m_Making].Of;
		light.Detail *= 0.35f;
		m_Job = Growing::Start(std::move(light));
	}

	void NatureLibrary::Draw(const std::function<void(const Preset&)>& load, const std::function<void(const Preset&)>& add) {
		ImGui::SetNextItemWidth(-FLT_MIN);
		ImGui::InputTextWithHint("##librarySearch", "Search...", m_Search, sizeof(m_Search));

		// Categories, as many in a line as fit
		std::vector<std::string> categories{ "" };
		for (const Preset& preset : Presets()) if (std::find(categories.begin(), categories.end(), preset.Group) == categories.end()) categories.push_back(preset.Group);
		const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
		for (size_t i = 0; i < categories.size(); i++) {
			const std::string label = (categories[i].empty() ? std::string("All") : categories[i]) + "##category";
			const float width = ImGui::CalcTextSize(label.c_str(), nullptr, true).x + ImGui::GetStyle().FramePadding.x * 2.0f;
			if (i && ImGui::GetItemRectMax().x + 4.0f + width < right) ImGui::SameLine(0, 4);
			if (NatureUI::Chip(label.c_str(), m_Category == categories[i])) m_Category = categories[i];
		}
		ImGui::Spacing();

		ImGui::BeginChild("##cards");
		constexpr float kGap = 6.0f;
		const float avail = ImGui::GetContentRegionAvail().x;
		const int columns = std::max(1, static_cast<int>((avail + kGap) / (100.0f + kGap)));
		const float side = std::max(48.0f, (avail - kGap * (columns - 1)) / columns), line = ImGui::GetTextLineHeight();
		const std::string search = Lower(m_Search);
		int shown = 0;
		for (const Preset& preset : Presets()) {
			// (a search looks in every category)
			if (search.empty() ? !m_Category.empty() && m_Category != preset.Group : Lower(std::string(preset.Name) + " " + preset.Help + " " + preset.Group).find(search) == std::string::npos) continue;
			if (shown++ % columns) ImGui::SameLine(0, kGap);
			ImGui::PushID(preset.Name);
			const ImVec2 at = ImGui::GetCursorScreenPos(), end(at.x + side, at.y + side);
			const bool pressed = ImGui::InvisibleButton((std::string(preset.Name) + "##card").c_str(), ImVec2(side, side + line + 6.0f));
			const bool hovered = ImGui::IsItemHovered();
			if (ImGui::IsItemVisible()) {
				ImDrawList* dl = ImGui::GetWindowDrawList();
				dl->AddRectFilled(at, ImVec2(end.x, end.y + line + 6.0f), (hovered ? UI::Colors::BgHover() : UI::Colors::BgCard()).ToImU32(), 6.0f);
				if (const Ref<Texture2D> picture = m_Thumbs.Get(preset.Name, [&preset] { return preset.Make(); }))
					dl->AddImageRounded((ImTextureID)(intptr_t)picture->GetRendererID(), at, end, ImVec2(0, 1), ImVec2(1, 0), IM_COL32_WHITE, 6.0f);
				else {
					const Recipe recipe = preset.Make();
					const Kind kind = recipe.Parts.empty() ? Kind::Stem : recipe.Parts.back().Is;
					const float icon = side * 0.4f;
					NatureUI::DrawKind(dl, kind, ImVec2(at.x + (side - icon) * 0.5f, at.y + (side - icon) * 0.5f), icon, (NatureUI::ColorOf(kind) & ~IM_COL32_A_MASK) | IM_COL32(0, 0, 0, 90));
				}
				const float width = ImGui::CalcTextSize(preset.Name).x;
				dl->PushClipRect(ImVec2(at.x + 2.0f, end.y), ImVec2(end.x - 2.0f, end.y + line + 6.0f), true);
				dl->AddText(ImVec2(at.x + std::max(4.0f, (side - width) * 0.5f), end.y + 3.0f), UI::Colors::TextPrimary().ToImU32(), preset.Name);
				dl->PopClipRect();
				if (hovered) dl->AddRect(at, ImVec2(end.x, end.y + line + 6.0f), UI::Colors::Primary().ToImU32(), 6.0f, 0, 1.5f);
			}
			if (hovered) ImGui::SetTooltip("%s\n%s", preset.Name, preset.Help);
			bool wantsAdd = false, wantsLoad = pressed;
			if (UI::ContextMenu::BeginForLastItem("##cardMenu")) {
				if (UI::ContextMenu::Item("Load", UI::Icon::FolderOpen)) wantsLoad = true;
				if (UI::ContextMenu::Item("Add To This Plant", UI::Icon::Plus)) wantsAdd = true;
				UI::ContextMenu::End();
			}
			ImGui::PopID();
			if (wantsAdd) add(preset);
			else if (wantsLoad) load(preset);
		}
		if (!shown) ImGui::TextDisabled("Nothing has that name");
		ImGui::EndChild();
	}

}
