#include "stpch.h"
#include "HairStudioCommon.h"

#include "RHI/RHI.h"
#include "UI/Controls/ValueSlider.h"
#include "UI/LunexUI.h"

#include <glm/gtc/matrix_transform.hpp>
#include <imgui.h>

#include <algorithm>
#include <array>
#include <cmath>

namespace Lunex {

	using namespace Nature;
	using UI::Icon;

	namespace {
		using Tool = HairStudioPanel::Tool;
		constexpr float kDab = 1.0f / 30.0f;

		struct ToolInfo { Tool Is; const char* Name; const char* Help; ImGuiKey Key; };
		constexpr ToolInfo kTools[] = {
			{ Tool::Comb, "Comb", "Drag: the hair goes the way the mouse goes", ImGuiKey_C },
			{ Tool::Add, "Add Hair", "Hair grows where you paint (Ctrl: takes it out)", ImGuiKey_A },
			{ Tool::Remove, "Remove Hair", "No hair where you paint (Ctrl: adds it)", ImGuiKey_X },
			{ Tool::Lengthen, "Lengthen", "Longer while held (Ctrl: cuts it)", ImGuiKey_L },
			{ Tool::Shorten, "Cut", "Scissors: the hair ends where you pass (Ctrl: longer)", ImGuiKey_K },
			{ Tool::Smooth, "Smooth", "As the hair around it (Shift, with any brush)", ImGuiKey_S },
			{ Tool::Puff, "Puff", "Stands it up (Ctrl: lays it down)", ImGuiKey_P },
			{ Tool::Flatten, "Flatten", "Lays it on the skin (Ctrl: stands it up)", ImGuiKey_None },
			{ Tool::Gel, "Gel", "Holds it: where it is painted it does not move (Ctrl: washes it)", ImGuiKey_G },
			{ Tool::Wash, "Wash", "Takes the gel out (Ctrl: puts it)", ImGuiKey_None },
			{ Tool::Tie, "Tie", "Click the head: what hair there is near is tied there. Then drag its points", ImGuiKey_T },
			{ Tool::Gather, "Gather", "The hair you paint goes into the chosen tie (Ctrl: lets it loose)", ImGuiKey_None },
			{ Tool::Let, "Let Loose", "Takes hair out of what is tied", ImGuiKey_None },
		};
		static_assert(std::size(kTools) == static_cast<size_t>(Tool::Count));
		const ToolInfo& Info(Tool tool) { return kTools[static_cast<size_t>(tool)]; }

		ImU32 TieColor(int tie) {
			constexpr ImU32 colors[] = { IM_COL32(255, 170, 70, 255), IM_COL32(90, 200, 255, 255), IM_COL32(160, 230, 100, 255), IM_COL32(240, 120, 200, 255), IM_COL32(190, 150, 255, 255), IM_COL32(255, 230, 90, 255) };
			return colors[static_cast<size_t>(std::max(tie, 0)) % std::size(colors)];
		}

