/**
 * @file NavigationBar.cpp
 */

#include "stpch.h"
#include "NavigationBar.h"
#include "../Icons/Icons.h"
#include "../Controls/UIButton.h"

#include <algorithm>

namespace Lunex::UI {

	namespace {
		constexpr float kGap = 4.0f, kNarrow = 400.0f, kPath = 170.0f, kSearch = 90.0f;
	}

	void NavigationBar::Render(const NavigationBarState& state, const NavigationBarCallbacks& callbacks) {
		ImGui::PushStyleColor(ImGuiCol_ChildBg, m_Style.backgroundColor.ToImVec4());
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f, (m_Style.height - m_Style.buttonSize) * 0.5f));
		ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(kGap, 0.0f));
		ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8.0f, (m_Style.buttonSize - ImGui::GetTextLineHeight()) * 0.5f));
		ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 4.0f);
		ImGui::BeginChild("##NavigationBar", ImVec2(0.0f, m_Style.height), ImGuiChildFlags_AlwaysUseWindowPadding,
			ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

		// In a narrow panel the search shrinks first, then the path goes, and then what can be done in another way
		const bool narrow = ImGui::GetContentRegionAvail().x < kNarrow;
		RenderButtons(state, callbacks, narrow);
		ImGui::SameLine(0.0f, 10.0f);

		const float room = ImGui::GetContentRegionAvail().x, views = narrow ? 0.0f : m_Style.buttonSize * 2.0f + kGap * 2.0f + 8.0f;
		float search = std::clamp(room - views - kPath - 8.0f, kSearch, std::max(m_Style.searchWidth, kSearch));
		if (const float path = room - views - search - 8.0f; path >= kPath * 0.6f) {
			RenderPath(state, callbacks, path);
			ImGui::SameLine(0.0f, 8.0f);
		}
		else search = std::clamp(room - views, 40.0f, std::max(m_Style.searchWidth, 40.0f));
		RenderSearch(state, search);
		if (!narrow) {
			ImGui::SameLine(0.0f, 8.0f);
			RenderViewSwitch(state);
		}

		ImGui::EndChild();
		ImGui::PopStyleVar(4);
		ImGui::PopStyleColor();

		// Thin line under the bar
		const ImVec2 min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
		ImGui::GetWindowDrawList()->AddLine(ImVec2(min.x, max.y - 0.5f), ImVec2(max.x, max.y - 0.5f), IM_COL32(0, 0, 0, 160));
	}

	void NavigationBar::RenderButtons(const NavigationBarState& state, const NavigationBarCallbacks& callbacks, bool narrow) {
		if (callbacks.onCreate) {
			if (Button("+  New", ButtonVariant::Primary)) callbacks.onCreate();
			ImGui::SetItemTooltip("Create something in this folder");
			ImGui::SameLine();
		}
		if (callbacks.onImport && !narrow) {
			if (Button("Import")) callbacks.onImport();
			ImGui::SetItemTooltip("Bring models, textures, sounds... into this folder. They can be dropped on it too");
			ImGui::SameLine(0.0f, 12.0f);
		}
		IconButtonProps props;
		props.Size = m_Style.buttonSize;
		props.Color = m_Style.iconColor.ToImU32();
		props.Padding = 0.18f;
		auto button = [&](const char* id, Icon icon, const char* tooltip, bool enabled, const std::function<void()>& onClick) {
			props.Tooltip = tooltip;
			props.Enabled = enabled;
			if (IconButton(id, icon, props) && onClick) onClick();
			ImGui::SameLine();
		};
		button("##Back", Icon::Back, "Back", state.canGoBack, callbacks.onBack);
		if (!narrow) button("##Forward", Icon::Forward, "Forward", state.canGoForward, callbacks.onForward);
		button("##Up", Icon::Up, "Parent folder", state.current != state.root, callbacks.onUp);
		props.Padding = 0.22f;
		if (!narrow) button("##Refresh", Icon::Refresh, "Refresh thumbnails", true, callbacks.onRefresh);
	}

	void NavigationBar::RenderPath(const NavigationBarState& state, const NavigationBarCallbacks& callbacks, float width) {
		std::vector<BreadcrumbItem> items{ { state.rootLabel, state.root.string() } };
		std::error_code error;
		const std::filesystem::path relative = std::filesystem::relative(state.current, state.root, error);
		std::filesystem::path walked = state.root;
		if (!error && relative != ".")
			for (const auto& part : relative) {
				walked /= part;
				items.push_back({ part.string(), walked.string() });
			}

		// Rounded field behind the breadcrumb
		const ImVec2 pos = ImGui::GetCursorScreenPos();
		const float height = ImGui::GetFrameHeight();
		ImGui::GetWindowDrawList()->AddRectFilled(pos, ImVec2(pos.x + width, pos.y + height), m_Style.pathBgColor.ToImU32(), 4.0f);
		DrawIcon(ImGui::GetWindowDrawList(), Icon::Folder, ImVec2(pos.x + 7.0f, pos.y + (height - 14.0f) * 0.5f), 14.0f, m_Style.mutedColor.ToImU32());

		ImGui::BeginGroup();
		ImGui::Dummy(ImVec2(26.0f, height));
		ImGui::SameLine(0.0f, 0.0f);
		const int clicked = m_Breadcrumb.Render("##Path", items, width - 34.0f);
		ImGui::EndGroup();
		if (clicked >= 0 && callbacks.onNavigate) callbacks.onNavigate(items[clicked].path);

		// Reserve the whole field width
		ImGui::SameLine(0.0f, 0.0f);
		const float used = ImGui::GetCursorScreenPos().x - pos.x;
		if (used < width) ImGui::Dummy(ImVec2(width - used, height));
	}

	void NavigationBar::RenderSearch(const NavigationBarState& state, float width) {
		if (!state.searchBuffer) return;
		ImGui::PushStyleColor(ImGuiCol_FrameBg, m_Style.searchBgColor.ToImVec4());
		ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, m_Style.searchHoverColor.ToImVec4());
		ImGui::PushStyleColor(ImGuiCol_FrameBgActive, m_Style.searchHoverColor.ToImVec4());
		const ImVec2 pos = ImGui::GetCursorScreenPos();
		const float height = ImGui::GetFrameHeight();
		ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(26.0f, ImGui::GetStyle().FramePadding.y));
		ImGui::SetNextItemWidth(width);
		ImGui::InputTextWithHint("##Search", "Search", state.searchBuffer, state.searchBufferSize);
		ImGui::PopStyleVar();
		ImGui::PopStyleColor(3);
		DrawIcon(ImGui::GetWindowDrawList(), Icon::Search, ImVec2(pos.x + 7.0f, pos.y + (height - 14.0f) * 0.5f), 14.0f, m_Style.mutedColor.ToImU32());

		// Clear button inside the field
		if (state.searchBuffer[0]) {
			const float side = height - 8.0f;
			ImGui::SetCursorScreenPos(ImVec2(pos.x + width - side - 4.0f, pos.y + 4.0f));
			IconButtonProps clear;
			clear.Size = side;
			clear.Color = m_Style.mutedColor.ToImU32();
			clear.Tooltip = "Clear search";
			if (IconButton("##ClearSearch", Icon::Close, clear)) state.searchBuffer[0] = '\0';
			ImGui::SetCursorScreenPos(ImVec2(pos.x + width, pos.y));
			ImGui::Dummy(ImVec2(0.0f, height));
		}
	}

	void NavigationBar::RenderViewSwitch(const NavigationBarState& state) {
		if (!state.view) return;
		IconButtonProps props;
		props.Size = m_Style.buttonSize;
		props.Color = m_Style.iconColor.ToImU32();
		props.Padding = 0.25f;
		props.Selected = *state.view == FileGridView::Grid;
		props.Tooltip = "Thumbnails";
		if (IconButton("##GridView", Icon::Grid, props)) *state.view = FileGridView::Grid;
		ImGui::SameLine();
		props.Selected = *state.view == FileGridView::List;
		props.Tooltip = "List";
		if (IconButton("##ListView", Icon::List, props)) *state.view = FileGridView::List;
	}

} // namespace Lunex::UI
