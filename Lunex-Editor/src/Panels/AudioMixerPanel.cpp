#include "stpch.h"
#include "UI/UICore.h"
#include "UI/Controls/UIText.h"
#include "UI/Icons/Icons.h"
#include "Editor/Layout/EditorLayouts.h"
#include "UI/Controls/ValueSlider.h"
#include "UI/UILayout.h"
#include "AudioMixerPanel.h"
#include "AudioEditorPanel.h"
#include "Audio/SoundGraph.h"
#include "UI/Controls/ContextMenu.h"

#include "Audio/AudioWwise.h"
#include "ImGui/ImGuiLayer.h"
#include "Project/Project.h"
#include "Utils/PlatformUtils.h"

#include "../UI/UICore.h"

#include <imgui.h>

#include <cmath>

namespace Lunex {

	namespace {
		ImU32 U32(const UI::Color& c, float alpha = -1.0f) { ImVec4 v = c.ToImVec4(); if (alpha >= 0.0f) v.w = alpha; return ImGui::ColorConvertFloat4ToU32(v); }
		float ToDb(float v) { return v <= 0.001f ? -60.0f : 20.0f * std::log10(v); }

		bool TextField(const char* id, std::string& value, const char* hint = "") {
			char buffer[256];
			strncpy_s(buffer, value.c_str(), sizeof(buffer) - 1);
			if (!ImGui::InputTextWithHint(id, hint, buffer, sizeof(buffer))) return false;
			value = buffer;
			return true;
		}
		bool BusCombo(const char* id, std::string& bus, bool withNone = false) {
			bool changed = false;
			if (!ImGui::BeginCombo(id, bus.empty() ? "-" : bus.c_str())) return false;
			if (withNone && ImGui::Selectable("-", bus.empty())) { bus.clear(); changed = true; }
			for (const std::string& name : AudioEngine::GetBusNames())
				if (ImGui::Selectable(name.c_str(), name == bus)) { bus = name; changed = true; }
			ImGui::EndCombo();
			return changed;
		}
		bool ToggleButton(const char* label, bool& on, const ImVec4& color, const ImVec2& size, const char* tip) {
			const bool was = on;
			if (was) {
				ImGui::PushStyleColor(ImGuiCol_Button, color);
				ImGui::PushStyleColor(ImGuiCol_ButtonHovered, color);
				ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.06f, 0.06f, 0.06f, 1.0f));
			}
			const bool pressed = ImGui::Button(label, size);
			if (was) ImGui::PopStyleColor(3);
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tip);
			if (pressed) on = !on;
			return pressed;
		}

		bool DrawEffects(AudioBusEffects& e) {
			bool changed = false;
			ImGui::PushItemWidth(210.0f);
			ImGui::SeparatorText("Filters");
			changed |= UI::SliderFloat("Low pass", &e.LowPass, 60.0f, 20000.0f, e.LowPass >= 19000.0f ? "off" : "%.0f Hz", ImGuiSliderFlags_Logarithmic);
			changed |= UI::SliderFloat("High pass", &e.HighPass, 20.0f, 8000.0f, e.HighPass <= 24.0f ? "off" : "%.0f Hz", ImGuiSliderFlags_Logarithmic);
			ImGui::SeparatorText("Reverb");
			changed |= UI::SliderFloat("Wet##rev", &e.ReverbWet, 0.0f, 1.0f, e.ReverbWet <= 0.001f ? "off" : "%.2f");
			changed |= UI::SliderFloat("Room", &e.ReverbRoom, 0.0f, 1.0f, "%.2f");
			changed |= UI::SliderFloat("Damping", &e.ReverbDamp, 0.0f, 1.0f, "%.2f");
			ImGui::SeparatorText("Echo");
			changed |= UI::SliderFloat("Wet##echo", &e.EchoWet, 0.0f, 1.0f, e.EchoWet <= 0.001f ? "off" : "%.2f");
			changed |= UI::SliderFloat("Time", &e.EchoTime, 0.01f, 1.9f, "%.2f s");
			changed |= UI::SliderFloat("Feedback", &e.EchoFeedback, 0.0f, 0.95f, "%.2f");
			ImGui::SeparatorText("Dynamics");
			changed |= UI::SliderFloat("Threshold", &e.CompressThreshold, -60.0f, 0.0f, e.CompressThreshold >= -0.1f ? "off" : "%.0f dB");
			changed |= UI::SliderFloat("Ratio", &e.CompressRatio, 1.0f, 20.0f, "%.1f : 1");
			changed |= UI::Checkbox("Limiter", &e.Limiter);
			ImGui::PopItemWidth();
			return changed;
		}

		bool HasEffects(const AudioBusEffects& e) {
			return e.LowPass < 19000.0f || e.HighPass > 24.0f || e.ReverbWet > 0.001f || e.EchoWet > 0.001f || e.CompressThreshold < -0.1f || e.Limiter;
		}
	}

	void AudioMixerPanel::OnImGuiRender() {
		// Edits are written a moment after the last one
		if (m_Dirty && !ImGui::IsAnyItemActive() && (m_SaveTimer -= ImGui::GetIO().DeltaTime) <= 0.0f) {
			AudioEngine::SaveMixer();
			m_Dirty = false;
		}
		if (!m_Open) return;
		AudioEngine::Init();
		ImGui::SetNextWindowSize(ImVec2(900.0f, 520.0f), ImGuiCond_FirstUseEver);
		EditorLayouts::Place("Audio");
		if (ImGui::Begin("Audio", &m_Open)) {
			if (UI::BeginTabBar("##audiotabs")) {
				if (ImGui::BeginTabItem("Mixer")) { DrawMixer(); ImGui::EndTabItem(); }
				if (ImGui::BeginTabItem("Events")) { DrawEvents(); ImGui::EndTabItem(); }
				if (ImGui::BeginTabItem("Parameters and snapshots")) { DrawRouting(); ImGui::EndTabItem(); }
				if (ImGui::BeginTabItem("Voices")) { DrawVoices(); ImGui::EndTabItem(); }
				if (ImGui::BeginTabItem("Wwise")) { DrawWwise(); ImGui::EndTabItem(); }
				ImGui::EndTabBar();
			}
		}
		ImGui::End();
	}

	// ============================================================================
	// MIXER
	// ============================================================================

	void AudioMixerPanel::DrawMixer() {
		AudioMixer& mixer = AudioEngine::GetMixer();
		bool changed = false;

		ImGui::AlignTextToFramePadding();
		if (AudioEngine::IsReady()) ImGui::TextDisabled("%s, %u Hz.  %d voices of", AudioEngine::GetDeviceName(), AudioEngine::GetSampleRate(), static_cast<int>(AudioEngine::GetVoices().size()));
		else ImGui::TextColored(UI::Colors::Danger().ToImVec4(), "No sound device.  Voices");
		ImGui::SameLine();
		ImGui::SetNextItemWidth(56.0f);
		changed |= ImGui::DragInt("##voices", &mixer.MaxVoices, 1.0f, 8, 512, "%d");
		if (ImGui::IsItemHovered()) ImGui::SetTooltip("Sounds that can play at once; the least important one stops");

		ImGui::BeginChild("##strips", ImVec2(0, 0), ImGuiChildFlags_None, ImGuiWindowFlags_HorizontalScrollbar);
		const float stripW = 112.0f, height = std::max(190.0f, ImGui::GetContentRegionAvail().y - 14.0f);
		int remove = -1;
		for (int i = 0; i < static_cast<int>(mixer.Buses.size()); i++) {
			AudioBusInfo& bus = mixer.Buses[i];
			ImGui::PushID(i);
			if (i > 0) ImGui::SameLine(0.0f, 6.0f);
			ImGui::PushStyleColor(ImGuiCol_ChildBg, UI::Colors::BgCard().ToImVec4());
			ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 6.0f);
			ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f, 8.0f));
			ImGui::BeginChild("##strip", ImVec2(stripW, height), ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
			ImGui::PopStyleVar(2);
			ImGui::PopStyleColor();

			const float w = ImGui::GetContentRegionAvail().x;
			ImGui::PushFont(ImGuiLayer::Fonts().SemiBold, 0.0f);
			if (i == 0) ImGui::TextUnformatted("Master");
			else {
				std::string name = bus.Name;
				ImGui::SetNextItemWidth(w - ImGui::GetFrameHeight() - 2.0f);
				char buffer[48];
				strncpy_s(buffer, name.c_str(), sizeof(buffer) - 1);
				if (ImGui::InputText("##name", buffer, sizeof(buffer), ImGuiInputTextFlags_EnterReturnsTrue) && buffer[0]) {
					const std::string next = buffer;
					bool taken = false;
					for (const auto& b : mixer.Buses) taken |= b.Name == next;
					if (!taken) {
						for (auto& b : mixer.Buses) if (b.Parent == bus.Name) b.Parent = next;
						for (auto& d : mixer.Ducks) { if (d.Source == bus.Name) d.Source = next; if (d.Target == bus.Name) d.Target = next; }
						for (auto& b : mixer.Bindings) if (b.Bus == bus.Name) b.Bus = next;
						for (auto& s : mixer.Snapshots) for (auto& b : s.Buses) if (b.Name == bus.Name) b.Name = next;
						bus.Name = next;
						AudioEngine::ApplyMixer();
						changed = true;
					}
				}
			}
			ImGui::PopFont();
			if (i > 0) {
				ImGui::SameLine(0.0f, 2.0f);
				if (UI::RemoveButton("Remove this bus: what goes into it goes into the master")) remove = i;
				ImGui::SetNextItemWidth(w);
				std::string parent = bus.Parent.empty() ? "Master" : bus.Parent;
				if (BusCombo("##parent", parent) && parent != bus.Name) { bus.Parent = parent; AudioEngine::ApplyMixer(); changed = true; }
				if (ImGui::IsItemHovered()) ImGui::SetTooltip("Bus it goes into");
			}
			else ImGui::TextDisabled("Output");

			// Meters + fader
			const float bottom = ImGui::GetFrameHeight() * 2.0f + ImGui::GetStyle().ItemSpacing.y * 2.0f;
			const float meterH = std::max(60.0f, ImGui::GetContentRegionAvail().y - bottom);
			const ImVec2 p = ImGui::GetCursorScreenPos();
			const glm::vec2 level = AudioEngine::GetBusLevel(bus.Name);
			ImDrawList* dl = ImGui::GetWindowDrawList();
			const float meterX = p.x + w - 26.0f;
			for (int c = 0; c < 2; c++) {
				const float x0 = meterX + c * 13.0f, x1 = x0 + 10.0f;
				dl->AddRectFilled(ImVec2(x0, p.y), ImVec2(x1, p.y + meterH), U32(UI::Colors::BgDark()), 2.0f);
				const float db = ToDb(c == 0 ? level.x : level.y);
				const float t = std::clamp((db + 60.0f) / 66.0f, 0.0f, 1.0f), y = p.y + meterH * (1.0f - t);
				if (t > 0.0f) {
					const float yellow = p.y + meterH * (1.0f - 54.0f / 66.0f), red = p.y + meterH * (1.0f - 60.0f / 66.0f);
					dl->AddRectFilled(ImVec2(x0, std::max(y, yellow)), ImVec2(x1, p.y + meterH), U32(UI::Colors::Success()), 2.0f);
					if (y < yellow) dl->AddRectFilled(ImVec2(x0, std::max(y, red)), ImVec2(x1, yellow), U32(UI::Colors::Warning()));
					if (y < red) dl->AddRectFilled(ImVec2(x0, y), ImVec2(x1, red), U32(UI::Colors::Danger()));
				}
			}
			for (int db = 0; db >= -48; db -= 12) {
				const float y = p.y + meterH * (1.0f - (db + 60.0f) / 66.0f);
				dl->AddLine(ImVec2(p.x + 30.0f, y), ImVec2(p.x + 36.0f, y), U32(UI::Colors::TextMuted()));
			}
			ImGui::SetCursorScreenPos(ImVec2(p.x + 4.0f, p.y));
			changed |= ImGui::VSliderFloat("##volume", ImVec2(22.0f, meterH), &bus.VolumeDb, -60.0f, 6.0f, "");
			if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) { bus.VolumeDb = 0.0f; changed = true; }
			ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + meterH + ImGui::GetStyle().ItemSpacing.y));

			ImGui::SetNextItemWidth(w);
			changed |= ImGui::DragFloat("##db", &bus.VolumeDb, 0.1f, -60.0f, 6.0f, bus.VolumeDb <= -59.9f ? "-inf" : "%.1f dB");
			const float b3 = (w - 8.0f) / 3.0f, fh = ImGui::GetFrameHeight();
			changed |= ToggleButton("M", bus.Mute, UI::Colors::Danger().ToImVec4(), ImVec2(b3, fh), "Mute");
			ImGui::SameLine(0.0f, 4.0f);
			ToggleButton("S", bus.Solo, UI::Colors::Warning().ToImVec4(), ImVec2(b3, fh), "Solo (only while editing)");
			ImGui::SameLine(0.0f, 4.0f);
			bool fx = HasEffects(bus.Effects);
			if (ToggleButton("FX", fx, UI::Colors::Primary().ToImVec4(), ImVec2(b3, fh), "Effects")) { m_FxBus = i; ImGui::OpenPopup("##fx"); }
			if (UI::ContextMenu::Begin("##fx")) {
				changed |= DrawEffects(bus.Effects);
				ImGui::SeparatorText("Game");
				changed |= UI::Checkbox("Keeps playing while the game is paused", &bus.IgnorePause);
				UI::ContextMenu::End();
			}
			ImGui::EndChild();
			ImGui::PopID();
		}
		// New bus
		ImGui::SameLine(0.0f, 6.0f);
		ImGui::BeginGroup();
		ImGui::SetNextItemWidth(120.0f);
		const bool enter = ImGui::InputTextWithHint("##newbus", "New bus", m_NewBus, sizeof(m_NewBus), ImGuiInputTextFlags_EnterReturnsTrue);
		if ((ImGui::Button("+ Add bus", ImVec2(120.0f, 0.0f)) || enter) && m_NewBus[0]) {
			bool taken = false;
			for (const auto& b : mixer.Buses) taken |= b.Name == m_NewBus;
			if (!taken) {
				AudioBusInfo b;
				b.Name = m_NewBus;
				b.Parent = "Master";
				mixer.Buses.push_back(b);
				AudioEngine::ApplyMixer();
				m_NewBus[0] = 0;
				changed = true;
			}
		}
		ImGui::EndGroup();
		ImGui::EndChild();

		if (remove > 0) {
			const std::string name = mixer.Buses[remove].Name;
			for (auto& b : mixer.Buses) if (b.Parent == name) b.Parent = "Master";
			mixer.Buses.erase(mixer.Buses.begin() + remove);
			AudioEngine::ApplyMixer();
			changed = true;
		}
		if (changed) { m_Dirty = true; m_SaveTimer = 0.6f; }
	}

	// ============================================================================
	// EVENTS
	// ============================================================================

	void AudioMixerPanel::DrawEvents() {
		const float buttons = ImGui::CalcTextSize("RefreshStop all").x + ImGui::GetStyle().FramePadding.x * 4.0f + ImGui::GetStyle().ItemSpacing.x * 2.0f;
		ImGui::SetNextItemWidth(std::clamp(ImGui::GetContentRegionAvail().x - buttons, 60.0f, 260.0f));
		ImGui::InputTextWithHint("##filter", "Search", m_Filter, sizeof(m_Filter));
		ImGui::SetItemTooltip("Every .luaudio asset is an event: PostEvent(\"name\") from scripts and blueprints");
		ImGui::SameLine();
		if (ImGui::Button("Refresh")) AudioEngine::RefreshEvents();
		ImGui::SameLine();
		if (ImGui::Button("Stop all")) AudioEngine::StopAll(true);
		if (!ImGui::BeginTable("##events", 5, ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp)) return;
		ImGui::TableSetupScrollFreeze(0, 1);
		ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 84.0f);
		ImGui::TableSetupColumn("Event", 0, 3.0f);
		ImGui::TableSetupColumn("Bus", 0, 1.2f);
		ImGui::TableSetupColumn("Clips", 0, 1.6f);
		ImGui::TableSetupColumn("LUFS", ImGuiTableColumnFlags_WidthFixed, 56.0f);
		ImGui::TableHeadersRow();
		std::string filter = m_Filter;
		for (char& c : filter) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
		for (const std::string& name : AudioEngine::GetEventNames()) {
			std::string low = name;
			for (char& c : low) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
			if (!filter.empty() && low.find(filter) == std::string::npos) continue;
			const auto file = AudioEngine::FindEvent(name);
			Ref<AudioAsset> asset = AudioAsset::GetOrLoad(file);
			ImGui::PushID(name.c_str());
			ImGui::TableNextRow();
			ImGui::TableNextColumn();
			if (ImGui::SmallButton("Play") && asset) { AudioPlayParams p; p.Preview = true; AudioEngine::Play(asset, p); }
			ImGui::SameLine();
			if (ImGui::SmallButton("Edit")) if (auto* editor = AudioEditorPanel::Get()) editor->Open(file);
			ImGui::TableNextColumn();
			ImGui::TextUnformatted(name.c_str());
			ImGui::SetItemTooltip("%s", name.c_str());
			ImGui::TableNextColumn();
			ImGui::TextDisabled("%s", asset ? asset->Bus.c_str() : "");
			ImGui::TableNextColumn();
			const auto program = asset ? asset->GetProgram() : nullptr;
			ImGui::TextDisabled("%d%s%s", program ? static_cast<int>(program->Files.size()) : asset ? static_cast<int>(asset->Clips.size()) : 0, program ? "  graph" : "", asset && AudioEngine::SpatialOf(*asset).Enabled ? "  3D" : "");
			// To see at a glance which one stands out (measured only while its row is on screen)
			ImGui::TableNextColumn();
			ImGui::Dummy(ImVec2(1.0f, ImGui::GetTextLineHeight()));
			if (const bool seen = ImGui::IsItemVisible(); seen && asset && !asset->FirstFile().empty()) {
				ImGui::SameLine(0.0f, 0.0f);
				if (const auto wave = m_Waves.Get(file); wave && wave->Loud.Loudest > Loudness::kSilence) {
					const float volume = asset->Volume * (program || asset->Clips.empty() ? 1.0f : asset->Clips.front().Volume), loud = wave->Loud.Loudest + 20.0f * std::log10(std::max(volume, 0.0001f));
					char text[24];
					snprintf(text, sizeof(text), "%.0f", loud);
					ImGui::ProgressBar(std::clamp((loud + 50.0f) / 50.0f, 0.0f, 1.0f), ImVec2(-FLT_MIN, ImGui::GetTextLineHeight()), text);
					ImGui::SetItemTooltip("How loud its first file is heard, with the volume of the asset, up close: its loudest 400 ms.\nWithout its bus, its distance or what a graph does to it");
				}
				else ImGui::TextDisabled("...");
			}
			ImGui::PopID();
		}
		ImGui::EndTable();
	}

	// ============================================================================
	// PARAMETERS, DUCKING, SNAPSHOTS
	// ============================================================================

	void AudioMixerPanel::DrawRouting() {
		AudioMixer& mixer = AudioEngine::GetMixer();
		bool changed = false;
		ImGui::BeginChild("##routing");

		ImGui::SeparatorText("Game parameters");
		UI::TextWrapped("Values sent by the game (audio.SetParameter). Bindings drive the mixer with them; Wwise gets them as RTPCs.", UI::TextVariant::Muted);
		for (const auto& [name, value] : AudioEngine::GetParameters()) {
			float v = value;
			ImGui::SetNextItemWidth(220.0f);
			if (ImGui::DragFloat(name.c_str(), &v, 0.01f)) { const std::string key = name; AudioEngine::SetParameter(key, v); break; }
		}
		ImGui::SetNextItemWidth(220.0f);
		ImGui::InputTextWithHint("##newparam", "Parameter", m_NewParameter, sizeof(m_NewParameter));
		ImGui::SameLine();
		if (ImGui::Button("Test value") && m_NewParameter[0]) AudioEngine::SetParameter(m_NewParameter, AudioEngine::GetParameter(m_NewParameter));

		ImGui::Spacing();
		ImGui::TextUnformatted("Bindings");
		int remove = -1;
		for (int i = 0; i < static_cast<int>(mixer.Bindings.size()); i++) {
			AudioBinding& b = mixer.Bindings[i];
			ImGui::PushID(1000 + i);
			ImGui::SetNextItemWidth(140.0f);
			changed |= TextField("##param", b.Parameter, "parameter");
			ImGui::SameLine();
			ImGui::SetNextItemWidth(120.0f);
			changed |= ImGui::DragFloatRange2("##in", &b.InMin, &b.InMax, 0.01f, 0.0f, 0.0f, "%.2f");
			ImGui::SameLine();
			ImGui::TextUnformatted("->");
			ImGui::SameLine();
			ImGui::SetNextItemWidth(110.0f);
			changed |= BusCombo("##bus", b.Bus);
			ImGui::SameLine();
			ImGui::SetNextItemWidth(120.0f);
			int what = static_cast<int>(b.What);
			if (ImGui::Combo("##what", &what, "Volume (dB)\0Low pass (Hz)\0Reverb\0Pitch\0")) {
				b.What = static_cast<AudioBinding::Target>(what);
				static const float range[4][2] = { { -60.0f, 0.0f }, { 400.0f, 20000.0f }, { 0.0f, 0.6f }, { 0.5f, 1.0f } };
				b.OutMin = range[what][0];
				b.OutMax = range[what][1];
				changed = true;
			}
			ImGui::SameLine();
			ImGui::SetNextItemWidth(150.0f);
			changed |= ImGui::DragFloatRange2("##out", &b.OutMin, &b.OutMax, what == 1 ? 20.0f : 0.05f, 0.0f, 0.0f, "%.2f");
			ImGui::SameLine();
			if (UI::RemoveButton()) remove = i;
			ImGui::PopID();
		}
		if (remove >= 0) { mixer.Bindings.erase(mixer.Bindings.begin() + remove); changed = true; }
		if (ImGui::Button("+ Binding")) { mixer.Bindings.emplace_back(); changed = true; }

		ImGui::Spacing();
		ImGui::SeparatorText("Ducking");
		remove = -1;
		for (int i = 0; i < static_cast<int>(mixer.Ducks.size()); i++) {
			AudioDuck& d = mixer.Ducks[i];
			ImGui::PushID(2000 + i);
			ImGui::TextUnformatted("While");
			ImGui::SameLine();
			ImGui::SetNextItemWidth(110.0f);
			changed |= BusCombo("##src", d.Source);
			ImGui::SameLine();
			ImGui::TextUnformatted("sounds,");
			ImGui::SameLine();
			ImGui::SetNextItemWidth(110.0f);
			changed |= BusCombo("##dst", d.Target);
			ImGui::SameLine();
			ImGui::SetNextItemWidth(80.0f);
			changed |= ImGui::DragFloat("##amount", &d.AmountDb, 0.1f, -60.0f, 0.0f, "%.0f dB");
			ImGui::SameLine();
			ImGui::SetNextItemWidth(90.0f);
			changed |= ImGui::DragFloat("##threshold", &d.ThresholdDb, 0.2f, -60.0f, 0.0f, "over %.0f dB");
			ImGui::SameLine();
			ImGui::SetNextItemWidth(130.0f);
			changed |= ImGui::DragFloatRange2("##times", &d.Attack, &d.Release, 0.01f, 0.0f, 10.0f, "in %.2fs", "out %.2fs");
			ImGui::SameLine();
			if (UI::RemoveButton()) remove = i;
			ImGui::PopID();
		}
		if (remove >= 0) { mixer.Ducks.erase(mixer.Ducks.begin() + remove); changed = true; }
		if (ImGui::Button("+ Ducking")) { AudioDuck d; d.Source = "Voice"; d.Target = "Music"; mixer.Ducks.push_back(d); changed = true; }

		ImGui::Spacing();
		ImGui::SeparatorText("Snapshots");
		UI::TextWrapped("States of the mixer (underwater, menu, combat...). audio.SetSnapshot(\"name\", seconds) blends to one; \"\" goes back.", UI::TextVariant::Muted);
		remove = -1;
		for (int i = 0; i < static_cast<int>(mixer.Snapshots.size()); i++) {
			AudioSnapshot& s = mixer.Snapshots[i];
			ImGui::PushID(3000 + i);
			const bool active = AudioEngine::GetSnapshot() == s.Name;
			const bool open = ImGui::TreeNodeEx("##snap", ImGuiTreeNodeFlags_AllowOverlap, "%s%s", s.Name.c_str(), active ? "  (active)" : "");
			ImGui::SameLine(220.0f);
			if (ImGui::SmallButton(active ? "Back" : "Try")) AudioEngine::SetSnapshot(active ? "" : s.Name, 0.5f);
			ImGui::SameLine();
			if (ImGui::SmallButton("Remove")) remove = i;
			if (open) {
				for (const std::string& bus : AudioEngine::GetBusNames()) {
					ImGui::PushID(bus.c_str());
					auto it = std::find_if(s.Buses.begin(), s.Buses.end(), [&](const auto& b) { return b.Name == bus; });
					bool used = it != s.Buses.end();
					if (UI::Checkbox(bus.c_str(), &used)) {
						if (used) { AudioSnapshot::Bus b; b.Name = bus; b.VolumeDb = AudioEngine::GetBusVolume(bus); s.Buses.push_back(b); }
						else s.Buses.erase(it);
						changed = true;
						it = std::find_if(s.Buses.begin(), s.Buses.end(), [&](const auto& b) { return b.Name == bus; });
					}
					if (it != s.Buses.end()) {
						ImGui::SameLine(180.0f);
						ImGui::SetNextItemWidth(110.0f);
						changed |= ImGui::DragFloat("##v", &it->VolumeDb, 0.1f, -60.0f, 6.0f, "%.1f dB");
						ImGui::SameLine();
						ImGui::SetNextItemWidth(150.0f);
						changed |= UI::SliderFloat("##l", &it->LowPass, 60.0f, 20000.0f, it->LowPass >= 19000.0f ? "low pass off" : "low pass %.0f Hz", ImGuiSliderFlags_Logarithmic);
						ImGui::SameLine();
						ImGui::SetNextItemWidth(120.0f);
						changed |= UI::SliderFloat("##r", &it->ReverbWet, 0.0f, 1.0f, "reverb %.2f");
					}
					ImGui::PopID();
				}
				ImGui::TreePop();
			}
			ImGui::PopID();
		}
		if (remove >= 0) { mixer.Snapshots.erase(mixer.Snapshots.begin() + remove); changed = true; }
		ImGui::SetNextItemWidth(220.0f);
		ImGui::InputTextWithHint("##newsnap", "Snapshot", m_NewSnapshot, sizeof(m_NewSnapshot));
		ImGui::SameLine();
		if (ImGui::Button("+ Snapshot") && m_NewSnapshot[0]) {
			AudioSnapshot s;
			s.Name = m_NewSnapshot;
			mixer.Snapshots.push_back(s);
			m_NewSnapshot[0] = 0;
			changed = true;
		}
		ImGui::Spacing();
		ImGui::SeparatorText("World");
		ImGui::SetNextItemWidth(220.0f);
		changed |= UI::SliderFloat("Doppler", &mixer.DopplerFactor, 0.0f, 3.0f, "%.2f");
		ImGui::EndChild();
		if (changed) { m_Dirty = true; m_SaveTimer = 0.6f; }
	}

	// ============================================================================
	// VOICES
	// ============================================================================

	void AudioMixerPanel::DrawVoices() {
		const auto voices = AudioEngine::GetVoices();
		const auto dropped = AudioEngine::GetDropped();
		ImGui::TextDisabled("%d playing of %d", static_cast<int>(voices.size()), AudioEngine::GetMixer().MaxVoices);
		const float below = dropped.empty() ? 0.0f : std::min(ImGui::GetContentRegionAvail().y * 0.4f, ImGui::GetTextLineHeightWithSpacing() * (dropped.size() + 2.5f));
		if (ImGui::BeginTable("##voices", 6, ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp, ImVec2(0.0f, -below))) {
		ImGui::TableSetupScrollFreeze(0, 1);
		for (const char* c : { "Sound", "Bus", "Time", "Heard", "Distance", "" }) ImGui::TableSetupColumn(c);
		ImGui::TableHeadersRow();
		for (const AudioVoiceInfo& v : voices) {
			ImGui::PushID(static_cast<int>(v.ID));
			ImGui::TableNextRow();
			ImGui::TableNextColumn();
			ImGui::Text("%s%s%s%s", v.Name.c_str(), v.Preview ? "  (preview)" : "", v.Streaming ? "  (stream)" : "", v.Paused ? "  (paused)" : "");
			// Which of its clips was picked
			if (!v.Clip.empty() && v.Clip != v.Name) ImGui::TextDisabled("%s", v.Clip.c_str());
			ImGui::TableNextColumn();
			ImGui::TextUnformatted(v.Bus.c_str());
			ImGui::TableNextColumn();
			char time[24];
			snprintf(time, sizeof(time), v.Duration < 10.0f ? "%.1f s" : "%.0f s", v.Duration);
			ImGui::ProgressBar(v.Duration > 0.0f ? v.Time / v.Duration : 0.0f, ImVec2(-FLT_MIN, 0.0f), time);
			ImGui::SetItemTooltip("%.1f of %.1f s%s", v.Time, v.Duration, v.Loop ? ", loops" : "");
			ImGui::TableNextColumn();
			if (v.Heard > 0.001f) ImGui::Text("%.0f%%", v.Heard * 100.0f); else ImGui::TextColored(UI::Colors::Warning().ToImVec4(), "silent");
			ImGui::SetItemTooltip("Volume %.2f, before the distance and the bus", v.Volume);
			ImGui::TableNextColumn();
			if (v.Spatial) ImGui::Text(v.Virtual ? "%.1f m (out of range)" : "%.1f m", v.Distance); else ImGui::TextDisabled("2D");
			ImGui::TableNextColumn();
			if (ImGui::SmallButton("Stop")) AudioEngine::Stop(v.ID);
			ImGui::PopID();
		}
		ImGui::EndTable();
		}
		if (dropped.empty()) return;
		ImGui::SeparatorText("Did not play, or were cut");
		if (ImGui::SmallButton("Clear")) AudioEngine::ClearDropped();
		ImGui::BeginChild("##dropped");
		for (const AudioDropInfo& d : dropped) {
			ImGui::TextUnformatted(d.Name.c_str());
			ImGui::SameLine();
			ImGui::TextDisabled("%s  (%d time%s, %.0f s ago)", d.Reason.c_str(), d.Times, d.Times == 1 ? "" : "s", d.Ago);
		}
		ImGui::EndChild();
	}

	// ============================================================================
	// WWISE
	// ============================================================================

	void AudioMixerPanel::DrawWwise() {
		AudioMixer& mixer = AudioEngine::GetMixer();
		bool changed = false;
		ImGui::BeginChild("##wwise");
		if (!Wwise::IsBuilt()) {
			ImGui::TextColored(UI::Colors::Warning().ToImVec4(), "This editor was built without the Wwise SDK");
			ImGui::TextWrapped("1. Install Wwise with the Audiokinetic launcher (SDK C++ and the Visual Studio 2022 package).\n"
				"2. Its installer sets WWISESDK. Run GenerateProjects / premake again: it prints \"Wwise SDK found\".\n"
				"3. Build the engine. Until then events play the .luaudio assets with the same name.");
		}
		else {
			ImGui::Text("Wwise %s", Wwise::GetVersion());
			ImGui::SameLine();
			if (Wwise::IsRunning()) ImGui::TextColored(UI::Colors::Success().ToImVec4(), "running");
			else ImGui::TextColored(UI::Colors::Warning().ToImVec4(), "%s", Wwise::GetError().empty() ? "stopped" : Wwise::GetError().c_str());
			if (ImGui::Button(Wwise::IsRunning() ? "Restart" : "Start")) {
				Wwise::Stop();
				mixer.WwiseEnabled = true;
				changed = true;
				if (Wwise::Start(AudioAsset::Resolve(mixer.WwiseBanks), mixer.WwiseLanguage)) for (const auto& b : mixer.WwiseLoad) Wwise::LoadBank(b);
			}
			ImGui::SameLine();
			if (ImGui::Button("Stop")) { Wwise::Stop(); mixer.WwiseEnabled = false; changed = true; }
		}
		ImGui::SeparatorText("Project");
		changed |= UI::Checkbox("Use Wwise in this project", &mixer.WwiseEnabled);
		ImGui::SetNextItemWidth(420.0f);
		changed |= TextField("Generated SoundBanks", mixer.WwiseBanks, "SoundBanks/Windows");
		if (ImGui::IsItemHovered()) ImGui::SetTooltip("Folder of the generated banks of the Windows platform, relative to the project assets or absolute");
		ImGui::SameLine();
		if (ImGui::Button("Browse...")) {
			const std::string folder = FileDialogs::SelectFolder();
			if (!folder.empty()) { mixer.WwiseBanks = AudioAsset::MakeRelative(folder); changed = true; }
		}
		ImGui::SetNextItemWidth(220.0f);
		changed |= TextField("Language", mixer.WwiseLanguage);

		ImGui::SeparatorText("Banks");
		static std::vector<Wwise::BankInfo> s_Banks;
		static std::string s_Folder = "?";
		const std::string folder = AudioAsset::Resolve(mixer.WwiseBanks).string();
		if (folder != s_Folder || ImGui::Button("Reload list")) { s_Folder = folder; s_Banks = Wwise::ReadBanks(folder); }
		if (s_Banks.empty()) ImGui::TextDisabled("No generated banks in %s", folder.c_str());
		for (const auto& bank : s_Banks) {
			ImGui::PushID(bank.Name.c_str());
			auto listed = std::find(mixer.WwiseLoad.begin(), mixer.WwiseLoad.end(), bank.Name);
			bool load = bank.Name == "Init" || listed != mixer.WwiseLoad.end();
			ImGui::BeginDisabled(bank.Name == "Init");
			if (UI::Checkbox("##load", &load)) {
				if (load) { mixer.WwiseLoad.push_back(bank.Name); Wwise::LoadBank(bank.Name); }
				else { mixer.WwiseLoad.erase(listed); Wwise::UnloadBank(bank.Name); }
				changed = true;
			}
			ImGui::EndDisabled();
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("Load it with the project");
			ImGui::SameLine();
			if (ImGui::TreeNode(bank.Name.c_str())) {
				for (const std::string& event : bank.Events) {
					ImGui::PushID(event.c_str());
					ImGui::BeginDisabled(!Wwise::IsRunning());
					if (ImGui::SmallButton("Post")) Wwise::PostEvent(event, 0);
					ImGui::EndDisabled();
					ImGui::SameLine();
					ImGui::TextUnformatted(event.c_str());
					ImGui::PopID();
				}
				if (bank.Events.empty()) ImGui::TextDisabled("No events listed");
				ImGui::TreePop();
			}
			ImGui::PopID();
		}
		ImGui::EndChild();
		if (changed) { m_Dirty = true; m_SaveTimer = 0.6f; }
	}

}
