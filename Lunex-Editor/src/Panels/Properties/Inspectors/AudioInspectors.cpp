#include "stpch.h"
#include "Panels/Properties/Inspectors.h"
#include "UI/Controls/PickerMenu.h"

#include "UI/LunexUI.h"
#include "UI/Components/ComponentDrawer.h"
#include "UI/Controls/AttenuationEditor.h"
#include "UI/Controls/PropertyFields.h"
#include "UI/Graph/MaterialSurfaceUI.h"
#include "UI/Graph/NodeWidgets.h"
#include "Panels/ContentBrowser/ContentBrowserPayload.h"
#include "Panels/AnimationEditorPanel.h"
#include "Panels/BlueprintEditorPanel.h"
#include "Panels/AudioEditorPanel.h"
#include "Panels/MusicEditorPanel.h"
#include "Scripting/ScriptingEngine.h"
#include "Scripting/ScriptBuild.h"
#include "Scripting/ScriptReflection.h"
#include "Assets/Materials/MaterialRegistry.h"
#include "Assets/Animation/AnimationAsset.h"
#include "Assets/Mesh/MeshAsset.h"
#include "Project/ProjectManager.h"
#include "Project/Project.h"
#include "Scene/Components.h"
#include "Scene/Scene.h"
#include "Scene/Systems/AudioSystem.h"
#include "Audio/AudioEngine.h"
#include "Audio/AudioMusic.h"
#include "Audio/SoundGraph.h"

#include <glm/gtc/type_ptr.hpp>
#include <imgui.h>

#include <algorithm>
#include <filesystem>

// Audio source, listener, reverb zone and music

namespace Lunex::Inspectors {

	namespace {
		// Mixer bus of a source or a zone
		void BusRow(std::string& bus) {
			using namespace UI;
			const auto buses = AudioEngine::GetBusNames();
			int index = 0;
			for (int i = 0; i < static_cast<int>(buses.size()); i++) if (buses[i] == bus) index = i;
			if (PropertyDropdown("Bus", index, buses)) bus = buses[index];
		}

