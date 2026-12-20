#include "stpch.h"
#include "InterfaceGizmo.h"

#include "Editor/Selection/EntitySelection.h"
#include "Interface/UILayout.h"
#include "Scene/Scene.h"
#include "Scene/Components.h"
#include "Scene/Systems/UISystem.h"

#include <imgui.h>

#include <algorithm>
#include <cmath>

namespace Lunex {

	namespace {
		using Element = UIElementComponent;

		enum Part { Left = 1, Right = 2, Top = 4, Bottom = 8, Move = 16, AnchorCorner = 32 };   // AnchorCorner + the sides it has

		constexpr ImU32 kColor = IM_COL32(255, 150, 30, 255), kGuide = IM_COL32(255, 70, 160, 255), kAnchor = IM_COL32(90, 190, 255, 255);
		constexpr float kHandle = 4.5f, kReach = 8.0f, kMagnet = 6.0f;

		bool IsElement(Entity e) { return e && e.HasComponent<Element>(); }
		ImVec2 V(const glm::vec2& p) { return ImVec2(p.x, p.y); }

		void AnchorsOf(const Element& e, glm::vec2& min, glm::vec2& max, glm::vec2& pivot) {
			if (e.Anchor == Element::AnchorPreset::Custom) { min = e.AnchorMin; max = e.AnchorMax; pivot = e.Pivot; }
			else UILayout::Preset(static_cast<int>(e.Anchor), min, max, pivot);
		}

		glm::vec2 OnScreen(const Element& e, const glm::vec2& p) { return glm::vec2(e.ToScreen * glm::vec3(p, 1.0f)); }

		// The screen to the space where the rect of an element is (the one of its parent)
		glm::mat3 ParentSpace(Scene& scene, Entity entity) {
			Entity parent = scene.GetParent(entity);
			return IsElement(parent) ? glm::inverse(parent.GetComponent<Element>().ToScreen) : glm::mat3(1.0f);
		}

		std::vector<Entity> Siblings(Scene& scene, Entity entity) {
			std::vector<Entity> out;
			Entity parent = scene.GetParent(entity);
			for (auto h : scene.GetAllEntitiesWith<Element>()) {
				Entity other{ h, &scene };
				if (other != entity && other.GetComponent<Element>().DrawIndex >= 0 && scene.GetParent(other) == parent) out.push_back(other);
			}
			std::sort(out.begin(), out.end(), [](Entity a, Entity b) { return a.GetComponent<Element>().DrawIndex < b.GetComponent<Element>().DrawIndex; });
			return out;
		}

		// Moves the edges given (bits of Part) of `r` to the nearest line of the others
		void Magnet(glm::vec4& r, int part, const std::vector<glm::vec4>& others, ImDrawList* dl) {
			for (int a = 0; a < 2; a++) {
				const int low = a ? Top : Left, high = a ? Bottom : Right;
				std::vector<float> mine;
				if (part == Move) mine = { r[a], r[a] + r[a + 2] * 0.5f, r[a] + r[a + 2] };
				else if (part & low) mine = { r[a] };
				else if (part & high) mine = { r[a] + r[a + 2] };
				float best = kMagnet, line = 0.0f;
				bool found = false;
				for (float m : mine) for (const glm::vec4& o : others) for (float k : { 0.0f, 0.5f, 1.0f }) {
					const float at = o[a] + o[a + 2] * k;
					if (std::abs(at - m) >= std::abs(best)) continue;
					best = at - m;
					line = at;
					found = true;
				}
				if (!found) continue;
				if (part == Move) r[a] += best;
				else if (part & low) { r[a] += best; r[a + 2] -= best; }
				else r[a + 2] += best;
				// As long as everything on that line
				float from = r[1 - a], to = r[1 - a] + r[3 - a];
				for (const glm::vec4& o : others)
					for (float k : { 0.0f, 0.5f, 1.0f })
						if (std::abs(o[a] + o[a + 2] * k - line) < 0.5f) { from = std::min(from, o[1 - a]); to = std::max(to, o[1 - a] + o[3 - a]); }
				if (a) dl->AddLine(ImVec2(from, line), ImVec2(to, line), kGuide, 1.0f);
				else dl->AddLine(ImVec2(line, from), ImVec2(line, to), kGuide, 1.0f);
			}
		}

