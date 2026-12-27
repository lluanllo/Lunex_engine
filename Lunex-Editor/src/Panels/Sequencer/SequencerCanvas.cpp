#include "stpch.h"
#include "SequencerPanel.h"

#include "Audio/AudioAsset.h"
#include "Cinematics/SequenceProperties.h"
#include "Panels/Animation/AnimEditorCommon.h"
#include "Panels/ContentBrowser/AssetFileTypes.h"
#include "Panels/ContentBrowser/ContentBrowserPayload.h"
#include "Resources/Mesh/Model.h"
#include "Scene/Components.h"
#include "Scene/Systems/AnimatorClips.h"

#include "UI/UICore.h"
#include "UI/Input/Shortcuts.h"
#include "UI/Controls/ContextMenu.h"

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cmath>

// The time line: the ruler, the keys and the sections

namespace Lunex {

	using namespace Cinematics;

	namespace {
		constexpr float kKey = 5.0f, kEdge = 6.0f, kCorner = 5.0f;

		ImU32 ColorOf(TrackType type) {
			switch (type) {
				case TrackType::Camera: return IM_COL32(86, 120, 190, 255);
				case TrackType::Animation: return IM_COL32(60, 140, 125, 255);
				case TrackType::Audio: return IM_COL32(150, 75, 115, 255);
				case TrackType::Subtitle: return IM_COL32(120, 110, 70, 255);
				default: return IM_COL32(190, 130, 60, 255);
			}
		}

		void Diamond(ImDrawList* dl, const ImVec2& p, float size, bool selected) {
			dl->AddQuadFilled(ImVec2(p.x, p.y - size), ImVec2(p.x + size, p.y), ImVec2(p.x, p.y + size), ImVec2(p.x - size, p.y), selected ? UI::Colors::PrimaryHover().ToImU32() : UI::Colors::TextPrimary().ToImU32());
			dl->AddQuad(ImVec2(p.x, p.y - size), ImVec2(p.x + size, p.y), ImVec2(p.x, p.y + size), ImVec2(p.x - size, p.y), UI::Colors::Border().ToImU32());
		}

		// The frames with a key, of a channel or of all of them
		std::vector<float> FramesOf(const Track& track, int channel) {
			std::vector<float> frames;
			for (size_t c = 0; c < track.Curves.size(); c++)
				if (channel < 0 || static_cast<size_t>(channel) == c) for (const auto& k : track.Curves[c].Keys) frames.push_back(k.Co.x);
			std::sort(frames.begin(), frames.end());
			frames.erase(std::unique(frames.begin(), frames.end(), [](float a, float b) { return std::abs(a - b) < 0.01f; }), frames.end());
			return frames;
		}
	}

	// ============================================================================
	// RULER
	// ============================================================================

	void SequencerPanel::DrawRuler(const Rect& r) {
		ImDrawList* dl = ImGui::GetWindowDrawList();
		ImGui::SetCursorScreenPos(ImVec2(r.X0, r.Y0));
		ImGui::InvisibleButton("##ruler", ImVec2(r.X1 - r.X0, r.Y1 - r.Y0));
		if (ImGui::IsItemActive()) Seek(ToFrame(ImGui::GetMousePos().x));
		if (ImGui::IsItemHovered() && ImGui::GetIO().MouseWheel != 0.0f) ZoomAt(ImGui::GetMousePos().x, std::pow(1.2f, ImGui::GetIO().MouseWheel));

		dl->AddRectFilled(ImVec2(r.X0, r.Y0), ImVec2(r.X1, r.Y1), ImGui::GetColorU32(UI::Colors::BgDark().ToImVec4()));
		dl->PushClipRect(ImVec2(r.X0, r.Y0), ImVec2(r.X1, r.Y1), true);
		const float rate = m_Sequence->FrameRate;
		const std::vector<float> steps = m_Seconds ? std::vector<float>{ rate * 0.1f, rate * 0.5f, rate, rate * 2, rate * 5, rate * 10, rate * 30, rate * 60, rate * 300 }
			: std::vector<float>{ 1, 2, 5, 10, 20, 50, 100, 200, 500, 1000, 2000, 5000 };
		float step = steps.back();
		for (const float s : steps) if (s * m_Zoom >= 52.0f) { step = s; break; }
		const ImU32 ink = ImGui::GetColorU32(UI::Colors::TextMuted().ToImVec4());
		for (float f = std::max(std::floor(m_ViewStart / step) * step, 0.0f); ToX(f) < r.X1; f += step) {
			const float x = ToX(f);
			dl->AddLine(ImVec2(x, r.Y1 - 6.0f), ImVec2(x, r.Y1), ink);
			char label[24];
			if (m_Seconds) snprintf(label, sizeof(label), step < rate ? "%.1f" : "%.0f", f / rate);
			else snprintf(label, sizeof(label), "%.0f", f);
			dl->AddText(ImVec2(x + 3.0f, r.Y0 + 2.0f), ink, label);
		}
		dl->PopClipRect();
	}

