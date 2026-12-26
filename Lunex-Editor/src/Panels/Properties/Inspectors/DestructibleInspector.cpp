#include "stpch.h"
#include "Panels/Properties/Inspectors.h"

#include "Scene/Components.h"
#include "Scene/Scene.h"
#include "Scene/Systems/DestructionSystem.h"
#include "UI/Components/ComponentDrawer.h"
#include "UI/Controls/PropertyFields.h"
#include "UI/LunexUI.h"

#include <imgui.h>

#include <cstdio>

// Destructible: how an object breaks

namespace Lunex::Inspectors {

	void DrawDestructible(Entity entity, InspectorContext&) {
		using namespace UI;
		ComponentDrawer::Draw<DestructibleComponent>("Destructible", entity, [entity](DestructibleComponent& c) mutable {
			const auto status = DestructionSystem::StatusOf(c);
			Scene* scene = entity.GetScene();
			const bool playing = scene->GetMode() != SceneMode::Edit;
			char text[128];
			if (!entity.HasComponent<MeshComponent>()) TextWrapped("Needs a mesh to break.", TextVariant::Warning);
			else if (!status.Ready) TextStyled("Cutting...", TextVariant::Muted);
			else {
				std::snprintf(text, sizeof(text), "%d pieces, %d links, %.0f kg - cut in %.0f ms", status.Pieces, status.Links, status.Mass, status.Milliseconds);
				TextStyled(text, TextVariant::Muted);
				if (!status.Closed) TextWrapped("The mesh has holes: some pieces may look hollow. A closed mesh breaks clean.", TextVariant::Warning);
			}
			if (playing) {
				if (Button("Break It", ButtonVariant::Primary, ButtonSize::Small))
					if (auto* system = scene->GetSystem<DestructionSystem>()) system->Shatter(entity);
				ImGui::SetItemTooltip("Cuts all its links at once");
				if (status.Broken) {
					SameLine();
					std::snprintf(text, sizeof(text), "%d in place, %d loose", status.Holding, status.Loose);
					TextStyled(text, TextVariant::Success);
				}
			}

			ComponentDrawer::DrawSectionHeader("", "Made Of");
			ComponentDrawer::BeginIndent();
			const float width = (ImGui::GetContentRegionAvail().x - 2.0f * ImGui::GetStyle().ItemSpacing.x) / 3.0f;
			for (int i = 0; i < static_cast<int>(DestructiblePreset::Count); i++) {
				const auto preset = static_cast<DestructiblePreset>(i);
				DestructibleComponent like = c;
				ApplyDestructiblePreset(like, preset);
				const bool chosen = like.Pattern == c.Pattern && like.Strength == c.Strength && like.Carries == c.Carries && like.Density == c.Density;
				if (i % 3) SameLine();
				if (chosen) ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
				if (ImGui::Button(DestructiblePresetName(preset), { width, 0.0f })) ApplyDestructiblePreset(c, preset);
				if (chosen) ImGui::PopStyleColor();
			}
			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "Pieces");
			ComponentDrawer::BeginIndent();
			if (!playing) PropertySlider("Take Apart", c.Explode, 0.0f, 1.5f, "%.2f", "Shows the pieces apart while editing. Not saved");
			PropertyInt("Pieces", c.Pieces, 1.0f, 2, 500, "How many it is cut into");
			PropertyEnum("Pattern", c.Pattern, { "Even", "Clustered", "Splinters" }, "Even: pieces alike. Clustered: small ones in places, large ones in others. Splinters: long ones along its longest side");
			PropertyInt("Seed", c.Seed, 1.0f, 0, 1000000, "Another number, other cuts");
			PropertyAssetPath("Inside Material", c.InsideMaterial, { ".lumat" });
			PropertyFloat("Inside Size", c.InsideScale, 0.01f, 0.01f, 100.0f, "Metres one repetition of its texture covers on the cut faces");
			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "Strength");
			ComponentDrawer::BeginIndent();
			PropertyFloat("Strength", c.Strength, 0.5f, 0.1f, 100000.0f, "Impulse (N s) that cuts one square metre between two pieces. A ball of 10 kg at 20 m/s hits with 200");
			PropertyFloat("Carries", c.Carries, 2.0f, 0.0f, 100000.0f, "kPa a link bears: with less left under it, the weight breaks the rest. 0: any weight");
			PropertyCheckbox("Wears Out", c.WearsOut, "Hits that break nothing add up");
			const bool moves = entity.HasComponent<Rigidbody3DComponent>() && entity.GetComponent<Rigidbody3DComponent>().Type == Rigidbody3DComponent::BodyType::Dynamic;
			if (moves) TextStyled("It moves: its body gives the mass, and nothing holds it.", TextVariant::Muted);
			else {
				PropertyEnum("Held By", c.HeldBy, { "What It Touches", "Its Bottom", "Itself" }, "What stays up when it breaks. What It Touches: pieces against the floor, a wall, anything static hold the rest. Itself: only what a hit takes out falls");
				PropertyFloat("Density", c.Density, 5.0f, 1.0f, 30000.0f, "kg per cubic metre");
			}
			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "Loose Pieces");
			ComponentDrawer::BeginIndent();
			PropertyFloat("Lifetime", c.Lifetime, 0.2f, 0.0f, 3600.0f, "Seconds a piece stays once it lies still. 0: for good");
			PropertyCheckbox("Hit Each Other", c.PiecesCollide, "Off: they only hit the rest of the world, and many more of them fit in a frame");
			PropertyAssetPath("Effect", c.Effect, { ".luprefab" });
			ImGui::SetItemTooltip("A prefab placed where it breaks: dust, sparks, a sound");
			ComponentDrawer::EndIndent();
			if (!playing) c.Inspected = true;
		});
	}

}
