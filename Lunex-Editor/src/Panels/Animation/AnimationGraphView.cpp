#include "stpch.h"
#include "Panels/AnimationEditorPanel.h"
#include "Panels/Animation/AnimEditorCommon.h"

#include "Assets/Animation/ActionAsset.h"
#include "Animation/Curves/Action.h"
#include "UI/Controls/ContextMenu.h"

#include <algorithm>
#include <cmath>

// The Graph Editor: the F-curves drawn as they evaluate (keys, interpolation, extrapolation and
// modifiers), their keys and Bezier handles. Click / box select, drag or G to move (X / Y lock an
// axis), S to scale about the selection, drag a handle to shape the curve, Ctrl+click to add a key
// on the active curve, Normalize to see curves of any range together.

namespace Lunex {

	using namespace Anim;
	using namespace AnimEditor;
	namespace Menu = UI::ContextMenu;
	using UI::Icon;

	void AnimationEditorPanel::CurveNormalization(const FCurve& c, float& scale, float& offset) const {
		scale = 1.0f; offset = 0.0f;
		if (c.Keys.empty()) return;
		float lo = c.Keys.front().Co.y, hi = lo;
		for (const Anim::Keyframe& k : c.Keys) { lo = std::min(lo, k.Co.y); hi = std::max(hi, k.Co.y); }
		if (hi - lo < 1e-6f) { offset = -lo; return; }
		scale = 2.0f / (hi - lo);
		offset = -1.0f - lo * scale;
	}