		// The pictures of the tools, drawn so they are sharp at any size
		void DrawTool(ImDrawList* dl, Tool tool, ImVec2 c, float s, ImU32 col) {
			const auto at = [&](float x, float y) { return ImVec2(c.x + s * x, c.y + s * y); };
			const auto line = [&](float x0, float y0, float x1, float y1) { dl->AddLine(at(x0, y0), at(x1, y1), col, s * 0.08f); };
			const auto skin = [&] { dl->AddBezierQuadratic(at(-0.42f, 0.36f), at(0.0f, 0.2f), at(0.42f, 0.36f), col, s * 0.08f); };
			switch (tool) {
				case Tool::Comb: line(-0.36f, -0.18f, 0.36f, -0.18f); for (int k = -3; k <= 3; k++) line(k * 0.11f, -0.18f, k * 0.11f, 0.24f); break;
				case Tool::Add: skin(); for (int k = -1; k <= 1; k++) line(k * 0.2f - 0.1f, 0.26f, k * 0.24f - 0.1f, -0.06f); line(0.14f, -0.28f, 0.42f, -0.28f); line(0.28f, -0.42f, 0.28f, -0.14f); break;
				case Tool::Remove: skin(); for (int k = -1; k <= 1; k++) line(k * 0.2f - 0.1f, 0.26f, k * 0.24f - 0.1f, -0.06f); line(0.14f, -0.28f, 0.42f, -0.28f); break;
				case Tool::Lengthen: skin(); line(0.0f, -0.38f, 0.0f, 0.2f); line(0.0f, -0.38f, -0.16f, -0.18f); line(0.0f, -0.38f, 0.16f, -0.18f); break;
				case Tool::Shorten:   // scissors
					dl->AddCircle(at(-0.2f, 0.28f), s * 0.11f, col, 0, s * 0.07f); dl->AddCircle(at(0.2f, 0.28f), s * 0.11f, col, 0, s * 0.07f);
					line(-0.14f, 0.18f, 0.2f, -0.38f); line(0.14f, 0.18f, -0.2f, -0.38f);
					break;
				case Tool::Smooth: for (int k = 0; k < 2; k++) { const float y = -0.14f + 0.28f * k; dl->AddBezierCubic(at(-0.36f, y), at(-0.12f, y - 0.2f), at(0.12f, y + 0.2f), at(0.36f, y), col, s * 0.08f); } break;
				case Tool::Puff: skin(); for (int k = -2; k <= 2; k++) line(k * 0.1f, 0.24f, k * 0.19f, -0.34f); break;
				case Tool::Flatten: for (int k = -1; k <= 1; k++) line(-0.32f + 0.12f * k, 0.26f, 0.28f + 0.12f * k, 0.04f); line(-0.44f, 0.34f, 0.44f, 0.34f); break;
				case Tool::Gel:       // a drop
				case Tool::Wash:
					dl->PathLineTo(at(0.0f, -0.4f)); dl->PathBezierQuadraticCurveTo(at(0.34f, 0.04f), at(0.22f, 0.24f)); dl->PathBezierQuadraticCurveTo(at(0.0f, 0.5f), at(-0.22f, 0.24f)); dl->PathBezierQuadraticCurveTo(at(-0.34f, 0.04f), at(0.0f, -0.4f));
					if (tool == Tool::Gel) dl->PathFillConcave(col); else { dl->PathStroke(col, 0, s * 0.08f); line(-0.38f, 0.38f, 0.38f, -0.34f); }
					break;
				case Tool::Tie: for (int k = -1; k <= 1; k++) { dl->AddBezierQuadratic(at(-0.4f, k * 0.28f), at(-0.1f, k * 0.1f), at(0.0f, k * 0.05f), col, s * 0.07f); dl->AddBezierQuadratic(at(0.0f, k * 0.05f), at(0.2f, k * 0.14f), at(0.4f, k * 0.2f), col, s * 0.07f); } line(0.0f, -0.16f, 0.0f, 0.16f); break;
				case Tool::Gather: for (int k = -1; k <= 1; k++) line(-0.38f, k * 0.28f, 0.2f, 0.0f); dl->AddCircleFilled(at(0.26f, 0.0f), s * 0.1f, col); break;
				case Tool::Let: for (int k = -1; k <= 1; k++) line(-0.2f, 0.0f, 0.38f, k * 0.28f); dl->AddCircle(at(-0.26f, 0.0f), s * 0.1f, col, 0, s * 0.07f); break;
				default: break;
			}
		}
	}

	// ------------------------------------------------------------------ edits of the combing

	HairGroom& HairStudioPanel::Edit() {
		if (!m_Editing) m_Editing = m_Asset->Style.Groom ? std::make_shared<HairGroom>(*m_Asset->Style.Groom) : std::make_shared<HairGroom>();
		return *m_Editing;
	}

	void HairStudioPanel::Publish() {
		if (!m_Editing) return;
		m_Asset->Style.Groom = std::move(m_Editing);
		m_Editing = nullptr;
		Changed();
	}

	bool HairStudioPanel::Faces(const glm::vec3& normal) const { return glm::dot(normal, m_Preview.Toward()) > 0.0f; }

	bool HairStudioPanel::Pick(const ImVec2& mouse, glm::vec3& point, glm::vec3& normal) const {
		glm::vec3 from, along;
		if (!m_Skin || !m_Preview.RayAt(mouse, from, along)) return false;
		float nearest = FLT_MAX;
		for (size_t i = 0; i + 2 < m_Skin->Indices.size(); i += 3) {
			const uint32_t* of = &m_Skin->Indices[i];
			const glm::vec3 a = m_Skin->Positions[of[0]], e1 = m_Skin->Positions[of[1]] - a, e2 = m_Skin->Positions[of[2]] - a, p = glm::cross(along, e2);
			const float det = glm::dot(e1, p);
			if (std::abs(det) < 1e-14f) continue;
			const glm::vec3 t = from - a, q = glm::cross(t, e1);
			const float u = glm::dot(t, p) / det, v = glm::dot(along, q) / det, d = glm::dot(e2, q) / det;
			if (u < 0.0f || v < 0.0f || u + v > 1.0f || d <= 0.0f || d >= nearest) continue;
			nearest = d;
			point = from + along * d;
			normal = glm::normalize(m_Skin->Normals[of[0]] * (1.0f - u - v) + m_Skin->Normals[of[1]] * u + m_Skin->Normals[of[2]] * v);
		}
		return nearest < FLT_MAX;
	}

