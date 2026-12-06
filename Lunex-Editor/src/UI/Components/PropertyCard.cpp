/**
 * @file PropertyCard.cpp
 */

#include "stpch.h"
#include "PropertyCard.h"

#include "ImGui/ImGuiLayer.h"

namespace Lunex::UI {

	PropertyCardState BeginPropertyCard(const char* title, const PropertyCardOptions& options) {
		PropertyCardState state;
		ImGui::PushID(title);
		ImGuiStorage* storage = ImGui::GetStateStorage();
		const ImGuiID openID = ImGui::GetID("##open");
		bool open = storage->GetBool(openID, options.DefaultOpen);
		if (options.ForceOpen >= 0) open = options.ForceOpen == 1;

		const float h = ImGui::GetTextLineHeight() + 14.0f, width = std::max(ImGui::GetContentRegionAvail().x, 1.0f);   // 0 on a panel's first frame
		const ImVec2 p = ImGui::GetCursorScreenPos();
		ImDrawList* dl = ImGui::GetWindowDrawList();

		ImGui::SetNextItemAllowOverlap();
		if (ImGui::InvisibleButton("##header", ImVec2(width, h))) open = !open;
		const bool hovered = ImGui::IsItemHovered();
		if (options.MenuButton && ImGui::IsItemClicked(ImGuiMouseButton_Right)) state.MenuClicked = true;
		storage->SetBool(openID, open);

		const bool tinted = options.Tint.a > 0.0f;
		const ImU32 accent = (tinted ? options.Tint : Colors::TextSecondary()).ToImU32();
		dl->AddRectFilled(p, ImVec2(p.x + width, p.y + h), (hovered ? Colors::BgHover() : Colors::BgLight()).ToImU32(), 5.0f,
			open ? ImDrawFlags_RoundCornersTop : ImDrawFlags_RoundCornersAll);
		if (tinted)
			dl->AddRectFilled(p, ImVec2(p.x + 3.0f, p.y + h), accent, 5.0f, open ? ImDrawFlags_RoundCornersTopLeft : ImDrawFlags_RoundCornersLeft);

		const float cy = p.y + h * 0.5f;
		DrawIcon(dl, open ? Icon::ChevronDown : Icon::ChevronRight, ImVec2(p.x + 9.0f, cy - 5.0f), 10.0f, Colors::TextMuted().ToImU32());
		float textX = p.x + 26.0f;
		if (options.Symbol || options.DrawIcon) {
			const ImVec2 iconPos(p.x + 27.0f, cy - 8.0f);
			if (options.DrawIcon) options.DrawIcon(dl, iconPos, 16.0f, accent);
			else DrawIcon(dl, *options.Symbol, iconPos, 16.0f, accent);
			textX = p.x + 52.0f;
		}
		ImGui::PushFont(ImGuiLayer::Fonts().SemiBold, 0.0f);
		dl->AddText(ImVec2(textX, cy - ImGui::GetTextLineHeight() * 0.5f), Colors::TextPrimary().ToImU32(), title);
		ImGui::PopFont();

		if (options.MenuButton) {
			const ImVec2 back = ImGui::GetCursorScreenPos();
			ImGui::SetCursorScreenPos(ImVec2(p.x + width - h, p.y));
			if (ImGui::InvisibleButton("##menu", ImVec2(h, h))) state.MenuClicked = true;
			const ImU32 c = (ImGui::IsItemHovered() ? Colors::TextPrimary() : Colors::TextMuted()).ToImU32();
			for (int i = -1; i <= 1; i++) dl->AddCircleFilled(ImVec2(p.x + width - h * 0.5f, cy + i * 5.0f), 1.6f, c);
			ImGui::SetCursorScreenPos(back);
		}

		state.Open = open;
		if (!open) {
			ImGui::Dummy(ImVec2(0.0f, 1.0f));
			ImGui::PopID();
			return state;
		}
		ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + h));
		ImGui::PushStyleColor(ImGuiCol_ChildBg, Colors::BgCard().ToImVec4());
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f, 10.0f));
		ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 5.0f);
		ImGui::BeginChild("##body", ImVec2(0.0f, 0.0f), ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysUseWindowPadding,
			ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
		ImGui::PopStyleVar(2);
		ImGui::PopStyleColor();
		ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(7.0f, 4.0f));
		ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.0f, 5.0f));
		ImGui::PushStyleColor(ImGuiCol_FrameBg, Colors::BgDark().Darker(0.02f).ToImVec4());
		ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, Colors::BgDark().Lighter(0.02f).ToImVec4());
		return state;
	}

	void EndPropertyCard() {
		ImGui::PopStyleColor(2);
		ImGui::PopStyleVar(2);
		ImGui::EndChild();
		ImGui::Dummy(ImVec2(0.0f, 3.0f));
		ImGui::PopID();
	}

}
