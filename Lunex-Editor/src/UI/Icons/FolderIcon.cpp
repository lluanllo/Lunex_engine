#include "stpch.h"
#include "FolderIcon.h"

#include <algorithm>

namespace Lunex::UI {

	namespace {
		// Color scaled toward black (k < 1) or white (k > 1), alpha kept
		ImU32 Shade(ImU32 c, float k) {
			ImVec4 v = ImGui::ColorConvertU32ToFloat4(c);
			auto f = [k](float x) { return k <= 1.0f ? x * k : x + (1.0f - x) * (k - 1.0f); };
			return ImGui::ColorConvertFloat4ToU32(ImVec4(f(v.x), f(v.y), f(v.z), v.w));
		}
		ImU32 Fade(ImU32 c, float alpha) {
			ImVec4 v = ImGui::ColorConvertU32ToFloat4(c);
			v.w *= alpha;
			return ImGui::ColorConvertFloat4ToU32(v);
		}
	}

	void DrawFolderIcon(ImDrawList* dl, ImVec2 pos, float size, const FolderIconStyle& style) {
		auto P = [&](float x, float y) { return ImVec2(pos.x + x * size, pos.y + y * size); };
		const bool detailed = size >= 32.0f;
		const float r = size * 0.06f;
		const ImU32 base = style.Color;

		// Shadow under it
		if (detailed) dl->AddRectFilled(P(0.09f, 0.83f), P(0.95f, 0.91f), IM_COL32(0, 0, 0, 55), r);

		// Back panel and its tab
		const ImU32 back = Shade(base, 0.68f);
		dl->AddRectFilled(P(0.06f, 0.14f), P(0.42f, 0.30f), back, r);
		dl->AddRectFilled(P(0.06f, 0.22f), P(0.94f, 0.86f), back, r);

		// Papers inside
		if (style.HasContents && detailed) {
			dl->AddRectFilled(P(0.18f, 0.25f), P(0.86f, 0.62f), IM_COL32(200, 204, 212, 255), r * 0.5f);
			dl->AddRectFilled(P(0.13f, 0.30f), P(0.82f, 0.66f), IM_COL32(236, 238, 242, 255), r * 0.5f);
			for (int i = 0; i < 2; i++)
				dl->AddLine(P(0.22f, 0.37f + i * 0.06f), P(0.6f - i * 0.12f, 0.37f + i * 0.06f), IM_COL32(170, 176, 188, 255), std::max(1.0f, size * 0.015f));
		}

		// Front: straight when closed, tilted back when open
		const float top = style.Open ? 0.44f : 0.36f;
		const float skew = style.Open ? 0.06f : 0.0f;
		const ImVec2 a = P(0.06f + skew, top), b = P(0.94f + skew, top), c = P(0.94f, 0.86f), d = P(0.06f, 0.86f);
		if (style.Open) {
			dl->AddQuadFilled(a, b, c, d, base);
		}
		else {
			dl->AddRectFilled(a, c, base, r);
		}
		// Light from above: a lighter top band and a thin edge
		if (detailed) {
			const ImU32 light = Shade(base, 1.22f);
			const ImVec2 bandA = a, bandB = P(0.94f + skew, top + 0.12f);
			dl->AddRectFilledMultiColor(ImVec2(std::min(bandA.x, d.x) + r * 0.5f, bandA.y + 1.0f), ImVec2(bandB.x - r * 0.5f, bandB.y),
				Fade(light, 0.55f), Fade(light, 0.55f), Fade(light, 0.0f), Fade(light, 0.0f));
			dl->AddLine(ImVec2(a.x + r, a.y + 0.5f), ImVec2(b.x - r, b.y + 0.5f), IM_COL32(255, 255, 255, 90), std::max(1.0f, size * 0.012f));
			// Darker toward the bottom
			const ImVec2 lowA(d.x + r * 0.5f, pos.y + 0.70f * size), lowB(c.x - r * 0.5f, c.y - r * 0.5f);
			dl->AddRectFilledMultiColor(lowA, lowB, Fade(IM_COL32_BLACK, 0.0f), Fade(IM_COL32_BLACK, 0.0f), Fade(IM_COL32_BLACK, 0.16f), Fade(IM_COL32_BLACK, 0.16f));
		}

		// What it holds
		if (style.Emblem != Icon::Folder && size >= 24.0f) {
			const float side = size * 0.30f;
			const ImVec2 center((a.x + c.x) * 0.5f, (top + 0.86f) * 0.5f * size + pos.y);
			DrawIcon(dl, style.Emblem, ImVec2(center.x - side * 0.5f, center.y - side * 0.5f), side, Fade(Shade(base, 0.38f), 0.85f));
		}
	}

}