	bool HairStudioPanel::Dab(Tool tool, const glm::vec2& at, const glm::vec2& moved) {
		bool touched = false;
		for (int side = 0; side < (m_Mirror ? 2 : 1); side++) {
			const float middle = m_Head.Center.x;
			const auto flip = [&](const glm::vec3& p) { return side ? glm::vec3(middle * 2.0f - p.x, p.y, p.z) : p; };
			const auto turn = [&](const glm::vec3& v) { return side ? glm::vec3(-v.x, v.y, v.z) : v; };
			const auto reach = [&](const glm::vec3& point) {
				ImVec2 on;
				if (!m_Preview.ToScreen(flip(point), on)) return 0.0f;
				const float t = std::min(std::hypot(on.x - at.x, on.y - at.y) / m_Radius, 1.0f);
				return 1.0f - t * t * (3.0f - 2.0f * t);
			};
			const HairReach onSkin = [&](const glm::vec3& place, const glm::vec3& normal) { return Faces(turn(normal)) ? reach(place) : 0.0f; };
			if (tool == Tool::Add) {
				HairGroom& groom = Edit();
				if (groom.Reach <= 0.0f) groom.Reach = m_Seats.Apart * 1.1f;
				touched |= AddGuides(groom, m_Seats, m_Asset->Style, *m_Skin, onSkin) > 0;
				continue;
			}
			if (tool == Tool::Remove) {
				HairGroom& groom = Edit();
				if (groom.Reach <= 0.0f) groom.Reach = m_Seats.Apart * 1.1f;
				touched |= RemoveGuides(groom, onSkin) > 0;
				continue;
			}
			HairGroom& groom = Edit();
			HairStroke stroke;
			switch (tool) {
				case Tool::Comb: stroke.Tool = Comb::Comb; break;
				case Tool::Lengthen: stroke.Tool = Comb::Lengthen; break;
				case Tool::Shorten: stroke.Tool = Comb::Cut; break;
				case Tool::Smooth: stroke.Tool = Comb::Smooth; break;
				case Tool::Puff: stroke.Tool = Comb::Puff; break;
				case Tool::Flatten: stroke.Tool = Comb::Flatten; break;
				case Tool::Gel: stroke.Tool = Comb::Gel; break;
				case Tool::Wash: stroke.Tool = Comb::Wash; break;
				case Tool::Gather: if (m_Tie < 0) return false; stroke.Tool = Comb::Gather; stroke.Tie = static_cast<uint8_t>(m_Tie + 1); break;
				default: stroke.Tool = Comb::Let; break;
			}
			stroke.Strength = m_Strength;
			stroke.Outside = std::cref(m_Outside);
			// (what is tied is seen at its root only)
			const bool roots = stroke.Tool == Comb::Gel || stroke.Tool == Comb::Wash || stroke.Tool == Comb::Gather || stroke.Tool == Comb::Let;
			stroke.Reaches = reach;
			stroke.Moves = [&](const glm::vec3& point) {
				ImVec2 on;
				glm::vec3 from, along;
				if (!m_Preview.ToScreen(flip(point), on) || !m_Preview.RayAt(ImVec2(on.x + moved.x, on.y + moved.y), from, along)) return glm::vec3(0.0f);
				const float facing = glm::dot(along, m_Preview.Toward());
				if (std::abs(facing) < 1e-5f) return glm::vec3(0.0f);
				return turn(from + along * (glm::dot(flip(point) - from, m_Preview.Toward()) / facing) - flip(point));
			};
			// Only the guides that are seen
			HairGroom part;
			part.Ties = groom.Ties;
			std::vector<size_t> ids;
			for (size_t g = 0; g < groom.Guides.size(); g++) {
				// (the scissors go through all of it)
				if ((stroke.Tool != Comb::Cut && !Faces(turn(groom.Guides[g].Normal))) || (!roots && groom.Guides[g].Tie)) continue;
				if (roots && reach(groom.Guides[g].Root) <= 0.0f) continue;
				ids.push_back(g);
				part.Guides.push_back(groom.Guides[g]);
			}
			stroke.Lengths.assign(part.Guides.size(), m_Asset->Style.Length * m_Skin->Meter);
			if (!Brush(part, stroke)) continue;
			for (size_t i = 0; i < ids.size(); i++) groom.Guides[ids[i]] = part.Guides[i];
			touched = true;
		}
		return touched;
	}