		float ToGrid(float at, float origin, float grid) { return origin + std::round((at - origin) / grid) * grid; }
	}

	// ============================================================================
	// EDITS
	// ============================================================================

	void InterfaceGizmo::SetRect(Entity entity, const glm::vec4& rect) {
		Element& e = entity.GetComponent<Element>();
		const float unit = std::max(e.UnitScale, 1e-4f);
		if (IsInContainer(*entity.GetScene(), entity)) {   // it only decides its size
			if (!e.FitWidth) e.Size.x = std::round(rect.z / unit);
			if (!e.FitHeight) e.Size.y = std::round(rect.w / unit);
			return;
		}
		glm::vec2 min, max, pivot, position, size;
		AnchorsOf(e, min, max, pivot);
		UILayout::KeepRect(rect / unit, e.ParentRect / unit, min, max, pivot, position, size);
		// A size that comes from the content stays as it was written
		if (e.FitWidth && max.x <= min.x) size.x = e.Size.x;
		if (e.FitHeight && max.y <= min.y) size.y = e.Size.y;
		e.Position = glm::round(position * 100.0f) / 100.0f;
		e.Size = glm::round(size * 100.0f) / 100.0f;
	}

	void InterfaceGizmo::SetAnchors(Entity entity, const glm::vec2& min, const glm::vec2& max, const glm::vec2& pivot) {
		Element& e = entity.GetComponent<Element>();
		const glm::vec4 rect = e.Rect;
		e.Anchor = Element::AnchorPreset::Custom;
		e.AnchorMin = min;
		e.AnchorMax = max;
		e.Pivot = pivot;
		if (e.DrawIndex >= 0 && !IsInContainer(*entity.GetScene(), entity)) SetRect(entity, rect);
	}

	void InterfaceGizmo::SetAnchorPreset(Entity entity, int preset, bool alsoMove) {
		Element& e = entity.GetComponent<Element>();
		const glm::vec4 rect = e.Rect;
		e.Anchor = static_cast<Element::AnchorPreset>(preset);
		if (IsInContainer(*entity.GetScene(), entity)) return;   // (there its size is always its size)
		if (e.DrawIndex >= 0) SetRect(entity, rect);
		if (!alsoMove) return;
		e.Position = glm::vec2(0.0f);
		if (e.Anchor == Element::AnchorPreset::Stretch) e.Size = glm::vec2(0.0f);
	}

	bool InterfaceGizmo::IsInContainer(Scene& scene, Entity entity) {
		Entity parent = scene.GetParent(entity);
		return IsElement(parent) && parent.GetComponent<Element>().Layout != 0 && !entity.GetComponent<Element>().IgnoreLayout;
	}

	void InterfaceGizmo::Nudge(Scene& scene, const EntitySelection& selection, const glm::vec2& units) {
		for (Entity entity : selection.GetTopLevel()) {
			if (!IsElement(entity) || IsInContainer(scene, entity) || entity.GetComponent<Element>().DrawIndex < 0) continue;
			const Element& e = entity.GetComponent<Element>();
			SetRect(entity, e.Rect + glm::vec4(units * e.UnitScale, 0.0f, 0.0f));
		}
	}

