#include "stpch.h"
#include "SceneCostPanel.h"
#include "Editor/Layout/EditorLayouts.h"

#include "Scene/Components.h"
#include "UI/Components/Readouts.h"
#include "UI/UIComponents.h"
#include "UI/UICore.h"
#include "UI/UILayout.h"

#include <imgui.h>

#include <algorithm>

namespace Lunex {

	namespace {
		constexpr double kRecount = 2.0;   // seconds: the scene is walked this often at most

		std::string Bytes(uint64_t bytes) {
			char text[32];
			if (bytes >= (1ull << 30)) snprintf(text, sizeof(text), "%.2f GB", bytes / static_cast<double>(1ull << 30));
			else if (bytes >= (1ull << 20)) snprintf(text, sizeof(text), "%.1f MB", bytes / static_cast<double>(1ull << 20));
			else snprintf(text, sizeof(text), "%.0f KB", bytes / 1024.0);
			return text;
		}

		std::string Number(uint64_t n) {
			char text[32];
			if (n >= 1000000) snprintf(text, sizeof(text), "%.2f M", n / 1.0e6);
			else if (n >= 10000) snprintf(text, sizeof(text), "%.1f K", n / 1.0e3);
			else snprintf(text, sizeof(text), "%llu", static_cast<unsigned long long>(n));
			return text;
		}

		// Width 0: what is left. First: the list opens sorted by it, the most expensive on top
		struct Column { const char* Name; float Width; bool Descending = true, First = false; };

		bool BeginList(const char* id, std::initializer_list<Column> columns) {
			constexpr ImGuiTableFlags flags = ImGuiTableFlags_Sortable | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable | ImGuiTableFlags_BordersInnerV;
			if (!ImGui::BeginTable(id, static_cast<int>(columns.size()), flags)) return false;
			ImGui::TableSetupScrollFreeze(0, 1);
			// The name keeps room to be read: in a narrow panel the last columns are the ones that go, never the one of the order
			const float em = ImGui::GetFontSize(), padding = ImGui::GetStyle().CellPadding.x * 2.0f + 1.0f;
			float room = ImGui::GetContentRegionAvail().x - 9.0f * em;
			for (const Column& c : columns) if (c.First) room -= c.Width * em + padding;
			for (const Column& c : columns) {
				bool fits = true;
				if (c.Width > 0.0f && !c.First) { room -= c.Width * em + padding; fits = room >= 0.0f; }
				ImGui::TableSetupColumn(c.Name, (fits ? 0 : ImGuiTableColumnFlags_Disabled) | (c.Width > 0.0f ? ImGuiTableColumnFlags_WidthFixed : ImGuiTableColumnFlags_WidthStretch) |
					(c.Descending ? ImGuiTableColumnFlags_PreferSortDescending : 0) | (c.First ? ImGuiTableColumnFlags_DefaultSort : 0), c.Width > 0.0f ? c.Width * em : 1.0f);
			}
			ImGui::TableHeadersRow();
			return true;
		}

		// Sorts by the column the user clicked; `key(row, column)` is a number, or `name(row)` for the first column
		template<typename Row, typename Key>
		void SortRows(std::vector<Row>& rows, Key key, bool recounted) {
			ImGuiTableSortSpecs* specs = ImGui::TableGetSortSpecs();
			if (!specs || specs->SpecsCount == 0 || (!specs->SpecsDirty && !recounted)) return;
			const int column = specs->Specs[0].ColumnIndex;
			const bool descending = specs->Specs[0].SortDirection == ImGuiSortDirection_Descending;
			std::stable_sort(rows.begin(), rows.end(), [&](const Row& a, const Row& b) {
				const Row& first = descending ? b : a;
				const Row& second = descending ? a : b;
				return column == 0 ? first.Name < second.Name : key(first, column) < key(second, column);
			});
			specs->SpecsDirty = false;
		}

		bool RowName(int id, const std::string& name, const std::string& help) {
			ImGui::TableNextRow();
			ImGui::TableNextColumn();
			ImGui::PushID(id);
			const bool clicked = ImGui::Selectable(name.c_str(), false, ImGuiSelectableFlags_SpanAllColumns);
			if (ImGui::IsItemHovered() && !help.empty()) ImGui::SetTooltip("%s", help.c_str());
			ImGui::PopID();
			return clicked;
		}

		void Cell(const std::string& text) {
			ImGui::TableNextColumn();
			ImGui::TextUnformatted(text.c_str());
		}
	}

	void SceneCostPanel::SetContext(const Ref<Scene>& scene) {
		if (scene == m_Scene) return;
		m_Scene = scene;
		m_Cost = {};   // (its entities are of the other scene)
		m_Stale = true;
	}

	void SceneCostPanel::Select(std::vector<Entity> entities) {
		// Counted a moment ago: some may be gone
		entities.erase(std::remove_if(entities.begin(), entities.end(), [](Entity& e) { return !e || !e.HasComponent<IDComponent>(); }), entities.end());
		if (OnSelect && !entities.empty()) OnSelect(entities);
	}

