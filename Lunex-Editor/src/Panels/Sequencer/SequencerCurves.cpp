#include "stpch.h"
#include "SequencerPanel.h"

#include "Cinematics/SequenceProperties.h"

#include "UI/UICore.h"

#include <imgui.h>

#include <algorithm>
#include <cmath>

// The curves of the active track: its keys in time and value, and their handles

namespace Lunex {

	using namespace Cinematics;
	namespace KeySelect = Anim::KeySelect;

	namespace {
		ImU32 ChannelColor(int channel, int count) {
			if (count == 1) return IM_COL32(235, 180, 90, 255);
			static const ImU32 colors[] = { IM_COL32(230, 85, 85, 255), IM_COL32(120, 210, 90, 255), IM_COL32(90, 150, 240, 255), IM_COL32(200, 200, 200, 255) };
			return colors[std::clamp(channel, 0, 3)];
		}
	}

	void SequencerPanel::FitCurves() {
		const Track* track = m_Sequence->FindTrack(m_Active);
		float low = 1e30f, high = -1e30f;
		if (track) for (const auto& curve : track->Curves) {
			if (curve.Keys.empty()) continue;
			// (with the curve itself: it can go beyond its keys)
			for (int i = 0; i <= 64; i++) { const float v = curve.Evaluate(m_Sequence->Length * static_cast<float>(i) / 64.0f); low = std::min(low, v); high = std::max(high, v); }
			for (const auto& k : curve.Keys) { low = std::min(low, k.Co.y); high = std::max(high, k.Co.y); }
		}
		if (low > high) { low = 0.0f; high = 1.0f; }
		const float range = std::max(high - low, 0.1f);
		m_ValueZoom = std::max(m_Canvas.Y1 - m_Canvas.Y0, 20.0f) / (range * 1.3f);
		m_ValueTop = (low + high) * 0.5f + range * 0.65f;
	}