	void InterfaceGizmo::AlignSelection(Scene& scene, const EntitySelection& selection, Align how) {
		std::vector<Entity> list;
		for (Entity e : selection.GetTopLevel()) if (IsElement(e) && e.GetComponent<Element>().DrawIndex >= 0 && !IsInContainer(scene, e)) list.push_back(e);
		if (list.empty()) return;
		const int axis = how == Align::Top || how == Align::CenterY || how == Align::Bottom || how == Align::SpaceY ? 1 : 0;
		auto rect = [](Entity e) -> const glm::vec4& { return e.GetComponent<Element>().Rect; };

		if (how == Align::SpaceX || how == Align::SpaceY) {
			if (list.size() < 3) return;
			std::sort(list.begin(), list.end(), [&](Entity a, Entity b) { return rect(a)[axis] < rect(b)[axis]; });
			float used = 0.0f;
			for (Entity e : list) used += rect(e)[axis + 2];
			float at = rect(list.front())[axis];
			const float gap = (rect(list.back())[axis] + rect(list.back())[axis + 2] - at - used) / static_cast<float>(list.size() - 1);
			for (Entity e : list) {
				glm::vec4 r = rect(e);
				r[axis] = at;
				at += r[axis + 2] + gap;
				SetRect(e, r);
			}
			return;
		}
		const float k = how == Align::Left || how == Align::Top ? 0.0f : how == Align::Right || how == Align::Bottom ? 1.0f : 0.5f;
		Entity active = IsElement(selection.GetActive()) ? selection.GetActive() : list.front();
		for (Entity e : list) {
			if (list.size() > 1 && e == active) continue;
			const glm::vec4 to = list.size() > 1 ? rect(active) : e.GetComponent<Element>().ParentRect;
			glm::vec4 r = rect(e);
			r[axis] = to[axis] + (to[axis + 2] - r[axis + 2]) * k;
			SetRect(e, r);
		}
	}

	// ============================================================================
	// DRAGS
	// ============================================================================

	void InterfaceGizmo::Begin(Scene& scene, EntitySelection& selection, int part, const glm::vec2& mouse) {
		m_Part = part;
		m_Start = mouse;
		m_Moving = false;
		m_Entity = selection.GetActive();
		m_Moved.clear();
		if (part != Move) { m_Moved.push_back({ m_Entity, m_Entity.GetComponent<Element>().Rect }); return; }
		for (Entity e : selection.GetTopLevel())
			if (IsElement(e) && !IsInContainer(scene, e)) m_Moved.push_back({ e, e.GetComponent<Element>().Rect });
	}

	void InterfaceGizmo::DragInContainer(Scene& scene, ImDrawList* dl, const glm::vec2& mouse) {
		const Element& box = scene.GetParent(m_Entity).GetComponent<Element>();
		const glm::vec2 p(glm::inverse(box.ToScreen) * glm::vec3(mouse, 1.0f));
		std::vector<Entity> flow;
		for (Entity e : Siblings(scene, m_Entity)) if (!e.GetComponent<Element>().IgnoreLayout) flow.push_back(e);
		// After every sibling whose middle is before the mouse
		size_t place = 0;
		for (Entity e : flow) {
			const glm::vec4& r = e.GetComponent<Element>().Rect;
			const glm::vec2 middle(r.x + r.z * 0.5f, r.y + r.w * 0.5f);
			if (box.Layout == 1 ? middle.x < p.x : box.Layout == 2 ? middle.y < p.y : r.y + r.w < p.y || (r.y <= p.y && middle.x < p.x)) place++;
		}
		const glm::vec4& r = m_Entity.GetComponent<Element>().Rect;
		dl->AddRectFilled(V(OnScreen(box, { r.x, r.y })), V(OnScreen(box, { r.x + r.z, r.y + r.w })), IM_COL32(90, 190, 255, 60));
		flow.insert(flow.begin() + static_cast<std::ptrdiff_t>(place), m_Entity);
		if (std::is_sorted(flow.begin(), flow.end(), [](Entity a, Entity b) { return a.GetComponent<Element>().DrawIndex < b.GetComponent<Element>().DrawIndex; })) return;
		for (size_t i = 0; i < flow.size(); i++) flow[i].GetComponent<Element>().Order = static_cast<int>(i);
	}

