#include "stpch.h"
#include "MusicEditorPanel.h"
#include "UI/Controls/UIText.h"
#include "UI/Icons/Icons.h"
#include "Editor/Layout/EditorLayouts.h"
#include "UI/Controls/ValueSlider.h"
#include "Panels/ContentBrowser/ContentBrowserPayload.h"
#include "UI/Controls/ContextMenu.h"

#include "Audio/AudioAsset.h"
#include "Audio/AudioEngine.h"
#include "Log/Log.h"
#include "Editor/Undo/UndoDocuments.h"

#include "../UI/UICore.h"
#include "../UI/Controls/UIProperty.h"
#include "../UI/Controls/UIButton.h"
#include "../UI/Controls/PropertyFields.h"
#include "../UI/Components/ComponentDrawer.h"

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <set>

namespace Lunex {

	namespace {
		const char* kSyncs[] = { "Immediate", "Next beat", "Next bar", "End of section" };

		// Audio file slot: drop from the Content Browser, right click clears
		bool ClipSlot(const char* id, std::string& clip, float width) {
			bool changed = false;
			ImGui::PushID(id);
			const std::string shown = clip.empty() ? std::string("(drop a sound)") : std::filesystem::path(clip).filename().string();
			ImGui::Button(shown.c_str(), ImVec2(width, 0.0f));
			if (ImGui::IsItemHovered() && !clip.empty()) ImGui::SetTooltip("%s\nRight click: clear", clip.c_str());
			if (ImGui::IsItemClicked(ImGuiMouseButton_Right) && !clip.empty()) { clip.clear(); changed = true; }
			if (ImGui::BeginDragDropTarget()) {
				if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("CONTENT_BROWSER_ITEM")) {
					const auto* data = static_cast<const ContentBrowserPayload*>(payload->Data);
					if (AudioAsset::IsAudioFile(data->Extension)) { clip = AudioAsset::MakeRelative(data->FilePath); changed = true; }
					else LNX_LOG_WARN("{0} is not an audio file", data->FilePath);
				}
				ImGui::EndDragDropTarget();
			}
			ImGui::PopID();
			return changed;
		}

		bool TextField(const char* id, std::string& text, float width, const char* hint = "") {
			char buffer[128];
			strncpy_s(buffer, text.c_str(), sizeof(buffer) - 1);
			ImGui::SetNextItemWidth(width);
			if (!ImGui::InputTextWithHint(id, hint, buffer, sizeof(buffer))) return false;
			text = buffer;
			return true;
		}

		// Section picker: "*" (any) first when `any`
		bool SectionCombo(const char* id, std::string& value, const MusicAsset& m, float width, bool any, const char* none = nullptr) {
			bool changed = false;
			ImGui::SetNextItemWidth(width);
			const std::string shown = value.empty() ? (none ? none : "") : value == "*" ? "(any)" : value;
			if (ImGui::BeginCombo(id, shown.c_str())) {
				if (none && ImGui::Selectable(none, value.empty())) { value.clear(); changed = true; }
				if (any && ImGui::Selectable("(any)", value == "*")) { value = "*"; changed = true; }
				for (const MusicSection& s : m.Sections)
					if (ImGui::Selectable(s.Name.c_str(), value == s.Name)) { value = s.Name; changed = true; }
				ImGui::EndCombo();
			}
			return changed;
		}

		bool SyncCombo(const char* id, MusicSync& sync, float width) {
			int index = static_cast<int>(sync);
			ImGui::SetNextItemWidth(width);
			if (!ImGui::Combo(id, &index, kSyncs, 4)) return false;
			sync = static_cast<MusicSync>(index);
			return true;
		}

