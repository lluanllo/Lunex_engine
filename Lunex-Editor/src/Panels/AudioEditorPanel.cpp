#include "stpch.h"
#include "AudioEditorPanel.h"
#include "SoundGraphPanel.h"
#include "Panels/ContentBrowser/ContentBrowserPayload.h"

#include "Project/Project.h"
#include "Utils/PlatformUtils.h"
#include "Log/Log.h"
#include "Editor/Undo/UndoDocuments.h"

#include "../UI/UICore.h"
#include "../UI/Controls/UIProperty.h"
#include "../UI/Controls/PropertyFields.h"
#include "../UI/Controls/UIButton.h"
#include "../UI/Components/ComponentDrawer.h"

#include <imgui.h>
#include <imgui_internal.h>
#include "UI/Controls/AttenuationEditor.h"
#include "Audio/SoundGraph.h"
#include "UI/Controls/SurfaceField.h"
#include "Gameplay/Footsteps.h"
#include "UI/Input/Shortcuts.h"
#include "UI/Input/ShortcutScopes.h"

namespace Lunex {

	std::filesystem::path AudioEditorPanel::CreateFromFiles(const std::vector<std::filesystem::path>& files) {
		if (files.empty()) return {};
		std::vector<std::string> clips;
		for (const auto& f : files) clips.push_back(f.string());
		// Named after what the files have in common: step_wood_1, step_grass_1 -> step
		std::string name = files[0].stem().string();
		for (const auto& f : files) {
			const std::string other = f.stem().string();
			name.resize(static_cast<size_t>(std::mismatch(name.begin(), name.end(), other.begin(), other.end()).first - name.begin()));
		}
		while (files.size() > 1 && !name.empty() && (name.back() == '_' || name.back() == '-' || name.back() == ' ' || name.back() == '.' || (name.back() >= '0' && name.back() <= '9'))) name.pop_back();
		if (name.empty()) name = files[0].stem().string();
		std::filesystem::path path = files[0].parent_path() / (name + ".luaudio");
		for (int i = 1; std::filesystem::exists(path); i++) path = files[0].parent_path() / (name + "_" + std::to_string(i) + ".luaudio");
		const Ref<AudioAsset> asset = AudioAsset::CreateNew(path, clips);
		if (!asset) return {};
		// Files of several surfaces are footsteps (or impacts): sorted from the start
		std::vector<std::string> surfaces;
		for (const auto& f : files) surfaces.push_back(Footsteps::GuessSurface(f.stem().string()));
		if (std::any_of(surfaces.begin(), surfaces.end(), [&](const std::string& s) { return !s.empty() && s != surfaces[0]; })) {
			asset->SwitchGroup = Footsteps::kSwitch;
			for (size_t i = 0; i < asset->Clips.size() && i < surfaces.size(); i++) asset->Clips[i].Switch = surfaces[i];
			asset->Save();
		}
		AudioEngine::RefreshEvents();
		LNX_LOG_INFO("Audio asset created: {0}", path.string());
		return path;
	}

	void AudioEditorPanel::Open(const std::filesystem::path& path, bool settings) {
		if (!settings)
			if (const Ref<AudioAsset> asset = AudioAsset::GetOrLoad(path); asset && asset->Nodes) { SoundGraphPanel::Open(path); return; }
		if (m_Dirty && m_Asset && m_IsAsset) m_Asset->Save();
		AudioEngine::StopPreviews();
		m_Asset = AudioAsset::GetOrLoad(path);
		if (!m_Asset) return;
		m_Path = path;
		m_IsAsset = path.extension() == ".luaudio";
		m_Open = true;
		m_Dirty = false;
		m_Selected = 0;
		m_Focus = 3;
	}

	AudioEditorPanel::Wave& AudioEditorPanel::GetWave(const std::filesystem::path& file) {
		Wave& w = m_Waves[file.string()];
		if (!w.Started) {
			w.Started = true;
			w.Loading = std::async(std::launch::async, [file] { return AudioDecoder::Get(file); });
		}
		if (w.Loading.valid() && w.Loading.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
			if (auto pcm = w.Loading.get()) {
				w.Columns = AudioDecoder::Waveform(*pcm, 1200);
				w.Seconds = pcm->Seconds();
				char info[96];
				snprintf(info, sizeof(info), "%.2f s  |  %u Hz  |  %s", w.Seconds, pcm->SampleRate, pcm->Channels == 1 ? "mono" : pcm->Channels == 2 ? "stereo" : (std::to_string(pcm->Channels) + " channels").c_str());
				w.Info = info;
			}
			else w.Failed = true;
		}
		return w;
	}

