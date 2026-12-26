#include "stpch.h"
#include "Panels/Properties/Inspectors.h"

#include "UI/Controls/ValueSlider.h"
#include "UI/LunexUI.h"
#include "UI/Components/ComponentDrawer.h"
#include "UI/Controls/UIText.h"
#include "UI/Controls/PropertyFields.h"
#include "Animation/Rig/BoneNames.h"
#include "Animation/Shape/ShapeKeys.h"
#include "Animation/Skin/SkinBinding.h"
#include "Assets/Animation/ActionAsset.h"
#include "Editor/Undo/UndoHistory.h"
#include "Project/Project.h"
#include "Resources/Mesh/Mesh.h"
#include "Resources/Mesh/Model.h"
#include "Scene/Components.h"
#include "Scene/Scene.h"
#include "Scene/Systems/AnimatorClips.h"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <string>

// Shape Keys: Blender's shape key panel. The keys with their values, the active key's range,
// vertex group, relative key, mute and driver; keying values into the Animator's action;
// New Shape from Mix, duplicate, mirror and remove

namespace Lunex::Inspectors {

	namespace {
		std::string s_Message;

		// The current mix of every submesh, as new custom shapes
		std::vector<Anim::ShapeGeometry> GeometryFromMix(const Model& model) {
			std::vector<Anim::ShapeGeometry> out;
			for (const auto& mesh : model.GetMeshes()) out.push_back(Anim::ShapeFromMix(mesh->GetBasisVertices(), mesh->GetVertices()));
			return out;
		}

		// A key's shape per submesh, as its own copy (imported ones read from the model)
		std::vector<Anim::ShapeGeometry> GeometryOf(const Anim::ShapeKey& key, const Model& model) {
			std::vector<Anim::ShapeGeometry> out;
			const auto& meshes = model.GetMeshes();
			for (size_t m = 0; m < meshes.size(); m++) {
				Anim::ShapeGeometry scratch;
				const Anim::ShapeGeometry* g = Anim::KeyGeometry(key, m, *meshes[m], scratch);
				out.push_back(g ? *g : Anim::ShapeGeometry{});
			}
			return out;
		}

		std::string UniqueName(const ShapeKeysComponent& shapes, const std::string& base) {
			if (shapes.Find(base) < 0) return base;
			for (int i = 1;; i++) {
				char suffix[16];
				std::snprintf(suffix, sizeof(suffix), ".%03d", i);
				if (shapes.Find(base + suffix) < 0) return base + suffix;
			}
		}

		// Writes the key's value at the Animator's current frame into its action (an imported clip
		// becomes an action first, as in Pose mode)
		void KeyValue(Entity entity, const Model& model, const Anim::ShapeKey& key) {
			if (!entity.HasComponent<AnimatorComponent>()) { s_Message = "Keying needs an Animator"; return; }
			AnimatorComponent& animator = entity.GetComponent<AnimatorComponent>();
			const auto& mesh = entity.GetComponent<MeshComponent>();
			const std::string stem = mesh.FilePath.empty() ? std::string("Model") : std::filesystem::path(mesh.FilePath).stem().string();
			Ref<ActionAsset> action;
			std::filesystem::path file;
			const int index = AnimatorClips::EditableAction(model, animator, animator.ClipIndex, stem, action, file);
			if (index < 0 || !action) { s_Message = "Could not write the action file"; return; }
			animator.ClipIndex = index;
			std::weak_ptr<ActionAsset> weak = action;
			UndoHistory::Get().TrackDocument<ActionAsset>(action, "Action: " + action->Data.Name,
				[](const ActionAsset& a) { return a.ToText(); },
				[](ActionAsset& a, const std::string& state) { a.FromText(state); a.MarkEdited(); },
				[weak, file] { if (auto a = weak.lock()) a->SaveToFile(file); });
			const float frame = std::round(action->FrameAt(animator.Time, animator.Loop));
			Anim::FCurve& curve = action->Data.FindOrAdd(Anim::ShapeKeyPath(key.Name), 0, "Shape Keys");
			curve.InsertKey(frame, key.Shown());
			curve.RecalculateHandles();
			action->Data.InvalidateBindings();
			action->MarkEdited();
			action->SaveToFile(file);
			s_Message = "Keyed " + key.Name + " = " + std::to_string(key.Shown()) + " at frame " + std::to_string(static_cast<int>(frame));
		}
	}

