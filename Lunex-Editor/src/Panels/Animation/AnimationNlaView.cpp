#include "stpch.h"
#include "Panels/AnimationEditorPanel.h"
#include "UI/Controls/ValueSlider.h"
#include "Panels/Animation/AnimEditorCommon.h"

#include "Animation/Nla/Nla.h"
#include "Resources/Mesh/Model.h"
#include "UI/Input/Shortcuts.h"
#include "UI/Controls/ContextMenu.h"
#include "UI/Controls/PickerMenu.h"

#include <algorithm>
#include <cmath>
#include <cstring>

// The NLA editor: the Animator's tracks of clip strips (Anim::NlaTrack), the active clip on top.
// Click / Shift+click strips, drag to move, drag an end to trim, Shift+A adds a strip of a clip at
// the current frame, X deletes, Shift+D duplicates, H mutes, Tab edits the strip's clip in the
// Dope Sheet, Push Down turns the active clip into a strip.

namespace Lunex {

	using namespace Anim;
	using namespace AnimEditor;
	namespace Menu = UI::ContextMenu;
	using UI::Icon;

	namespace {
		// The name a strip stores for clip `index` of the Animator (model clip name or the stored asset path)
		std::string ClipKey(const Model& model, const AnimatorComponent& animator, int index) {
			const int modelClips = int(model.GetAnimations().size());
			if (index >= modelClips && index - modelClips < int(animator.AnimationAssets.size())) return animator.AnimationAssets[index - modelClips];
			return AnimatorClips::Resolve(model, animator, index).Name;
		}

		ImU32 StripColor(const NlaStrip& s) {
			if (s.Muted) return UI::Colors::TextDisabled().Lighter(0.05f).ToImU32();
			switch (s.Blend) {
			case NlaBlend::Replace: return s.Selected ? IM_COL32(235, 190, 110, 255) : IM_COL32(190, 150, 80, 255);
			case NlaBlend::Combine: return s.Selected ? IM_COL32(170, 150, 235, 255) : IM_COL32(125, 110, 190, 255);
			default: return s.Selected ? IM_COL32(130, 210, 200, 255) : IM_COL32(90, 160, 150, 255);
			}
		}
	}

	void AnimationEditorPanel::PushDown(Target& t) {
		if (!t.Clip) return;
		NlaTrack track;
		track.Name = t.Clip.Name;
		NlaStrip strip;
		strip.Name = t.Clip.Name;
		strip.Clip = ClipKey(*t.ModelPtr, *t.Animator, t.Animator->ClipIndex);
		strip.ClipEnd = std::max(t.Clip.Duration, 1.0f / t.Fps);
		strip.Extend = t.Animator->NlaTracks.empty() ? NlaExtend::Hold : NlaExtend::HoldForward;
		track.Strips.push_back(strip);
		t.Animator->NlaTracks.push_back(track);
		t.Animator->NlaPlayActive = false;
		m_ActiveTrack = int(t.Animator->NlaTracks.size()) - 1;
	}

