#include "stpch.h"
#include "PickerMenu.h"
#include "FuzzyMatch.h"
#include "ContextMenu.h"
#include "UIText.h"

#include "UI/UICore.h"

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>

namespace Lunex::UI::PickerMenu {

	namespace {
		constexpr size_t kMostRecent = 5;
		constexpr const char* kAll = "All";
		constexpr const char* kRecent = "Recent";

		struct State {
			char Search[96] = {};
			std::string Category = kAll;
			int Cursor = 0;
			bool Focus = false;                // back to the search box: the keyboard goes on after a click
			int Move = 0;                      // arrows pressed in the search box
			std::vector<std::string> Recent;   // category/name, last first
		};

		State& StateOf(const char* id) {
			static std::unordered_map<std::string, State> states;
			return states[id];
		}

		struct Row {
			const PickerItem* Item = nullptr;
			const char* Title = nullptr;       // the first of a group: its name over it
			bool Recent = false;
		};

		ImVec2 Size() {
			const float unit = ImGui::GetFontSize() / 15.0f;
			const ImVec2 screen = ImGui::GetMainViewport()->WorkSize;
			return ImVec2(std::min(590.0f * unit, screen.x * 0.9f), std::min(470.0f * unit, screen.y * 0.7f));
		}

		ImU32 U32(const Color& c) { return c.ToImU32(); }
		ImU32 Faded(ImU32 color, float alpha) {
			ImVec4 c = ImGui::ColorConvertU32ToFloat4(color);
			c.w *= alpha;
			return ImGui::ColorConvertFloat4ToU32(c);
		}

		std::string KeyOf(const PickerItem& item) { return item.Category + "/" + item.Name; }

		std::vector<Row> RowsOf(const State& state, std::span<const PickerItem> items) {
			std::vector<Row> rows;
			if (state.Search[0]) {
				std::vector<std::pair<int, const PickerItem*>> found;
				for (const PickerItem& item : items)
					if (const int score = FuzzyMatch(state.Search, item.Name, item.Category + " " + item.Help)) found.emplace_back(score, &item);
				std::stable_sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
				for (const auto& [score, item] : found) rows.push_back({ item });
				return rows;
			}
			const bool all = state.Category == kAll;
			if (all) {
				for (const std::string& key : state.Recent)
					for (const PickerItem& item : items)
						if (KeyOf(item) == key) { rows.push_back({ &item, rows.empty() ? kRecent : nullptr, true }); break; }
			}
			const std::string* last = nullptr;
			for (const PickerItem& item : items) {
				if (!all && item.Category != state.Category) continue;
				const bool first = !last || *last != item.Category;
				last = &item.Category;
				rows.push_back({ &item, first ? item.Category.c_str() : nullptr });
			}
			return rows;
		}

		int OnSearchKey(ImGuiInputTextCallbackData* data) {
			State& state = *static_cast<State*>(data->UserData);
			if (data->EventFlag == ImGuiInputTextFlags_CallbackHistory) state.Move += data->EventKey == ImGuiKey_UpArrow ? -1 : 1;
			else if (data->EventFlag == ImGuiInputTextFlags_CallbackEdit) state.Cursor = 0;
			return 0;
		}

