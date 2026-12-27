#include "stpch.h"
#include "Panels/AnimationEditorPanel.h"
#include "Panels/Animation/AnimEditorCommon.h"

#include "Assets/Animation/ActionAsset.h"
#include "Animation/Curves/Action.h"
#include "UI/Controls/ContextMenu.h"

#include <algorithm>
#include <cmath>

// The Dope Sheet: one row per channel (and a merged row per bone and for the whole action), a
// diamond per key. Click / Shift+click / box select, drag or G to move, S to scale about the
// current frame, right click for the key menu.

namespace Lunex {

	using namespace Anim;
	using namespace AnimEditor;
	namespace Menu = UI::ContextMenu;
	using UI::Icon;

	namespace {
		struct KeyRef { int Curve; int Key; };
		struct Mark {
			float Frame;
			std::vector<KeyRef> Keys;
			bool Selected = false;
			KeyType Type = KeyType::Keyframe;
		};

		// Keys of the given curves merged by frame
		std::vector<Mark> Marks(const Action& action, const std::vector<int>& curves) {
			std::vector<Mark> marks;
			for (int c : curves) {
				const auto& keys = action.Curves[c].Keys;
				for (int i = 0; i < int(keys.size()); i++) {
					const float f = keys[i].Co.x;
					auto it = std::find_if(marks.begin(), marks.end(), [&](const Mark& m) { return std::abs(m.Frame - f) < 1e-3f; });
					if (it == marks.end()) { marks.push_back({ f, {}, false, keys[i].Type }); it = marks.end() - 1; }
					it->Keys.push_back({ c, i });
					it->Selected |= (keys[i].Select & KeySelect::Key) != 0;
				}
			}
			std::sort(marks.begin(), marks.end(), [](const Mark& a, const Mark& b) { return a.Frame < b.Frame; });
			return marks;
		}

		void Diamond(ImDrawList* dl, ImVec2 c, float r, ImU32 fill, bool selected) {
			const ImVec2 p[4] = { { c.x, c.y - r }, { c.x + r, c.y }, { c.x, c.y + r }, { c.x - r, c.y } };
			dl->AddConvexPolyFilled(p, 4, fill);
			dl->AddPolyline(p, 4, selected ? IM_COL32(255, 255, 255, 255) : UI::Colors::Border().ToImU32(), ImDrawFlags_Closed, 1.0f);
		}
	}

	void AnimationEditorPanel::DrawDopeSheet(Target& t, const ImVec2& origin, const ImVec2& size) {
		Action& action = t.Action->Data;
		ImDrawList* dl = ImGui::GetWindowDrawList();
		ImGuiIO& io = ImGui::GetIO();

		m_CanvasX = origin.x + kChannelWidth;
		m_CanvasY = origin.y + kRulerHeight;
		m_CanvasW = std::max(size.x - kChannelWidth, 10.0f);
		m_CanvasH = std::max(size.y - kRulerHeight, 10.0f);
		if (!m_ViewInitialized) { ViewAll(t); m_ViewInitialized = true; }

		// Takes the mouse over the whole area (the window is not dragged)
		ImGui::SetCursorScreenPos(ImVec2(m_CanvasX, origin.y));
		ImGui::InvisibleButton("##DopeSheet", ImVec2(m_CanvasW, size.y), ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
		const bool hovered = ImGui::IsItemHovered();

		DrawChannelList(t, origin, size);

		const ImVec2 c0(m_CanvasX, m_CanvasY), c1(m_CanvasX + m_CanvasW, m_CanvasY + m_CanvasH);
		dl->AddRectFilled(c0, c1, UI::Colors::BgLight().Lighter(0.02f).ToImU32());
		dl->PushClipRect(c0, c1, true);

		// Outside the action's range: darker
		const glm::vec2 range = action.Range();
		dl->AddRectFilled(c0, ImVec2(std::max(c0.x, FrameToX(range.x)), c1.y), IM_COL32(0, 0, 0, 50));
		dl->AddRectFilled(ImVec2(std::min(c1.x, FrameToX(range.y)), c0.y), c1, IM_COL32(0, 0, 0, 50));

		// Rows and frame grid
		for (const Row& row : m_Rows) {
			const float y = m_CanvasY + row.Y - m_ChannelScroll;
			if (y + kRowHeight < c0.y || y > c1.y) continue;
			const ImU32 bg = row.Type == Row::Summary ? UI::Colors::BgHover().Lighter(0.03f).WithAlpha(120.0f / 255.0f).ToImU32() : row.Type == Row::GroupRow ? UI::Colors::BgHover().WithAlpha(120.0f / 255.0f).ToImU32() : 0;
			if (bg) dl->AddRectFilled(ImVec2(c0.x, y), ImVec2(c1.x, y + kRowHeight), bg);
			dl->AddLine(ImVec2(c0.x, y + kRowHeight - 1), ImVec2(c1.x, y + kRowHeight - 1), UI::Colors::BgCard().ToImU32());
		}
		const float steps[] = { 1, 2, 5, 10, 20, 50, 100, 200, 500, 1000 };
		float step = 1000.0f;
		for (float s : steps) if (s * m_PixelsPerFrame >= 50.0f) { step = s; break; }
		for (float f = std::floor(m_ViewStart / step) * step; FrameToX(f) < c1.x; f += step)
			dl->AddLine(ImVec2(FrameToX(f), c0.y), ImVec2(FrameToX(f), c1.y), UI::Colors::TextPrimary().WithAlpha(14.0f / 255.0f).ToImU32());

		// Keys
		struct Hit { int Row; Mark M; float X, Y; };
		std::vector<Hit> hits;
		for (int r = 0; r < int(m_Rows.size()); r++) {
			const Row& row = m_Rows[r];
			const float y = m_CanvasY + row.Y - m_ChannelScroll + kRowHeight * 0.5f;
			if (y < c0.y - kRowHeight || y > c1.y + kRowHeight) continue;
			std::vector<int> curves = RowCurves(row);
			const std::vector<Mark> marks = Marks(action, curves);
			// Holds: two keys with the same value on a channel
			if (row.Type == Row::ChannelRow) {
				const auto& keys = action.Curves[row.Curve].Keys;
				for (size_t i = 0; i + 1 < keys.size(); i++)
					if (std::abs(keys[i].Co.y - keys[i + 1].Co.y) < 1e-5f)
						dl->AddRectFilled(ImVec2(FrameToX(keys[i].Co.x), y - 2), ImVec2(FrameToX(keys[i + 1].Co.x), y + 2), UI::Colors::TextMuted().WithAlpha(160.0f / 255.0f).ToImU32());
			}
			for (const Mark& m : marks) {
				const float x = FrameToX(m.Frame);
				if (x < c0.x - 10 || x > c1.x + 10) continue;
				const float radius = row.Type == Row::ChannelRow ? KeySize(m.Type) : 5.0f;
				Diamond(dl, ImVec2(x, y), radius, KeyFill(m.Type, m.Selected), m.Selected);
				hits.push_back({ r, m, x, y });
			}
		}

		// Current frame
		const float cx = FrameToX(CurrentFrame(t));
		dl->AddLine(ImVec2(cx, c0.y), ImVec2(cx, c1.y), UI::Colors::Info().ToImU32(), 2.0f);

		// Box selection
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
						if (h.X >= a.x && h.X <= b.x && h.Y + 6 >= a.y && h.Y - 6 <= b.y)
							for (const KeyRef& k : h.M.Keys) action.Curves[k.Curve].Keys[k.Key].Select = KeySelect::All;
			}
		}
		dl->PopClipRect();