	void HairStudioPanel::Stroke(const ImVec2& mouse) {
		const ImGuiIO& io = ImGui::GetIO();
		Tool tool = m_Tool;
		if (io.KeyShift) tool = Tool::Smooth;
		else if (io.KeyCtrl) switch (tool) {
			case Tool::Add: tool = Tool::Remove; break;
			case Tool::Remove: tool = Tool::Add; break;
			case Tool::Lengthen: tool = Tool::Shorten; break;
			case Tool::Shorten: tool = Tool::Lengthen; break;
			case Tool::Puff: tool = Tool::Flatten; break;
			case Tool::Flatten: tool = Tool::Puff; break;
			case Tool::Gel: tool = Tool::Wash; break;
			case Tool::Wash: tool = Tool::Gel; break;
			case Tool::Gather: tool = Tool::Let; break;
			default: break;
		}
		bool touched = false;
		if (tool == Tool::Comb) {
			const glm::vec2 from(m_Last.x, m_Last.y), moved(mouse.x - m_Last.x, mouse.y - m_Last.y);
			if (const float far_ = glm::length(moved); far_ > 0.0f) {
				const int dabs = std::clamp(static_cast<int>(std::ceil(far_ / std::max(m_Radius * 0.25f, 4.0f))), 1, 16);
				for (int i = 0; i < dabs; i++) touched |= Dab(tool, from + moved * (static_cast<float>(i) / dabs), moved / static_cast<float>(dabs));
			}
		}
		else {
			m_Held = std::min(m_Held + io.DeltaTime, kDab * 4.0f);
			for (; m_Held >= kDab; m_Held -= kDab) touched |= Dab(tool, { mouse.x, mouse.y }, {});
		}
		m_Last = mouse;
		if (touched) Publish();
		else m_Editing = nullptr;
	}

	// ------------------------------------------------------------------ what is tied

	void HairStudioPanel::NewTie(const glm::vec3& point, const glm::vec3& normal) {
		HairGroom& groom = Edit();
		if (groom.Ties.size() >= kMostTies) { m_Editing = nullptr; return; }
		const float meter = m_Skin->Meter, lift = m_Head.Radius * (m_NewTie == Weave::Bun ? 0.02f : 0.08f);
		const float length = std::max(m_Asset->Style.Length, m_Head.Radius / meter * 1.5f);
		const bool first = groom.Ties.empty();
		for (int side = 0; side < (m_Mirror && std::abs(point.x - m_Head.Center.x) > m_Head.Radius * 0.15f ? 2 : 1); side++) {
			const auto flip = [&](glm::vec3 p) { if (side) p.x = m_Head.Center.x * 2.0f - p.x; return p; };
			const glm::vec3 out = side ? glm::vec3(-normal.x, normal.y, normal.z) : normal;
			groom.Ties.push_back(MakeTie(m_Head, meter, flip(point) + out * lift, out, length, m_NewTie));
			m_Tie = static_cast<int>(groom.Ties.size()) - 1;
		}
		// The first takes all the hair there is; the next ones share what is tied with the others, each one what is nearer
		for (HairGuide& guide : groom.Guides) {
			if (!guide.Tie && !first) continue;
			float nearest = FLT_MAX;
			for (size_t t = 0; t < groom.Ties.size(); t++) if (const float d = glm::distance(guide.Root, groom.Ties[t].Point); d < nearest) { nearest = d; guide.Tie = static_cast<uint8_t>(t + 1); }
		}
		Publish();
	}

	void HairStudioPanel::RemoveTie(size_t tie) {
		HairGroom& groom = Edit();
		if (tie >= groom.Ties.size()) { m_Editing = nullptr; return; }
		groom.Ties.erase(groom.Ties.begin() + tie);
		for (HairGuide& guide : groom.Guides) {
			if (guide.Tie == tie + 1) guide.Tie = 0;
			else if (guide.Tie > tie + 1) guide.Tie--;
		}
		m_Tie = std::min(m_Tie, static_cast<int>(groom.Ties.size()) - 1);
		Publish();
	}