	void SequencerPanel::DrawCurves(const Rect& area) {
		if (m_FitCurves && m_Drag == Drag::None) { FitCurves(); m_FitCurves = false; }
		ImDrawList* dl = ImGui::GetWindowDrawList();
		ImGuiIO& io = ImGui::GetIO();
		ImGui::SetCursorScreenPos(ImVec2(area.X0, area.Y0));
		ImGui::InvisibleButton("##curves", ImVec2(area.X1 - area.X0, area.Y1 - area.Y0), ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
		const bool hovered = ImGui::IsItemHovered();
		const ImVec2 mouse = ImGui::GetMousePos();
		dl->AddRectFilled(ImVec2(area.X0, area.Y0), ImVec2(area.X1, area.Y1), UI::Colors::BgCard().ToImU32());
		Track* track = m_Sequence->FindTrack(m_Active);
		const PropertyDef* def = track && track->Type == TrackType::Property ? FindProperty(track->Property) : nullptr;
		if (!def) {
			dl->AddText(ImVec2(area.X0 + 12.0f, area.Y0 + 10.0f), ImGui::GetColorU32(UI::Colors::TextMuted().ToImVec4()), "Pick a track with keys in the list");
			if (m_Drag != Drag::None) m_Drag = Drag::None;
			return;
		}

		dl->PushClipRect(ImVec2(area.X0, area.Y0), ImVec2(area.X1, area.Y1), true);
		float step = std::pow(10.0f, std::floor(std::log10(36.0f / m_ValueZoom)));
		while (step * m_ValueZoom < 36.0f) step *= step * 2.0f * m_ValueZoom >= 36.0f ? 2.0f : 5.0f;
		for (float v = std::floor(ToValue(area.Y1) / step) * step; v <= m_ValueTop; v += step) {
			const bool zero = std::abs(v) < step * 0.01f;
			dl->AddLine(ImVec2(area.X0, ToY(v)), ImVec2(area.X1, ToY(v)), zero ? UI::Colors::TextPrimary().WithAlpha(45.0f / 255.0f).ToImU32() : UI::Colors::TextPrimary().WithAlpha(14.0f / 255.0f).ToImU32());
			char label[24];
			snprintf(label, sizeof(label), "%g", zero ? 0.0f : v);
			dl->AddText(ImVec2(area.X0 + 4.0f, ToY(v) - 14.0f), UI::Colors::TextMuted().ToImU32(), label);
		}
		if (ToX(m_Sequence->Length) < area.X1) dl->AddRectFilled(ImVec2(std::max(ToX(m_Sequence->Length), area.X0), area.Y0), ImVec2(area.X1, area.Y1), IM_COL32(0, 0, 0, 90));

		struct Hit { int Channel = -1, Key = -1; Drag What = Drag::None; float Far = 8.0f; } hit;
		const auto look = [&](const ImVec2& p, int channel, int key, Drag what) {
			const float distance = std::hypot(mouse.x - p.x, mouse.y - p.y);
			if (hovered && distance < hit.Far) hit = { channel, key, what, distance };
		};
		for (int c = 0; c < def->Count() && static_cast<size_t>(c) < track->Curves.size(); c++) {
			const Anim::FCurve& curve = track->Curves[static_cast<size_t>(c)];
			if (curve.Keys.empty()) continue;
			const ImU32 color = ChannelColor(c, def->Count());
			std::vector<ImVec2> points;
			for (float x = area.X0; x <= area.X1 + 2.0f; x += 2.0f) points.emplace_back(x, ToY(curve.Evaluate(ToFrame(x))));
			dl->AddPolyline(points.data(), static_cast<int>(points.size()), color, ImDrawFlags_None, 1.8f);
			for (int i = 0; i < static_cast<int>(curve.Keys.size()); i++) {
				const Anim::Keyframe& k = curve.Keys[static_cast<size_t>(i)];
				const ImVec2 p(ToX(k.Co.x), ToY(k.Co.y));
				const auto handle = [&](const glm::vec2& at, Drag what) {
					const ImVec2 h(ToX(at.x), ToY(at.y));
					dl->AddLine(p, h, UI::Colors::TextSecondary().WithAlpha(200.0f / 255.0f).ToImU32());
					dl->AddCircleFilled(h, 3.5f, UI::Colors::TextPrimary().ToImU32());
					look(h, c, i, what);
				};
				if (k.Select) {
					if (i > 0 && curve.Keys[static_cast<size_t>(i - 1)].Interp == Anim::Interpolation::Bezier) handle(k.HandleLeft, Drag::HandleLeft);
					if (k.Interp == Anim::Interpolation::Bezier && i + 1 < static_cast<int>(curve.Keys.size())) handle(k.HandleRight, Drag::HandleRight);
				}
				dl->AddCircleFilled(p, 4.5f, k.Select ? UI::Colors::PrimaryHover().ToImU32() : color);
				dl->AddCircle(p, 4.5f, UI::Colors::Border().ToImU32());
				look(p, c, i, Drag::Curve);
			}
		}

		// ---- Mouse
		const auto press = [&](Drag what) { m_Drag = what; m_DragStart = mouse; m_DragFrom = m_Sequence->Tracks; m_DragChannel = hit.Channel; m_DragKey = hit.Key; m_DragMoved = false; };
		if (hovered && io.MouseWheel != 0.0f) {
			const float factor = std::pow(1.2f, io.MouseWheel);
			if (!io.KeyCtrl) ZoomAt(mouse.x, factor);
			if (!io.KeyShift) { const float v = ToValue(mouse.y); m_ValueZoom = std::clamp(m_ValueZoom * factor, 1e-4f, 1e6f); m_ValueTop = v + (mouse.y - m_Canvas.Y0) / m_ValueZoom; }
		}
		if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Middle)) press(Drag::Pan);
		if (hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && hit.What == Drag::None) {
			// On the nearest curve
			int best = 0;
			float nearest = 1e30f;
			const float frame = Snapped(std::max(ToFrame(mouse.x), 0.0f));
			for (int c = 0; c < def->Count() && static_cast<size_t>(c) < track->Curves.size(); c++)
				if (const float d = std::abs(ToY(track->Curves[static_cast<size_t>(c)].Evaluate(frame)) - mouse.y); d < nearest) { nearest = d; best = c; }
			ClearSelection();
			Sequence::SetKey(*track, best, frame, def->Steps() ? (ToValue(mouse.y) >= 0.5f ? 1.0f : 0.0f) : ToValue(mouse.y), def->Steps());
			SelectKeys(*track, best, frame, true);
			Changed();
		}
		else if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
			if (hit.What == Drag::Curve) {
				Anim::Keyframe& k = track->Curves[static_cast<size_t>(hit.Channel)].Keys[static_cast<size_t>(hit.Key)];
				if (io.KeyShift) k.Select = k.Select ? uint8_t(0) : static_cast<uint8_t>(KeySelect::All);
				else if (!k.Select) { ClearSelection(); k.Select = KeySelect::All; }
			}
			press(hit.What == Drag::None ? Drag::Box : hit.What);
		}
		if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
			if (hit.What == Drag::Curve) {
				Anim::Keyframe& k = track->Curves[static_cast<size_t>(hit.Channel)].Keys[static_cast<size_t>(hit.Key)];
				if (!k.Select) { ClearSelection(); k.Select = KeySelect::All; }
			}
			m_MenuTrack = track->ID;
			m_MenuFrame = ToFrame(mouse.x);
			ImGui::OpenPopup("##canvasmenu");
		}

		if (m_Drag != Drag::None) {
			const bool held = ImGui::IsMouseDown(m_Drag == Drag::Pan ? ImGuiMouseButton_Middle : ImGuiMouseButton_Left);
			if (std::abs(mouse.x - m_DragStart.x) + std::abs(mouse.y - m_DragStart.y) > 3.0f) m_DragMoved = true;
			const float frames = (mouse.x - m_DragStart.x) / m_Zoom, values = (m_DragStart.y - mouse.y) / m_ValueZoom;
			if (held && m_DragMoved) {
				if (m_Drag == Drag::Pan) { m_ViewStart -= io.MouseDelta.x / m_Zoom; m_ValueTop += io.MouseDelta.y / m_ValueZoom; }
				else if (m_Drag == Drag::Box) {
					dl->AddRectFilled(m_DragStart, mouse, UI::Colors::PrimaryHover().WithAlpha(25.0f / 255.0f).ToImU32());
					dl->AddRect(m_DragStart, mouse, UI::Colors::PrimaryHover().WithAlpha(150.0f / 255.0f).ToImU32());
				}
				else if (m_Drag == Drag::Curve) {
					// Shift: only one of the two
					const bool flat = io.KeyShift && std::abs(mouse.x - m_DragStart.x) > std::abs(mouse.y - m_DragStart.y), upright = io.KeyShift && !flat;
					MoveSelected(m_DragFrom, upright ? 0.0f : frames);
					if (!flat) for (auto& curve : m_Sequence->FindTrack(m_Active)->Curves) {
						for (auto& k : curve.Keys) if (k.Select) {
							const float to = def->Max > def->Min ? std::clamp(k.Co.y + values, def->Min, def->Max) : def->Steps() ? std::clamp(std::round(k.Co.y + values), 0.0f, 1.0f) : k.Co.y + values;
							const float by = to - k.Co.y;
							k.Co.y += by; k.HandleLeft.y += by; k.HandleRight.y += by;
						}
						curve.RecalculateHandles();
					}
				}
				else {
					m_Sequence->Tracks = m_DragFrom;
					Track* now = m_Sequence->FindTrack(m_Active);
					if (now && static_cast<size_t>(m_DragChannel) < now->Curves.size()) {
						auto& curve = now->Curves[static_cast<size_t>(m_DragChannel)];
						auto& k = curve.Keys[static_cast<size_t>(m_DragKey)];
						const bool left = m_Drag == Drag::HandleLeft;
						glm::vec2& own = left ? k.HandleLeft : k.HandleRight;
						glm::vec2& other = left ? k.HandleRight : k.HandleLeft;
						auto& type = left ? k.LeftType : k.RightType;
						auto& otherType = left ? k.RightType : k.LeftType;
						// An automatic handle moved by hand is aligned with the other one from then on
						if (k.IsAuto()) type = otherType = Anim::HandleType::Aligned;
						else if (type != Anim::HandleType::Aligned) type = Anim::HandleType::Free;
						own += glm::vec2(frames, values);
						own.x = left ? std::min(own.x, k.Co.x) : std::max(own.x, k.Co.x);
						if (otherType == Anim::HandleType::Aligned) {
							// In pixels: frames and values are not the same size
							const glm::vec2 scale(m_Zoom, m_ValueZoom), way = (own - k.Co) * scale;
							const float length = glm::length((other - k.Co) * scale);
							if (glm::length(way) > 1e-4f) other = k.Co - glm::normalize(way) * length / scale;
						}
						curve.RecalculateHandles();
					}
					Changed();
				}
			}
			else if (!held) {
				if (m_Drag == Drag::Curve && m_DragMoved) MergeKeys();
				if (m_Drag == Drag::Box) {
					if (!io.KeyShift) ClearSelection();
					const glm::vec2 lo(ToFrame(std::min(m_DragStart.x, mouse.x)), ToValue(std::max(m_DragStart.y, mouse.y))), hi(ToFrame(std::max(m_DragStart.x, mouse.x)), ToValue(std::min(m_DragStart.y, mouse.y)));
					if (m_DragMoved) for (auto& curve : track->Curves) for (auto& k : curve.Keys)
						if (k.Co.x >= lo.x && k.Co.x <= hi.x && k.Co.y >= lo.y && k.Co.y <= hi.y) k.Select = KeySelect::All;
				}
				m_Drag = Drag::None;
				m_DragFrom.clear();
			}
		}
		dl->PopClipRect();
		CanvasMenu();
	}

}
