#pragma once

/**
 * @file NatureCommon.h
 * @brief What the files of the Nature panel draw alike: the colour and the small drawing of each kind of part
 */

#include "Nature/Recipe.h"
#include "UI/Icons/Icons.h"
#include "UI/UICore.h"

#include <imgui.h>

#include <algorithm>
#include <cstdio>
#include <string>

namespace Lunex::NatureUI {

	// Behind the pictures of plants: dark leaves are seen on it
	inline const glm::vec4 kThumbBack{ 0.27f, 0.3f, 0.32f, 1.0f };

	inline ImU32 ColorOf(Nature::Kind kind) {
		constexpr ImU32 colors[] = { IM_COL32(176, 128, 84, 255), IM_COL32(120, 190, 80, 255), IM_COL32(224, 120, 110, 255), IM_COL32(150, 116, 92, 255), IM_COL32(160, 160, 158, 255), IM_COL32(130, 190, 240, 255), IM_COL32(186, 150, 230, 255), IM_COL32(210, 190, 80, 255) };
		static_assert(std::size(colors) == static_cast<size_t>(Nature::Kind::Count), "a colour for each kind");
		return colors[static_cast<int>(kind)];
	}

	// A small drawing of each kind
	inline void DrawKind(ImDrawList* dl, Nature::Kind kind, ImVec2 p, float size, ImU32 color) {
		using Nature::Kind;
		const auto at = [&](float x, float y) { return ImVec2(p.x + x * size, p.y + y * size); };
		const float line = std::max(1.2f, size * 0.09f);
		switch (kind) {
			case Kind::Stem:
				dl->AddBezierQuadratic(at(0.42f, 0.95f), at(0.5f, 0.5f), at(0.62f, 0.06f), color, line * 1.7f);
				dl->AddLine(at(0.48f, 0.56f), at(0.14f, 0.26f), color, line); dl->AddLine(at(0.53f, 0.42f), at(0.9f, 0.24f), color, line);
				break;
			case Kind::Leaf:
				dl->PathLineTo(at(0.12f, 0.9f)); dl->PathBezierQuadraticCurveTo(at(0.08f, 0.2f), at(0.9f, 0.1f)); dl->PathBezierQuadraticCurveTo(at(0.9f, 0.86f), at(0.12f, 0.9f));
				dl->PathStroke(color, 0, line);
				dl->AddLine(at(0.12f, 0.9f), at(0.62f, 0.38f), color, line * 0.8f);
				break;
			case Kind::Body:
				dl->PathArcTo(at(0.5f, 0.52f), size * 0.42f, 3.14159f, 6.28318f); dl->PathFillConvex(color);
				dl->AddLine(at(0.5f, 0.5f), at(0.5f, 0.95f), color, line * 2.2f);
				break;
			case Kind::Plate: {
				const ImVec2 q[] = { at(0.2f, 0.12f), at(0.62f, 0.05f), at(0.8f, 0.5f), at(0.68f, 0.95f), at(0.26f, 0.86f) };
				dl->AddPolyline(q, 5, color, ImDrawFlags_Closed, line); dl->AddLine(at(0.4f, 0.2f), at(0.46f, 0.8f), color, line * 0.7f);
				break;
			}
			case Kind::Rock: {
				const ImVec2 q[] = { at(0.05f, 0.85f), at(0.16f, 0.4f), at(0.46f, 0.14f), at(0.82f, 0.3f), at(0.96f, 0.85f) };
				dl->AddPolyline(q, 5, color, ImDrawFlags_Closed, line); dl->AddLine(at(0.46f, 0.14f), at(0.56f, 0.5f), color, line * 0.8f); dl->AddLine(at(0.56f, 0.5f), at(0.96f, 0.85f), color, line * 0.8f);
				break;
			}
			case Kind::Crystal: {
				const ImVec2 q[] = { at(0.5f, 0.03f), at(0.78f, 0.3f), at(0.7f, 0.96f), at(0.3f, 0.96f), at(0.22f, 0.3f) };
				dl->AddPolyline(q, 5, color, ImDrawFlags_Closed, line); dl->AddLine(at(0.22f, 0.3f), at(0.52f, 0.38f), color, line * 0.8f); dl->AddLine(at(0.52f, 0.38f), at(0.78f, 0.3f), color, line * 0.8f); dl->AddLine(at(0.52f, 0.38f), at(0.5f, 0.96f), color, line * 0.8f);
				break;
			}
			case Kind::Lichen:
				for (const ImVec2 c : { at(0.34f, 0.62f), at(0.66f, 0.38f) }) {
					for (int i = 0; i < 6; i++) dl->AddCircleFilled(ImVec2(c.x + std::cos(i * 1.047f) * size * 0.16f, c.y + std::sin(i * 1.047f) * size * 0.16f), size * 0.09f, color);
					dl->AddCircle(c, size * 0.07f, color, 0, line);
				}
				break;
			default: {   // a box: a model
				const ImVec2 q[] = { at(0.5f, 0.06f), at(0.92f, 0.28f), at(0.92f, 0.72f), at(0.5f, 0.95f), at(0.08f, 0.72f), at(0.08f, 0.28f) };
				dl->AddPolyline(q, 6, color, ImDrawFlags_Closed, line);
				dl->AddLine(at(0.08f, 0.28f), at(0.5f, 0.5f), color, line * 0.8f); dl->AddLine(at(0.92f, 0.28f), at(0.5f, 0.5f), color, line * 0.8f); dl->AddLine(at(0.5f, 0.5f), at(0.5f, 0.95f), color, line * 0.8f);
				break;
			}
		}
	}

	inline std::string Count(size_t n) {
		char text[32];
		if (n >= 1'000'000) snprintf(text, sizeof(text), "%.2f M", n / 1e6);
		else if (n >= 10'000) snprintf(text, sizeof(text), "%.0f k", n / 1e3);
		else snprintf(text, sizeof(text), "%zu", n);
		return text;
	}

	// A button that stays lit while it is the chosen one
	inline bool Chip(const char* label, bool on, float width = 0.0f) {
		if (on) ImGui::PushStyleColor(ImGuiCol_Button, UI::Colors::Primary().ToImVec4());
		const bool pressed = ImGui::Button(label, ImVec2(width, 0.0f));
		if (on) ImGui::PopStyleColor();
		return pressed;
	}

}
