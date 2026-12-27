#include "stpch.h"
#include "AttenuationEditor.h"
#include "UI/Controls/UIText.h"

#include "UI/Controls/PropertyFields.h"
#include "UI/LunexUI.h"
#include "Audio/AudioEngine.h"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace Lunex::UI {

	namespace {
		struct Preset { const char* Name; const char* Tip; float Min, Max; };
		constexpr Preset kPresets[] = {
			{ "Whisper", "Footsteps, a clock, cloth: up to 6 m", 0.5f, 6.0f },
			{ "Voice", "Someone talking, a door: up to 20 m", 1.0f, 20.0f },
			{ "Machine", "An engine, a shout, a radio: up to 45 m", 2.5f, 45.0f },
			{ "Gunshot", "Shots, alarms: up to 150 m", 6.0f, 150.0f },
			{ "Explosion", "Heard from the other side of the level: up to 400 m", 15.0f, 400.0f },
		};

		bool Curve(AudioSpatial& s, float listener) {
			const float width = ImGui::GetContentRegionAvail().x, height = 104.0f;
			if (width < 60.0f) return false;
			const ImVec2 min = ImGui::GetCursorScreenPos(), max(min.x + width, min.y + height);
			ImGui::InvisibleButton("##curve", ImVec2(width, height));
			const bool hovered = ImGui::IsItemHovered();
			ImGuiStorage* store = ImGui::GetStateStorage();
			const ImGuiID dragId = ImGui::GetID("drag"), scaleId = ImGui::GetID("scale");
			int drag = store->GetInt(dragId, -1);
			// The scale waits for the end of a drag: the handle stays under the mouse
			const float scale = drag >= 0 ? store->GetFloat(scaleId, s.MaxDistance * 1.12f) : s.MaxDistance * 1.12f;
			store->SetFloat(scaleId, scale);

			const float top = min.y + 8.0f, bottom = max.y - 18.0f, left = min.x + 6.0f, right = max.x - 6.0f;
			// Square root: the first metres, where most of it happens, get more room
			auto x = [&](float d) { return left + std::sqrt(std::clamp(d / scale, 0.0f, 1.0f)) * (right - left); };
			auto y = [&](float gain) { return bottom - gain * (bottom - top); };

			bool changed = false;
			const float mouse = ImGui::GetMousePos().x;
			const float toMin = std::abs(mouse - x(s.MinDistance)), toMax = std::abs(mouse - x(s.MaxDistance));
			const int hot = drag >= 0 ? drag : hovered ? (toMax <= toMin ? 1 : 0) : -1;
			if (ImGui::IsItemActivated()) drag = hot;
			if (!ImGui::IsItemActive()) drag = -1;
			store->SetInt(dragId, drag);
			if (drag >= 0 && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 1.0f)) {
				const float t = std::clamp((mouse - left) / (right - left), 0.0f, 1.0f);
				const float value = std::max(t * t * scale, 0.05f);
				if (drag == 0) { s.MinDistance = value; s.MaxDistance = std::max(s.MaxDistance, value); }
				else { s.MaxDistance = value; s.MinDistance = std::min(s.MinDistance, value); }
				changed = true;
			}
			if (hot >= 0) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);

			ImDrawList* dl = ImGui::GetWindowDrawList();
			const Color accent = Colors::Primary();
			const ImU32 line = accent.ToImU32(), fill = Color(accent.r, accent.g, accent.b, 0.16f).ToImU32(), muted = Colors::TextMuted().ToImU32();
			dl->AddRectFilled(min, max, Colors::BgDark().ToImU32(), 4.0f);
			dl->AddLine(ImVec2(left, y(0.5f)), ImVec2(right, y(0.5f)), Colors::Border().ToImU32());
			constexpr int kSteps = 96;
			ImVec2 last(left, y(s.Gain(0.0f)));
			for (int i = 1; i <= kSteps; i++) {
				const float t = static_cast<float>(i) / kSteps;
				const ImVec2 p(left + t * (right - left), y(t * t * scale > s.MaxDistance ? 0.0f : s.Gain(t * t * scale)));
				dl->AddQuadFilled(last, p, ImVec2(p.x, bottom), ImVec2(last.x, bottom), fill);
				dl->AddLine(last, p, line, 2.0f);
				last = p;
			}
			for (int i = 0; i < 2; i++) {
				const float d = i ? s.MaxDistance : s.MinDistance, px = x(d);
				const ImU32 color = hot == i ? Colors::TextPrimary().ToImU32() : line;
				dl->AddLine(ImVec2(px, top), ImVec2(px, bottom), color, hot == i ? 2.0f : 1.0f);
				dl->AddCircleFilled(ImVec2(px, i ? bottom : y(s.Gain(d))), hot == i ? 5.5f : 4.5f, color);
				char text[32];
				snprintf(text, sizeof(text), "%.1f m", d);
				const float w = ImGui::CalcTextSize(text).x;
				// The two labels never touch: the first goes to the left when they are close
				const float at = i ? std::clamp(px - w * 0.5f, left, right - w) : std::clamp(px - w * 0.5f, left, std::max(left, std::min(right, x(s.MaxDistance)) - w * 2.2f));
				dl->AddText(ImVec2(at, bottom + 2.0f), hot == i ? color : muted, text);
			}
			if (listener >= 0.0f) {
				const float px = x(listener), gain = listener > s.MaxDistance ? 0.0f : s.Gain(listener);
				const ImU32 here = Colors::Success().ToImU32();
				dl->AddLine(ImVec2(px, top), ImVec2(px, bottom), here, 1.0f);
				dl->AddCircleFilled(ImVec2(px, y(gain)), 4.0f, here);
			}
			if (hovered && drag < 0) {
				const float t = std::clamp((mouse - left) / (right - left), 0.0f, 1.0f), d = t * t * scale;
				const float gain = d > s.MaxDistance ? 0.0f : s.Gain(d);
				if (gain > 0.0f) ImGui::SetTooltip("At %.1f m: %.0f%% (%.1f dB)\nDrag to move the nearest distance", d, gain * 100.0f, 20.0f * std::log10(gain));
				else ImGui::SetTooltip("At %.1f m: not heard\nDrag to move the nearest distance", d);
			}
			return changed;
		}
	}

	bool AttenuationEditor(AudioSpatial& s, float listener) {
		bool changed = false;
		ImGui::PushID("##attenuation");

		// Usual distances, as many per row as fit
		const float spacing = 4.0f, avail = ImGui::GetContentRegionAvail().x;
		float used = 0.0f;
		for (const Preset& p : kPresets) {
			const float w = ImGui::CalcTextSize(p.Name).x + 16.0f;
			if (used > 0.0f && used + spacing + w <= avail) ImGui::SameLine(0.0f, spacing);
			else used = 0.0f;
			used += (used > 0.0f ? spacing : 0.0f) + w;
			const bool on = std::abs(s.MinDistance - p.Min) < 0.01f && std::abs(s.MaxDistance - p.Max) < 0.01f;
			if (Button(p.Name, on ? ButtonVariant::Primary : ButtonVariant::Default, ButtonSize::Small, Size(w, 22))) {
				s.MinDistance = p.Min;
				s.MaxDistance = p.Max;
				changed = true;
			}
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", p.Tip);
		}
		changed |= Curve(s, listener);

		int rolloff = static_cast<int>(s.Rolloff);
		if (PropertyDropdown("Shape", rolloff, std::vector<std::string>{ "Inverse (natural)", "Linear", "Exponential", "None" })) { s.Rolloff = static_cast<AudioRolloff>(rolloff); changed = true; }
		changed |= PropertyFloat("Min Distance", s.MinDistance, 0.05f, 0.01f, 10000.0f, "Full volume up to here");
		changed |= PropertyFloat("Max Distance", s.MaxDistance, 0.2f, 0.1f, 100000.0f, "Not heard past here");
		changed |= PropertySlider("Strength", s.RolloffFactor, 0.0f, 4.0f, "%.2f", "How fast it gets quieter between the two");
		changed |= PropertySlider("Doppler", s.Doppler, 0.0f, 3.0f);
		changed |= PropertySlider("Cone Inner", s.ConeInner, 0.0f, 360.0f, "%.0f deg", "Full volume in front of the entity, inside this angle");
		if (s.ConeInner < 360.0f) {
			changed |= PropertySlider("Cone Outer", s.ConeOuter, 0.0f, 360.0f, "%.0f deg");
			changed |= PropertySlider("Outside Cone", s.ConeOuterGain, 0.0f, 1.0f);
		}
		changed |= PropertyCheckbox("Occlusion", s.Occlusion, "Muffled when there are colliders in between");
		ImGui::PopID();
		return changed;
	}

	bool SharedAttenuation(std::string& name, AudioSpatial& own) {
		auto& shared = AudioEngine::GetMixer().Attenuations;
		const auto find = [&](const std::string& n) { return std::find_if(shared.begin(), shared.end(), [&](const AudioAttenuation& a) { return a.Name == n; }); };
		bool changed = false;
		ImGui::PushID("##shared");
		std::vector<std::string> names = { "Only of this sound" };
		int index = 0;
		for (const AudioAttenuation& a : shared) { names.push_back(a.Name); if (a.Name == name) index = static_cast<int>(names.size()) - 1; }
		if (PropertyDropdown("Distance", index, names)) { name = index ? names[static_cast<size_t>(index)] : std::string(); changed = true; }
		if (ImGui::IsItemHovered()) ImGui::SetTooltip("A distance with a name is shared: change it once and every sound that uses it changes");

		auto current = find(name);
		if (name.empty() || current == shared.end()) {
			if (Button("Share it with a name...", ButtonVariant::Default, ButtonSize::Small, Size(170, 22))) ImGui::OpenPopup("##name");
			if (ImGui::BeginPopup("##name")) {
				static char s_Name[48];
				if (ImGui::IsWindowAppearing()) { s_Name[0] = 0; ImGui::SetKeyboardFocusHere(); }
				ImGui::SetNextItemWidth(200.0f);
				const bool enter = ImGui::InputTextWithHint("##text", "Gunshots, voices, doors...", s_Name, sizeof(s_Name), ImGuiInputTextFlags_EnterReturnsTrue);
				ImGui::SameLine();
				if ((ImGui::Button("Share") || enter) && s_Name[0] && find(s_Name) == shared.end()) {
					shared.push_back({ s_Name, own });
					name = s_Name;
					AudioEngine::SaveMixer();
					changed = true;
					ImGui::CloseCurrentPopup();
				}
				ImGui::EndPopup();
			}
			changed |= AttenuationEditor(own);
			ImGui::PopID();
			return changed;
		}
		UI::TextWrapped("Shared: it changes for every sound that uses it", UI::TextVariant::Muted);
		static bool s_Unsaved = false;
		s_Unsaved |= AttenuationEditor(current->Spatial);
		if (s_Unsaved && !ImGui::IsAnyItemActive()) { AudioEngine::SaveMixer(); s_Unsaved = false; }
		if (Button("Make it only of this sound", ButtonVariant::Default, ButtonSize::Small, Size(190, 22))) { own = current->Spatial; name.clear(); changed = true; }
		SameLine();
		if (Button("Delete", ButtonVariant::Default, ButtonSize::Small, Size(70, 22))) {
			own = current->Spatial;
			name.clear();
			shared.erase(current);
			AudioEngine::SaveMixer();
			changed = true;
		}
		if (ImGui::IsItemHovered()) ImGui::SetTooltip("The other sounds that use it go back to their own distance");
		ImGui::PopID();
		return changed;
	}

}