		std::string UniqueSection(const MusicAsset& m, const std::string& base) {
			std::string name = base;
			for (int i = 2; m.FindSection(name) >= 0; i++) name = base + " " + std::to_string(i);
			return name;
		}
	}

	std::filesystem::path MusicEditorPanel::CreateIn(const std::filesystem::path& folder) {
		std::filesystem::path path = folder / "NewMusic.lumusic";
		for (int i = 1; std::filesystem::exists(path); i++) path = folder / ("NewMusic_" + std::to_string(i) + ".lumusic");
		if (!MusicAsset::CreateNew(path)) { LNX_LOG_ERROR("Could not create {0}", path.string()); return {}; }
		return path;
	}

	void MusicEditorPanel::Open(const std::filesystem::path& path) {
		if (m_Dirty && m_Asset) m_Asset->Save();
		Ref<MusicAsset> asset = MusicAsset::GetOrLoad(path);
		if (!asset) { LNX_LOG_WARN("{0} is not a music asset that can be read", path.string()); return; }
		m_Asset = asset;
		m_Path = path;
		m_Open = true;
		m_Dirty = false;
		m_Section = 0;
		m_Focus = 3;
	}

	bool MusicEditorPanel::Previewing() const {
		const MusicStatus status = AudioMusic::GetStatus();
		return status.Playing && AudioMusic::GetMusic() == m_Asset;
	}

	void MusicEditorPanel::OnImGuiRender() {
		if (!m_Open || !m_Asset) return;
		ImGui::SetNextWindowSize(ImVec2(820.0f, 760.0f), ImGuiCond_FirstUseEver);
		if (m_Focus > 0) { ImGui::SetNextWindowFocus(); m_Focus--; }
		const std::string title = "Music - " + m_Asset->Name + (m_Dirty ? " *" : "") + "###MusicEditor";
		bool open = true;
		UndoDocuments::TrackMusic(m_Asset, [this] { m_Asset->Save(); m_Dirty = false; });
		EditorLayouts::Place("###MusicEditor");
		if (ImGui::Begin(title.c_str(), &open)) {
			if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_S, false)) { m_Asset->Save(); m_Dirty = false; }
			DrawToolbar();
			DrawTimeline();
			bool changed = false;
			ImGui::BeginChild("##musicbody");
			DrawSettings(changed);
			DrawSections(changed);
			DrawTransitions(changed);
			DrawStingers(changed);
			DrawPreview();
			ImGui::EndChild();
			if (changed) m_Dirty = true;
			if (m_Dirty && !ImGui::IsAnyItemActive()) { m_Asset->Save(); m_Dirty = false; MusicAsset::GetOrLoad(m_Path); }
		}
		ImGui::End();
		if (!open) {
			if (Previewing()) AudioMusic::Stop(0.3f);
			if (m_Dirty) m_Asset->Save();
			m_Dirty = false;
			m_Open = false;
		}
	}

	void MusicEditorPanel::DrawToolbar() {
		const bool playing = Previewing();
		if (UI::Button(playing ? "Stop" : "Play", UI::ButtonVariant::Primary, UI::ButtonSize::Medium, UI::Size(90.0f, 0.0f))) {
			if (playing) AudioMusic::Stop(0.3f);
			else {
				if (m_Dirty) { m_Asset->Save(); m_Dirty = false; }
				const std::string section = m_Section >= 0 && m_Section < static_cast<int>(m_Asset->Sections.size()) ? m_Asset->Sections[m_Section].Name : std::string();
				AudioMusic::Play(m_Path, 0.2f, section, true);
			}
		}
		ImGui::SameLine();
		if (ImGui::Button("Save")) { m_Asset->Save(); m_Dirty = false; }
		ImGui::SameLine();
		const MusicStatus status = AudioMusic::GetStatus();
		if (playing) {
			ImGui::AlignTextToFramePadding();
			ImGui::Text("'%s'  bar %d  beat %d", status.Section.c_str(), status.Bar + 1, status.Beat + 1);
			if (!status.Next.empty()) { ImGui::SameLine(); ImGui::TextColored(UI::Colors::Warning().ToImVec4(), "-> %s", status.Next.c_str()); }
		}
		else if (status.Playing) {
			ImGui::AlignTextToFramePadding();
			ImGui::TextDisabled("The game plays '%s'", status.Music.c_str());
		}
	}

	// Bars of the section that plays (or the selected one), with the playhead
	void MusicEditorPanel::DrawTimeline() {
		const MusicAsset& m = *m_Asset;
		const bool playing = Previewing();
		const MusicStatus status = AudioMusic::GetStatus();
		const int index = playing ? m.FindSection(status.Section) : m_Section;
		if (index < 0 || index >= static_cast<int>(m.Sections.size())) return;
		const MusicSection& s = m.Sections[index];
		float length = 0.0f;
		if (!s.Layers.empty() && !s.Layers[0].Clip.empty()) length = AudioDecoder::Duration(AudioAsset::Resolve(s.Layers[0].Clip));
		const float bar = m.BarLength(), beat = m.BeatLength();
		if (length <= 0.0f) length = bar * 4.0f;
		const ImVec2 p = ImGui::GetCursorScreenPos();
		const float width = ImGui::GetContentRegionAvail().x, height = 46.0f;
		ImDrawList* dl = ImGui::GetWindowDrawList();
		dl->AddRectFilled(p, ImVec2(p.x + width, p.y + height), ImGui::ColorConvertFloat4ToU32(UI::Colors::BgDark().ToImVec4()), 5.0f);
		const auto x = [&](double t) { return p.x + static_cast<float>(t / length) * width; };
		if (beat * width / length > 4.0f)
			for (double t = beat; t < length; t += beat) dl->AddLine(ImVec2(x(t), p.y + height * 0.65f), ImVec2(x(t), p.y + height), UI::Colors::TextPrimary().WithAlpha(40.0f / 255.0f).ToImU32());
		int n = 1;
		for (double t = 0.0; t < length - 1e-3; t += bar, n++) {
			dl->AddLine(ImVec2(x(t), p.y), ImVec2(x(t), p.y + height), UI::Colors::TextPrimary().WithAlpha(90.0f / 255.0f).ToImU32());
			if (bar * width / length > 18.0f) dl->AddText(ImVec2(x(t) + 3.0f, p.y + 2.0f), UI::Colors::TextPrimary().WithAlpha(120.0f / 255.0f).ToImU32(), std::to_string(n).c_str());
		}
		char label[128];
		snprintf(label, sizeof(label), "%s  %.2f s  %d bars%s", s.Name.c_str(), length, static_cast<int>(std::round(length / bar)), s.Loop ? "  loop" : "");
		dl->AddText(ImVec2(p.x + 8.0f, p.y + height - 18.0f), UI::Colors::TextPrimary().WithAlpha(170.0f / 255.0f).ToImU32(), label);
		if (playing && length > 0.0f) {
			const double t = std::fmod(status.Position, static_cast<double>(length));
			dl->AddLine(ImVec2(x(t), p.y), ImVec2(x(t), p.y + height), UI::Colors::Danger().Lighter(0.18f).ToImU32(), 2.0f);
		}
		ImGui::Dummy(ImVec2(width, height));
		ImGui::Spacing();
	}

	void MusicEditorPanel::DrawSettings(bool& changed) {
		using namespace UI;
		MusicAsset& m = *m_Asset;
		UI::ComponentDrawer::DrawSectionHeader("", "Music");
		changed |= PropertyFloat("Tempo", m.Tempo, 0.1f, 20.0f, 400.0f, "Beats per minute");
		float beats = static_cast<float>(m.BeatsPerBar);
		if (PropertyFloat("Beats per bar", beats, 0.05f, 1.0f, 16.0f)) { m.BeatsPerBar = std::clamp(static_cast<int>(beats), 1, 16); changed = true; }
		const auto buses = AudioEngine::GetBusNames();
		int bus = 0;
		for (int i = 0; i < static_cast<int>(buses.size()); i++) if (buses[i] == m.Bus) bus = i;
		if (!buses.empty() && PropertyDropdown("Bus", bus, buses)) { m.Bus = buses[bus]; changed = true; }
		changed |= PropertySlider("Volume", m.Volume, 0.0f, 2.0f);
		changed |= PropertyText("State group", m.StateGroup);
		if (ImGui::IsItemHovered()) ImGui::SetTooltip("Set Audio State with this group and a section name moves the music there");
		BeginPropertyRow("Start");
		changed |= SectionCombo("##start", m.Start, m, ImGui::GetContentRegionAvail().x, false, "(the first one)");
		EndPropertyRow();
	}

	void MusicEditorPanel::DrawSections(bool& changed) {
		MusicAsset& m = *m_Asset;
		UI::ComponentDrawer::DrawSectionHeader("", "Sections");
		const bool playing = Previewing();
		const MusicStatus status = AudioMusic::GetStatus();
		m_Section = std::clamp(m_Section, 0, std::max(0, static_cast<int>(m.Sections.size()) - 1));

		// Tabs of the sections
		int remove = -1;
		for (int i = 0; i < static_cast<int>(m.Sections.size()); i++) {
			ImGui::PushID(i);
			if (i > 0) ImGui::SameLine();
			const bool current = playing && status.Section == m.Sections[i].Name;
			if (current) ImGui::PushStyleColor(ImGuiCol_Text, UI::Colors::Danger().Lighter(0.18f).ToImVec4());
			if (ImGui::RadioButton(m.Sections[i].Name.c_str(), m_Section == i)) m_Section = i;
			if (current) ImGui::PopStyleColor();
			if (UI::ContextMenu::BeginForLastItem()) {
				if (UI::ContextMenu::Item("Duplicate", UI::Icon::Duplicate)) { MusicSection copy = m.Sections[i]; copy.Name = UniqueSection(m, copy.Name); m.Sections.insert(m.Sections.begin() + i + 1, copy); changed = true; }
				ImGui::Separator();
				if (UI::ContextMenu::DangerItem("Delete", UI::Icon::Trash, nullptr, m.Sections.size() > 1)) remove = i;
				UI::ContextMenu::End();
			}
			ImGui::PopID();
		}
		ImGui::SameLine();
		if (ImGui::SmallButton("+ Section")) {
			MusicSection s;
			s.Name = UniqueSection(m, "Section");
			m.Sections.push_back(s);
			m_Section = static_cast<int>(m.Sections.size()) - 1;
			changed = true;
		}
		if (remove >= 0) { m.Sections.erase(m.Sections.begin() + remove); m_Section = std::max(0, m_Section - 1); changed = true; return; }
		if (m.Sections.empty()) return;

		MusicSection& s = m.Sections[m_Section];
		ImGui::Spacing();
		std::string name = s.Name;
		ImGui::AlignTextToFramePadding();
		ImGui::TextUnformatted("Name");
		ImGui::SameLine(70.0f);
		if (TextField("##name", name, 160.0f) && !name.empty() && (name == s.Name || m.FindSection(name) < 0)) {
			// Renamed: transitions, Next and Start follow it
			for (MusicTransition& t : m.Transitions) { if (t.From == s.Name) t.From = name; if (t.To == s.Name) t.To = name; }
			for (MusicSection& other : m.Sections) if (other.Next == s.Name) other.Next = name;
			if (m.Start == s.Name) m.Start = name;
			s.Name = name;
			changed = true;
		}
		ImGui::SameLine();
		changed |= UI::Checkbox("Loop", &s.Loop);
		if (!s.Loop) {
			ImGui::SameLine();
			ImGui::TextUnformatted("then");
			ImGui::SameLine();
			changed |= SectionCombo("##next", s.Next, m, 150.0f, false, "(the music ends)");
		}
		if (playing) {
			ImGui::SameLine();
			if (ImGui::Button("Go here")) AudioMusic::GoTo(s.Name);
		}

		// Layers
		if (ImGui::BeginTable("##layers", 7, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV)) {
			ImGui::TableSetupColumn("Layer", ImGuiTableColumnFlags_WidthStretch, 1.0f);
			ImGui::TableSetupColumn("Clip", ImGuiTableColumnFlags_WidthStretch, 1.6f);
			ImGui::TableSetupColumn("Volume", ImGuiTableColumnFlags_WidthFixed, 70.0f);
			ImGui::TableSetupColumn("Parameter", ImGuiTableColumnFlags_WidthStretch, 1.0f);
			ImGui::TableSetupColumn("Range", ImGuiTableColumnFlags_WidthFixed, 120.0f);
			ImGui::TableSetupColumn("Fade", ImGuiTableColumnFlags_WidthFixed, 56.0f);
			ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 22.0f);
			ImGui::TableHeadersRow();
			int removeLayer = -1;
			for (int i = 0; i < static_cast<int>(s.Layers.size()); i++) {
				MusicLayer& l = s.Layers[i];
				ImGui::PushID(i);
				ImGui::TableNextRow();
				ImGui::TableNextColumn(); changed |= TextField("##n", l.Name, -1.0f, i == 0 ? "base (sets the length)" : "name");
				ImGui::TableNextColumn(); changed |= ClipSlot("clip", l.Clip, -1.0f);
				ImGui::TableNextColumn(); ImGui::SetNextItemWidth(-1.0f); changed |= UI::SliderFloat("##v", &l.Volume, 0.0f, 2.0f, "%.2f");
				ImGui::TableNextColumn(); changed |= TextField("##p", l.Parameter, -1.0f, "always on");
				ImGui::TableNextColumn();
				ImGui::BeginDisabled(l.Parameter.empty());
				ImGui::SetNextItemWidth(-1.0f);
				changed |= ImGui::DragFloatRange2("##r", &l.InMin, &l.InMax, 0.01f, -10000.0f, 10000.0f, "%.2f", "%.2f");
				ImGui::EndDisabled();
				if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("Silent at the first value of the parameter, full at the second");
				ImGui::TableNextColumn(); ImGui::SetNextItemWidth(-1.0f); changed |= ImGui::DragFloat("##f", &l.Fade, 0.01f, 0.0f, 30.0f, "%.2f s");
				ImGui::TableNextColumn(); if (UI::RemoveButton()) removeLayer = i;
				ImGui::PopID();
			}
			ImGui::EndTable();
			if (removeLayer >= 0) { s.Layers.erase(s.Layers.begin() + removeLayer); changed = true; }
		}
		if (ImGui::Button("+ Layer")) { MusicLayer l; l.Name = s.Layers.empty() ? "Base" : "Layer " + std::to_string(s.Layers.size() + 1); s.Layers.push_back(l); changed = true; }
		ImGui::SameLine();
		UI::TextWrapped("Layers start together and loop together. Drop audio files on the Clip column", UI::TextVariant::Muted);
	}

	void MusicEditorPanel::DrawTransitions(bool& changed) {
		MusicAsset& m = *m_Asset;
		UI::ComponentDrawer::DrawSectionHeader("", "Transitions");
		UI::TextWrapped("The first row that matches is used; without one: next bar, 1 s crossfade", UI::TextVariant::Muted);
		if (ImGui::BeginTable("##transitions", 6, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV)) {
			ImGui::TableSetupColumn("From", ImGuiTableColumnFlags_WidthStretch, 1.0f);
			ImGui::TableSetupColumn("To", ImGuiTableColumnFlags_WidthStretch, 1.0f);
			ImGui::TableSetupColumn("When", ImGuiTableColumnFlags_WidthFixed, 120.0f);
			ImGui::TableSetupColumn("Crossfade", ImGuiTableColumnFlags_WidthFixed, 70.0f);
			ImGui::TableSetupColumn("Bridge clip", ImGuiTableColumnFlags_WidthStretch, 1.3f);
			ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 22.0f);
			ImGui::TableHeadersRow();
			int remove = -1;
			for (int i = 0; i < static_cast<int>(m.Transitions.size()); i++) {
				MusicTransition& t = m.Transitions[i];
				ImGui::PushID(i);
				ImGui::TableNextRow();
				ImGui::TableNextColumn(); changed |= SectionCombo("##from", t.From, m, -1.0f, true);
				ImGui::TableNextColumn(); changed |= SectionCombo("##to", t.To, m, -1.0f, true);
				ImGui::TableNextColumn(); changed |= SyncCombo("##sync", t.Sync, -1.0f);
				ImGui::TableNextColumn(); ImGui::SetNextItemWidth(-1.0f); changed |= ImGui::DragFloat("##fade", &t.Fade, 0.01f, 0.0f, 30.0f, "%.2f s");
				ImGui::TableNextColumn(); changed |= ClipSlot("bridge", t.Clip, -1.0f);
				ImGui::TableNextColumn(); if (UI::RemoveButton()) remove = i;
				ImGui::PopID();
			}
			ImGui::EndTable();
			if (remove >= 0) { m.Transitions.erase(m.Transitions.begin() + remove); changed = true; }
		}
		if (ImGui::Button("+ Transition")) { m.Transitions.push_back({}); changed = true; }
	}

	void MusicEditorPanel::DrawStingers(bool& changed) {
		MusicAsset& m = *m_Asset;
		UI::ComponentDrawer::DrawSectionHeader("", "Stingers");
		const bool playing = Previewing();
		if (ImGui::BeginTable("##stingers", 5, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV)) {
			ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch, 1.0f);
			ImGui::TableSetupColumn("Clip", ImGuiTableColumnFlags_WidthStretch, 1.4f);
			ImGui::TableSetupColumn("When", ImGuiTableColumnFlags_WidthFixed, 120.0f);
			ImGui::TableSetupColumn("Volume", ImGuiTableColumnFlags_WidthFixed, 70.0f);
			ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 60.0f);
			ImGui::TableHeadersRow();
			int remove = -1;
			for (int i = 0; i < static_cast<int>(m.Stingers.size()); i++) {
				MusicStinger& s = m.Stingers[i];
				ImGui::PushID(i);
				ImGui::TableNextRow();
				ImGui::TableNextColumn(); changed |= TextField("##n", s.Name, -1.0f, "name");
				ImGui::TableNextColumn(); changed |= ClipSlot("clip", s.Clip, -1.0f);
				ImGui::TableNextColumn(); changed |= SyncCombo("##sync", s.Sync, -1.0f);
				ImGui::TableNextColumn(); ImGui::SetNextItemWidth(-1.0f); changed |= UI::SliderFloat("##v", &s.Volume, 0.0f, 2.0f, "%.2f");
				ImGui::TableNextColumn();
				ImGui::BeginDisabled(!playing);
				if (ImGui::SmallButton("Play")) AudioMusic::PlayStinger(s.Name);
				ImGui::EndDisabled();
				ImGui::SameLine();
				if (UI::RemoveButton()) remove = i;
				ImGui::PopID();
			}
			ImGui::EndTable();
			if (remove >= 0) { m.Stingers.erase(m.Stingers.begin() + remove); changed = true; }
		}
		if (ImGui::Button("+ Stinger")) { MusicStinger s; s.Name = "Stinger " + std::to_string(m.Stingers.size() + 1); m.Stingers.push_back(s); changed = true; }
	}

	// Game parameters and the state while the preview plays
	void MusicEditorPanel::DrawPreview() {
		using namespace UI;
		const MusicAsset& m = *m_Asset;
		std::set<std::string> parameters;
		for (const MusicSection& s : m.Sections) for (const MusicLayer& l : s.Layers) if (!l.Parameter.empty()) parameters.insert(l.Parameter);
		if (parameters.empty() && m.StateGroup.empty()) return;
		UI::ComponentDrawer::DrawSectionHeader("", "Try it");
		for (const std::string& name : parameters) {
			float value = AudioEngine::GetParameter(name);
			if (PropertySlider(name, value, 0.0f, 1.0f)) AudioEngine::SetParameter(name, value);
		}
		if (!m.StateGroup.empty()) {
			BeginPropertyRow(m.StateGroup.c_str());
			const std::string state = AudioEngine::GetState(m.StateGroup);
			for (size_t i = 0; i < m.Sections.size(); i++) {
				if (i > 0) ImGui::SameLine();
				if (ImGui::RadioButton(m.Sections[i].Name.c_str(), state == m.Sections[i].Name)) AudioEngine::SetState(m.StateGroup, m.Sections[i].Name);
			}
			EndPropertyRow();
		}
		UI::TextWrapped("Values set here stay until the game starts or stops", UI::TextVariant::Muted);
	}

}