		// True: Enter
		bool DrawSearch(State& state, const char* hint, float unit) {
			const bool opened = ImGui::IsWindowAppearing();
			if (opened) {
				state.Search[0] = '\0';
				state.Cursor = 0;
				state.Category = kAll;   // the recent ones are there
			}
			const bool escape = ImGui::IsKeyPressed(ImGuiKey_Escape, false);
			if (escape && !state.Search[0] && !opened) ImGui::CloseCurrentPopup();
			if (opened || escape || state.Focus) ImGui::SetKeyboardFocusHere();
			state.Focus = false;

			const float side = ImGui::GetFontSize();
			ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(side + 16.0f * unit, 8.0f * unit));
			ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 6.0f);
			ImGui::PushStyleColor(ImGuiCol_FrameBg, U32(Colors::BgDark()));
			ImGui::SetNextItemWidth(-FLT_MIN);
			const bool enter = ImGui::InputTextWithHint("##PickerSearch", hint, state.Search, sizeof(state.Search),
				ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_EscapeClearsAll | ImGuiInputTextFlags_CallbackHistory | ImGuiInputTextFlags_CallbackEdit,
				OnSearchKey, &state);
			ImGui::PopStyleColor();
			ImGui::PopStyleVar(2);
			const ImVec2 min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
			DrawIcon(ImGui::GetWindowDrawList(), Icon::Search, ImVec2(min.x + 9.0f * unit, (min.y + max.y - side) * 0.5f), side, U32(Colors::TextMuted()));
			return enter;
		}

		void DrawCategories(State& state, std::span<const PickerItem> items, float unit) {
			struct Group { const std::string* Name; Icon Symbol; ImU32 Color; int Count; };
			std::vector<Group> groups;
			for (const PickerItem& item : items) {
				if (groups.empty() || *groups.back().Name != item.Category) groups.push_back({ &item.Category, item.Symbol, item.Color, 0 });
				groups.back().Count++;
			}
			const bool searching = state.Search[0] != '\0';
			const auto row = [&](const std::string& name, Icon icon, ImU32 color, int count) {
				const ImVec2 at = ImGui::GetCursorScreenPos();
				const float height = ImGui::GetTextLineHeight() + 11.0f * unit;
				const bool chosen = !searching && state.Category == name;
				ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32_BLACK_TRANS);   // drawn after its icon
				const bool pressed = ImGui::Selectable((name + "##Category").c_str(), chosen, ImGuiSelectableFlags_NoAutoClosePopups, ImVec2(0.0f, height));
				ImGui::PopStyleColor();
				if (pressed) {
					state.Category = name;
					state.Search[0] = '\0';
					state.Cursor = 0;
					state.Focus = true;
				}
				ImDrawList* dl = ImGui::GetWindowDrawList();
				const float width = ImGui::GetItemRectMax().x - at.x, side = ImGui::GetFontSize();
				const float textY = at.y + (height - ImGui::GetTextLineHeight()) * 0.5f;
				if (chosen) dl->AddRectFilled(ImVec2(at.x, at.y + 4.0f), ImVec2(at.x + 2.5f, at.y + height - 4.0f), U32(Colors::Primary()), 1.0f);
				DrawIcon(dl, icon, ImVec2(at.x + 9.0f * unit, at.y + (height - side) * 0.5f), side, searching ? Faded(color, 0.5f) : color);
				dl->AddText(ImVec2(at.x + side + 18.0f * unit, textY), U32(searching ? Colors::TextMuted() : Colors::TextPrimary()), name.c_str());
				const std::string number = std::to_string(count);
				dl->AddText(ImVec2(at.x + width - ImGui::CalcTextSize(number.c_str()).x - 8.0f * unit, textY), U32(Colors::TextMuted()), number.c_str());
			};
			row(kAll, Icon::Grid, U32(Colors::TextSecondary()), static_cast<int>(items.size()));
			for (const Group& group : groups) row(*group.Name, group.Symbol, group.Color, group.Count);
		}

		// True: clicked
		bool DrawRow(const Row& row, bool current, bool reveal, bool searching, float unit) {
			const PickerItem& item = *row.Item;
			if (row.Title) ContextMenu::Section(row.Title);
			const ImVec2 at = ImGui::GetCursorScreenPos();
			const float line = ImGui::GetTextLineHeight();
			const float height = line * 2.0f + 9.0f * unit;
			ImGui::BeginDisabled(!item.Enabled);
			ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32_BLACK_TRANS);
			const std::string label = item.Name + (row.Recent ? "##Recent" : "##" + item.Category);
			ImGui::PushID(row.Item);   // (two can have the same name)
			const bool clicked = ImGui::Selectable(label.c_str(), current, ImGuiSelectableFlags_NoAutoClosePopups, ImVec2(0.0f, height));
			ImGui::PopID();
			ImGui::PopStyleColor();
			ImGui::EndDisabled();
			if (reveal) ImGui::SetScrollHereY(0.5f);
			if (!ImGui::IsItemVisible()) return clicked;

			ImDrawList* dl = ImGui::GetWindowDrawList();
			const float right = ImGui::GetItemRectMax().x - 10.0f * unit;
			const float strength = item.Enabled ? 1.0f : 0.4f;
			const float badge = height - 8.0f * unit, side = badge * 0.6f;
			const ImVec2 corner(at.x + 6.0f * unit, at.y + 4.0f * unit);
			dl->AddRectFilled(corner, ImVec2(corner.x + badge, corner.y + badge), Faded(item.Color, 0.16f * strength), 5.0f);
			const ImVec2 symbol(corner.x + (badge - side) * 0.5f, corner.y + (badge - side) * 0.5f);
			if (item.DrawSymbol) item.DrawSymbol(dl, symbol, side, Faded(item.Color, strength));
			else DrawIcon(dl, item.Symbol, symbol, side, Faded(item.Color, strength));

			// At the right: its shortcut, whether it is on, or (searching) where it is
			const std::string note = item.Checked ? (*item.Checked ? "On" : "Off") : item.Shortcut ? item.Shortcut : searching ? item.Category : "";
			const float noteWidth = note.empty() ? 0.0f : ImGui::CalcTextSize(note.c_str()).x + 12.0f * unit;
			const float textX = corner.x + badge + 10.0f * unit;
			const float top = at.y + (height - line * 2.0f - 1.0f) * 0.5f;
			dl->AddText(ImVec2(textX, top), Faded(U32(Colors::TextPrimary()), strength), FitText(item.Name, right - noteWidth - textX).c_str());
			dl->AddText(ImVec2(textX, top + line + 1.0f), Faded(U32(Colors::TextMuted()), strength), FitText(item.Help, right - textX).c_str());
			if (!note.empty()) dl->AddText(ImVec2(right - noteWidth + 12.0f * unit, top), item.Checked && *item.Checked ? U32(Colors::Primary()) : U32(Colors::TextMuted()), note.c_str());
			return clicked;
		}

		void Remember(State& state, const PickerItem& item) {
			const std::string key = KeyOf(item);
			std::erase(state.Recent, key);
			state.Recent.insert(state.Recent.begin(), key);
			if (state.Recent.size() > kMostRecent) state.Recent.resize(kMostRecent);
		}
	}

	bool Begin(const char* popup, bool centered) {
		// Inside the editor: where it did not fit, it would open in a window of its own
		if (ImGui::IsPopupOpen(popup)) {
			const ImGuiViewport* screen = ImGui::GetMainViewport();
			const ImVec2 mouse = ImGui::GetMousePos(), size = Size();
			const float margin = 24.0f;   // its padding and some air
			const ImVec2 last(screen->WorkPos.x + screen->WorkSize.x - size.x - margin, screen->WorkPos.y + screen->WorkSize.y - size.y - margin);
			if (centered) ImGui::SetNextWindowPos(ImVec2(screen->WorkPos.x + (screen->WorkSize.x - size.x) * 0.5f, screen->WorkPos.y + screen->WorkSize.y * 0.14f), ImGuiCond_Appearing);
			else ImGui::SetNextWindowPos(ImVec2(std::max(std::min(mouse.x, last.x), screen->WorkPos.x), std::max(std::min(mouse.y, last.y), screen->WorkPos.y)), ImGuiCond_Appearing);
		}
		return ContextMenu::Begin(popup);
	}
	void End() { ContextMenu::End(); }

	bool Draw(const char* id, const char* hint, std::span<const PickerItem> items) {
		State& state = StateOf(id);
		const float unit = ImGui::GetFontSize() / 15.0f;

		ImGui::PushID(id);
		ImGui::BeginChild("##Picker", Size(), 0, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
		state.Move = 0;
		const bool enter = DrawSearch(state, hint, unit);
		const bool searching = state.Search[0] != '\0';
		const std::vector<Row> rows = RowsOf(state, items);
		const int count = static_cast<int>(rows.size());
		if (state.Move != 0 && count > 0) state.Cursor = (state.Cursor + state.Move + count) % count;
		state.Cursor = std::clamp(state.Cursor, 0, std::max(count - 1, 0));

		const PickerItem* picked = nullptr;
		ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.0f * unit, 2.0f * unit));
		ImGui::Dummy(ImVec2(0.0f, 2.0f * unit));
		ImGui::BeginChild("##PickerCategories", ImVec2(158.0f * unit, 0.0f));
		DrawCategories(state, items, unit);
		ImGui::EndChild();
		ImGui::SameLine();
		// (named after what it shows: each one starts at its top)
		ImGui::BeginChild(searching ? "##PickerFound" : ("##PickerItems" + state.Category).c_str());
		for (int i = 0; i < count; i++) {
			const bool current = i == state.Cursor;
			if (DrawRow(rows[i], current, current && state.Move != 0, searching, unit)) picked = rows[i].Item;
		}
		if (count == 0) {
			ImGui::Dummy(ImVec2(0.0f, 24.0f * unit));
			const std::string text = std::string("Nothing called \"") + state.Search + "\"";
			ImGui::SetCursorPosX(std::max((ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize(text.c_str()).x) * 0.5f, 0.0f));
			ImGui::TextDisabled("%s", text.c_str());
		}
		ImGui::EndChild();
		ImGui::PopStyleVar();

		if (enter && count > 0 && rows[state.Cursor].Item->Enabled) picked = rows[state.Cursor].Item;
		ImGui::EndChild();
		ImGui::PopID();
		if (!picked) return false;
		Remember(state, *picked);
		ImGui::CloseCurrentPopup();
		if (picked->Pick) picked->Pick();
		return true;
	}

}
