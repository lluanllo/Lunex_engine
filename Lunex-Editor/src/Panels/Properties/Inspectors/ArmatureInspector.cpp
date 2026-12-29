#include "stpch.h"
#include "Panels/Properties/Inspectors.h"

#include "UI/LunexUI.h"
#include "UI/Components/ComponentDrawer.h"
#include "UI/Controls/UIText.h"
#include "UI/Controls/PropertyFields.h"
#include "Animation/Rig/BoneNames.h"
#include "Animation/Rig/Metarig.h"
#include "Animation/Skin/AutoWeights.h"
#include "Animation/Skin/SkinBinding.h"
#include "Animation/Skin/VertexGroups.h"
#include "Editor/Sculpt/SculptSession.h"
#include "Project/Project.h"
#include "Resources/Mesh/Mesh.h"
#include "Resources/Mesh/Model.h"
#include "Scene/Components.h"

#include <imgui.h>

#include <algorithm>
#include <string>

// Armature: a skeleton made in the engine for a model imported without one. Rigify's human
// metarig fitted to the model or the bones of another model, edited here and in Edit Armature
// mode, then bound to the mesh with automatic weights

namespace Lunex::Inspectors {

	namespace {
		std::string s_Message;
		std::string s_CopyPath;

		// The model's box in its own space (where the bones live)
		bool Bounds(const Model& model, glm::vec3& lo, glm::vec3& hi) {
			lo = glm::vec3(1e30f); hi = glm::vec3(-1e30f);
			for (const auto& mesh : model.GetMeshes())
				for (const Vertex& v : mesh->GetBasisVertices()) { lo = glm::min(lo, v.Position); hi = glm::max(hi, v.Position); }
			return hi.x >= lo.x;
		}

		// The right side made from the left one (Blender's Symmetrize): .R bones mirror their .L partner
		int Symmetrize(std::vector<Anim::ArmatureBone>& bones) {
			int changed = 0;
			const auto copy = bones;
			for (const auto& b : copy) {
				const std::string other = Anim::MirrorBoneName(b.Name);
				if (other == b.Name || b.Head.x < 0.0f) continue;   // from the +X (left) side
				Anim::ArmatureBone m = b;
				m.Name = other;
				m.Parent = Anim::MirrorBoneName(b.Parent);
				m.Head.x = -b.Head.x;
				m.Tail.x = -b.Tail.x;
				m.Roll = -b.Roll;
				const int at = Anim::FindBone(bones, other);
				if (at >= 0) bones[static_cast<size_t>(at)] = m;
				else bones.push_back(m);
				changed++;
			}
			return changed;
		}
	}