	void DrawShapeKeys(Entity entity, InspectorContext&) {
		using namespace UI;

		ComponentDrawer::Draw<ShapeKeysComponent>("Shape Keys", entity, [entity](auto& shapes) mutable {
			const MeshComponent* mc = entity.HasComponent<MeshComponent>() ? &entity.GetComponent<MeshComponent>() : nullptr;
			const Model* model = mc && mc->MeshModel ? mc->MeshModel.get() : nullptr;
			if (!model) { TextWrapped("Shapes of the Mesh Renderer's model: add a model first.", TextVariant::Muted); return; }
			if (shapes.Keys.empty() && shapes.Filled)
				TextWrapped("The model has no shapes. Pose or deform it, then New Shape from Mix, or import a model with shape keys (glTF morph targets, FBX blend shapes).", TextVariant::Muted);

			// ---- The keys ----
			if (!shapes.Keys.empty()) {
				const float height = std::min(240.0f, 30.0f + 26.0f * static_cast<float>(shapes.Keys.size()));
				if (ImGui::BeginChild("##Keys", ImVec2(0.0f, height), ImGuiChildFlags_Borders)) {
					ImGui::TextDisabled("Basis");
					for (int i = 0; i < static_cast<int>(shapes.Keys.size()); i++) {
						Anim::ShapeKey& key = shapes.Keys[static_cast<size_t>(i)];
						ImGui::PushID(i);
						const float width = ImGui::GetContentRegionAvail().x;
						if (ImGui::Selectable(key.Name.c_str(), i == shapes.ActiveKey, ImGuiSelectableFlags_AllowOverlap, ImVec2(width * 0.42f, 0.0f))) shapes.ActiveKey = i;
						ImGui::SameLine(width * 0.45f);
						ImGui::SetNextItemWidth(width * 0.42f);
						// Animated or driven: shown, not editable (as Blender colors the field)
						const bool overridden = !std::isnan(key.Current);
						ImGui::BeginDisabled(overridden);
						if (overridden) { float shown = key.Current; UI::SliderFloat("##Value", &shown, key.SliderMin, key.SliderMax, "%.3f"); }
						else UI::SliderFloat("##Value", &key.Value, key.SliderMin, key.SliderMax, "%.3f");
						ImGui::EndDisabled();
						if (overridden && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
							ImGui::SetTooltip(key.UseDriver && !key.Driver.Muted ? "Set by its driver" : "Animated by the Animator's clip");
						ImGui::SameLine();
						bool on = !key.Mute;
						if (UI::Checkbox("##On", &on)) key.Mute = !on;
						if (ImGui::IsItemHovered()) ImGui::SetTooltip("Off: the key is muted");
						ImGui::PopID();
					}
				}
				ImGui::EndChild();
			}
			shapes.ActiveKey = std::clamp(shapes.ActiveKey, 0, std::max(0, static_cast<int>(shapes.Keys.size()) - 1));

			// ---- List operations ----
			if (Button("New Shape from Mix", ButtonVariant::Default, ButtonSize::Small)) {
				Anim::ShapeKey key;
				key.Name = UniqueName(shapes, "Key");
				key.Imported = false;
				key.Geometry = GeometryFromMix(*model);
				key.Driver.DataPath = Anim::ShapeKeyPath(key.Name);
				shapes.Keys.push_back(std::move(key));
				shapes.ActiveKey = static_cast<int>(shapes.Keys.size()) - 1;
				shapes.Changed();
				s_Message = "The current mix is a new key (at 0)";
			}
			ImGui::SameLine();
			if (Button("Clear Values", ButtonVariant::Default, ButtonSize::Small)) for (auto& key : shapes.Keys) key.Value = 0.0f;

			if (!shapes.Keys.empty()) {
				Anim::ShapeKey& key = shapes.Keys[static_cast<size_t>(shapes.ActiveKey)];
				if (Button("Duplicate", ButtonVariant::Default, ButtonSize::Small)) {
					Anim::ShapeKey copy = key;
					copy.Name = UniqueName(shapes, key.Name);
					copy.Imported = false;
					copy.Geometry = GeometryOf(key, *model);
					copy.UseDriver = false;
					copy.Driver.DataPath = Anim::ShapeKeyPath(copy.Name);
					shapes.Keys.push_back(std::move(copy));
					shapes.ActiveKey = static_cast<int>(shapes.Keys.size()) - 1;
					shapes.Changed();
					return;
				}
				ImGui::SameLine();
				if (Button("Mirror", ButtonVariant::Default, ButtonSize::Small)) {
					// Flipped across X (the model's own axis), in place
					std::vector<Anim::ShapeGeometry> geometry = GeometryOf(key, *model);
					size_t missing = 0;
					for (size_t m = 0; m < geometry.size() && m < model->GetMeshes().size(); m++) {
						// Mirrors are found on the unmixed vertices
						glm::vec3 lo(1e30f), hi(-1e30f);
						std::vector<glm::vec3> basis;
						for (const Vertex& v : model->GetMeshes()[m]->GetBasisVertices()) { basis.push_back(v.Position); lo = glm::min(lo, v.Position); hi = glm::max(hi, v.Position); }
						const auto map = Anim::BuildMirrorMap(basis, 0, std::max(glm::length(hi - lo) * 1e-4f, 1e-6f));
						for (int p : map) missing += p < 0;
						geometry[m] = Anim::MirrorShape(geometry[m], map, basis.size());
					}
					key.Imported = false;
					key.Geometry = std::move(geometry);
					const std::string other = Anim::MirrorBoneName(key.Name);
					if (other != key.Name && shapes.Find(other) < 0) key.Name = other;
					if (!key.VertexGroup.empty()) key.VertexGroup = Anim::MirrorBoneName(key.VertexGroup);
					key.Driver.DataPath = Anim::ShapeKeyPath(key.Name);
					shapes.Changed();
					s_Message = missing ? std::to_string(missing) + " vertices have no mirror (they do not move)" : "Mirrored";
					return;
				}
				ImGui::SameLine();
				if (Button("Remove", ButtonVariant::Default, ButtonSize::Small)) {
					const std::string name = key.Name;
					shapes.Keys.erase(shapes.Keys.begin() + shapes.ActiveKey);
					for (auto& k : shapes.Keys) if (k.RelativeTo == name) k.RelativeTo.clear();
					shapes.ActiveKey = std::max(0, shapes.ActiveKey - 1);
					shapes.Changed();
					return;
				}

				// ---- The active key ----
				ComponentDrawer::DrawSectionHeader("", key.Name);
				ComponentDrawer::BeginIndent();
				bool changed = false;
				if (!key.Imported) {
					std::string name = key.Name;
					if (PropertyText("Name", name) && !name.empty() && shapes.Find(name) < 0) {
						for (auto& k : shapes.Keys) if (k.RelativeTo == key.Name) k.RelativeTo = name;
						key.Name = name;
						key.Driver.DataPath = Anim::ShapeKeyPath(name);
						changed = true;
					}
				}
				else TextWrapped(("Imported shape \"" + key.Name + "\" (Duplicate or Mirror makes an editable copy)").c_str(), TextVariant::Muted);
				if (std::isnan(key.Current)) PropertySlider("Value", key.Value, key.SliderMin, key.SliderMax, "%.3f");
				else Text("Value: %.3f (%s)", key.Current, key.UseDriver && !key.Driver.Muted ? "driver" : "animated");
				if (Button("Key Value", ButtonVariant::Primary, ButtonSize::Small)) KeyValue(entity, *model, key);
				if (ImGui::IsItemHovered()) ImGui::SetTooltip("A keyframe of the value at the current frame, in the Animator's action (I in Blender)");
				PropertyFloat("Range Min", key.SliderMin, 0.01f, -10.0f, key.SliderMax);
				PropertyFloat("Range Max", key.SliderMax, 0.01f, key.SliderMin, 10.0f);
				PropertyCheckbox("Mute", key.Mute);

				// Vertex group: the painted groups, or the bones of the skeleton
				std::vector<std::string> groups = { "(none)" };
				if (entity.HasComponent<SkinWeightsComponent>()) for (const auto& g : entity.GetComponent<SkinWeightsComponent>().Weights.Groups) groups.push_back(g);
				else if (model->GetSkeleton()) for (const auto& [name, index] : model->GetSkeleton()->BoneIndexByName) groups.push_back(name);
				std::sort(groups.begin() + 1, groups.end());
				int group = 0;
				for (size_t g = 1; g < groups.size(); g++) if (groups[g] == key.VertexGroup) group = static_cast<int>(g);
				if (PropertyDropdown("Vertex Group", group, groups, "The key moves each vertex by the vertex's weight in this group")) {
					key.VertexGroup = group == 0 ? std::string() : groups[static_cast<size_t>(group)];
					changed = true;
				}
				std::vector<std::string> relatives = { "Basis" };
				for (const auto& k : shapes.Keys) if (k.Name != key.Name) relatives.push_back(k.Name);
				int relative = 0;
				for (size_t r = 1; r < relatives.size(); r++) if (relatives[r] == key.RelativeTo) relative = static_cast<int>(r);
				if (PropertyDropdown("Relative To", relative, relatives, "The key adds (its shape - this one) x value")) {
					key.RelativeTo = relative == 0 ? std::string() : relatives[static_cast<size_t>(relative)];
					changed = true;
				}

				// Driver: a corrective shape from a bone's rotation, or any expression
				if (PropertyCheckbox("Driver", key.UseDriver, "The value is computed every frame (bones, other keys, rig properties)") && key.UseDriver && key.Driver.D.Variables.empty()) {
					key.Driver.DataPath = Anim::ShapeKeyPath(key.Name);
					key.Driver.D.Type = Anim::DriverType::Scripted;
					key.Driver.D.Expression = "var";
					Anim::DriverVariable var;
					var.Type = Anim::DriverVarType::TransformChannel;
					var.Targets[0].Channel = Anim::TransformChannelType::RotX;
					var.Targets[0].Space = Anim::DriverSpace::Local;
					key.Driver.D.Variables.push_back(var);
				}
				if (key.UseDriver) {
					std::vector<std::string> bones;
					if (model->GetSkeleton()) for (const auto& node : model->GetSkeleton()->Nodes) if (!Anim::IsHelperNode(node.Name)) bones.push_back(node.Name);
					const float value = key.Shown();
					DrawDriverFields(key.Driver, entity.GetScene(), bones, &value, key.Driver.D.Error().empty());
					if (!key.Driver.D.Error().empty()) TextWrapped(key.Driver.D.Error().c_str(), TextVariant::Muted);
					TextWrapped("Variables read this model's bones (Object: This Rig) and other keys (Single Property: key_blocks[\"Name\"].value).", TextVariant::Muted);
				}
				if (changed) shapes.Changed();
				ComponentDrawer::EndIndent();
			}
			if (!s_Message.empty()) TextWrapped(s_Message.c_str(), TextVariant::Muted);
		});
	}

}