	// ============================================================================
	// SECTIONS
	// ============================================================================

	void SequencerPanel::DrawWaveform(ImDrawList* dl, const Section& s, const Rect& r) {
		auto it = m_Waveforms.find(s.Asset);
		if (it == m_Waveforms.end()) {
			std::filesystem::path file = AudioAsset::Resolve(s.Asset);
			if (AssetFileTypes::Extension(file) == ".luaudio")
				if (const auto asset = AudioAsset::GetOrLoad(file); asset && !asset->FirstFile().empty()) file = AudioAsset::Resolve(asset->FirstFile());
			std::vector<glm::vec2> columns;
			std::error_code ec;
			if (std::filesystem::is_regular_file(file, ec))
				if (const auto pcm = AudioDecoder::Get(file)) { columns = AudioDecoder::Waveform(*pcm, 2000); m_Durations[s.Asset] = AudioDecoder::Duration(file); }
			it = m_Waveforms.emplace(s.Asset, std::move(columns)).first;
		}
		const float length = m_Durations[s.Asset];
		if (it->second.empty() || length <= 0.0f) return;
		const float middle = (r.Y0 + r.Y1) * 0.5f, half = (r.Y1 - r.Y0) * 0.42f;
		for (float x = std::max(std::floor(r.X0), m_Canvas.X0); x < std::min(r.X1, m_Canvas.X1); x += 1.0f) {
			float seconds = s.Offset + (ToFrame(x) - s.Start) / m_Sequence->FrameRate * s.Rate;
			if (s.Loop) seconds = std::fmod(std::max(seconds, 0.0f), length);
			const auto at = static_cast<size_t>(std::max(seconds, 0.0f) / length * static_cast<float>(it->second.size()));
			if (at >= it->second.size()) break;
			const glm::vec2 v = it->second[at];
			dl->AddLine(ImVec2(x, middle - std::max(v.y, 0.02f) * half), ImVec2(x, middle - std::min(v.x, -0.02f) * half), IM_COL32(255, 205, 230, 90));
		}
	}

