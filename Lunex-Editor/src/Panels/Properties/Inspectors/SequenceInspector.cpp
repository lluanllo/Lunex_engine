#include "stpch.h"
#include "Panels/Properties/Inspectors.h"

#include "Cinematics/SequencePlayer.h"
#include "Input/Gamepad.h"
#include "Input/KeyNames.h"
#include "Panels/BehaviorTreePanel.h"
#include "Panels/Sequencer/SequencerPanel.h"
#include "Project/Project.h"
#include "Scene/Components.h"
#include "Scene/Systems/SequenceSystem.h"
#include "UI/Components/ComponentDrawer.h"
#include "UI/Controls/PropertyFields.h"
#include "UI/LunexUI.h"

#include <imgui.h>

// Sequence: its file, how it plays, how it is skipped and who takes each part

namespace Lunex::Inspectors {

	void DrawSequence(Entity entity, InspectorContext& context) {
		using namespace UI;
		(void)context;
		ComponentDrawer::Draw<SequenceComponent>("Sequence", entity, [entity](auto& c) mutable {
			ComponentDrawer::BeginIndent();
			PropertyAssetPath("Sequence", c.Sequence, { Cinematics::SequenceExtension });
			const auto sequence = c.Sequence.empty() ? nullptr : Cinematics::Sequence::GetOrLoad(Project::ResolveAssetPath(c.Sequence));
			if (sequence) {
				if (ButtonBlock("Open Sequencer", ButtonVariant::Primary)) SequencerPanel::Open(sequence->Path, entity);
			}
			else {
				TextWrapped(c.Sequence.empty() ? "A cinematic: cameras, animations, sounds and subtitles along a time line." : "There is no such file.", TextVariant::Muted);
				if (ButtonBlock("Create Sequence", ButtonVariant::Primary)) {
					const std::filesystem::path folder = Project::GetActive() ? Project::GetActiveAssetDirectory() / "Cinematics" : std::filesystem::path("Cinematics");
					std::string name = entity.GetName();
					for (char& ch : name) if (!std::isalnum(static_cast<unsigned char>(ch)) && ch != '_' && ch != '-') ch = '_';
					const auto path = SequencerPanel::CreateIn(folder, name.empty() ? "Cinematic" : name);
					if (!path.empty()) { c.Sequence = BehaviorTreePanel::Stored(path); SequencerPanel::Open(path, entity); }
				}
			}
			PropertyCheckbox("Play On Start", c.PlayOnStart, "Off: a script, a blueprint or nobody plays it");
			PropertyCheckbox("Loop", c.Loop);
			PropertyFloat("Speed", c.Speed, 0.01f, -10.0f, 10.0f, "Negative: backwards");
			PropertyCheckbox("Restore At End", c.RestoreAtEnd, "Everything it animated goes back to how it was before. Off: it stays as the last frame leaves it (the camera, the sounds and the screen are given back always)");
			PropertyCheckbox("Destroy At End", c.DestroyAtEnd, "This entity goes away when it ends");

			const auto pick = [](const char* label, std::string& value, const std::vector<std::string>& all, const char* tip) {
				BeginPropertyRow(label, tip);
				ImGui::SetNextItemWidth(-FLT_MIN);
				if (ImGui::BeginCombo((std::string("##") + label).c_str(), value.empty() ? "None" : value.c_str())) {
					if (ImGui::Selectable("None", value.empty())) value.clear();
					for (const std::string& name : all) if (ImGui::Selectable(name.c_str(), name == value)) value = name;
					ImGui::EndCombo();
				}
				EndPropertyRow();
			};
			pick("Skip Key", c.SkipKey, KeyNames::All(), "The player goes to the end with it. None: it cannot be skipped");
			pick("Skip Button", c.SkipButton, Gamepad::ButtonNames(), "The same, with a gamepad");
			if (SequenceSystem::IsPlaying(entity)) {
				const auto* player = SequenceSystem::Of(entity);
				TextColored(Colors::Success(), "  Playing: %.1f of %.1f s", player->Frame() / player->Get()->FrameRate, player->Get()->Seconds());
			}
			ComponentDrawer::EndIndent();

			if (!sequence || sequence->Bindings.empty()) return;
			ComponentDrawer::DrawSectionHeader("", "Entities");
			ComponentDrawer::BeginIndent();
			for (const auto& binding : sequence->Bindings) {
				const auto it = c.Bindings.find(binding.Name);
				uint64_t id = it != c.Bindings.end() ? it->second : 0;
				if (PropertyEntity(binding.Name.c_str(), entity.GetScene(), id, "The one of the sequence", false)) {
					if (id) c.Bindings[binding.Name] = id;
					else c.Bindings.erase(binding.Name);
				}
			}
			ComponentDrawer::EndIndent();
		});
	}

}