	void SceneCostPanel::OnImGuiRender() {
		if (!m_Open) return;
		ImGui::SetNextWindowSize(ImVec2(760, 460), ImGuiCond_FirstUseEver);
		EditorLayouts::Place("Scene Cost");
		if (UI::BeginPanel("Scene Cost", &m_Open)) {
			const double now = ImGui::GetTime();
			if (m_Scene && (m_Stale || now - m_CountedAt > kRecount)) {
				m_Cost = SceneCost::Count(*m_Scene);
				m_CountedAt = now;
				m_Stale = true;   // the lists sort again
			}
			constexpr const char* kAll = "Everything in the scene, seen or not. What a frame draws and how long it takes is in the Stats panel (F1)";
			UI::Tiles({
				{ "Triangles", Number(m_Cost.Triangles), UI::Colors::TextPrimary(), kAll },
				{ "Draw Calls", Number(m_Cost.Draws), UI::Colors::TextPrimary(), kAll },
				{ "Models", Bytes(m_Cost.ModelBytes), UI::Colors::TextPrimary(), "Memory of the models" },
				{ "Textures", Bytes(m_Cost.ImageBytes), UI::Colors::TextPrimary(), "Memory of the textures" },
			});
			ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(4.0f, 4.0f));
			for (const std::string& advice : m_Cost.Advice) UI::Note(UI::Icon::Info, UI::Colors::Warning(), advice);
			ImGui::PopStyleVar();
			if (UI::BeginTabBar("##SceneCost")) {
				if (ImGui::BeginTabItem("Models")) { DrawModels(); ImGui::EndTabItem(); }
				if (ImGui::BeginTabItem("Textures")) { DrawImages(); ImGui::EndTabItem(); }
				if (ImGui::BeginTabItem("Lights")) { DrawLights(); ImGui::EndTabItem(); }
				ImGui::EndTabBar();
			}
			m_Stale = false;
		}
		UI::EndPanel();
	}

	void SceneCostPanel::DrawModels() {
		if (!BeginList("##models", { { "Model", 0.0f, false }, { "Used", 4 }, { "Triangles", 6 }, { "In all", 6, true, true }, { "Pieces", 4 }, { "Draw calls", 6 }, { "Memory", 6 } })) return;
		SortRows(m_Cost.Models, [](const SceneCost::Model& m, int column) -> uint64_t {
			const uint64_t keys[] = { 0, m.Users.size(), m.Triangles, m.TotalTriangles(), m.Submeshes, m.TotalDraws(), m.Bytes };
			return keys[column];
		}, m_Stale);
		int id = 0;
		for (const SceneCost::Model& m : m_Cost.Models) {
			if (RowName(id++, m.Name, m.Skinned ? "Animated: its vertices are moved on every frame, also for the shadows. Click: select the entities that use it" : "Click: select the entities that use it")) Select(m.Users);
			Cell(Number(m.Users.size()));
			Cell(Number(m.Triangles));
			Cell(Number(m.TotalTriangles()));
			Cell(Number(m.Submeshes));
			Cell(Number(m.TotalDraws()));
			Cell(Bytes(m.Bytes));
		}
		ImGui::EndTable();
	}

	void SceneCostPanel::DrawImages() {
		if (!BeginList("##images", { { "Texture", 0.0f, false }, { "Size", 7 }, { "Memory", 6, true, true }, { "Compressed", 6 }, { "Used", 4 } })) return;
		SortRows(m_Cost.Images, [](const SceneCost::Image& i, int column) -> uint64_t {
			const uint64_t keys[] = { 0, static_cast<uint64_t>(i.Width) * i.Height, i.Bytes, i.Compressed ? 1u : 0u, i.Users.size() };
			return keys[column];
		}, m_Stale);
		int id = 0;
		for (const SceneCost::Image& i : m_Cost.Images) {
			if (RowName(id++, i.Name, i.Path + "\nClick: select the entities that use it")) Select(i.Users);
			Cell(std::to_string(i.Width) + " x " + std::to_string(i.Height));
			Cell(Bytes(i.Bytes));
			Cell(i.Compressed ? "yes" : "no");
			Cell(Number(i.Users.size()));
		}
		ImGui::EndTable();
	}

	void SceneCostPanel::DrawLights() {
		if (!BeginList("##lights", { { "Light", 0.0f, false }, { "Type", 7, false }, { "Range", 5 }, { "Shadow maps", 7, true, true } })) return;
		SortRows(m_Cost.Lights, [](const SceneCost::Light& l, int column) -> uint64_t {
			const uint64_t keys[] = { 0, static_cast<uint64_t>(l.Kind[0]), static_cast<uint64_t>(l.Range * 100.0f), l.ShadowMaps };
			return keys[column];
		}, m_Stale);
		int id = 0;
		for (const SceneCost::Light& l : m_Cost.Lights) {
			if (RowName(id++, l.Name, "Shadow maps are drawn again when something moves inside its range. Click: select it")) Select({ l.Owner });
			Cell(l.Kind);
			char range[16];
			snprintf(range, sizeof(range), "%.1f m", l.Range);
			Cell(l.Range > 0.0f ? range : "-");
			Cell(l.ShadowMaps ? std::to_string(l.ShadowMaps) : "none");
		}
		ImGui::EndTable();
	}

}