	void SequencerPanel::DrawSection(ImDrawList* dl, const Row& row, const Track& track, const Section& s, const Rect& r) {
		const bool selected = m_Sections.count(s.ID) > 0;
		const float middle = (r.Y0 + r.Y1) * 0.5f;
		if (track.Type == TrackType::Event) {
			const ImU32 color = selected ? UI::Colors::PrimaryHover().ToImU32() : s.Always ? IM_COL32(120, 200, 235, 255) : ColorOf(track.Type);
			dl->AddTriangleFilled(ImVec2(r.X0 - 6, middle - 7), ImVec2(r.X0 + 6, middle - 7), ImVec2(r.X0, middle + 6), color);
			dl->AddText(ImVec2(r.X0 + 9.0f, middle - ImGui::GetFontSize() * 0.5f), UI::Colors::TextPrimary().ToImU32(), s.Asset.c_str());
			return;
		}
		ImU32 color = ColorOf(track.Type);
		if (track.Muted) color = (color & 0x00FFFFFF) | 0x60000000;
		dl->AddRectFilled(ImVec2(r.X0, r.Y0), ImVec2(r.X1, r.Y1), color, 3.0f);
		dl->PushClipRect(ImVec2(std::max(r.X0, m_Canvas.X0), r.Y0), ImVec2(std::min(r.X1, m_Canvas.X1), r.Y1), true);
		if (track.Type == TrackType::Audio) DrawWaveform(dl, s, r);
		const float in = ToX(s.Start + s.BlendIn), out = ToX(s.End - s.BlendOut);
		if (s.BlendIn > 0.0f) dl->AddTriangleFilled(ImVec2(r.X0, r.Y0), ImVec2(in, r.Y0), ImVec2(r.X0, r.Y1), IM_COL32(0, 0, 0, 110));
		if (s.BlendOut > 0.0f) dl->AddTriangleFilled(ImVec2(r.X1, r.Y0), ImVec2(out, r.Y0), ImVec2(r.X1, r.Y1), IM_COL32(0, 0, 0, 110));

		std::string label;
		bool missing = false;
		if (track.Type == TrackType::Camera) {
			const Binding* camera = m_Sequence->FindBinding(s.Camera);
			label = camera ? camera->Name : "No camera";
			missing = !camera || !EntityOf(s.Camera);
		}
		else if (track.Type == TrackType::Subtitle) label = (s.Speaker.empty() ? "" : s.Speaker + ": ") + s.Text;
		else label = std::filesystem::path(s.Asset).stem().string();
		if (track.Type == TrackType::Animation && s.Loop) {
			// Where the clip starts again
			Entity entity = EntityOf(row.Binding);
			if (entity && entity.HasComponent<AnimatorComponent>() && entity.HasComponent<MeshComponent>() && entity.GetComponent<MeshComponent>().MeshModel) {
				const float seconds = AnimatorClips::ResolveName(*entity.GetComponent<MeshComponent>().MeshModel, entity.GetComponent<AnimatorComponent>(), s.Asset).Duration;
				const float frames = seconds / std::max(std::abs(s.Rate), 0.01f) * m_Sequence->FrameRate;
				if (frames * m_Zoom > 6.0f) for (float f = s.Start + frames - s.Offset * m_Sequence->FrameRate; f < s.End; f += frames) if (f > s.Start) dl->AddLine(ImVec2(ToX(f), r.Y0), ImVec2(ToX(f), r.Y1), IM_COL32(255, 255, 255, 60));
			}
		}
		// (seen too when its start is out of the view)
		dl->AddText(ImVec2(std::max(r.X0, m_Canvas.X0) + 7.0f, middle - ImGui::GetFontSize() * 0.5f), missing ? UI::Colors::Warning().ToImU32() : IM_COL32(240, 240, 240, track.Muted ? 120 : 255), label.c_str());
		dl->PopClipRect();
		dl->AddRect(ImVec2(r.X0, r.Y0), ImVec2(r.X1, r.Y1), selected ? UI::Colors::PrimaryHover().ToImU32() : IM_COL32(0, 0, 0, 160), 3.0f, 0, selected ? 1.6f : 1.0f);
		if (selected) {
			dl->AddCircleFilled(ImVec2(in, r.Y0 + 2.0f), 3.5f, IM_COL32(255, 255, 255, 255));
			dl->AddCircleFilled(ImVec2(out, r.Y0 + 2.0f), 3.5f, IM_COL32(255, 255, 255, 255));
		}
	}

	// ============================================================================
	// CANVAS
	// ============================================================================