	void InterfaceGizmo::Drag(Scene& scene, ImDrawList* dl, const glm::vec2& mouse, const Options& options) {
		const ImGuiIO& io = ImGui::GetIO();
		if (m_Part == Move && m_Moved.empty()) {
			if (IsElement(m_Entity) && IsInContainer(scene, m_Entity)) DragInContainer(scene, dl, mouse);
			return;
		}
		if (m_Moved.empty() || !IsElement(m_Moved[0].E)) return;
		const Element& first = m_Moved[0].E.GetComponent<Element>();
		glm::mat3 space = ParentSpace(scene, m_Moved[0].E);
		if (m_Part != Move && first.Rotation != 0.0f) {   // along the sides of a rotated element
			const float a = glm::radians(-first.Rotation), c = std::cos(a), s = std::sin(a);
			space = glm::mat3(c, s, 0.0f, -s, c, 0.0f, 0.0f, 0.0f, 1.0f) * space;
		}
		glm::vec2 delta = glm::vec2(space * glm::vec3(mouse, 1.0f)) - glm::vec2(space * glm::vec3(m_Start, 1.0f));
		const bool snap = options.Snap && !io.KeyAlt && first.Rotation == 0.0f;
		const float grid = io.KeyAlt ? 0.0f : options.Grid * first.UnitScale;

		std::vector<glm::vec4> others{ first.ParentRect };
		if (snap) for (Entity e : Siblings(scene, m_Moved[0].E))
			if (std::none_of(m_Moved.begin(), m_Moved.end(), [&](const Moved& m) { return m.E == e; })) others.push_back(e.GetComponent<Element>().Rect);

		const glm::vec4 was = m_Moved[0].Rect;
		glm::vec4 r = was;
		if (m_Part == Move) {
			if (io.KeyShift) (std::abs(delta.x) > std::abs(delta.y) ? delta.y : delta.x) = 0.0f;
			r.x += delta.x;
			r.y += delta.y;
			if (grid > 0.0f) for (int a = 0; a < 2; a++) r[a] = ToGrid(r[a], others[0][a], grid);
			else if (snap) Magnet(r, Move, others, dl);
			for (const Moved& m : m_Moved) if (IsElement(m.E)) SetRect(m.E, m.Rect + glm::vec4(r.x - was.x, r.y - was.y, 0.0f, 0.0f));
			return;
		}
		for (int a = 0; a < 2; a++) {
			const int low = a ? Top : Left, high = a ? Bottom : Right;
			const float end = r[a] + r[a + 2];
			if (m_Part & low) {
				r[a] += delta[a];
				if (grid > 0.0f) r[a] = ToGrid(r[a], others[0][a], grid);
				r[a + 2] = end - r[a];
			}
			else if (m_Part & high) {
				r[a + 2] += delta[a];
				if (grid > 0.0f) r[a + 2] = ToGrid(r[a] + r[a + 2], others[0][a], grid) - r[a];
			}
		}
		if (snap && grid <= 0.0f && !io.KeyShift) Magnet(r, m_Part, others, dl);
		const bool corner = (m_Part & (Left | Right)) && (m_Part & (Top | Bottom));
		if (io.KeyShift && corner && was.z > 1.0f && was.w > 1.0f) {   // same shape
			const float k = std::max(std::abs(r.z / was.z), std::abs(r.w / was.w));
			if (m_Part & Left) r.x = was.x + was.z - was.z * k;
			if (m_Part & Top) r.y = was.y + was.w - was.w * k;
			r.z = was.z * k;
			r.w = was.w * k;
		}
		constexpr float kLeast = 4.0f;
		if (r.z < kLeast) { if (m_Part & Left) r.x += r.z - kLeast; r.z = kLeast; }
		if (r.w < kLeast) { if (m_Part & Top) r.y += r.w - kLeast; r.w = kLeast; }
		SetRect(m_Moved[0].E, r);
	}