	bool HairStudioPanel::DrawTies(bool mine) {
		if (!m_Asset->Style.Groom || m_Asset->Style.Groom->Ties.empty()) return false;
		const std::vector<HairTie>& ties = m_Asset->Style.Groom->Ties;
		const ImVec2 mouse = ImGui::GetIO().MousePos;
		int over = -1, overTie = -1;
		for (int t = 0; t < static_cast<int>(ties.size()); t++) {
			const HairTie& tie = ties[t];
			const bool chosen = t == m_Tie;
			const ImU32 color = TieColor(t), faint = (color & ~IM_COL32_A_MASK) | IM_COL32(0, 0, 0, 110);
			const int many = chosen && tie.Is != Weave::Bun ? 4 : 1;
			ImVec2 last{};
			for (int i = 0; i < many; i++) {
				const glm::vec3 p = i ? tie.Point + tie.Path[i - 1] : tie.Point;
				ImVec2 at;
				if (!m_Preview.ToScreen(p, at)) continue;
				const bool near_ = std::hypot(mouse.x - at.x, mouse.y - at.y) < (i ? 9.0f : 12.0f);
				if (near_ && mine) { over = i; overTie = t; }
				const bool lit = near_ || (chosen && m_Handle.Which == i);
				const float size = (i ? 5.5f : 8.0f) + (lit ? 2.0f : 0.0f);
				m_Preview.After([=](ImDrawList* dl) {
					if (i) dl->AddLine(last, at, color, 1.5f);
					dl->AddCircleFilled(at, size, chosen ? color : faint);
					dl->AddCircle(at, size, IM_COL32(20, 20, 20, 220), 0, 1.5f);
				});
				last = at;
			}
		}
		if (m_Handle.Which >= 0) {
			if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) m_Handle.Which = -1;
			else if (m_Tie >= 0 && m_Tie < static_cast<int>(ties.size())) {
				glm::vec3 to = m_Handle.Point, from, along, normal;
				if (m_Handle.Which == 0 && Pick(mouse, to, normal)) {
					// On the head, and its tail with it
					HairTie& tie = Edit().Ties[m_Tie];
					tie.Point = to + normal * (m_Head.Radius * (tie.Is == Weave::Bun ? 0.02f : 0.08f));
					tie.Out = normal;
					Publish();
				}
				else if (m_Preview.RayAt(mouse, from, along)) {
					const float facing = glm::dot(along, m_Preview.Toward());
					if (std::abs(facing) > 1e-5f) {
						to = from + along * (glm::dot(m_Handle.Point - from, m_Preview.Toward()) / facing);
						HairTie& tie = Edit().Ties[m_Tie];
						if (m_Handle.Which == 0) tie.Point = to;
						else {
							// What comes after it goes too
							const glm::vec3 moved = to - tie.Point - tie.Path[m_Handle.Which - 1];
							for (int i = m_Handle.Which - 1; i < 3; i++) tie.Path[i] += moved;
							if (m_Handle.Which == 1 && glm::length(tie.Path[0]) > 1e-6f) tie.Out = glm::normalize(tie.Path[0]);
						}
						Publish();
					}
				}
			}
			return true;
		}
		if (over < 0) return false;
		ImGui::SetTooltip(over ? "Drag: the way its tail goes" : "Drag: where it is tied");
		if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
			m_Tie = overTie;
			const HairTie& tie = ties[overTie];
			m_Handle = { over, mouse, over ? tie.Point + tie.Path[over - 1] : tie.Point };
		}
		return true;
	}

	// ------------------------------------------------------------------ the view

	// Asked by the preview with its image in place
	bool HairStudioPanel::Mouse() {
		const ImGuiIO& io = ImGui::GetIO();
		const ImVec2 mouse = io.MousePos;
		const bool hovered = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
		const bool still = m_Motion == Motion::Still;
		if (!still) { m_Stroking = false; m_Handle.Which = -1; }
		if (m_ShowGuides && still) m_Preview.After([this](ImDrawList* dl) { DrawGuides(dl); });
		const bool handles = still && DrawTies(hovered && !m_Stroking);
		const bool left = ImGui::IsMouseDown(ImGuiMouseButton_Left) && !io.KeyAlt;
		if (m_Stroking && !left) m_Stroking = false;
		if (hovered && !handles && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !io.KeyAlt) {
			if (!still) m_Motion = Motion::Still;   // (it is combed at rest)
			if (m_Tool == Tool::Tie) {
				glm::vec3 point, normal;
				bool found = Pick(mouse, point, normal);
				if (!found && m_Preview.RayAt(mouse, point, normal)) {
					// (on the hair, past the edge of the head: the nearest place of it)
					const glm::vec3 near_ = point + normal * glm::dot(m_Head.Center - point, normal), side = near_ - m_Head.Center;
					if (const float off = glm::length(side); off < m_Head.Radius * 2.5f && off > 1e-6f) { normal = side / off; point = m_Head.Center + normal * m_Head.Radius; found = true; }
				}
				if (found) NewTie(point, normal);
			}
			else { m_Stroking = true; m_Last = mouse; m_Held = kDab; }
		}
		if (m_Stroking) Stroke(mouse);

		if ((hovered || m_Stroking) && !handles && still && m_Tool != Tool::Tie) {
			const float radius = m_Radius, strength = m_Strength;
			m_Preview.After([=](ImDrawList* dl) {
				dl->AddCircle(mouse, radius, IM_COL32(20, 20, 20, 160), 48, 3.0f);
				dl->AddCircle(mouse, radius, IM_COL32(240, 240, 240, 230), 48, 1.5f);
				dl->AddCircle(mouse, radius * strength, IM_COL32(240, 240, 240, 110), 48, 1.0f);
			});
		}
		if (hovered && !io.WantTextInput) {
			const float more = ImGui::IsKeyPressed(ImGuiKey_RightBracket) ? 1.15f : ImGui::IsKeyPressed(ImGuiKey_LeftBracket) ? 1.0f / 1.15f : 1.0f;
			if (io.KeyShift) m_Strength = std::clamp(m_Strength * more, 0.05f, 1.0f);
			else m_Radius = std::clamp(m_Radius * more, 6.0f, 300.0f);
			if (!io.KeyCtrl && !io.KeyAlt) for (const ToolInfo& info : kTools) if (info.Key != ImGuiKey_None && ImGui::IsKeyPressed(info.Key, false)) m_Tool = info.Is;
		}
		return left || handles;
	}

	void HairStudioPanel::DrawGuides(ImDrawList* dl) const {
		const auto& groom = m_Asset->Style.Groom;
		if (!groom) return;
		const float length = m_Asset->Style.Length * m_Skin->Meter;
		const ImU32 plain = UI::Colors::Primary().WithAlpha(0.3f).ToImU32();
		const bool gel = m_Tool == Tool::Gel || m_Tool == Tool::Wash;
		for (const HairGuide& guide : groom->Guides) {
			if (!Faces(guide.Normal)) continue;
			ImU32 color = plain;
			if (gel) color = ImGui::GetColorU32(ImVec4(glm::mix(0.55f, 0.1f, guide.Gel), glm::mix(0.55f, 0.85f, guide.Gel), glm::mix(0.55f, 1.0f, guide.Gel), 0.35f + 0.6f * guide.Gel));
			else if (guide.Tie) color = (TieColor(guide.Tie - 1) & ~IM_COL32_A_MASK) | IM_COL32(0, 0, 0, 190);
			const auto points = PointsOf(guide, length);
			std::array<ImVec2, kGuideSteps + 1> line;
			int many = 0;
			for (const glm::vec3& p : points) {
				if (!m_Preview.ToScreen(p, line[many])) break;
				many++;
				if (guide.Tie) break;   // (where it goes is of the tie)
			}
			if (!many) continue;
			if (many > 1) dl->AddPolyline(line.data(), many, color, 0, 1.0f);
			dl->AddCircleFilled(line[0], guide.Tie || gel ? 2.6f : 1.8f, color, 6);
		}
	}

	// How the head moves, and the hair with it
	void HairStudioPanel::Animate() {
		const float dt = std::min(ImGui::GetIO().DeltaTime, 1.0f / 15.0f);
		m_Clock = std::fmod(m_Clock + dt * m_Speed, 3600.0f);
		const bool moves = m_Motion != Motion::Still;
		// (it starts little by little)
		m_Amount = moves ? std::min(m_Amount + dt * 2.0f, 1.0f) : 0.0f;
		if (!m_Chains || (!moves && m_Wind <= 0.0f)) {
			if (m_Chains) m_Chains->Reset();
			m_Preview.SetBones({});
			return;
		}
		const float t = m_Clock, radius = m_Head.Radius, much = m_Amount;
		const glm::vec3 neck = m_Head.Center - glm::vec3(0, radius * 1.1f, 0);
		glm::vec3 move(0.0f);
		float yaw = 0.0f, pitch = 0.0f, roll = 0.0f;
		switch (m_Motion) {
			case Motion::Turn: {   // from side to side, and it waits at each one
				const float a = std::sin(t * 1.9f);
				yaw = glm::radians(62.0f) * (a * 1.5f - 0.5f * a * a * a);
				break;
			}
			case Motion::Nod: pitch = glm::radians(32.0f) * std::sin(t * 2.6f); break;
			case Motion::Shake: yaw = glm::radians(40.0f) * std::sin(t * 9.0f); roll = glm::radians(8.0f) * std::sin(t * 4.3f); break;
			case Motion::Walk:
				move = glm::vec3(std::sin(t * 5.6f) * 0.16f, std::abs(std::sin(t * 5.6f)) * 0.28f, 0.0f) * radius;
				yaw = glm::radians(5.0f) * std::sin(t * 5.6f);
				pitch = glm::radians(2.5f) * std::sin(t * 11.2f);
				break;
			case Motion::Jump: {
				const float p = std::fmod(t, 1.5f) / 1.5f;
				move.y = (p < 0.45f ? 4.0f * (p / 0.45f) * (1.0f - p / 0.45f) * 4.2f : p < 0.62f ? -std::sin((p - 0.45f) / 0.17f * glm::pi<float>()) * 0.7f : 0.0f) * radius;
				break;
			}
			default: break;
		}
		glm::mat4 at = glm::translate(glm::mat4(1.0f), neck + move * much);
		at = glm::rotate(at, yaw * much, glm::vec3(0, 1, 0));
		at = glm::rotate(at, pitch * much, glm::vec3(1, 0, 0));
		at = glm::rotate(at, roll * much, glm::vec3(0, 0, 1));
		at = glm::translate(at, -neck);
		HairForces forces;
		forces.Time = m_Clock;
		forces.Gravity *= m_Skin->Meter;
		forces.Wind = glm::vec3(0.88f, 0.0f, 0.47f) * m_Wind * m_Skin->Meter;
		m_Chains->Step(m_Asset->Physics, std::vector<glm::mat4>(m_Chains->Rig().Strands.size(), at), forces, dt);
		std::vector<glm::mat4> bones{ at };
		m_Chains->Matrices(bones);
		m_Preview.SetBones(std::move(bones));
	}

	void HairStudioPanel::DrawView(const ImVec2& size) {
		const ImVec2 origin = ImGui::GetCursorScreenPos();
		Animate();
		ModelPreview::Outdoors outdoors;
		outdoors.On = m_Sky;
		m_Preview.SetOutdoors(std::move(outdoors));
		m_Preview.Draw(glm::mat4(1.0f), size, true);
		const ImVec2 after = ImGui::GetCursorScreenPos();
		DrawTools(origin, size);
		DrawBrushBar(origin, size);
		DrawMotionBar(origin, size);
		ImGui::SetCursorScreenPos(after);
		ImGui::Dummy(ImVec2(0, 0));
	}

	void HairStudioPanel::DrawTools(const ImVec2& origin, const ImVec2& size) {
		const float kGap = 3.0f, kSide = std::clamp((size.y - 180.0f) / static_cast<float>(std::size(kTools)) - kGap, 22.0f, 32.0f);
		ImDrawList* dl = ImGui::GetWindowDrawList();
		const ImVec2 at(origin.x + 10.0f, origin.y + (size.x < 660.0f ? 84.0f : 48.0f));
		// (a line between those of the hair, of the gel and of what is tied)
		const auto apart = [](Tool tool) { return tool == Tool::Gel || tool == Tool::Tie; };
		float height = 0.0f;
		for (const ToolInfo& info : kTools) height += kSide + kGap + (apart(info.Is) ? 7.0f : 0.0f);
		dl->AddRectFilled(ImVec2(at.x - 4.0f, at.y - 4.0f), ImVec2(at.x + kSide + 4.0f, at.y + height + 1.0f), UI::Colors::BgDark().WithAlpha(0.72f).ToImU32(), 8.0f);
		float y = at.y;
		for (const ToolInfo& info : kTools) {
			if (apart(info.Is)) { dl->AddLine(ImVec2(at.x + 5.0f, y + 2.0f), ImVec2(at.x + kSide - 5.0f, y + 2.0f), UI::Colors::TextMuted().WithAlpha(0.5f).ToImU32()); y += 7.0f; }
			ImGui::SetCursorScreenPos(ImVec2(at.x, y));
			const bool on = m_Tool == info.Is;
			if (ImGui::InvisibleButton((std::string(info.Name) + "##hairtool").c_str(), ImVec2(kSide, kSide))) m_Tool = info.Is;
			const bool hovered = ImGui::IsItemHovered();
			if (on || hovered) dl->AddRectFilled(ImVec2(at.x, y), ImVec2(at.x + kSide, y + kSide), (on ? UI::Colors::Primary() : UI::Colors::BgHover()).ToImU32(), 5.0f);
			DrawTool(dl, info.Is, ImVec2(at.x + kSide * 0.5f, y + kSide * 0.5f), kSide * 0.74f, IM_COL32(235, 235, 235, 255));
			if (hovered) {
				if (info.Key != ImGuiKey_None) ImGui::SetTooltip("%s (%s)\n%s", info.Name, ImGui::GetKeyName(info.Key), info.Help);
				else ImGui::SetTooltip("%s\n%s", info.Name, info.Help);
			}
			y += kSide + kGap;
		}
	}

	void HairStudioPanel::DrawBrushBar(const ImVec2& origin, const ImVec2& size) {
		ImDrawList* dl = ImGui::GetWindowDrawList();
		const float height = ImGui::GetFrameHeight();
		const ImVec2 at(origin.x + 10.0f, origin.y + 8.0f);
		const bool tie = m_Tool == Tool::Tie, two = size.x < 660.0f;
		const float width = std::min(size.x - 20.0f, two ? 440.0f : 640.0f);
		dl->AddRectFilled(ImVec2(at.x - 4.0f, at.y - 4.0f), ImVec2(at.x + width, at.y + height * (two ? 2.0f : 1.0f) + (two ? 8.0f : 4.0f)), UI::Colors::BgDark().WithAlpha(0.72f).ToImU32(), 8.0f);
		ImGui::SetCursorScreenPos(ImVec2(at.x + 4.0f, at.y));
		ImGui::AlignTextToFramePadding();
		ImGui::TextUnformatted(Info(m_Tool).Name);
		ImGui::SameLine(at.x + 100.0f - ImGui::GetWindowPos().x);
		if (tie) {
			constexpr const char* names[] = { "Ponytail", "Braid", "Rope", "Dreadlock", "Bun" };
			for (int i = 0; i < 5; i++) {
				const bool on = m_NewTie == static_cast<Weave>(i);
				if (on) ImGui::PushStyleColor(ImGuiCol_Button, UI::Colors::Primary().ToImVec4());
				if (ImGui::Button((std::string(names[i]) + "##newtie").c_str())) m_NewTie = static_cast<Weave>(i);
				if (on) ImGui::PopStyleColor();
				ImGui::SameLine(0, 4);
			}
		}
		else {
			ImGui::SetNextItemWidth(110.0f);
			UI::SliderFloat("##radius", &m_Radius, 6.0f, 300.0f, "Size %.0f");
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("Size of the brush ([ and ])");
			ImGui::SameLine(0, 6);
			ImGui::SetNextItemWidth(120.0f);
			UI::SliderFloat("##strength", &m_Strength, 0.05f, 1.0f, "Strength %.2f");
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("Strength (Shift+[ and ])");
			ImGui::SameLine(0, 10);
		}
		if (two) { ImGui::NewLine(); ImGui::SetCursorScreenPos(ImVec2(at.x + 4.0f, at.y + height + 4.0f)); }
		UI::Checkbox("Mirror", &m_Mirror);
		if (ImGui::IsItemHovered()) ImGui::SetTooltip("The same on the other side of the head");
		ImGui::SameLine(0, 10);
		UI::Checkbox("Guides", &m_ShowGuides);
		if (ImGui::IsItemHovered()) ImGui::SetTooltip("The hairs the brushes move: the others go with them");
		if (RHI::GetCurrentAPI() == RHI::GraphicsAPI::Vulkan) {
			ImGui::SameLine(0, 10);
			UI::Checkbox("Sky", &m_Sky);
		}
	}

	void HairStudioPanel::DrawMotionBar(const ImVec2& origin, const ImVec2& size) {
		ImDrawList* dl = ImGui::GetWindowDrawList();
		const float height = ImGui::GetFrameHeight();
		const bool two = size.x < 780.0f;
		const ImVec2 at(origin.x + 10.0f, origin.y + size.y - height * (two ? 2.0f : 1.0f) - (two ? 16.0f : 12.0f));
		const float width = std::min(size.x - 20.0f, two ? 400.0f : 760.0f);
		dl->AddRectFilled(ImVec2(at.x - 4.0f, at.y - 4.0f), ImVec2(at.x + width, at.y + height * (two ? 2.0f : 1.0f) + (two ? 8.0f : 4.0f)), UI::Colors::BgDark().WithAlpha(0.72f).ToImU32(), 8.0f);
		ImGui::SetCursorScreenPos(ImVec2(at.x + 4.0f, at.y));
		constexpr const char* names[] = { "Still", "Turn", "Nod", "Shake", "Walk", "Jump" };
		static_assert(std::size(names) == static_cast<size_t>(Motion::Count));
		ImGui::BeginDisabled(!m_Asset->Physics.On);
		for (int i = 0; i < static_cast<int>(Motion::Count); i++) {
			const bool on = m_Motion == static_cast<Motion>(i);
			if (on) ImGui::PushStyleColor(ImGuiCol_Button, UI::Colors::Primary().ToImVec4());
			if (ImGui::Button((std::string(names[i]) + "##motion").c_str())) { m_Motion = static_cast<Motion>(i); m_Amount = 0.0f; m_Clock = 0.0f; }
			if (on) ImGui::PopStyleColor();
			ImGui::SameLine(0, 4);
		}
		if (two) { ImGui::NewLine(); ImGui::SetCursorScreenPos(ImVec2(at.x + 4.0f, at.y + height + 4.0f)); }
		ImGui::SetNextItemWidth(95.0f);
		UI::SliderFloat("##speed", &m_Speed, 0.2f, 2.5f, "Speed %.1fx");
		ImGui::SameLine(0, 6);
		ImGui::SetNextItemWidth(115.0f);
		UI::SliderFloat("##wind", &m_Wind, 0.0f, 15.0f, "Wind %.1f m/s");
		ImGui::EndDisabled();
		ImGui::SameLine(0, 10);
		ImGui::AlignTextToFramePadding();
		if (m_Job) ImGui::TextDisabled("Growing...");
		else if (m_Grown) ImGui::TextDisabled("%.0f k triangles", m_Grown->Triangles / 1000.0);
		if (m_Grown && !m_Grown->Warning.empty()) dl->AddText(ImVec2(at.x + 4.0f, at.y - 24.0f), UI::Colors::Warning().ToImU32(), m_Grown->Warning.c_str());
	}

}