	void DrawArmature(Entity entity, InspectorContext&) {
		using namespace UI;

		ComponentDrawer::Draw<ArmatureComponent>("Armature", entity, [entity](auto& arm) mutable {
			MeshComponent* mc = entity.HasComponent<MeshComponent>() ? &entity.GetComponent<MeshComponent>() : nullptr;
			Model* model = mc && mc->MeshModel ? mc->MeshModel.get() : nullptr;
			if (!model) { TextWrapped("A skeleton for the Mesh Renderer's model: add a model first.", TextVariant::Muted); return; }
			if (!arm.Error.empty()) TextWrapped(arm.Error.c_str(), TextVariant::Muted);
			glm::vec3 lo, hi;
			const bool bounds = Bounds(*model, lo, hi);

			// ---- Make the bones ----
			if (arm.Bones.empty()) TextWrapped("No bones yet: start from a metarig (human, quadruped, bird...; fitted to the model) or from another model's skeleton.", TextVariant::Muted);
			static int s_Template = 0;
			const auto& templates = Anim::MetarigNames();
			PropertyDropdown("Metarig", s_Template, templates, "Ready-made skeletons, fitted to the model");
			const std::string& chosen = templates[static_cast<size_t>(std::clamp(s_Template, 0, static_cast<int>(templates.size()) - 1))];
			if (Button(arm.Bones.empty() ? "Add Metarig" : "Replace with Metarig", ButtonVariant::Primary, ButtonSize::Small)) {
				arm.Bones = Anim::MakeMetarig(chosen);
				if (bounds) Anim::FitToBounds(arm.Bones, lo, hi);
				arm.Source = chosen + " Metarig";
				arm.ActiveBone = 0;
				arm.Changed();
				s_Message = chosen + " metarig, fitted to the model's size. Adjust the joints in Edit Armature mode, then bind.";
			}
			PropertyAssetPath("Copy From", s_CopyPath, { ".fbx", ".glb", ".gltf", ".dae" });
			if (!s_CopyPath.empty() && Button("Copy Skeleton", ButtonVariant::Default, ButtonSize::Small)) {
				Model source(Project::ResolveAssetPath(s_CopyPath).string());
				if (source.GetSkeleton() && source.GetSkeleton()->GetBoneCount() > 0) {
					arm.Bones = Anim::BonesFromSkeleton(*source.GetSkeleton());
					if (bounds) Anim::FitToBounds(arm.Bones, lo, hi);
					arm.Source = s_CopyPath;
					arm.ActiveBone = 0;
					arm.Changed();
					s_Message = "Copied " + std::to_string(arm.Bones.size()) + " bones, fitted to the model.";
				}
				else s_Message = "That file has no skeleton.";
			}
			if (arm.Bones.empty()) { if (!s_Message.empty()) TextWrapped(s_Message.c_str(), TextVariant::Muted); return; }

			// ---- Edit ----
			SculptSession& session = SculptSession::Get();
			if (session.GetMode() == InteractionMode::EditArmature) { if (ButtonBlock("Back to Object Mode")) session.SetMode(InteractionMode::Object, entity); }
			else if (ButtonBlock("Edit Armature")) session.SetMode(InteractionMode::EditArmature, entity);
			if (Button("Fit to Mesh", ButtonVariant::Default, ButtonSize::Small) && bounds) { Anim::FitToBounds(arm.Bones, lo, hi); arm.Changed(); }
			ImGui::SameLine();
			if (Button("Symmetrize", ButtonVariant::Default, ButtonSize::Small)) {
				s_Message = std::to_string(Symmetrize(arm.Bones)) + " right bones made from the left ones";
				arm.Changed();
			}

			// Bone list
			arm.ActiveBone = std::clamp(arm.ActiveBone, 0, static_cast<int>(arm.Bones.size()) - 1);
			if (ImGui::BeginChild("##Bones", ImVec2(0.0f, 170.0f), ImGuiChildFlags_Borders)) {
				for (int i = 0; i < static_cast<int>(arm.Bones.size()); i++) {
					const auto& b = arm.Bones[static_cast<size_t>(i)];
					int depth = 0;
					for (int p = Anim::FindBone(arm.Bones, b.Parent); p >= 0 && depth < 16; p = Anim::FindBone(arm.Bones, arm.Bones[static_cast<size_t>(p)].Parent)) depth++;
					ImGui::PushID(i);
					ImGui::Indent(8.0f * static_cast<float>(depth));
					if (ImGui::Selectable(b.Deform ? b.Name.c_str() : (b.Name + "  (no deform)").c_str(), i == arm.ActiveBone)) arm.ActiveBone = i;
					ImGui::Unindent(8.0f * static_cast<float>(depth));
					ImGui::PopID();
				}
			}
			ImGui::EndChild();

			Anim::ArmatureBone& bone = arm.Bones[static_cast<size_t>(arm.ActiveBone)];
			bool changed = false;
			std::string name = bone.Name;
			if (PropertyText("Name", name) && !name.empty() && Anim::FindBone(arm.Bones, name) < 0) {
				for (auto& b : arm.Bones) if (b.Parent == bone.Name) b.Parent = name;
				bone.Name = name;
				changed = true;
			}
			std::vector<std::string> parents = { "(none)" };
			int parent = 0;
			for (const auto& b : arm.Bones) if (b.Name != bone.Name) { parents.push_back(b.Name); if (b.Name == bone.Parent) parent = static_cast<int>(parents.size()) - 1; }
			if (PropertyDropdown("Parent", parent, parents)) { bone.Parent = parent == 0 ? std::string() : parents[static_cast<size_t>(parent)]; changed = true; }
			changed |= PropertyVec3("Head", bone.Head, 0.005f);
			changed |= PropertyVec3("Tail", bone.Tail, 0.005f);
			float rollDeg = glm::degrees(bone.Roll);
			if (PropertyFloat("Roll", rollDeg, 0.5f, -180.0f, 180.0f)) { bone.Roll = glm::radians(rollDeg); changed = true; }
			changed |= PropertyCheckbox("Deform", bone.Deform, "Gets a vertex group and moves the mesh");
			if (Button("Add Child Bone", ButtonVariant::Default, ButtonSize::Small)) {
				Anim::ArmatureBone child;
				child.Name = bone.Name + ".child";
				for (int n = 1; Anim::FindBone(arm.Bones, child.Name) >= 0; n++) child.Name = bone.Name + ".child." + std::to_string(n);
				child.Parent = bone.Name;
				child.Head = bone.Tail;
				child.Tail = bone.Tail + (bone.Tail - bone.Head) * 0.5f;
				arm.Bones.push_back(child);
				arm.ActiveBone = static_cast<int>(arm.Bones.size()) - 1;
				changed = true;
			}
			ImGui::SameLine();
			if (Button("Remove Bone", ButtonVariant::Default, ButtonSize::Small) && arm.Bones.size() > 1) {
				const std::string gone = bone.Name, up = bone.Parent;
				for (auto& b : arm.Bones) if (b.Parent == gone) b.Parent = up;
				arm.Bones.erase(arm.Bones.begin() + arm.ActiveBone);
				arm.ActiveBone = std::max(0, arm.ActiveBone - 1);
				changed = true;
			}
			if (changed) arm.Changed();

			// ---- Bind ----
			ComponentDrawer::DrawSectionHeader("", "Bind");
			ComponentDrawer::BeginIndent();
			if (ButtonBlock("Bind with Automatic Weights", ButtonVariant::Primary)) {
				// The skeleton on the model now (the system would do it next frame), then the weights
				if (model->HasImportedSkeleton()) s_Message = "The model has its own skeleton";
				else {
					mc->OwnModel();      // the skeleton is of this entity, not of all that use the asset
					model = mc->MeshModel.get();
					model->SetSkeleton(Anim::BuildSkeleton(arm.Bones));
					arm.AppliedModel = model;
					arm.AppliedRevision = arm.Revision;
					const auto positions = Anim::MeshPositions(*model);
					std::vector<Anim::AutoWeightMesh> meshes;
					std::vector<std::vector<uint32_t>> indices;
					for (size_t m = 0; m < positions.size(); m++) meshes.push_back({ &positions[m], &model->GetMeshes()[m]->GetIndices() });
					Anim::AutoWeightReport report;
					Anim::SkinWeights weights = Anim::ComputeAutomaticWeights(meshes, Anim::DeformSegments(arm.Bones), {}, &report);
					if (!entity.HasComponent<SkinWeightsComponent>()) entity.AddComponent<SkinWeightsComponent>();
					auto& skin = entity.GetComponent<SkinWeightsComponent>();
					Anim::KeepOtherGroups(weights, skin.Weights);
					skin.Weights = std::move(weights);
					skin.Locked.assign(skin.Weights.Groups.size(), 0);
					skin.Changed();
					if (!entity.HasComponent<AnimatorComponent>()) entity.AddComponent<AnimatorComponent>();
					char text[200];
					std::snprintf(text, sizeof(text), "Bound: %zu bones over %zu points in %.2f s%s", Anim::DeformSegments(arm.Bones).size(), report.Vertices, report.Seconds,
						report.Unreached ? (", " + std::to_string(report.Unreached) + " points saw no bone").c_str() : "");
					s_Message = text;
					LNX_LOG_INFO("Armature: {0}", s_Message);
				}
			}
			TextWrapped("Adds Vertex Groups (paint them in Weight Paint mode) and an Animator (retarget animations onto it there).", TextVariant::Muted);
			ComponentDrawer::EndIndent();
			if (!s_Message.empty()) TextWrapped(s_Message.c_str(), TextVariant::Muted);
		});
	}

}