	void InterfaceGizmo::DragAnchor(const glm::vec2& mouse, bool snap) {
		if (!IsElement(m_Entity)) return;
		const Element& e = m_Entity.GetComponent<Element>();
		const glm::vec4 p = e.ParentRect;
		const glm::vec2 extent = glm::max(glm::vec2(p.z, p.w), glm::vec2(1.0f));
		glm::vec2 at = glm::clamp((mouse - glm::vec2(p.x, p.y)) / extent, glm::vec2(0.0f), glm::vec2(1.0f)), min, max, pivot;
		AnchorsOf(e, min, max, pivot);
		for (int a = 0; a < 2; a++) {
			const float from = (e.Rect[a] - p[a]) / extent[a], size = e.Rect[a + 2] / extent[a];
			if (snap) for (float s : { 0.0f, 0.25f, 1.0f / 3.0f, 0.5f, 2.0f / 3.0f, 0.75f, 1.0f, from, from + size * 0.5f, from + size })
				if (std::abs(at[a] - s) < 0.015f) { at[a] = std::clamp(s, 0.0f, 1.0f); break; }
			if (m_Part & (a ? Top : Left)) min[a] = std::min(at[a], max[a]);
			else max[a] = std::max(at[a], min[a]);
		}
		SetAnchors(m_Entity, min, max, pivot);
	}

	// ============================================================================
	// DRAW
	// ============================================================================

	void InterfaceGizmo::Draw(Scene& scene, EntitySelection& selection, ImDrawList* dl, bool hovered, const Options& options) {
		const ImGuiIO& io = ImGui::GetIO();
		const glm::vec2 mouse(io.MousePos.x, io.MousePos.y);
		if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) m_Part = 0;
		m_Over = m_Part != 0;

		Entity active = selection.GetActive();
		const bool shown = IsElement(active) && active.GetComponent<Element>().DrawIndex >= 0;

		for (Entity other : selection.GetAll()) {
			if (!IsElement(other) || other == active || other.GetComponent<Element>().DrawIndex < 0) continue;
			const Element& e = other.GetComponent<Element>();
			const ImVec2 corners[4] = { V(OnScreen(e, { e.Rect.x, e.Rect.y })), V(OnScreen(e, { e.Rect.x + e.Rect.z, e.Rect.y })),
				V(OnScreen(e, { e.Rect.x + e.Rect.z, e.Rect.y + e.Rect.w })), V(OnScreen(e, { e.Rect.x, e.Rect.y + e.Rect.w })) };
			dl->AddPolyline(corners, 4, IM_COL32(255, 190, 110, 255), ImDrawFlags_Closed, 1.5f);
		}

		// What the mouse has under it: an anchor, a side or corner, or an element
		int part = 0;
		if (shown) {
			const Element& e = active.GetComponent<Element>();
			const bool flow = IsInContainer(scene, active);
			if (options.Anchors && !flow) {
				glm::vec2 min, max, pivot;
				AnchorsOf(e, min, max, pivot);
				const glm::vec4 p = e.ParentRect;
				dl->AddRect(ImVec2(p.x, p.y), ImVec2(p.x + p.z, p.y + p.w), IM_COL32(90, 190, 255, 90));
				// Four petals around the anchors, together when they are the same point
				for (int c = 0; c < 4; c++) {
					const bool right = (c & 1) != 0, low = (c & 2) != 0;
					const glm::vec2 at(p.x + p.z * (right ? max.x : min.x), p.y + p.w * (low ? max.y : min.y)), out(right ? 1.0f : -1.0f, low ? 1.0f : -1.0f);
					const glm::vec2 to = mouse - at;
					const bool on = to.x * out.x >= 0.0f && to.y * out.y >= 0.0f && std::abs(to.x) < 14.0f && std::abs(to.y) < 14.0f;
					dl->AddQuadFilled(V(at), V(at + out * glm::vec2(13.0f, 4.0f)), V(at + out * 10.0f), V(at + out * glm::vec2(4.0f, 13.0f)), on ? IM_COL32(200, 235, 255, 255) : kAnchor);
					dl->AddQuad(V(at), V(at + out * glm::vec2(13.0f, 4.0f)), V(at + out * 10.0f), V(at + out * glm::vec2(4.0f, 13.0f)), IM_COL32(10, 30, 45, 255));
					if (on) part = AnchorCorner | (right ? Right : Left) | (low ? Bottom : Top);
				}
			}
			const glm::vec4 r = e.Rect;
			for (int y = 0; y < 3; y++)
				for (int x = 0; x < 3; x++) {
					if ((x == 1 && y == 1) || (flow && (x == 0 || y == 0))) continue;   // in a container its start is given
					const glm::vec2 at = OnScreen(e, { r.x + r.z * 0.5f * static_cast<float>(x), r.y + r.w * 0.5f * static_cast<float>(y) });
					const bool on = std::abs(mouse.x - at.x) < kReach && std::abs(mouse.y - at.y) < kReach;
					dl->AddRectFilled(ImVec2(at.x - kHandle, at.y - kHandle), ImVec2(at.x + kHandle, at.y + kHandle), on ? IM_COL32_WHITE : kColor);
					dl->AddRect(ImVec2(at.x - kHandle, at.y - kHandle), ImVec2(at.x + kHandle, at.y + kHandle), IM_COL32(20, 20, 20, 255));
					if (on) part = (x == 0 ? Left : x == 2 ? Right : 0) | (y == 0 ? Top : y == 2 ? Bottom : 0);   // before an anchor there
				}
		}