		// A sound: dropped, picked from the assets of the project or typed
		void SourceRow(const char* label, std::string& source) {
			using namespace UI;
			BeginPropertyRow(label, "Audio asset (.luaudio), audio file, or event name");
			const float h = ImGui::GetFrameHeight();
			char buffer[260];
			strncpy_s(buffer, source.c_str(), sizeof(buffer) - 1);
			ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - h - 4.0f);
			if (ImGui::InputTextWithHint("##source", "Drop a sound, or an event name", buffer, sizeof(buffer))) source = buffer;
			if (ImGui::BeginDragDropTarget()) {
				if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("CONTENT_BROWSER_ITEM")) {
					const auto* data = static_cast<const ContentBrowserPayload*>(payload->Data);
					if (std::string(data->Extension) == ".luaudio" || AudioAsset::IsAudioFile(data->Extension)) source = AudioAsset::MakeRelative(data->FilePath);
					else LNX_LOG_WARN("{0} is not a sound", data->FilePath);
				}
				ImGui::EndDragDropTarget();
			}
			ImGui::SameLine(0.0f, 4.0f);
			if (ImGui::Button("v##sources", ImVec2(h, h))) ImGui::OpenPopup("##sourcelist");
			if (PickerMenu::Begin("##sourcelist")) {
				static std::vector<std::pair<std::string, std::string>> s_Events;   // name and file, read when the popup opens
				if (ImGui::IsWindowAppearing()) {
					s_Events.clear();
					for (const std::string& name : AudioEngine::GetEventNames()) s_Events.emplace_back(name, AudioAsset::MakeRelative(AudioEngine::FindEvent(name)));
				}
				if (s_Events.empty()) ImGui::TextDisabled("No audio assets in the project");
				else {
					std::vector<PickerItem> items;
					for (const auto& [name, file] : s_Events)
						items.push_back({ "Sounds", name, file, Icon::AssetAudio, IM_COL32(150, 190, 255, 255), [&source, &file] { source = file; } });
					PickerMenu::Draw("AudioSource", "Which sound?", items);
				}
				PickerMenu::End();
			}
			EndPropertyRow();
		}
	}

	void DrawAudioSource(Entity entity, InspectorContext&) {
		using namespace UI;
		const glm::vec3 place = entity.HasComponent<TransformComponent>() ? glm::vec3(entity.GetScene()->GetWorldTransform(entity)[3]) : glm::vec3(0.0f);
		ComponentDrawer::Draw<AudioSourceComponent>("Audio Source", entity, [place](auto& c) {
			// Source: asset, file or event
			SourceRow("Source", c.Source);

			const auto file = AudioAsset::Resolve(c.Source);
			std::error_code ec;
			const bool exists = !c.Source.empty() && file.has_extension() && std::filesystem::exists(file, ec);
			static AudioVoice s_Preview = 0;
			const bool playing = AudioEngine::IsPlaying(s_Preview);
			if (Button(playing ? "Stop" : "Play", ButtonVariant::Primary, ButtonSize::Small, Size(70, 22))) {
				if (playing) AudioEngine::Stop(s_Preview, 0.05f);
				else {
					AudioPlayParams p;
					p.Preview = true;
					p.Volume = c.Volume;
					p.Pitch = c.Pitch;
					s_Preview = AudioEngine::Play(c.Source, p);
				}
			}
			if (exists) {
				SameLine();
				if (Button("Edit", ButtonVariant::Default, ButtonSize::Small, Size(60, 22))) if (auto* editor = AudioEditorPanel::Get()) editor->Open(file);
				if (file.extension() != ".luaudio") {
					SameLine();
					if (Button("Make asset", ButtonVariant::Default, ButtonSize::Small, Size(96, 22))) {
						const auto created = AudioEditorPanel::CreateFromFiles({ file });
						if (!created.empty()) c.Source = AudioAsset::MakeRelative(created);
					}
					if (ImGui::IsItemHovered()) ImGui::SetTooltip("Audio asset from this file: variations, bus, loop, 3D...");
				}
			}

			PropertyCheckbox("Play On Start", c.PlayOnStart);
			PropertySlider("Volume", c.Volume, 0.0f, 2.0f);
			PropertySlider("Pitch", c.Pitch, 0.1f, 3.0f);
			PropertyCheckbox("Mute", c.Mute);

			ComponentDrawer::DrawSectionHeader("", "Own settings");
			bool own = c.Override;
			if (PropertyCheckbox("Override asset", own, "Use the values below instead of the ones in the audio asset (plain files are 2D and play once by default)")) {
				if (own) AudioSystem::TakeOwnSettings(c);
				else c.Override = false;
			}
			if (c.Override) {
				BusRow(c.Bus);
				PropertyCheckbox("Loop", c.Loop);
				PropertyCheckbox("Spatial", c.Spatial, "Heard from the place of the entity");
				if (c.Spatial) {
					AudioSpatial spatial = AudioSystem::SpatialOf(c);
					const bool sounding = c.Voice.ID && AudioEngine::IsPlaying(c.Voice.ID);
					const float listener = sounding ? glm::length(AudioEngine::GetListenerPosition() - place) : -1.0f;
					if (AttenuationEditor(spatial, listener)) AudioSystem::SetSpatial(c, spatial);
				}
			}
		});
	}

	void DrawAudioListener(Entity entity, InspectorContext&) {
		using namespace UI;
		ComponentDrawer::Draw<AudioListenerComponent>("Audio Listener", entity, [](auto& c) {
			PropertyCheckbox("Active", c.Active, "Without a listener the game is heard from the primary camera");
		});
	}

	void DrawFootsteps(Entity entity, InspectorContext&) {
		using namespace UI;
		ComponentDrawer::Draw<FootstepsComponent>("Footsteps", entity, [&](FootstepsComponent& c) {
			SourceRow("Sound", c.Sound);
			const auto file = AudioAsset::Resolve(c.Sound);
			std::error_code ec;
			const Ref<AudioAsset> asset = !c.Sound.empty() && file.has_extension() && std::filesystem::exists(file, ec) ? AudioAsset::GetOrLoad(file) : nullptr;
			if (asset) {
				// Each surface it has clips for, to hear it
				std::vector<std::string> surfaces;
				if (asset->SwitchGroup == Footsteps::kSwitch)
					for (const auto& clip : asset->Clips)
						if (std::find(surfaces.begin(), surfaces.end(), clip.Switch) == surfaces.end()) surfaces.push_back(clip.Switch);
				if (const auto program = asset->GetProgram()) {
					surfaces.clear();
					for (const Sound::Op& op : program->Ops) if (op.What == Sound::Op::Kind::Switch && op.Text == Footsteps::kSwitch) surfaces = op.Cases;
				}
				if (surfaces.empty()) surfaces.push_back("");
				float used = 0.0f;
				const float avail = ImGui::GetContentRegionAvail().x;
				for (const std::string& surface : surfaces) {
					const std::string label = surface.empty() ? (surfaces.size() > 1 ? "Any other" : "Listen") : surface;
					const float w = ImGui::CalcTextSize(label.c_str()).x + 16.0f;
					if (used > 0.0f && used + 4.0f + w <= avail) ImGui::SameLine(0.0f, 4.0f);
					else used = 0.0f;
					used += (used > 0.0f ? 4.0f : 0.0f) + w;
					if (Button(label + "##listen", ButtonVariant::Default, ButtonSize::Small, Size(w, 22))) {
						AudioPlayParams p;
						p.Preview = true;
						p.Volume = c.Volume;
						p.Switch = surface;
						AudioEngine::Play(asset, p);
					}
				}
				if (file.extension() == ".luaudio" && Button("Edit its clips", ButtonVariant::Default, ButtonSize::Small, Size(110, 22)))
					if (auto* editor = AudioEditorPanel::Get()) editor->Open(file);
				if (asset->SwitchGroup != Footsteps::kSwitch) TextWrapped("The same on every surface: in its audio asset, press By Surface to sort the clips", TextVariant::Muted);
			}
			else if (!c.Sound.empty() && file.has_extension()) TextWrapped("There is no such file in the project", TextVariant::Warning);
			else if (c.Sound.empty()) TextWrapped("An audio asset with clips for each surface, or any sound", TextVariant::Muted);

			PropertySlider("Volume", c.Volume, 0.0f, 2.0f);
			PropertyFloat("Loud From", c.LoudSpeed, 0.1f, 0.1f, 50.0f, "Speed (m/s) of the full volume: slower is quieter");
			PropertyEnum("Steps From", c.From, { "Automatic", "Animation events", "Feet of the skeleton", "Distance walked" },
				"Automatic: the events of the animation named step or foot; without them, the feet of the skeleton; without a skeleton, the distance");
			if (c.From == Footsteps::Source::Automatic || c.From == Footsteps::Source::Distance)
				PropertyFloat("Step Length", c.StepLength, 0.01f, 0.05f, 10.0f, "Meters of a step when walking, for the steps by distance");
			PropertyCheckbox("Landing", c.Landing, "A louder one after a jump or a fall");
			if (c.Run.Known) TextStyled(std::to_string(c.Run.Steps) + " steps, the last on " + (c.Run.Surface.empty() ? "a material without a surface (Sounds Like)" : c.Run.Surface), TextVariant::Muted);
			else TextWrapped("What it walks on needs a collider. Its surface is Sounds Like, in the material", TextVariant::Muted);
		});
	}

	void DrawAudioReverbZone(Entity entity, InspectorContext&) {
		using namespace UI;
		ComponentDrawer::Draw<AudioReverbZoneComponent>("Audio Zone", entity, [](auto& c) {
			PropertyDropdown("Shape", c.Form, std::vector<std::string>{ "Sphere", "Box" });
			if (c.Form == static_cast<int>(AudioReverbZoneComponent::Shape::Box)) {
				if (PropertyVec3("Size", c.Size, 0.1f)) c.Size = glm::max(c.Size, glm::vec3(0.1f));
			}
			else PropertyFloat("Radius", c.Radius, 0.1f, 0.1f, 10000.0f);
			PropertyFloat("Falloff", c.Falloff, 0.1f, 0.0f, 10000.0f, "Distance outside of it where it fades");
			PropertyDragInt("Priority", c.Priority, -100, 100);
			ImGui::SetItemTooltip("A higher one covers the others inside it: a house in a forest.\nZones with the same one sound together");

			ComponentDrawer::DrawSectionHeader("", "Ambience");
			SourceRow("Sound", c.Ambience);
			if (!c.Ambience.empty()) PropertySlider("Volume", c.AmbienceVolume, 0.0f, 2.0f);

			ComponentDrawer::DrawSectionHeader("", "Reverb");
			static const char* presets[] = { "Presets...", "Small room", "Hall", "Cave", "Cathedral", "Bathroom", "Forest" };
			static const float values[][3] = { { 0, 0, 0 }, { 0.25f, 0.35f, 0.6f }, { 0.4f, 0.75f, 0.45f }, { 0.65f, 0.88f, 0.25f }, { 0.7f, 0.97f, 0.35f }, { 0.5f, 0.45f, 0.1f }, { 0.12f, 0.6f, 0.9f } };
			int preset = 0;
			if (PropertyDropdown("Preset", preset, presets, 7) && preset > 0) { c.Wet = values[preset][0]; c.Room = values[preset][1]; c.Damp = values[preset][2]; }
			BusRow(c.Bus);
			PropertySlider("Wet", c.Wet, 0.0f, 1.0f);
			PropertySlider("Room", c.Room, 0.0f, 1.0f);
			PropertySlider("Damping", c.Damp, 0.0f, 1.0f);
		});
	}


	void DrawAudioParameter(Entity entity, InspectorContext&) {
		using namespace UI;
		const bool auditioned = entity.GetScene()->GetMode() == SceneMode::Edit;
		ComponentDrawer::Draw<AudioParameterComponent>("Audio Parameter", entity, [&](auto& c) {
			using From = AudioParameterComponent::Source;
			PropertyText("Parameter", c.Parameter);
			ImGui::SetItemTooltip("Layers of music, modulations of sounds and the mixer follow it by this name");
			const From before = c.From;
			PropertyEnum("Moved By", c.From, { "Who knows about it", "Distance to the listener", "Its speed", "Hour of the day" },
				"Who knows about it: the entities with Perception that see, hear or remember this one. On the player, it is the combat");
			if (c.From != before) {
				static constexpr float kRanges[][2] = { { 0.0f, 3.0f }, { 20.0f, 3.0f }, { 0.0f, 6.0f }, { 21.0f, 6.0f } };
				c.Zero = kRanges[static_cast<int>(c.From)][0];
				c.One = kRanges[static_cast<int>(c.From)][1];
			}
			const char* unit = c.From == From::Threat ? "entities" : c.From == From::Distance ? "m" : c.From == From::Speed ? "m/s" : "h";
			if (c.From == From::Hour) {
				PropertyFloat("From", c.Zero, 0.1f, 0.0f, 24.0f, "It fades in during the hour before");
				PropertyFloat("To", c.One, 0.1f, 0.0f, 24.0f, "Can be past midnight. It fades out during the hour after");
			}
			else {
				PropertyFloat("Nothing At", c.Zero, 0.1f, 0.0f, 10000.0f, "The value that gives 0");
				PropertyFloat("All At", c.One, 0.1f, 0.0f, 10000.0f, "The value that gives 1. Lower than the other: the less, the more");
			}
			PropertyFloat("Rise", c.Rise, 0.05f, 0.0f, 120.0f, "Seconds from 0 to 1");
			PropertyFloat("Fall", c.Fall, 0.05f, 0.0f, 120.0f, "Seconds from 1 to 0: a long one keeps the tension");
			PropertyCheckbox("Whole Game", c.Global, "Else only the sounds of this entity follow it");

			char text[64];
			snprintf(text, sizeof(text), "%.2f   (%.1f %s)", c.Value, c.Raw, unit);
			BeginPropertyRow("Now");
			ImGui::ProgressBar(c.Value, ImVec2(-FLT_MIN, 0.0f), text);
			EndPropertyRow();
			if (auditioned) {
				bool testing = c.Test >= 0.0f;
				if (PropertyCheckbox("Try A Value", testing, "While the scene is heard without Play (the note of the viewport bar)")) c.Test = testing ? 1.0f : -1.0f;
				if (testing) PropertySlider("Value", c.Test, 0.0f, 1.0f);
			}
		});
	}

	void DrawMusic(Entity entity, InspectorContext&) {
		using namespace UI;
		ComponentDrawer::Draw<MusicComponent>("Music", entity, [](auto& c) {
			BeginPropertyRow("Music", "Dynamic music asset (.lumusic)");
			const float h = ImGui::GetFrameHeight();
			char buffer[260];
			strncpy_s(buffer, c.Music.c_str(), sizeof(buffer) - 1);
			ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - h * 2.0f - 8.0f);
			if (ImGui::InputTextWithHint("##music", "Drop a .lumusic", buffer, sizeof(buffer))) c.Music = buffer;
			if (ImGui::BeginDragDropTarget()) {
				if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("CONTENT_BROWSER_ITEM")) {
					const auto* data = static_cast<const ContentBrowserPayload*>(payload->Data);
					if (std::string(data->Extension) == MusicAsset::Extension) c.Music = AudioAsset::MakeRelative(data->FilePath);
					else LNX_LOG_WARN("{0} is not a music asset", data->FilePath);
				}
				ImGui::EndDragDropTarget();
			}
			const auto file = AudioAsset::Resolve(c.Music);
			Ref<MusicAsset> music = c.Music.empty() ? nullptr : MusicAsset::GetOrLoad(file);
			ImGui::SameLine(0.0f, 4.0f);
			ImGui::BeginDisabled(!music);
			if (ImGui::Button("...##openmusic", ImVec2(h * 2.0f, h))) if (auto* editor = MusicEditorPanel::Get()) editor->Open(file);
			ImGui::EndDisabled();
			if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("Open in the music editor");
			EndPropertyRow();
			if (!c.Music.empty() && !music) ImGui::TextColored(UI::Colors::Warning().ToImVec4(), "This music asset cannot be read");

			PropertyCheckbox("Play On Start", c.PlayOnStart);
			std::vector<std::string> sections = { "(state, else start)" };
			int index = 0;
			if (music) for (const MusicSection& s : music->Sections) { if (s.Name == c.Section) index = static_cast<int>(sections.size()); sections.push_back(s.Name); }
			if (PropertyDropdown("Section", index, sections)) c.Section = index == 0 ? std::string() : sections[index];
			PropertyFloat("Fade In", c.FadeIn, 0.01f, 0.0f, 60.0f);
			PropertyCheckbox("Stop On Destroy", c.StopOnDestroy, "Else the music keeps playing when the entity is destroyed");
			if (c.StopOnDestroy) PropertyFloat("Fade Out", c.FadeOut, 0.01f, 0.0f, 60.0f);

			const MusicStatus status = AudioMusic::GetStatus();
			if (status.Playing && music && status.Music == music->Name)
				ImGui::TextDisabled("Playing '%s'  bar %d  beat %d%s%s", status.Section.c_str(), status.Bar + 1, status.Beat + 1, status.Next.empty() ? "" : "  -> ", status.Next.c_str());
		});
	}

}