	void AudioEditorPanel::DrawWave(const std::filesystem::path& file, float height) {
		Wave& w = GetWave(file);
		const ImVec2 p = ImGui::GetCursorScreenPos();
		const float width = ImGui::GetContentRegionAvail().x;
		ImDrawList* dl = ImGui::GetWindowDrawList();
		dl->AddRectFilled(p, ImVec2(p.x + width, p.y + height), ImGui::ColorConvertFloat4ToU32(UI::Colors::BgDark().ToImVec4()), 5.0f);
		const float mid = p.y + height * 0.5f;
		const ImVec4 tint(0.96f, 0.50f, 0.56f, 1.0f);
		const bool playing = AudioEngine::IsPlaying(m_Voice);
		const float progress = playing && w.Seconds > 0.0f ? AudioEngine::GetTime(m_Voice) / w.Seconds : 0.0f;
		if (!w.Columns.empty()) {
			const int columns = std::max(1, static_cast<int>(width / 2.0f));
			for (int i = 0; i < columns; i++) {
				const glm::vec2 c = w.Columns[static_cast<size_t>(i) * w.Columns.size() / columns];
				const float x = p.x + i * 2.0f, t = static_cast<float>(i) / columns;
				const float y0 = mid - c.y * (height * 0.46f), y1 = mid - c.x * (height * 0.46f);
				dl->AddLine(ImVec2(x, y0), ImVec2(x, std::max(y1, y0 + 1.0f)), ImGui::ColorConvertFloat4ToU32(playing && t < progress ? tint : ImVec4(tint.x, tint.y, tint.z, 0.45f)), 1.4f);
			}
		}
		else {
			const char* text = w.Failed ? "This file cannot be decoded" : "Reading...";
			dl->AddText(ImVec2(p.x + 12.0f, mid - 8.0f), ImGui::GetColorU32(ImGuiCol_TextDisabled), text);
		}
		if (playing) dl->AddLine(ImVec2(p.x + width * progress, p.y), ImVec2(p.x + width * progress, p.y + height), IM_COL32(255, 255, 255, 220), 1.5f);
		ImGui::InvisibleButton("##wave", ImVec2(width, height));
		if (ImGui::IsItemActive() && playing && w.Seconds > 0.0f)
			AudioEngine::Seek(m_Voice, std::clamp((ImGui::GetIO().MousePos.x - p.x) / width, 0.0f, 0.999f) * w.Seconds);
		ImGui::TextDisabled("%s   %s", file.filename().string().c_str(), w.Info.c_str());
	}