	void AnimationEditorPanel::AddStripMenu(Target& t) {
		if (!UI::PickerMenu::Begin("##AddStrip")) return;
		const std::string hint = "Add Action Strip at frame " + std::to_string(int(std::round(CurrentFrame(t)))) + ": which clip?";
		const int count = AnimatorClips::Count(*t.ModelPtr, *t.Animator);
		std::vector<UI::PickerItem> items;
		for (int i = 0; i < count; i++) {
			const AnimatorClip clip = AnimatorClips::Resolve(*t.ModelPtr, *t.Animator, i);
			char help[64];
			std::snprintf(help, sizeof(help), "%.2f s%s", clip.Duration, clip.Action ? "" : ", imported");
			items.push_back({ "Clips", clip.Name, help, Icon::AssetAnimation, IM_COL32(235, 190, 110, 255), [this, &t, i, clip] {
				auto& tracks = t.Animator->NlaTracks;
				NlaStrip strip;
				strip.Name = clip.Name;
				strip.Clip = ClipKey(*t.ModelPtr, *t.Animator, i);
				strip.Start = std::max(std::round(CurrentFrame(t)), 0.0f) / t.Fps;
				strip.ClipEnd = std::max(clip.Duration, 1.0f / t.Fps);
				// On the active track when it has room, else on a new track on top
				int target = (m_ActiveTrack >= 0 && m_ActiveTrack < int(tracks.size()) && !tracks[m_ActiveTrack].Locked) ? m_ActiveTrack : -1;
				if (target >= 0)
					for (const NlaStrip& s : tracks[target].Strips)
						if (strip.Start < s.End() && strip.End() > s.Start) { target = -1; break; }
				if (target < 0) { tracks.push_back(NlaTrack{}); target = int(tracks.size()) - 1; tracks[target].Name = "NlaTrack." + std::to_string(target); }
				for (auto& tr : tracks) for (auto& s : tr.Strips) s.Selected = false;
				strip.Selected = true;
				tracks[target].Strips.push_back(strip);
				tracks[target].SortStrips();
				m_ActiveTrack = target;
			} });
		}
		if (items.empty()) ImGui::TextDisabled("The Animator has no clips");
		else UI::PickerMenu::Draw("AddStrip", hint.c_str(), items);
		UI::PickerMenu::End();
	}

