#include "stpch.h"
#include "Panels/Properties/Inspectors.h"

#include "Resources/Animation/Animation.h"
#include "Resources/Mesh/Model.h"
#include "Scene/Components.h"
#include "Scene/Scene.h"
#include "Scene/Systems/SoftBodySystem.h"
#include "UI/Components/ComponentDrawer.h"
#include "UI/Controls/PropertyFields.h"
#include "UI/LunexUI.h"

#include <imgui.h>

#include <algorithm>
#include <cstdio>

// Soft Body: a mesh that gives way

namespace Lunex::Inspectors {

	namespace {
		bool SameMaterial(const SoftBodyComponent& a, const SoftBodyComponent& b) {
			return a.Stiffness == b.Stiffness && a.KeepsVolume == b.KeepsVolume && a.Damping == b.Damping && a.Dents == b.Dents && a.Density == b.Density && a.Friction == b.Friction;
		}

		void PropertyBone(Entity holder, std::string& bone) {
			const auto model = holder && holder.HasComponent<MeshComponent>() ? holder.GetComponent<MeshComponent>().MeshModel : nullptr;
			const auto skeleton = model ? model->GetSkeleton() : nullptr;
			if (!skeleton || !skeleton->GetBoneCount()) return;
			std::vector<std::string> names{ "None" };
			for (const auto& [name, index] : skeleton->BoneIndexByName) names.push_back(name);
			std::sort(names.begin() + 1, names.end());
			const auto at = std::find(names.begin() + 1, names.end(), bone);
			int selected = at == names.end() ? 0 : static_cast<int>(at - names.begin());
			if (UI::PropertyDropdown("Bone", selected, names, "The bone of its skeleton that carries it")) bone = selected ? names[static_cast<size_t>(selected)] : std::string();
		}
	}

	void DrawSoftBody(Entity entity, InspectorContext&) {
		using namespace UI;
		ComponentDrawer::Draw<SoftBodyComponent>("Soft Body", entity, [entity](SoftBodyComponent& c) mutable {
			Scene* scene = entity.GetScene();
			const auto status = SoftBodySystem::StatusOf(c);
			char text[160];
			if (!entity.HasComponent<MeshComponent>()) TextWrapped("Needs a mesh.", TextVariant::Warning);
			else if (!status.Ready) TextStyled("Making its cells...", TextVariant::Muted);
			else if (!status.Possible) TextWrapped("Nothing can be made of this mesh: it has no size.", TextVariant::Warning);
			else {
				if (scene->GetMode() == SceneMode::Edit) std::snprintf(text, sizeof(text), "%d cells, %.1f kg", status.Cells, status.Mass);
				else std::snprintf(text, sizeof(text), "%d cells, %.1f kg - %.0f%% of its volume%s", status.Cells, status.Mass, status.Volume * 100.0f, status.Asleep ? ", asleep" : "");
				TextStyled(text, TextVariant::Muted);
				if (!status.Closed) TextWrapped("The mesh has holes: only its walls are filled. A closed mesh is solid inside.", TextVariant::Warning);
			}
			if (entity.HasComponent<Rigidbody3DComponent>()) {
				TextWrapped("It also has a Rigidbody 3D: both would move it.", TextVariant::Warning);
				if (Button("Remove the Rigidbody", ButtonVariant::Default, ButtonSize::Small)) { entity.RemoveComponent<Rigidbody3DComponent>(); return; }
			}

			ComponentDrawer::DrawSectionHeader("", "Made Of");
			ComponentDrawer::BeginIndent();
			const float width = (ImGui::GetContentRegionAvail().x - 2.0f * ImGui::GetStyle().ItemSpacing.x) / 3.0f;
			for (int i = 0; i < static_cast<int>(SoftBodyPreset::Count); i++) {
				const auto preset = static_cast<SoftBodyPreset>(i);
				SoftBodyComponent like = c;
				ApplySoftBodyPreset(like, preset);
				const bool chosen = SameMaterial(like, c);
				if (i % 3) SameLine();
				if (chosen) ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
				if (ImGui::Button(SoftBodyPresetName(preset), { width, 0.0f })) ApplySoftBodyPreset(c, preset);
				if (chosen) ImGui::PopStyleColor();
			}
			PropertyFloat("Stiffness", c.Stiffness, 0.2f, 0.1f, 20000.0f, "kPa. Jelly 8, a cushion 12, flesh 25, rubber 300");
			PropertySlider("Keeps Volume", c.KeepsVolume, 0.0f, 1.0f, "%.2f", "0: like foam, it gives way without bulging much. 1: like water, what sinks on one side comes out on the others");
			PropertyFloat("Damping", c.Damping, 0.05f, 0.0f, 50.0f, "How soon it stops wobbling");
			PropertyFloat("Density", c.Density, 2.0f, 0.1f, 20000.0f, "kg per cubic metre. Water is 1000");
			PropertyFloat("Friction", c.Friction, 0.01f, 0.0f, 5.0f);
			bool dents = c.Dents > 0.0f;
			if (PropertyCheckbox("Keeps Dents", dents, "Pushed far enough it does not come back: clay, a car body")) c.Dents = dents ? 0.05f : 0.0f;
			if (dents) PropertySlider("Dents From", c.Dents, 0.005f, 0.5f, "%.3f", "How far it is bent before it stays that way: 0.05 is 5%");
			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "Air");
			ComponentDrawer::BeginIndent();
			PropertySlider("Inflation", c.Inflation, 0.2f, 4.0f, "x%.2f", "Times its volume. Scripts and blueprints blow it up and let it down while playing");
			PropertyFloat("Gravity Scale", c.GravityScale, 0.02f, -5.0f, 5.0f, "Below 0 it goes up, like a balloon");
			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "Attached");
			ComponentDrawer::BeginIndent();
			PropertyEnum("What", c.Attached, { "Nothing", "Its Bottom", "Its Top", "Around a Point" }, "The part of it that something holds. The orange marks in the viewport");
			if (c.Attached != SoftBodyComponent::Hold::Nothing) {
				if (c.Attached == SoftBodyComponent::Hold::Around) {
					PropertyVec3("Point", c.AttachPoint, 0.01f, "In the space of the entity");
					PropertyFloat("Radius", c.AttachRadius, 0.005f, 0.0f, 100.0f, "Metres");
				}
				PropertyEntity("To", scene, c.AttachTo, "Its own place", false);
				if (c.AttachTo) {
					Entity holder = scene->GetEntityByUUID(c.AttachTo);
					PropertyBone(holder, c.AttachBone);
					if (holder && holder.HasComponent<Rigidbody3DComponent>() && c.AttachBone.empty()) TextWrapped("Tied to its rigid body: each one pulls the other.", TextVariant::Muted);
				}
				else TextWrapped("It hangs from where the entity is: moving the entity carries it.", TextVariant::Muted);
			}
			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "In The World");
			ComponentDrawer::BeginIndent();
			PropertyLayer(c.Layer);
			PropertyCheckbox("Solid", c.Solid, "Characters walk on it and rays find it");
			PropertyVec3("Start Velocity", c.StartVelocity, 0.05f, "m/s, when it appears");
			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "Quality");
			ComponentDrawer::BeginIndent();
			PropertyInt("Detail", c.Detail, 0.1f, 1, 24, "Cells along its longest side: more, finer folds. Twice as many cost eight times more");
			PropertyInt("Substeps", c.Substeps, 0.1f, 1, 40, "More for very stiff ones, or with heavy things on top");
			ComponentDrawer::EndIndent();
			c.Inspected = true;
		});
	}

}