	void AudioEditorPanel::OnImGuiRender() {
		if (!m_Open || !m_Asset) return;
		ImGui::SetNextWindowSize(ImVec2(640.0f, 720.0f), ImGuiCond_FirstUseEver);
		if (m_Focus > 0) { ImGui::SetNextWindowFocus(); m_Focus--; }
		const std::string title = "Audio - " + m_Asset->Name + (m_Dirty ? " *" : "") + "###AudioEditor";
		bool open = true;
		UndoDocuments::TrackAudio(m_Asset, [this] {
			if (m_IsAsset) m_Asset->Save();
			m_Dirty = false;
		});
		if (ImGui::Begin(title.c_str(), &open)) {
			Shortcuts::ActivateIfFocused(ShortcutScope::AudioEditor);
			if (Shortcuts::Pressed("AudioEditor.Save") && m_IsAsset) { m_Asset->Save(); m_Dirty = false; }
			const bool playing = AudioEngine::IsPlaying(m_Voice);
			if (UI::Button(playing ? "Stop" : "Play", UI::ButtonVariant::Primary, UI::ButtonSize::Medium, UI::Size(90.0f, 0.0f))) {
				if (playing) AudioEngine::Stop(m_Voice, 0.02f);
				else {
					AudioEngine::StopPreviews();
					AudioPlayParams params;
					params.Preview = true;
					m_Voice = AudioEngine::Play(m_Asset, params);
					// Show the clip that was picked
					for (int i = 0; i < static_cast<int>(m_Asset->Clips.size()); i++)
						if (m_Asset->Clips.size() == 1) m_Selected = i;
				}
			}
			ImGui::SameLine();
			if (m_IsAsset) {
				if (ImGui::Button("Save")) { m_Asset->Save(); m_Dirty = false; }
			}
			else if (ImGui::Button("Create audio asset from this file")) {
				const auto created = CreateFromFiles({ m_Path });
				if (!created.empty()) Open(created);
			}
			ImGui::Spacing();
			m_Selected = std::clamp(m_Selected, 0, std::max(0, static_cast<int>(m_Asset->Clips.size()) - 1));
			if (!m_Asset->Clips.empty() && !m_Asset->Nodes) DrawWave(AudioAsset::Resolve(m_Asset->Clips[m_Selected].Path), 130.0f);
			if (m_IsAsset) DrawProperties();
		}
		ImGui::End();
		if (!open) {
			AudioEngine::StopPreviews();
			if (m_Dirty && m_IsAsset) m_Asset->Save();
			m_Dirty = false;
			m_Open = false;
		}
	}