	void AnimationEditorPanel::DrawNlaChannels(Target& t, const ImVec2& origin, const ImVec2& size) {
		ImDrawList* dl = ImGui::GetWindowDrawList();
		const ImVec2 end(origin.x + kChannelWidth, origin.y + size.y);
		dl->AddRectFilled(origin, end, UI::Colors::BgCard().ToImU32());
		auto& tracks = t.Animator->NlaTracks;
		const ImVec2 mouse = ImGui::GetIO().MousePos;
		const bool hovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) && mouse.x >= origin.x && mouse.x < end.x && mouse.y >= origin.y + kRulerHeight && mouse.y < end.y;
		const bool click = hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left);

		// Active clip row
		float y = origin.y + kRulerHeight;
		dl->AddRectFilled(ImVec2(origin.x, y), ImVec2(end.x, y + kRowHeight), IM_COL32(80, 62, 36, 255));
		dl->PushClipRect(ImVec2(origin.x, y), ImVec2(end.x - 90, y + kRowHeight), true);
		dl->AddText(ImVec2(origin.x + 6, y + 3), IM_COL32(240, 220, 190, 255), t.Clip ? t.Clip.Name.c_str() : "(no clip)");
		dl->PopClipRect();
		ImGui::SetCursorScreenPos(ImVec2(end.x - 84, y + 1));
		ImGui::PushID("activeRow");
		if (t.Clip && ImGui::SmallButton("Push Down")) PushDown(t);
		if (ImGui::IsItemHovered()) ImGui::SetTooltip("The active clip becomes a strip on a new track (and stops playing on top)");
		ImGui::PopID();
		y += kRowHeight;

		// Tracks, the last (top) one first like Blender
		for (int i = int(tracks.size()) - 1; i >= 0; i--, y += kRowHeight) {
			NlaTrack& track = tracks[i];
			const bool active = i == m_ActiveTrack;
			dl->AddRectFilled(ImVec2(origin.x, y), ImVec2(end.x, y + kRowHeight), active ? UI::Colors::Selected().ToImU32() : UI::Colors::BgHover().ToImU32());
			dl->AddLine(ImVec2(origin.x, y + kRowHeight - 1), ImVec2(end.x, y + kRowHeight - 1), UI::Colors::BgMedium().ToImU32());
			if (m_RenameTrack == i) {
				ImGui::SetCursorScreenPos(ImVec2(origin.x + 4, y + 1));
				ImGui::SetNextItemWidth(kChannelWidth - 70);
				ImGui::PushID(i);
				if (ImGui::InputText("##rename", m_RenameBuffer, sizeof(m_RenameBuffer), ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll)) { track.Name = m_RenameBuffer; m_RenameTrack = -1; }
				if (!ImGui::IsItemActive() && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !ImGui::IsItemHovered()) m_RenameTrack = -1;
				ImGui::SetKeyboardFocusHere(-1);
				ImGui::PopID();
			}
			else dl->AddText(ImVec2(origin.x + 6, y + 3), track.Muted ? UI::Colors::TextMuted().ToImU32() : UI::Colors::TextPrimary().ToImU32(), track.Name.c_str());
			// Lock, solo, mute on the right
			const ImVec2 lock(end.x - 58, y + 3), solo(end.x - 38, y + 3), mute(end.x - 18, y + 3);
			const float cy = y + kRowHeight * 0.5f;
			DrawLock(dl, ImVec2(lock.x + 6, cy), track.Locked);
			DrawStar(dl, ImVec2(solo.x + 6, cy), track.Solo);
			DrawMuteBox(dl, ImVec2(mute.x + 6, cy), !track.Muted);
			const bool rowHovered = hovered && mouse.y >= y && mouse.y < y + kRowHeight;
			if (rowHovered) {
				if (mouse.x >= lock.x - 2 && mouse.x < lock.x + 14) ImGui::SetTooltip("Lock: its strips cannot be edited");
				else if (mouse.x >= solo.x - 2 && mouse.x < solo.x + 14) ImGui::SetTooltip("Solo: only the solo tracks play");
				else if (mouse.x >= mute.x - 2 && mouse.x < mute.x + 14) ImGui::SetTooltip("Plays (unchecked: muted)");
			}
			if (rowHovered && click) {
				if (mouse.x >= lock.x - 2 && mouse.x < lock.x + 14) track.Locked = !track.Locked;
				else if (mouse.x >= solo.x - 2 && mouse.x < solo.x + 14) track.Solo = !track.Solo;
				else if (mouse.x >= mute.x - 2 && mouse.x < mute.x + 14) track.Muted = !track.Muted;
				else m_ActiveTrack = i;
			}
			if (rowHovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && mouse.x < lock.x - 4) {
				m_RenameTrack = i;
				std::snprintf(m_RenameBuffer, sizeof(m_RenameBuffer), "%s", track.Name.c_str());
			}
		}
		// Track buttons under the list
		ImGui::SetCursorScreenPos(ImVec2(origin.x + 4, std::min(y + 4, end.y - 24)));
		if (ImGui::SmallButton("+ Track")) {
			NlaTrack track; track.Name = "NlaTrack." + std::to_string(tracks.size());
			tracks.push_back(track);
			m_ActiveTrack = int(tracks.size()) - 1;
		}
		ImGui::SameLine();
		ImGui::BeginDisabled(m_ActiveTrack < 0 || m_ActiveTrack >= int(tracks.size()));
		if (ImGui::SmallButton("- Track")) { tracks.erase(tracks.begin() + m_ActiveTrack); m_ActiveTrack = -1; }
		ImGui::EndDisabled();
		ImGui::SameLine();
		ImGui::BeginDisabled(m_ActiveTrack <= 0 || m_ActiveTrack >= int(tracks.size()));
		if (ImGui::ArrowButton("##down", ImGuiDir_Down)) { std::swap(tracks[m_ActiveTrack], tracks[m_ActiveTrack - 1]); m_ActiveTrack--; }
		if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("Move the track down (it plays earlier)");
		ImGui::EndDisabled();
		ImGui::SameLine();
		ImGui::BeginDisabled(m_ActiveTrack < 0 || m_ActiveTrack + 1 >= int(tracks.size()));
		if (ImGui::ArrowButton("##up", ImGuiDir_Up)) { std::swap(tracks[m_ActiveTrack], tracks[m_ActiveTrack + 1]); m_ActiveTrack++; }
		if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("Move the track up (it plays over the ones below)");
		ImGui::EndDisabled();
		dl->AddLine(ImVec2(end.x - 1, origin.y), ImVec2(end.x - 1, end.y), UI::Colors::Border().ToImU32());
	}

	void AnimationEditorPanel::DrawNla(Target& t, const ImVec2& origin, const ImVec2& size) {
		ImDrawList* dl = ImGui::GetWindowDrawList();
		ImGuiIO& io = ImGui::GetIO();
		auto& tracks = t.Animator->NlaTracks;
		const float fps = t.Fps;

		m_CanvasX = origin.x + kChannelWidth;
		m_CanvasY = origin.y + kRulerHeight;
		m_CanvasW = std::max(size.x - kChannelWidth, 10.0f);
		m_CanvasH = std::max(size.y - kRulerHeight, 10.0f);
		if (!m_ViewInitialized) { ViewAll(t); m_ViewInitialized = true; }

		// The canvas takes the mouse (the channel list keeps its own buttons)
		ImGui::SetCursorScreenPos(ImVec2(m_CanvasX, origin.y));
		ImGui::InvisibleButton("##Nla", ImVec2(m_CanvasW, size.y), ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
		const bool hovered = ImGui::IsItemHovered();

		const ImVec2 c0(m_CanvasX, m_CanvasY), c1(m_CanvasX + m_CanvasW, m_CanvasY + m_CanvasH);
		dl->AddRectFilled(c0, c1, UI::Colors::BgLight().Lighter(0.02f).ToImU32());
		dl->PushClipRect(c0, c1, true);
		const float steps[] = { 1, 2, 5, 10, 20, 50, 100, 200, 500, 1000 };
		float step = 1000.0f;
		for (float s : steps) if (s * m_PixelsPerFrame >= 50.0f) { step = s; break; }
		for (float f = std::floor(m_ViewStart / step) * step; FrameToX(f) < c1.x; f += step)
			dl->AddLine(ImVec2(FrameToX(f), c0.y), ImVec2(FrameToX(f), c1.y), UI::Colors::TextPrimary().WithAlpha(14.0f / 255.0f).ToImU32());

		// Active clip bar
		float y = m_CanvasY;
		if (t.Clip) {
			const ImU32 col = t.Animator->NlaPlayActive ? IM_COL32(200, 140, 60, 200) : IM_COL32(110, 90, 60, 120);
			dl->AddRectFilled(ImVec2(FrameToX(0.0f), y + 3), ImVec2(FrameToX(t.Clip.Duration * fps), y + kRowHeight - 3), col, 3.0f);
			const char* label = t.Animator->NlaPlayActive ? "active clip, on top" : "active clip (not played: pushed down)";
			dl->AddText(ImVec2(FrameToX(0.0f) + 6, y + 3), IM_COL32(255, 255, 255, 220), label);
		}
		y += kRowHeight;

		// Strips
		struct Hit { int Track, Strip; float X0, X1, Y; };
		std::vector<Hit> hits;
		for (int i = int(tracks.size()) - 1; i >= 0; i--, y += kRowHeight) {
			const NlaTrack& track = tracks[i];
			dl->AddRectFilled(ImVec2(c0.x, y), ImVec2(c1.x, y + kRowHeight), i == m_ActiveTrack ? UI::Colors::Selected().ToImU32() : UI::Colors::BgHover().ToImU32());
			dl->AddLine(ImVec2(c0.x, y + kRowHeight - 1), ImVec2(c1.x, y + kRowHeight - 1), UI::Colors::BgCard().ToImU32());
			for (int s = 0; s < int(track.Strips.size()); s++) {
				const NlaStrip& strip = track.Strips[s];
				const float x0 = FrameToX(strip.Start * fps), x1 = FrameToX(strip.End() * fps);
				const ImVec2 a(x0, y + 2), b(std::max(x1, x0 + 2.0f), y + kRowHeight - 2);
				const ImU32 col = (track.Muted || track.Locked) ? (StripColor(strip) & 0x00FFFFFF) | 0x90000000 : StripColor(strip);
				dl->AddRectFilled(a, b, col, 3.0f);
				// Repeats
				const float cycle = (strip.ClipEnd - strip.ClipStart) * strip.Scale * fps;
				if (strip.Repeat > 1.0f && cycle * m_PixelsPerFrame > 4.0f)
					for (float r = 1.0f; r < strip.Repeat; r += 1.0f) {
						const float x = FrameToX(strip.Start * fps + cycle * r);
						dl->AddLine(ImVec2(x, a.y + 3), ImVec2(x, b.y - 3), IM_COL32(0, 0, 0, 120));
					}
				// Blend in / out ramps
				if (strip.BlendIn > 0.0f) dl->AddLine(ImVec2(x0, b.y), ImVec2(FrameToX((strip.Start + strip.BlendIn) * fps), a.y), IM_COL32(0, 0, 0, 160), 1.5f);
				if (strip.BlendOut > 0.0f) dl->AddLine(ImVec2(FrameToX((strip.End() - strip.BlendOut) * fps), a.y), ImVec2(x1, b.y), IM_COL32(0, 0, 0, 160), 1.5f);
				dl->AddRect(a, b, strip.Selected ? IM_COL32(255, 255, 255, 255) : IM_COL32(0, 0, 0, 160), 3.0f);
				std::string label = strip.Name.empty() ? strip.Clip : strip.Name;
				if (strip.Blend != NlaBlend::Replace) label += std::string("  [") + NlaBlendName(strip.Blend) + "]";
				dl->PushClipRect(a, b, true);
				dl->AddText(ImVec2(a.x + 5, a.y + 1), IM_COL32(20, 20, 20, 255), label.c_str());
				dl->PopClipRect();
				hits.push_back({ i, s, x0, x1, y });
			}
		}
		const float cx = FrameToX(CurrentFrame(t));
		dl->AddLine(ImVec2(cx, c0.y), ImVec2(cx, c1.y), UI::Colors::Info().ToImU32(), 2.0f);
		dl->PopClipRect();

		DrawNlaChannels(t, origin, size);
		DrawRuler(t, ImVec2(m_CanvasX, origin.y), m_CanvasW);
		HandleScrub(t, ImVec2(m_CanvasX, origin.y), m_CanvasW);
		ZoomPan(false);

		const ImVec2 mouse = io.MousePos;
		const bool inCanvas = hovered && mouse.x >= c0.x && mouse.y >= c0.y && mouse.x < c1.x && mouse.y < c1.y;
		auto deselect = [&] { for (auto& tr : tracks) for (auto& s : tr.Strips) s.Selected = false; };

		// Press: select a strip and start moving or trimming it
		if (inCanvas && m_StripDrag == StripDrag::None && !m_Scrubbing && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
			const Hit* hit = nullptr;
			for (const Hit& h : hits) if (mouse.x >= h.X0 - 3 && mouse.x <= h.X1 + 3 && mouse.y >= h.Y && mouse.y < h.Y + kRowHeight) hit = &h;
			if (hit) {
				NlaStrip& strip = tracks[hit->Track].Strips[hit->Strip];
				if (io.KeyShift) strip.Selected = !strip.Selected;
				else if (!strip.Selected) { deselect(); strip.Selected = true; }
				m_ActiveTrack = hit->Track;
				if (!tracks[hit->Track].Locked && !io.KeyShift) {
					m_StripDrag = mouse.x < hit->X0 + 6 ? StripDrag::TrimLeft : mouse.x > hit->X1 - 6 ? StripDrag::TrimRight : StripDrag::Move;
					m_StripDragStartFrame = XToFrame(mouse.x);
					m_StripStart.clear();
					for (int ti = 0; ti < int(tracks.size()); ti++)
						for (int si = 0; si < int(tracks[ti].Strips.size()); si++)
							if (tracks[ti].Strips[si].Selected && !tracks[ti].Locked) {
								const NlaStrip& s = tracks[ti].Strips[si];
								m_StripStart.push_back({ ti, si, s.Start, s.ClipStart, s.ClipEnd });
							}
				}
			}
			else {
				deselect();
				// The row clicked becomes the active track
				const int row = int((mouse.y - m_CanvasY) / kRowHeight) - 1;
				if (row >= 0 && row < int(tracks.size())) m_ActiveTrack = int(tracks.size()) - 1 - row;
			}
		}
		if (m_StripDrag != StripDrag::None) {
			float delta = XToFrame(mouse.x) - m_StripDragStartFrame;
			if (m_Snap && !io.KeyCtrl) delta = std::round(delta);
			const float d = delta / fps;
			for (const StripSnapshot& s0 : m_StripStart) {
				if (s0.Track >= int(tracks.size()) || s0.Strip >= int(tracks[s0.Track].Strips.size())) continue;
				NlaTrack& track = tracks[s0.Track];
				NlaStrip& s = track.Strips[s0.Strip];
				// Neighbours on the track: strips never overlap
				float lo = -1e9f, hi = 1e9f;
				for (int k = 0; k < int(track.Strips.size()); k++) {
					if (k == s0.Strip || track.Strips[k].Selected) continue;
					if (track.Strips[k].Start < s0.Start) lo = std::max(lo, track.Strips[k].End());
					else hi = std::min(hi, track.Strips[k].Start);
				}
				const float scaleRepeat = std::max(s.Scale, 1e-4f) * std::max(s.Repeat, 1e-4f);
				if (m_StripDrag == StripDrag::Move) {
					const float length = s.Length();
					s.Start = std::clamp(s0.Start + d, std::max(lo, 0.0f), std::max(hi - length, std::max(lo, 0.0f)));
				}
				else if (m_StripDrag == StripDrag::TrimLeft) {
					// The start of the clip moves with the strip's start; the end stays
					const float clipD = std::clamp(d / scaleRepeat, -s0.ClipStart, s0.ClipEnd - s0.ClipStart - 1.0f / fps);
					s.ClipStart = s0.ClipStart + clipD;
					s.Start = s0.Start + clipD * scaleRepeat;
					if (s.Start < lo) { const float back = (lo - s.Start) / scaleRepeat; s.ClipStart += back; s.Start = lo; }
				}
				else {
					s.ClipEnd = std::max(s0.ClipEnd + d / scaleRepeat, s0.ClipStart + 1.0f / fps);
					if (s.End() > hi) s.ClipEnd = s.ClipStart + (hi - s.Start) / scaleRepeat;
				}
			}
			if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
				m_StripDrag = StripDrag::None;
				for (auto& tr : tracks) tr.SortStrips();
			}
		}

		// Keys of the NLA while the panel has the focus
		if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && m_StripDrag == StripDrag::None) {
			if (Shortcuts::Pressed("AnimationEditor.AddStrip")) ImGui::OpenPopup("##AddStrip");
			if (Shortcuts::Pressed("AnimationEditor.SelectAll")) for (auto& tr : tracks) for (auto& s : tr.Strips) s.Selected = true;
			if (Shortcuts::Pressed("AnimationEditor.DeselectAll")) deselect();
			if (Shortcuts::Pressed("AnimationEditor.DeleteKey"))
				for (auto& tr : tracks) if (!tr.Locked) tr.Strips.erase(std::remove_if(tr.Strips.begin(), tr.Strips.end(), [](const NlaStrip& s) { return s.Selected; }), tr.Strips.end());
			if (Shortcuts::Pressed("AnimationEditor.Mute"))
				for (auto& tr : tracks) for (auto& s : tr.Strips) if (s.Selected) s.Muted = !s.Muted;
			if (Shortcuts::Pressed("AnimationEditor.Duplicate")) {
				// A copy after the original when there is room on its track, else on a new track
				std::vector<std::pair<int, NlaStrip>> copies;
				for (int ti = 0; ti < int(tracks.size()); ti++)
					for (auto& s : tracks[ti].Strips) if (s.Selected) { NlaStrip c = s; c.Start = s.End(); copies.push_back({ ti, c }); s.Selected = false; }
				for (auto& [ti, c] : copies) {
					bool free = true;
					for (const auto& s : tracks[ti].Strips) if (c.Start < s.End() - 1e-5f && c.End() > s.Start + 1e-5f) free = false;
					if (!free) { tracks.push_back(NlaTrack{}); tracks.back().Name = "NlaTrack." + std::to_string(tracks.size() - 1); ti = int(tracks.size()) - 1; }
					tracks[ti].Strips.push_back(c);
					tracks[ti].SortStrips();
				}
			}
			if (Shortcuts::Pressed("AnimationEditor.Tweak")) {
				// The selected strip's clip becomes the active clip, edited in the Dope Sheet
				for (auto& tr : tracks) for (auto& s : tr.Strips) if (s.Selected) {
					const int count = AnimatorClips::Count(*t.ModelPtr, *t.Animator);
					for (int i = 0; i < count; i++) if (ClipKey(*t.ModelPtr, *t.Animator, i) == s.Clip) {
						t.Animator->ClipIndex = i;
						m_View = View::DopeSheet;
						m_ViewInitialized = false;
					}
					break;
				}
			}
		}
		bool openAdd = false;
		if (inCanvas && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) ImGui::OpenPopup("##NlaContext");
		if (Menu::Begin("##NlaContext")) {
			if (Menu::Item("Add Action Strip...", Icon::Plus, "Shift+A")) openAdd = true;
			if (Menu::Item("Push Down Active Clip", Icon::Timeline, nullptr, bool(t.Clip))) PushDown(t);
			if (Menu::Item("Toggle Muting", Icon::Eye, "H")) for (auto& tr : tracks) for (auto& s : tr.Strips) if (s.Selected) s.Muted = !s.Muted;
			ImGui::Separator();
			if (Menu::DangerItem("Delete Strips", Icon::Trash, "X"))
				for (auto& tr : tracks) if (!tr.Locked) tr.Strips.erase(std::remove_if(tr.Strips.begin(), tr.Strips.end(), [](const NlaStrip& s) { return s.Selected; }), tr.Strips.end());
			Menu::End();
		}
		if (openAdd) ImGui::OpenPopup("##AddStrip");
		AddStripMenu(t);
	}

	void AnimationEditorPanel::DrawNlaSidebar(Target& t) {
		auto& tracks = t.Animator->NlaTracks;
		if (ImGui::CollapsingHeader("Active Clip", ImGuiTreeNodeFlags_DefaultOpen)) {
			ImGui::TextDisabled("%s", t.Clip ? t.Clip.Name.c_str() : "(no clip)");
			UI::Checkbox("Play on Top", &t.Animator->NlaPlayActive);
			int blend = int(t.Animator->ActiveBlend);
			if (ImGui::Combo("Blending", &blend, "Replace\0Combine\0Add\0Subtract\0Multiply\0")) t.Animator->ActiveBlend = NlaBlend(blend);
			UI::SliderFloat("Influence", &t.Animator->ActiveInfluence, 0.0f, 1.0f);
		}

		NlaStrip* strip = nullptr;
		for (auto& tr : tracks) for (auto& s : tr.Strips) if (s.Selected) strip = &s;
		if (strip && ImGui::CollapsingHeader("Strip", ImGuiTreeNodeFlags_DefaultOpen)) {
			const float fps = t.Fps;
			char name[64]; std::snprintf(name, sizeof(name), "%s", strip->Name.c_str());
			if (ImGui::InputText("Name", name, sizeof(name))) strip->Name = name;
			const AnimatorClip clip = AnimatorClips::ResolveName(*t.ModelPtr, *t.Animator, strip->Clip);
			if (ImGui::BeginCombo("Clip", clip ? clip.Name.c_str() : strip->Clip.c_str())) {
				const int count = AnimatorClips::Count(*t.ModelPtr, *t.Animator);
				for (int i = 0; i < count; i++) {
					const AnimatorClip c = AnimatorClips::Resolve(*t.ModelPtr, *t.Animator, i);
					if (ImGui::Selectable(c.Name.c_str())) { strip->Clip = ClipKey(*t.ModelPtr, *t.Animator, i); strip->ClipStart = 0.0f; strip->ClipEnd = std::max(c.Duration, 1.0f / fps); }
				}
				ImGui::EndCombo();
			}
			// Shown in frames, stored in seconds
			float start = strip->Start * fps, clipStart = strip->ClipStart * fps, clipEnd = strip->ClipEnd * fps;
			if (ImGui::DragFloat("Start Frame", &start, 0.25f, 0.0f, 1e6f, "%.1f")) strip->Start = start / fps;
			ImGui::TextDisabled("End Frame %.1f", strip->End() * fps);
			if (ImGui::DragFloat("Clip Start", &clipStart, 0.25f, 0.0f, clipEnd - 1.0f, "%.1f")) strip->ClipStart = clipStart / fps;
			if (ImGui::DragFloat("Clip End", &clipEnd, 0.25f, clipStart + 1.0f, 1e6f, "%.1f")) strip->ClipEnd = clipEnd / fps;
			ImGui::DragFloat("Playback Scale", &strip->Scale, 0.01f, 0.01f, 100.0f);
			ImGui::DragFloat("Repeat", &strip->Repeat, 0.05f, 0.1f, 1000.0f);
			float blendIn = strip->BlendIn * fps, blendOut = strip->BlendOut * fps;
			if (ImGui::DragFloat("Blend In", &blendIn, 0.25f, 0.0f, strip->Length() * fps, "%.1f fr")) strip->BlendIn = blendIn / fps;
			if (ImGui::DragFloat("Blend Out", &blendOut, 0.25f, 0.0f, strip->Length() * fps, "%.1f fr")) strip->BlendOut = blendOut / fps;
			int blend = int(strip->Blend);
			if (ImGui::Combo("Blending", &blend, "Replace\0Combine\0Add\0Subtract\0Multiply\0")) strip->Blend = NlaBlend(blend);
			int extend = int(strip->Extend);
			if (ImGui::Combo("Extrapolation", &extend, "Nothing\0Hold\0Hold Forward\0")) strip->Extend = NlaExtend(extend);
			UI::Checkbox("Animated Influence", &strip->UseInfluence);
			if (strip->UseInfluence) UI::SliderFloat("Influence", &strip->Influence, 0.0f, 1.0f);
			UI::Checkbox("Reversed", &strip->Reversed);
			ImGui::SameLine();
			UI::Checkbox("Muted", &strip->Muted);
			if (ImGui::Button("Sync Length")) { if (clip) { strip->ClipStart = 0.0f; strip->ClipEnd = std::max(clip.Duration, 1.0f / fps); } }
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("The whole clip again (after the clip changed)");
		}
		if (m_ActiveTrack >= 0 && m_ActiveTrack < int(tracks.size()) && ImGui::CollapsingHeader("Track", ImGuiTreeNodeFlags_DefaultOpen)) {
			NlaTrack& track = tracks[m_ActiveTrack];
			char name[64]; std::snprintf(name, sizeof(name), "%s", track.Name.c_str());
			if (ImGui::InputText("Name##track", name, sizeof(name))) track.Name = name;
			UI::Checkbox("Muted##track", &track.Muted); ImGui::SameLine();
			UI::Checkbox("Solo", &track.Solo); ImGui::SameLine();
			UI::Checkbox("Locked", &track.Locked);
			ImGui::TextDisabled("%d strips", int(track.Strips.size()));
		}
		ImGui::Separator();
		ImGui::TextWrapped("Tracks play from the bottom up; each strip blends over what is below it. Shift+A adds a strip of a clip at the current frame, Tab edits a strip's clip.");
	}

}