	void AnimationEditorPanel::DrawGraph(Target& t, const ImVec2& origin, const ImVec2& size) {
		Action& action = t.Action->Data;
		ImDrawList* dl = ImGui::GetWindowDrawList();
		ImGuiIO& io = ImGui::GetIO();

		m_CanvasX = origin.x + kChannelWidth;
		m_CanvasY = origin.y + kRulerHeight;
		m_CanvasW = std::max(size.x - kChannelWidth, 10.0f);
		m_CanvasH = std::max(size.y - kRulerHeight, 10.0f);
		if (!m_ViewInitialized) { ViewAll(t); m_ViewInitialized = true; }

		ImGui::SetCursorScreenPos(ImVec2(m_CanvasX, origin.y));
		ImGui::InvisibleButton("##GraphEditor", ImVec2(m_CanvasW, size.y), ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
		const bool hovered = ImGui::IsItemHovered();

		DrawChannelList(t, origin, size);

		const ImVec2 c0(m_CanvasX, m_CanvasY), c1(m_CanvasX + m_CanvasW, m_CanvasY + m_CanvasH);
		dl->AddRectFilled(c0, c1, UI::Colors::BgLight().Lighter(0.015f).ToImU32());
		dl->PushClipRect(c0, c1, true);

		// Grid: frames and values
		const float frameSteps[] = { 1, 2, 5, 10, 20, 50, 100, 200, 500, 1000 };
		float fstep = 1000.0f;
		for (float s : frameSteps) if (s * m_PixelsPerFrame >= 50.0f) { fstep = s; break; }
		for (float f = std::floor(m_ViewStart / fstep) * fstep; FrameToX(f) < c1.x; f += fstep)
			dl->AddLine(ImVec2(FrameToX(f), c0.y), ImVec2(FrameToX(f), c1.y), UI::Colors::TextPrimary().WithAlpha(14.0f / 255.0f).ToImU32());
		float vstep = std::pow(10.0f, std::floor(std::log10(40.0f / m_PixelsPerValue)));
		while (vstep * m_PixelsPerValue < 40.0f) vstep *= (vstep * 2.0f * m_PixelsPerValue >= 40.0f) ? 2.0f : 5.0f;
		const float vTop = YToValue(c0.y), vBottom = YToValue(c1.y);
		for (float v = std::floor(vBottom / vstep) * vstep; v <= vTop; v += vstep) {
			const float y = ValueToY(v);
			dl->AddLine(ImVec2(c0.x, y), ImVec2(c1.x, y), std::abs(v) < vstep * 0.01f ? UI::Colors::TextPrimary().WithAlpha(40.0f / 255.0f).ToImU32() : UI::Colors::TextPrimary().WithAlpha(12.0f / 255.0f).ToImU32());
			char label[24]; std::snprintf(label, sizeof(label), "%g", std::abs(v) < vstep * 1e-3f ? 0.0f : v);
			dl->AddText(ImVec2(c0.x + 4, y - 14), UI::Colors::TextMuted().ToImU32(), label);
		}
		const glm::vec2 range = action.Range();
		dl->AddRectFilled(c0, ImVec2(std::max(c0.x, FrameToX(range.x)), c1.y), IM_COL32(0, 0, 0, 40));
		dl->AddRectFilled(ImVec2(std::min(c1.x, FrameToX(range.y)), c0.y), c1, IM_COL32(0, 0, 0, 40));

		// Curves, keys and handles
		struct Hit { int Curve, Key, Part; float X, Y; };
		std::vector<Hit> hits;
		for (const Row& row : m_Rows) {
			if (row.Type != Row::ChannelRow || !CurveVisible(row.Curve)) continue;
			const FCurve& curve = action.Curves[row.Curve];
			ImU32 color = UI::Colors::TextPrimary().ToImU32();
			for (const Channel& ch : m_Groups[row.GroupIndex].Channels) if (ch.Curve == row.Curve) color = ch.Color;
			const bool active = row.Curve == m_ActiveCurve;
			if (!active) color = (color & 0x00FFFFFF) | (curve.Muted ? 0x50000000 : 0xB0000000);
			float scale = 1.0f, offset = 0.0f;
			if (m_Normalize) CurveNormalization(curve, scale, offset);

			std::vector<ImVec2> pts;
			pts.reserve(size_t(m_CanvasW / 2.0f) + 2);
			for (float x = c0.x; x <= c1.x + 2.0f; x += 2.0f) {
				const float v = curve.Evaluate(XToFrame(x));
				pts.emplace_back(x, ValueToY(v * scale + offset));
			}
			dl->AddPolyline(pts.data(), int(pts.size()), color, ImDrawFlags_None, active ? 2.0f : 1.4f);

			// Baked clips key every frame: when keys are packed tighter than ~8 px, unselected
			// keys of curves other than the active one are small dots so the curve stays readable
			const int nkeys = int(curve.Keys.size());
			const float spacing = nkeys > 1 ? (curve.Keys.back().Co.x - curve.Keys.front().Co.x) / float(nkeys - 1) * m_PixelsPerFrame : 1e9f;
			const bool dense = spacing < 8.0f && !active;
			for (int i = 0; i < nkeys; i++) {
				const Anim::Keyframe& k = curve.Keys[i];
				const ImVec2 p(FrameToX(k.Co.x), ValueToY(k.Co.y * scale + offset));
				const bool showHandles = (m_ShowAllHandles || k.Select) && k.Interp == Interpolation::Bezier;
				const bool prevBezier = i > 0 && curve.Keys[i - 1].Interp == Interpolation::Bezier;
				if (showHandles || (k.Select && prevBezier)) {
					auto handle = [&](const glm::vec2& h, int part, bool shown) {
						if (!shown) return;
						const ImVec2 hp(FrameToX(h.x), ValueToY(h.y * scale + offset));
						const bool sel = (k.Select & (part == 1 ? KeySelect::Left : KeySelect::Right)) != 0;
						dl->AddLine(p, hp, sel ? UI::Colors::PrimaryHover().WithAlpha(220.0f / 255.0f).ToImU32() : UI::Colors::TextSecondary().WithAlpha(200.0f / 255.0f).ToImU32());
						dl->AddCircleFilled(hp, 3.5f, sel ? UI::Colors::PrimaryHover().ToImU32() : UI::Colors::Border().ToImU32());
						dl->AddCircle(hp, 3.5f, UI::Colors::TextPrimary().ToImU32());
						hits.push_back({ row.Curve, i, part, hp.x, hp.y });
					};
					handle(k.HandleLeft, 1, i > 0 && prevBezier);
					handle(k.HandleRight, 2, i + 1 < int(curve.Keys.size()) && k.Interp == Interpolation::Bezier);
				}
				const bool sel = (k.Select & KeySelect::Key) != 0;
				if (dense && !sel) {
					if (p.x >= c0.x - 2 && p.x <= c1.x + 2) dl->AddRectFilled(ImVec2(p.x - 1.0f, p.y - 1.0f), ImVec2(p.x + 1.0f, p.y + 1.0f), color);
					hits.push_back({ row.Curve, i, 0, p.x, p.y });
					continue;
				}
				dl->AddRectFilled(ImVec2(p.x - 3.5f, p.y - 3.5f), ImVec2(p.x + 3.5f, p.y + 3.5f), sel ? UI::Colors::PrimaryHover().ToImU32() : UI::Colors::Border().ToImU32());
				dl->AddRect(ImVec2(p.x - 3.5f, p.y - 3.5f), ImVec2(p.x + 3.5f, p.y + 3.5f), sel ? IM_COL32(255, 255, 255, 255) : color);
				hits.push_back({ row.Curve, i, 0, p.x, p.y });
			}
		}

		const float cx = FrameToX(CurrentFrame(t));
		dl->AddLine(ImVec2(cx, c0.y), ImVec2(cx, c1.y), UI::Colors::Info().ToImU32(), 2.0f);
		if (m_Transform != KeyTransform::None && m_AxisLock && m_TransformModal) {
			const char* lock = m_AxisLock == 1 ? "Time only (X)" : "Value only (Y)";
			dl->AddText(ImVec2(c0.x + 8, c1.y - 20), UI::Colors::Warning().Lighter(0.15f).ToImU32(), lock);
		}

		const ImVec2 mouse = io.MousePos;
		if (m_BoxSelecting) {
			const ImVec2 a(std::min(m_BoxStart.x, mouse.x), std::min(m_BoxStart.y, mouse.y)), b(std::max(m_BoxStart.x, mouse.x), std::max(m_BoxStart.y, mouse.y));
			dl->AddRectFilled(a, b, UI::Colors::TextPrimary().WithAlpha(25.0f / 255.0f).ToImU32());
			dl->AddRect(a, b, UI::Colors::TextPrimary().WithAlpha(120.0f / 255.0f).ToImU32());
			if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
				m_BoxSelecting = false;
				const bool tiny = std::abs(b.x - a.x) < 3.0f && std::abs(b.y - a.y) < 3.0f;
				if (!m_BoxExtend) SelectAll(t, 0);
				if (!tiny)
					for (const Hit& h : hits)
						if (h.Part == 0 && h.X >= a.x && h.X <= b.x && h.Y >= a.y && h.Y <= b.y)
							action.Curves[h.Curve].Keys[h.Key].Select = KeySelect::All;
			}
		}
		dl->PopClipRect();

		DrawRuler(t, ImVec2(m_CanvasX, origin.y), m_CanvasW);
		HandleScrub(t, ImVec2(m_CanvasX, origin.y), m_CanvasW);
		ZoomPan(true);

		const bool inCanvas = hovered && mouse.x >= c0.x && mouse.y >= c0.y && mouse.x < c1.x && mouse.y < c1.y;
		static bool s_PendingDrag = false;
		static int s_PendingPart = 0;
		static ImVec2 s_PressPos{};
		if (inCanvas && m_Transform == KeyTransform::None && !m_Scrubbing && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
			// Ctrl+click: a key on the active curve where the mouse is
			if (io.KeyCtrl && m_ActiveCurve >= 0 && m_ActiveCurve < int(action.Curves.size())) {
				FCurve& curve = action.Curves[m_ActiveCurve];
				float scale = 1.0f, offset = 0.0f;
				if (m_Normalize) CurveNormalization(curve, scale, offset);
				float frame = XToFrame(mouse.x);
				if (m_Snap) frame = std::round(frame);
				SelectAll(t, 0);
				const int i = curve.InsertKey(frame, (YToValue(mouse.y) - offset) / scale);
				curve.Keys[i].Select = KeySelect::All;
				Commit(t);
			}
			else {
				const Hit* best = nullptr;
				float bestDist = 8.0f;
				for (const Hit& h : hits) {
					const float d = std::hypot(h.X - mouse.x, h.Y - mouse.y);
					// Keys win over handles at the same spot
					if (d < bestDist - (h.Part == 0 ? 0.5f : 0.0f)) { bestDist = d; best = &h; }
				}
				if (best) {
					Anim::Keyframe& k = action.Curves[best->Curve].Keys[best->Key];
					const uint8_t part = best->Part == 0 ? uint8_t(KeySelect::All) : best->Part == 1 ? uint8_t(KeySelect::Left) : uint8_t(KeySelect::Right);
					const bool selected = best->Part == 0 ? (k.Select & KeySelect::Key) != 0 : (k.Select & part) != 0;
					if (io.KeyShift) k.Select = selected ? uint8_t(k.Select & ~part) : uint8_t(k.Select | part);
					else if (!selected) { SelectAll(t, 0); k.Select = part; }
					m_ActiveCurve = best->Curve;
					s_PendingDrag = !io.KeyShift;
					s_PendingPart = best->Part;
					s_PressPos = mouse;
					m_DragHandleCurve = best->Curve; m_DragHandleKey = best->Key; m_DragHandleSide = best->Part;
				}
				else {
					m_BoxSelecting = true;
					m_BoxExtend = io.KeyShift;
					m_BoxStart = mouse;
				}
			}
		}
		if (s_PendingDrag) {
			if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) s_PendingDrag = false;
			else if (std::hypot(mouse.x - s_PressPos.x, mouse.y - s_PressPos.y) > 3.0f) {
				s_PendingDrag = false;
				// A handle alone is shaped; a key (or several) moves
				Anim::Keyframe& k = action.Curves[m_DragHandleCurve].Keys[m_DragHandleKey];
				const bool handleOnly = s_PendingPart != 0 && !(k.Select & KeySelect::Key);
				BeginKeyTransform(t, handleOnly ? KeyTransform::MoveHandle : KeyTransform::Move, false);
				m_TransformStartMouse = s_PressPos;
			}
		}
		if (inCanvas && ImGui::IsMouseClicked(ImGuiMouseButton_Right) && m_Transform == KeyTransform::None) ImGui::OpenPopup("##GraphContext");
		if (Menu::Begin("##GraphContext")) {
			if (Menu::Item("Insert Keyframes", Icon::Plus, "I")) InsertKeys(t);
			if (Menu::Item("Copy", Icon::File, "Ctrl+C")) CopySelected(t);
			if (Menu::Item("Paste", Icon::Paste, "Ctrl+V", !m_Clipboard.empty())) Paste(t);
			if (Menu::Item("Duplicate", Icon::Duplicate, "Shift+D")) DuplicateSelected(t);
			Menu::Section("Selected keys");
			KeySubmenu(t, KeyChoice::Interpolation, "Interpolation Mode");
			KeySubmenu(t, KeyChoice::Easing, "Easing");
			KeySubmenu(t, KeyChoice::Handle, "Handle Type");
			ImGui::Separator();
			if (Menu::CheckItem("Show All Handles", Icon::Eye, m_ShowAllHandles)) m_ShowAllHandles = !m_ShowAllHandles;
			ImGui::Separator();
			if (Menu::DangerItem("Delete Keyframes", Icon::Trash, "X")) DeleteSelected(t);
			Menu::End();
		}
	}

}