		Entity picked = hovered && !part ? UISystem::Pick(scene, mouse) : Entity{};
		if (hovered && (part || picked)) m_Over = true;
		if (hovered && !m_Part && part) {
			const bool h = (part & (Left | Right)) != 0, v = (part & (Top | Bottom)) != 0;
			if (part & AnchorCorner) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
			else if (h && v) ImGui::SetMouseCursor(((part & Left) != 0) == ((part & Top) != 0) ? ImGuiMouseCursor_ResizeNWSE : ImGuiMouseCursor_ResizeNESW);
			else ImGui::SetMouseCursor(h ? ImGuiMouseCursor_ResizeEW : ImGuiMouseCursor_ResizeNS);
		}
		if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
			if (part) Begin(scene, selection, part, mouse);
			else if (io.KeyCtrl && shown) Begin(scene, selection, Move, mouse);   // what is selected, under anything
			else if (picked) {
				if (io.KeyShift) selection.Toggle(picked);
				else if (selection.Contains(picked)) selection.SetActive(picked);
				else selection.Select(picked);
				if (selection.Contains(picked)) Begin(scene, selection, Move, mouse);
			}
			else if (options.ClearOnEmpty) selection.Clear();
		}

		if (!m_Part) return;
		if (glm::distance(mouse, m_Start) > 3.0f) m_Moving = true;
		if (!m_Moving) return;
		if (m_Part & AnchorCorner) DragAnchor(mouse, !io.KeyAlt);
		else Drag(scene, dl, mouse, options);
		if (!IsElement(m_Entity)) return;

		// Where it is now, in the units of the canvas
		const Element& e = m_Entity.GetComponent<Element>();
		const float unit = std::max(e.UnitScale, 1e-4f);
		char text[96];
		if (m_Part & AnchorCorner) {
			glm::vec2 min, max, pivot;
			AnchorsOf(e, min, max, pivot);
			std::snprintf(text, sizeof(text), "%.0f%% - %.0f%%   %.0f%% - %.0f%%", min.x * 100.0f, max.x * 100.0f, min.y * 100.0f, max.y * 100.0f);
		}
		else if (m_Part == Move) std::snprintf(text, sizeof(text), "%.0f, %.0f", (e.Rect.x - e.ParentRect.x) / unit, (e.Rect.y - e.ParentRect.y) / unit);
		else std::snprintf(text, sizeof(text), "%.0f x %.0f", e.Rect.z / unit, e.Rect.w / unit);
		const ImVec2 size = ImGui::CalcTextSize(text), at(mouse.x + 14.0f, mouse.y + 18.0f);
		dl->AddRectFilled(ImVec2(at.x - 5.0f, at.y - 3.0f), ImVec2(at.x + size.x + 5.0f, at.y + size.y + 3.0f), IM_COL32(15, 16, 20, 230), 4.0f);
		dl->AddText(at, IM_COL32_WHITE, text);
	}

}
