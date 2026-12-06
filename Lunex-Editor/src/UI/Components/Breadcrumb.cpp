/**
 * @file Breadcrumb.cpp
 */

#include "stpch.h"
#include "Breadcrumb.h"
#include "../Icons/Icons.h"

namespace Lunex::UI {

	namespace {
		constexpr float kSegmentPadding = 5.0f;
	}

	int Breadcrumb::Render(const std::string& id, const std::vector<BreadcrumbItem>& items, float maxWidth) {
		ImGui::PushID(id.c_str());
		const float height = ImGui::GetFrameHeight();
		const float separator = m_Style.separatorSize + 6.0f;
		auto segmentWidth = [](const BreadcrumbItem& item) { return ImGui::CalcTextSize(item.label.c_str()).x + kSegmentPadding * 2.0f; };

		// First segment shown: the last ones that fit
		size_t first = 0;
		if (maxWidth > 0.0f) {
			float width = 0.0f;
			for (size_t i = items.size(); i-- > 0;) {
				width += segmentWidth(items[i]) + (i > 0 ? separator : 0.0f);
				if (width > maxWidth && i + 1 < items.size()) { first = i + 1; break; }
			}
		}

		int clicked = -1;
		ImDrawList* dl = ImGui::GetWindowDrawList();
		for (size_t i = first; i < items.size(); i++) {
			const bool last = i + 1 == items.size();
			if (i > first || first > 0) {
				ImVec2 pos = ImGui::GetCursorScreenPos();
				if (first > 0 && i == first) {   // segments left out
					dl->AddText(ImVec2(pos.x, pos.y + (height - ImGui::GetTextLineHeight()) * 0.5f), m_Style.separatorColor.ToImU32(), "...");
					ImGui::Dummy(ImVec2(ImGui::CalcTextSize("...").x + 2.0f, height));
					ImGui::SameLine(0.0f, 0.0f);
					pos = ImGui::GetCursorScreenPos();
				}
				DrawIcon(dl, Icon::ChevronRight, ImVec2(pos.x + 3.0f, pos.y + (height - m_Style.separatorSize) * 0.5f),
					m_Style.separatorSize, m_Style.separatorColor.ToImU32());
				ImGui::Dummy(ImVec2(separator, height));
				ImGui::SameLine(0.0f, 0.0f);
			}

			ImGui::PushID(static_cast<int>(i));
			const ImVec2 pos = ImGui::GetCursorScreenPos();
			const ImVec2 size(segmentWidth(items[i]), height);
			if (ImGui::InvisibleButton("##segment", size) && !last) clicked = static_cast<int>(i);
			const bool hovered = ImGui::IsItemHovered();
			if (hovered && !last) dl->AddRectFilled(pos, ImVec2(pos.x + size.x, pos.y + size.y), m_Style.hoverColor.ToImU32(), 4.0f);
			const Color color = last || hovered ? m_Style.activeTextColor : m_Style.textColor;
			dl->AddText(ImVec2(pos.x + kSegmentPadding, pos.y + (height - ImGui::GetTextLineHeight()) * 0.5f), color.ToImU32(), items[i].label.c_str());
			ImGui::PopID();
			if (!last) ImGui::SameLine(0.0f, 0.0f);
		}
		ImGui::PopID();
		return clicked;
	}

	int RenderBreadcrumb(const std::string& id, const std::vector<BreadcrumbItem>& items) {
		Breadcrumb breadcrumb;
		return breadcrumb.Render(id, items);
	}

} // namespace Lunex::UI
