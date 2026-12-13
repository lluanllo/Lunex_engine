#include "stpch.h"
#include "Panels/Properties/Inspectors.h"

#include "UI/LunexUI.h"
#include "UI/Components/ComponentDrawer.h"
#include "UI/Controls/PropertyFields.h"
#include "UI/Graph/MaterialSurfaceUI.h"
#include "UI/Graph/NodeWidgets.h"
#include "Panels/ContentBrowser/ContentBrowserPayload.h"
#include "Panels/AnimationEditorPanel.h"
#include "Panels/BlueprintEditorPanel.h"
#include "Panels/AudioEditorPanel.h"
#include "Scripting/ScriptingEngine.h"
#include "Scripting/ScriptBuild.h"
#include "Scripting/ScriptReflection.h"
#include "Assets/Materials/MaterialRegistry.h"
#include "Assets/Animation/AnimationAsset.h"
#include "Assets/Mesh/MeshAsset.h"
#include "Project/ProjectManager.h"
#include "Project/Project.h"
#include "Scene/Components.h"
#include "Audio/AudioEngine.h"

#include <glm/gtc/type_ptr.hpp>
#include <imgui.h>

#include <algorithm>
#include <filesystem>

// Audio source, listener and reverb zone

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
	}

	void DrawAudioSource(Entity entity, InspectorContext&) {
		using namespace UI;
		ComponentDrawer::Draw<AudioSourceComponent>("Audio Source", entity, [](auto& c) {
			// Source: asset, file or event
			BeginPropertyRow("Source", "Audio asset (.luaudio), audio file, or event name");
			const float h = ImGui::GetFrameHeight();
			char buffer[260];
			strncpy_s(buffer, c.Source.c_str(), sizeof(buffer) - 1);
			ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - h - 4.0f);
			if (ImGui::InputTextWithHint("##source", "Drop a sound, or an event name", buffer, sizeof(buffer))) c.Source = buffer;
			if (ImGui::BeginDragDropTarget()) {
				if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("CONTENT_BROWSER_ITEM")) {
					const auto* data = static_cast<const ContentBrowserPayload*>(payload->Data);
					if (std::string(data->Extension) == ".luaudio" || AudioAsset::IsAudioFile(data->Extension)) c.Source = AudioAsset::MakeRelative(data->FilePath);
					else LNX_LOG_WARN("{0} is not a sound", data->FilePath);
				}
				ImGui::EndDragDropTarget();
			}
			ImGui::SameLine(0.0f, 4.0f);
			if (ImGui::Button("v##sources", ImVec2(h, h))) ImGui::OpenPopup("##sourcelist");
			if (ImGui::BeginPopup("##sourcelist")) {
				const auto events = AudioEngine::GetEventNames();
				if (events.empty()) ImGui::TextDisabled("No audio assets in the project");
				for (const std::string& name : events)
					if (ImGui::MenuItem(name.c_str())) c.Source = AudioAsset::MakeRelative(AudioEngine::FindEvent(name));
				ImGui::EndPopup();
			}
			EndPropertyRow();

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
			PropertyCheckbox("Override asset", c.Override, "Use the values below instead of the ones in the audio asset (plain files are 2D and play once by default)");
			if (c.Override) {
				BusRow(c.Bus);
				PropertyCheckbox("Loop", c.Loop);
				PropertyCheckbox("Spatial", c.Spatial, "Heard from the place of the entity");
				if (c.Spatial) {
					PropertyDropdown("Attenuation", c.Rolloff, std::vector<std::string>{ "Inverse (natural)", "Linear", "Exponential", "None" });
					PropertyFloat("Min Distance", c.MinDistance, 0.05f, 0.01f, 10000.0f, "Full volume up to here");
					PropertyFloat("Max Distance", c.MaxDistance, 0.2f, 0.1f, 100000.0f, "Not heard past here");
					PropertySlider("Rolloff", c.RolloffFactor, 0.0f, 4.0f);
					PropertySlider("Doppler", c.Doppler, 0.0f, 3.0f);
					PropertySlider("Cone Inner", c.ConeInner, 0.0f, 360.0f, "%.0f deg");
					PropertySlider("Cone Outer", c.ConeOuter, 0.0f, 360.0f, "%.0f deg");
					if (c.ConeInner < 360.0f) PropertySlider("Outside Cone", c.ConeOuterGain, 0.0f, 1.0f);
					PropertyCheckbox("Occlusion", c.Occlusion, "Muffled when there are colliders in between");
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

	void DrawAudioReverbZone(Entity entity, InspectorContext&) {
		using namespace UI;
		ComponentDrawer::Draw<AudioReverbZoneComponent>("Audio Reverb Zone", entity, [](auto& c) {
			static const char* presets[] = { "Presets...", "Small room", "Hall", "Cave", "Cathedral", "Bathroom", "Forest" };
			static const float values[][3] = { { 0, 0, 0 }, { 0.25f, 0.35f, 0.6f }, { 0.4f, 0.75f, 0.45f }, { 0.65f, 0.88f, 0.25f }, { 0.7f, 0.97f, 0.35f }, { 0.5f, 0.45f, 0.1f }, { 0.12f, 0.6f, 0.9f } };
			int preset = 0;
			if (PropertyDropdown("Preset", preset, presets, 7) && preset > 0) { c.Wet = values[preset][0]; c.Room = values[preset][1]; c.Damp = values[preset][2]; }
			BusRow(c.Bus);
			PropertyFloat("Radius", c.Radius, 0.1f, 0.1f, 10000.0f);
			PropertyFloat("Falloff", c.Falloff, 0.1f, 0.0f, 10000.0f, "Distance outside the radius where it fades");
			PropertySlider("Wet", c.Wet, 0.0f, 1.0f);
			PropertySlider("Room", c.Room, 0.0f, 1.0f);
			PropertySlider("Damping", c.Damp, 0.0f, 1.0f);
		});
	}


}