	void SequencerPanel::DrawCanvas(const Rect& area) {
		ImDrawList* dl = ImGui::GetWindowDrawList();
		ImGuiIO& io = ImGui::GetIO();
		ImGui::SetCursorScreenPos(ImVec2(area.X0, area.Y0));
		ImGui::InvisibleButton("##canvas", ImVec2(area.X1 - area.X0, area.Y1 - area.Y0), ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
		const bool hovered = ImGui::IsItemHovered();
		const ImVec2 mouse = ImGui::GetMousePos();

		dl->AddRectFilled(ImVec2(area.X0, area.Y0), ImVec2(area.X1, area.Y1), UI::Colors::BgCard().ToImU32());
		dl->PushClipRect(ImVec2(area.X0, area.Y0), ImVec2(area.X1, area.Y1), true);
		const float end = ToX(m_Sequence->Length);

		// Rows, then what is in them. Hit: what the mouse is over
		struct Hit { Drag What = Drag::None; uint32_t Track = 0, Section = 0; int Channel = -1; float Frame = 0.0f; } hit;
		const Row* over = nullptr;
		for (const Row& row : m_Rows) {
			const Rect r{ area.X0, area.Y0 + row.Y - m_ScrollY, area.X1, area.Y0 + row.Y - m_ScrollY + row.Height };
			if (r.Y1 < area.Y0 || r.Y0 > area.Y1) continue;
			if (hovered && r.Has(mouse)) over = &row;
			dl->AddRectFilled(ImVec2(r.X0, r.Y0), ImVec2(r.X1, r.Y1 - 1.0f), row.What == Row::Kind::Binding ? UI::Colors::BgHover().ToImU32() : row.Track == m_Active ? UI::Colors::Selected().ToImU32() : UI::Colors::BgLight().ToImU32());
		}
		for (float f = 0.0f, step = m_Sequence->FrameRate; m_Zoom * step >= 14.0f && ToX(f) < area.X1; f += step)
			if (ToX(f) >= area.X0) dl->AddLine(ImVec2(ToX(f), area.Y0), ImVec2(ToX(f), area.Y1), UI::Colors::TextPrimary().WithAlpha(13.0f / 255.0f).ToImU32());
		if (end < area.X1) dl->AddRectFilled(ImVec2(std::max(end, area.X0), area.Y0), ImVec2(area.X1, area.Y1), IM_COL32(0, 0, 0, 90));
		if (ToX(0.0f) > area.X0) dl->AddRectFilled(ImVec2(area.X0, area.Y0), ImVec2(ToX(0.0f), area.Y1), IM_COL32(0, 0, 0, 90));

		for (const Row& row : m_Rows) {
			const Rect r{ area.X0, area.Y0 + row.Y - m_ScrollY, area.X1, area.Y0 + row.Y - m_ScrollY + row.Height };
			if (r.Y1 < area.Y0 || r.Y0 > area.Y1) continue;
			const bool here = hovered && r.Has(mouse);
			if (row.What == Row::Kind::Binding) {
				// The keys of its tracks, small, when they are not seen
				if (m_Collapsed.count(row.Binding))
					for (const Track& t : m_Sequence->Tracks) if (t.Binding == row.Binding) {
						for (const float f : FramesOf(t, -1)) Diamond(dl, ImVec2(ToX(f), (r.Y0 + r.Y1) * 0.5f), 3.0f, false);
						for (const Section& s : t.Sections) dl->AddRectFilled(ImVec2(ToX(s.Start), r.Y1 - 6.0f), ImVec2(std::max(ToX(s.End), ToX(s.Start) + 2.0f), r.Y1 - 3.0f), ColorOf(t.Type));
					}
				continue;
			}
			const Track* track = m_Sequence->FindTrack(row.Track);
			if (!track) continue;
			if (track->Type == TrackType::Property) {
				for (const float f : FramesOf(*track, row.Channel)) {
					const ImVec2 p(ToX(f), (r.Y0 + r.Y1) * 0.5f);
					if (p.x < area.X0 - 8.0f || p.x > area.X1 + 8.0f) continue;
					Diamond(dl, p, kKey, KeysSelected(*track, row.Channel, f));
					if (here && std::abs(mouse.x - p.x) <= kKey + 1.0f) hit = { Drag::Move, track->ID, 0, row.Channel, f };
				}
				continue;
			}
			for (const Section& s : track->Sections) {
				const Rect box{ ToX(s.Start), r.Y0 + 2.0f, std::max(ToX(s.End), ToX(s.Start) + 2.0f), r.Y1 - 3.0f };
				if (box.X1 < area.X0 - 200.0f || box.X0 > area.X1) continue;
				DrawSection(dl, row, *track, s, box);
				if (!here) continue;
				if (track->Type == TrackType::Event) { if (std::abs(mouse.x - box.X0) <= 7.0f) hit = { Drag::Move, track->ID, s.ID, -1, s.Start }; continue; }
				if (mouse.x < box.X0 - 2.0f || mouse.x > box.X1 + 2.0f) continue;
				hit = { Drag::Move, track->ID, s.ID, -1, s.Start };
				const float edge = std::min(kEdge, (box.X1 - box.X0) * 0.3f);
				if (m_Sections.count(s.ID) && mouse.y < box.Y0 + 8.0f && std::abs(mouse.x - ToX(s.Start + s.BlendIn)) < kCorner) hit.What = Drag::BlendIn;
				else if (m_Sections.count(s.ID) && mouse.y < box.Y0 + 8.0f && std::abs(mouse.x - ToX(s.End - s.BlendOut)) < kCorner) hit.What = Drag::BlendOut;
				else if (mouse.x < box.X0 + edge) hit.What = Drag::Start;
				else if (mouse.x > box.X1 - edge) hit.What = Drag::End;
			}
		}
		if (m_Drag == Drag::None && (hit.What == Drag::Start || hit.What == Drag::End || hit.What == Drag::BlendIn || hit.What == Drag::BlendOut)) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);

		// ---- Mouse
		const auto press = [&](Drag what) { m_Drag = what; m_DragStart = mouse; m_DragFrom = m_Sequence->Tracks; m_DragSection = hit.Section; m_DragMoved = false; };
		if (hovered && io.MouseWheel != 0.0f) {
			if (io.KeyShift) m_ViewStart -= io.MouseWheel * 60.0f / m_Zoom;
			else ZoomAt(mouse.x, std::pow(1.2f, io.MouseWheel));
		}
		if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Middle)) press(Drag::Pan);
		if (hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && hit.What == Drag::None && over && over->Track) {
			Track* track = m_Sequence->FindTrack(over->Track);
			Seek(ToFrame(mouse.x));
			if (track->Type == TrackType::Property) KeyTrack(*track, over->Channel);
			else { m_MenuTrack = track->ID; ImGui::OpenPopup("##newsection"); }
			m_Active = over->Track;
		}
		else if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
			if (hit.What == Drag::None) press(Drag::Box);
			else {
				Track* track = m_Sequence->FindTrack(hit.Track);
				const bool selected = hit.Section ? m_Sections.count(hit.Section) > 0 : KeysSelected(*track, hit.Channel, hit.Frame);
				if (io.KeyShift) {
					if (hit.Section) { if (selected) m_Sections.erase(hit.Section); else m_Sections.insert(hit.Section); }
					else SelectKeys(*track, hit.Channel, hit.Frame, !selected);
				}
				else if (!selected) {
					ClearSelection();
					if (hit.Section) m_Sections.insert(hit.Section);
					else SelectKeys(*track, hit.Channel, hit.Frame, true);
				}
				if (m_Active != hit.Track) m_FitCurves = true;
				m_Active = hit.Track;
				press(hit.What);
			}
		}
		if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
			if (hit.What != Drag::None) {
				Track* track = m_Sequence->FindTrack(hit.Track);
				const bool selected = hit.Section ? m_Sections.count(hit.Section) > 0 : KeysSelected(*track, hit.Channel, hit.Frame);
				if (!selected) { ClearSelection(); if (hit.Section) m_Sections.insert(hit.Section); else SelectKeys(*track, hit.Channel, hit.Frame, true); }
			}
			m_MenuTrack = over ? over->Track : 0;
			m_MenuFrame = ToFrame(mouse.x);
			ImGui::OpenPopup("##canvasmenu");
		}
		DragItems(area);
		if (m_Drag == Drag::Box && m_DragMoved) {
			dl->AddRectFilled(m_DragStart, mouse, UI::Colors::PrimaryHover().WithAlpha(25.0f / 255.0f).ToImU32());
			dl->AddRect(m_DragStart, mouse, UI::Colors::PrimaryHover().WithAlpha(150.0f / 255.0f).ToImU32());
		}
		dl->PopClipRect();

		if (ImGui::BeginDragDropTarget()) {
			if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("CONTENT_BROWSER_ITEM"))
				Drop(static_cast<const ContentBrowserPayload*>(payload->Data)->FilePath, over ? over->Binding : 0, ToFrame(mouse.x));
			ImGui::EndDragDropTarget();
		}
		CanvasMenu();
	}

	void SequencerPanel::DragItems(const Rect& area) {
		if (m_Drag == Drag::None) return;
		const ImVec2 mouse = ImGui::GetMousePos();
		const bool middle = m_Drag == Drag::Pan;
		if (ImGui::IsMouseDown(middle ? ImGuiMouseButton_Middle : ImGuiMouseButton_Left)) {
			if (std::abs(mouse.x - m_DragStart.x) + std::abs(mouse.y - m_DragStart.y) > 3.0f) m_DragMoved = true;
			if (!m_DragMoved) return;
			const float frames = (mouse.x - m_DragStart.x) / m_Zoom;
			if (middle) { m_ViewStart -= ImGui::GetIO().MouseDelta.x / m_Zoom; return; }
			if (m_Drag == Drag::Box) return;
			if (m_Drag == Drag::Move) { MoveSelected(m_DragFrom, frames); return; }

			// One section: from how it was when the drag began
			const Section* was = nullptr;
			for (Track& t : m_DragFrom) if (Section* s = t.Find(m_DragSection)) was = s;
			Section* now = nullptr;
			Track* track = nullptr;
			for (Track& t : m_Sequence->Tracks) if (Section* s = t.Find(m_DragSection)) { now = s; track = &t; }
			if (!was || !now) return;
			switch (m_Drag) {
				case Drag::Start:
					now->Start = std::clamp(Snapped(was->Start + frames), 0.0f, was->End - 1.0f);
					// What it plays stays where it was
					if (track->Type == TrackType::Animation || track->Type == TrackType::Audio) {
						now->Offset = was->Offset + (now->Start - was->Start) / m_Sequence->FrameRate * was->Rate;
						if (!now->Loop && now->Offset < 0.0f) { now->Start -= now->Offset * m_Sequence->FrameRate / std::max(was->Rate, 0.01f); now->Offset = 0.0f; }
					}
					break;
				case Drag::End: now->End = std::max(Snapped(was->End + frames), was->Start + 1.0f); break;
				case Drag::BlendIn: now->BlendIn = std::clamp(Snapped(was->BlendIn + frames), 0.0f, was->Length()); break;
				case Drag::BlendOut: now->BlendOut = std::clamp(Snapped(was->BlendOut - frames), 0.0f, was->Length()); break;
				default: break;
			}
			now->BlendIn = std::min(now->BlendIn, now->Length());
			now->BlendOut = std::min(now->BlendOut, now->Length());
			Changed();
			return;
		}

		// Released
		if (m_Drag == Drag::Move && m_DragMoved) MergeKeys();
		if (m_Drag == Drag::Start) for (Track& t : m_Sequence->Tracks) t.SortSections();
		if (m_Drag == Drag::Box) {
			if (!ImGui::GetIO().KeyShift) ClearSelection();
			if (m_DragMoved) {
				const float y0 = std::min(m_DragStart.y, mouse.y), y1 = std::max(m_DragStart.y, mouse.y);
				const float f0 = ToFrame(std::min(m_DragStart.x, mouse.x)), f1 = ToFrame(std::max(m_DragStart.x, mouse.x));
				for (const Row& row : m_Rows) {
					const float top = area.Y0 + row.Y - m_ScrollY;
					Track* track = row.Track ? m_Sequence->FindTrack(row.Track) : nullptr;
					if (!track || top + row.Height < y0 || top > y1) continue;
					for (const float f : FramesOf(*track, row.Channel)) if (f >= f0 && f <= f1) SelectKeys(*track, row.Channel, f, true);
					for (const Section& s : track->Sections) if (s.End >= f0 && s.Start <= f1) m_Sections.insert(s.ID);
				}
			}
		}
		m_Drag = Drag::None;
		m_DragFrom.clear();
	}

	void SequencerPanel::CanvasMenu() {
		namespace Menu = UI::ContextMenu;
		using UI::Icon;
		if (Menu::Begin("##newsection")) {
			if (Track* track = m_Sequence->FindTrack(m_MenuTrack)) AddSectionMenu(*track);
			Menu::End();
		}
		if (!Menu::Begin("##canvasmenu")) return;
		Track* track = m_Sequence->FindTrack(m_MenuTrack);
		const bool any = AnySelected();
		bool keys = false;
		for (const Track& t : m_Sequence->Tracks) for (const auto& c : t.Curves) for (const auto& k : c.Keys) keys |= k.Select != 0;
		const auto shortcut = [](const char* action) { return Shortcuts::Label(action); };
		if (track && track->Type == TrackType::Property && Menu::Item("Key here", Icon::Record)) { Seek(m_MenuFrame); KeyTrack(*track); }
		if (track && track->Type != TrackType::Property && Menu::BeginSubmenu("Add here", Icon::Plus)) {
			if (ImGui::IsWindowAppearing()) Seek(m_MenuFrame);
			AddSectionMenu(*track);
			Menu::EndSubmenu();
		}
		if (Menu::Item("Put the playhead here", Icon::Timeline)) Seek(m_MenuFrame);
		ImGui::Separator();
		if (keys && Menu::BeginSubmenu("Interpolation", Icon::Chart)) {
			for (const auto i : AnimEditor::AllInterpolations())
				if (Menu::Item(AnimEditor::InterpolationName(i), Icon::Chart)) ForSelectedKeys([i](Anim::FCurve&, Anim::Keyframe& k) { k.Interp = i; });
			Menu::EndSubmenu();
		}
		if (!m_Sections.empty() && Menu::Item("Split at the playhead", Icon::Cut, shortcut("Sequencer.Split").c_str())) SplitSections();
		if (Menu::Item("Copy", Icon::File, shortcut("Sequencer.Copy").c_str(), any)) CopySelected();
		if (Menu::Item("Paste at the playhead", Icon::Paste, shortcut("Sequencer.Paste").c_str(), !m_Clipboard.empty())) Paste();
		if (Menu::Item("Duplicate", Icon::Duplicate, shortcut("Sequencer.Duplicate").c_str(), any)) DuplicateSelected();
		ImGui::Separator();
		if (Menu::DangerItem("Delete", Icon::Trash, shortcut("Sequencer.Delete").c_str(), any)) DeleteSelected();
		Menu::End();
	}

}