		DrawRuler(t, ImVec2(m_CanvasX, origin.y), m_CanvasW);
		HandleScrub(t, ImVec2(m_CanvasX, origin.y), m_CanvasW);
		ZoomPan(false);

		// Clicks on the keys
		const bool inCanvas = hovered && mouse.x >= c0.x && mouse.y >= c0.y && mouse.x < c1.x && mouse.y < c1.y;
		static bool s_PendingDrag = false;
		static ImVec2 s_PressPos{};
		if (inCanvas && m_Transform == KeyTransform::None && !m_Scrubbing && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
			const Hit* best = nullptr;
			float bestDist = 8.0f;
			for (const Hit& h : hits) {
				const float d = std::max(std::abs(h.X - mouse.x), std::abs(h.Y - mouse.y));
				if (d < bestDist) { bestDist = d; best = &h; }
			}
			if (best) {
				const bool extend = io.KeyShift;
				if (extend) {
					const uint8_t v = best->M.Selected ? 0 : KeySelect::All;
					for (const KeyRef& k : best->M.Keys) action.Curves[k.Curve].Keys[k.Key].Select = v;
				}
				else if (!best->M.Selected) {
					SelectAll(t, 0);
					for (const KeyRef& k : best->M.Keys) action.Curves[k.Curve].Keys[k.Key].Select = KeySelect::All;
				}
				const Row& row = m_Rows[best->Row];
				if (row.Type == Row::ChannelRow) { m_ActiveCurve = row.Curve; m_ActiveGroup = row.GroupIndex; }
				else if (row.Type == Row::GroupRow) m_ActiveGroup = row.GroupIndex;
				s_PendingDrag = !extend;
				s_PressPos = mouse;
			}
			else {
				m_BoxSelecting = true;
				m_BoxExtend = io.KeyShift;
				m_BoxStart = mouse;
			}
		}
		// A click on a key that turns into a drag moves the selection
		if (s_PendingDrag) {
			if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) s_PendingDrag = false;
			else if (std::abs(mouse.x - s_PressPos.x) > 3.0f) {
				s_PendingDrag = false;
				BeginKeyTransform(t, KeyTransform::Move, false);
				m_TransformStartMouse = s_PressPos;
			}
		}
		if (inCanvas && ImGui::IsMouseClicked(ImGuiMouseButton_Right) && m_Transform == KeyTransform::None) ImGui::OpenPopup("##DopeContext");
		if (Menu::Begin("##DopeContext")) {
			if (Menu::Item("Insert Keyframes", Icon::Plus, "I")) InsertKeys(t);
			if (Menu::Item("Copy", Icon::File, "Ctrl+C")) CopySelected(t);
			if (Menu::Item("Paste", Icon::Paste, "Ctrl+V", !m_Clipboard.empty())) Paste(t);
			if (Menu::Item("Duplicate", Icon::Duplicate, "Shift+D")) DuplicateSelected(t);
			Menu::Section("Selected keys");
			KeySubmenu(t, KeyChoice::Interpolation, "Interpolation Mode");
			KeySubmenu(t, KeyChoice::Handle, "Handle Type");
			KeySubmenu(t, KeyChoice::Type, "Keyframe Type");
			ImGui::Separator();
			if (Menu::DangerItem("Delete Keyframes", Icon::Trash, "X")) DeleteSelected(t);
			Menu::End();
		}
	}

}