	bool AudioEditorPanel::DrawClips() {
		using namespace UI;
		AudioAsset& a = *m_Asset;
		bool changed = false;
		// Sorted by surface, the name of the file usually says which one
		auto addClip = [&a](const std::string& path) {
			a.Clips.push_back({ AudioAsset::MakeRelative(path), 1.0f, 1.0f });
			if (a.SwitchGroup == Footsteps::kSwitch) a.Clips.back().Switch = Footsteps::GuessSurface(std::filesystem::path(path).stem().string());
		};

		ComponentDrawer::DrawSectionHeader("", "Clips");
		int remove = -1;
		for (int i = 0; i < static_cast<int>(a.Clips.size()); i++) {
			ImGui::PushID(i);
			const float w = ImGui::GetContentRegionAvail().x;
			const float extra = a.SwitchGroup.empty() ? 0.0f : 110.0f;
			if (ImGui::Selectable(std::filesystem::path(a.Clips[i].Path).filename().string().c_str(), m_Selected == i, ImGuiSelectableFlags_AllowOverlap, ImVec2(w - 250.0f - extra, 0.0f))) m_Selected = i;
			if (!a.SwitchGroup.empty()) {
				ImGui::SameLine(w - 240.0f - extra);
				if (a.SwitchGroup == Footsteps::kSwitch) changed |= SurfaceField("##sw", a.Clips[i].Switch, "Any other", 100.0f);
				else {
					ImGui::SetNextItemWidth(100.0f);
					char sw[64];
					strncpy_s(sw, a.Clips[i].Switch.c_str(), sizeof(sw) - 1);
					if (ImGui::InputTextWithHint("##sw", "any switch", sw, sizeof(sw))) { a.Clips[i].Switch = sw; changed = true; }
				}
				if (ImGui::IsItemHovered()) ImGui::SetTooltip("Played when the switch '%s' has this value (empty: when no clip has it)", a.SwitchGroup.c_str());
			}
			ImGui::SameLine(w - 240.0f);
			ImGui::SetNextItemWidth(100.0f);
			changed |= ImGui::DragFloat("##v", &a.Clips[i].Volume, 0.01f, 0.0f, 4.0f, "volume %.2f");
			ImGui::SameLine();
			ImGui::SetNextItemWidth(100.0f);
			changed |= ImGui::DragFloat("##w", &a.Clips[i].Weight, 0.01f, 0.0f, 100.0f, "chance %.2f");
			ImGui::SameLine();
			if (ImGui::SmallButton("x")) remove = i;
			ImGui::PopID();
		}
		if (remove >= 0) { a.Clips.erase(a.Clips.begin() + remove); changed = true; }
		if (ImGui::Button("+ Add files...")) {
			for (const std::string& f : FileDialogs::OpenFiles("Audio\0*.wav;*.mp3;*.flac;*.ogg;*.oga;*.opus;*.aif;*.aiff;*.aifc;*.au;*.snd;*.aac;*.m4a;*.mp4;*.wma;*.ac3;*.3gp;*.webm\0All files\0*.*\0", "Add sounds")) {
				addClip(f);
				changed = true;
			}
		}
		ImGui::SameLine();
		ImGui::TextDisabled("or drop them here");
		if (a.SwitchGroup.empty()) {
			ImGui::SameLine();
			if (ImGui::Button("By Surface")) {
				a.SwitchGroup = Footsteps::kSwitch;
				for (auto& clip : a.Clips) if (clip.Switch.empty()) clip.Switch = Footsteps::GuessSurface(std::filesystem::path(clip.Path).stem().string());
				changed = true;
			}
			ImGui::SetItemTooltip("For footsteps: each clip belongs to a surface (grass, wood...), taken from the name of its file when it says it.\nThe Footsteps component plays the ones of what is under the foot");
		}
		ImGui::SetCursorPosY(ImGui::GetCursorPosY());
		if (ImGui::BeginDragDropTargetCustom(ImRect(ImGui::GetWindowPos(), ImVec2(ImGui::GetWindowPos().x + ImGui::GetWindowSize().x, ImGui::GetItemRectMax().y + 4.0f)), ImGui::GetID("##clipdrop"))) {
			if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("CONTENT_BROWSER_ITEM")) {
				const auto* data = static_cast<const ContentBrowserPayload*>(payload->Data);
				if (AudioAsset::IsAudioFile(data->Extension)) { addClip(data->FilePath); changed = true; }
			}
			ImGui::EndDragDropTarget();
		}
		if (a.Clips.size() > 1) {
			int mode = static_cast<int>(a.Mode);
			if (PropertyDropdown("Order", mode, std::vector<std::string>{ "Random", "Shuffle (no repeats)", "Sequence" })) { a.Mode = static_cast<AudioAsset::PlayMode>(mode); changed = true; }
			changed |= PropertyText("Switch group", a.SwitchGroup);
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("Each clip can belong to a value of this switch (\"Surface\": Grass, Stone...).\nSet it per entity with Set Audio Switch, or for everyone with a state of that name");
		}
		if (!a.Clips.empty()) {
			if (UI::Button("Make it a graph")) SoundGraphPanel::Open(m_Path);
			ImGui::SetItemTooltip("The same sound made with nodes, to go further: one after another, layers by distance, numbers of the game...");
		}
		return changed;
	}

	bool AudioEditorPanel::DrawModulations() {
		using namespace UI;
		AudioAsset& a = *m_Asset;
		bool changed = false;
		ComponentDrawer::DrawSectionHeader("", "Game parameters");
		int removeMod = -1;
		for (int i = 0; i < static_cast<int>(a.Modulations.size()); i++) {
			AudioAsset::Modulation& m = a.Modulations[i];
			ImGui::PushID(1000 + i);
			ImGui::SetNextItemWidth(110.0f);
			char name[64];
			strncpy_s(name, m.Parameter.c_str(), sizeof(name) - 1);
			if (ImGui::InputTextWithHint("##p", "parameter", name, sizeof(name))) { m.Parameter = name; changed = true; }
			ImGui::SameLine();
			ImGui::SetNextItemWidth(80.0f);
			int what = static_cast<int>(m.What);
			if (ImGui::Combo("##t", &what, "Volume\0Pitch\0")) { m.What = static_cast<AudioAsset::Modulation::Target>(what); changed = true; }
			ImGui::SameLine();
			ImGui::SetNextItemWidth(130.0f);
			changed |= ImGui::DragFloatRange2("##in", &m.InMin, &m.InMax, 0.01f, -10000.0f, 10000.0f, "in %.2f", "%.2f");
			ImGui::SameLine();
			ImGui::SetNextItemWidth(130.0f);
			changed |= ImGui::DragFloatRange2("##out", &m.OutMin, &m.OutMax, 0.01f, 0.0f, 16.0f, "x %.2f", "%.2f");
			ImGui::SameLine();
			ImGui::TextDisabled("now x%.2f", m.Map(AudioEngine::GetParameter(m.Parameter)));
			ImGui::SameLine();
			if (ImGui::SmallButton("x")) removeMod = i;
			ImGui::PopID();
		}
		if (removeMod >= 0) { a.Modulations.erase(a.Modulations.begin() + removeMod); changed = true; }
		if (ImGui::Button("+ Parameter")) { a.Modulations.push_back({ "RPM", AudioAsset::Modulation::Target::Pitch, 0.0f, 1.0f, 1.0f, 2.0f }); changed = true; }
		ImGui::SameLine();
		ImGui::TextDisabled("scales volume or pitch: the entity's parameter, else the global one");
		return changed;
	}

	void AudioEditorPanel::DrawProperties() {
		using namespace UI;
		AudioAsset& a = *m_Asset;
		bool changed = false;
		ImGui::BeginChild("##audioprops");

		// ---- What plays ----
		if (a.Nodes) {
			ComponentDrawer::DrawSectionHeader("", "Sound graph");
			const auto program = a.GetProgram();
			ImGui::TextDisabled("%d files, %d nodes", static_cast<int>(program->Files.size()), static_cast<int>(program->Ops.size()));
			if (UI::Button("Open the graph", UI::ButtonVariant::Primary)) SoundGraphPanel::Open(m_Path);
			ImGui::SameLine();
			if (UI::Button("Back to a list of clips")) { a.Nodes.reset(); changed = true; }
			ImGui::SetItemTooltip("Without the graph. Ctrl+Z brings it back");
		}
		else {
			changed |= DrawClips();
			changed |= DrawModulations();
		}

		// ---- Playback ----
		ComponentDrawer::DrawSectionHeader("", "Playback");
		const auto buses = AudioEngine::GetBusNames();
		int bus = 0;
		for (int i = 0; i < static_cast<int>(buses.size()); i++) if (buses[i] == a.Bus) bus = i;
		if (PropertyDropdown("Bus", bus, buses)) { a.Bus = buses[bus]; changed = true; }
		changed |= PropertySlider("Volume", a.Volume, 0.0f, 2.0f);
		changed |= PropertySlider("Volume variation", a.VolumeRandom, 0.0f, 1.0f, "+- %.2f");
		changed |= PropertySlider("Pitch", a.Pitch, 0.1f, 3.0f);
		changed |= PropertySlider("Pitch variation", a.PitchRandom, 0.0f, 1.0f, "+- %.2f");
		changed |= PropertyCheckbox("Loop", a.Loop);
		changed |= PropertyCheckbox("Stream", a.Stream, "Read from disk while it plays: music and long ambiences (WAV, MP3, FLAC, OGG)");
		changed |= PropertyFloat("Delay", a.Delay, 0.01f, 0.0f, 60.0f, "Seconds before it starts");
		changed |= PropertyFloat("Fade in", a.FadeIn, 0.01f, 0.0f, 60.0f);
		changed |= PropertyFloat("Fade out", a.FadeOut, 0.01f, 0.0f, 60.0f);
		float value = static_cast<float>(a.MaxInstances);
		if (PropertyFloat("Max at once", value, 0.1f, 1.0f, 256.0f, "The oldest one stops when there are more")) { a.MaxInstances = std::max(1, static_cast<int>(value)); changed = true; }
		value = static_cast<float>(a.Priority);
		if (PropertyFloat("Priority", value, 1.0f, 0.0f, 255.0f, "Low ones stop first when every voice is in use")) { a.Priority = static_cast<int>(value); changed = true; }

		// ---- 3D ----
		ComponentDrawer::DrawSectionHeader("", "3D");
		AudioSpatial& s = a.Spatial;
		changed |= PropertyCheckbox("Spatial", s.Enabled, "Heard from a place of the scene");
		if (s.Enabled) changed |= SharedAttenuation(a.Attenuation, s);
		ImGui::EndChild();
		if (changed) m_Dirty = true;
		if (m_Dirty && !ImGui::IsAnyItemActive() && changed) { m_Asset->Save(); m_Dirty = false; AudioAsset::GetOrLoad(m_Path); }
	}

}
