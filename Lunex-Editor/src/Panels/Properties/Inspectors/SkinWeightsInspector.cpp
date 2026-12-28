#include "stpch.h"
#include "Panels/Properties/Inspectors.h"

#include "UI/Controls/ValueSlider.h"
#include "UI/LunexUI.h"
#include "UI/Components/ComponentDrawer.h"
#include "UI/Controls/UIText.h"
#include "Animation/Skin/AutoWeights.h"
#include "Animation/Skin/SkinBinding.h"
#include "Animation/Skin/VertexGroups.h"
#include "Animation/Rig/BoneNames.h"
#include "Editor/Sculpt/SculptSession.h"
#include "Editor/WeightPaint/WeightPaintSession.h"
#include "UI/Controls/VertexGroupField.h"
#include "Resources/Mesh/Mesh.h"
#include "Resources/Mesh/Model.h"
#include "Scene/Components.h"

#include <imgui.h>

#include <algorithm>
#include <cctype>
#include <numeric>
#include <string>

// Vertex Groups (SkinWeightsComponent): Blender's panel (list, lock, active, add / remove, order), tools on the
// active group, ways of making a group without painting and, with a skeleton, the weight tools and automatic weights

namespace Lunex::Inspectors {

	namespace {
		struct AutoSettings {
			int Mode = 0;              // Heat, Distance, Nearest
			bool AllNodes = false;
			bool Visibility = true;
			int MaxInfluences = 8;
		};
		struct ToolSettings {
			float CleanThreshold = 0.01f;
			int Limit = 4;
			int Steps = 10;
			char Filter[64] = "";
			int AddChoice = 0;
		};
		struct MakeSettings {
			float Weight = 1.0f;
			bool ReplaceActive = false;
			int Axis = 1, Channel = 0, Slot = 0;
			float NoiseSize = 0.25f, Contrast = 2.0f;
		};
		MakeSettings s_Make;
		// The group being renamed (double click), and whose
		uint64_t s_RenameOf = 0;
		int s_Rename = -1;
		bool s_RenameFocus = false;
		char s_Name[128] = "";
		AutoSettings s_Auto;
		ToolSettings s_Tools;
		std::string s_Message;

		std::string Lower(std::string s) {
			std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			return s;
		}

		// Weights for the whole model from its bones; the locks stay on the groups of the same name
		void Generate(SkinWeightsComponent& skin, const Model& model) {
			const auto skeleton = model.GetSkeleton();
			if (!skeleton) return;
			const auto bones = Anim::DeformBones(*skeleton, s_Auto.AllNodes);
			const auto positions = Anim::MeshPositions(model);
			std::vector<Anim::AutoWeightMesh> meshes;
			for (size_t m = 0; m < positions.size(); m++) meshes.push_back({ &positions[m], &model.GetMeshes()[m]->GetIndices() });
			Anim::AutoWeightOptions options;
			options.Mode = static_cast<Anim::AutoWeightMode>(s_Auto.Mode);
			options.Visibility = s_Auto.Visibility;
			options.MaxInfluences = s_Auto.MaxInfluences;
			Anim::AutoWeightReport report;
			Anim::SkinWeights weights = Anim::ComputeAutomaticWeights(meshes, bones, options, &report);

			std::vector<uint8_t> locked(weights.Groups.size(), 0);
			for (size_t g = 0; g < weights.Groups.size(); g++) {
				const int old = skin.Weights.FindGroup(weights.Groups[g]);
				if (old >= 0 && skin.IsLocked(old)) locked[g] = 1;
			}
			const std::string active = skin.ActiveGroup >= 0 && skin.ActiveGroup < static_cast<int>(skin.Weights.Groups.size()) ? skin.Weights.Groups[static_cast<size_t>(skin.ActiveGroup)] : std::string();
			Anim::KeepOtherGroups(weights, skin.Weights);
			locked.resize(weights.Groups.size(), 0);
			skin.Weights = std::move(weights);
			skin.Locked = std::move(locked);
			skin.ActiveGroup = std::max(0, skin.Weights.FindGroup(active));
			skin.Changed();
			char text[256];
			std::snprintf(text, sizeof(text), "%zu bones over %zu points, %zu triangles in %.2f s%s", bones.size(), report.Vertices, report.Triangles, report.Seconds,
				report.Unreached ? (", " + std::to_string(report.Unreached) + " points saw no bone (nearest used)").c_str() : "");
			s_Message = text;
			LNX_LOG_INFO("Automatic weights: {0}", s_Message);
		}

		// Mirror of every vertex across X (rest pose), per submesh
		std::vector<std::vector<int>> MirrorMaps(const Model& model) {
			std::vector<std::vector<int>> maps;
			for (const auto& positions : Anim::MeshPositions(model)) {
				glm::vec3 lo(1e30f), hi(-1e30f);
				for (const glm::vec3& p : positions) { lo = glm::min(lo, p); hi = glm::max(hi, p); }
				maps.push_back(Anim::BuildMirrorMap(positions, 0, std::max(glm::length(hi - lo) * 1e-4f, 1e-6f)));
			}
			return maps;
		}

		// side: 0 flip both sides, +1 the +X side takes the -X side's weights, -1 the other way
		void Mirror(SkinWeightsComponent& skin, const Model& model, int side) {
			const auto maps = MirrorMaps(model);
			if (side == 0) { skin.Weights.Mirror(maps); }
			else {
				const auto positions = Anim::MeshPositions(model);
				std::vector<std::vector<uint8_t>> selected(positions.size());
				for (size_t m = 0; m < positions.size(); m++) {
					selected[m].resize(positions[m].size());
					for (size_t v = 0; v < positions[m].size(); v++) selected[m][v] = side > 0 ? positions[m][v].x > 0.0f : positions[m][v].x < 0.0f;
				}
				skin.Weights.Mirror(maps, true, &selected);
			}
			skin.Locked.resize(skin.Weights.Groups.size(), 0);
			size_t unmatched = 0;
			for (const auto& map : maps) for (int p : map) unmatched += p < 0;
			s_Message = unmatched ? std::to_string(unmatched) + " vertices have no mirror (left as they were)" : "Mirrored";
			skin.Changed();
		}

		bool HasActive(const SkinWeightsComponent& skin) {
			return skin.ActiveGroup >= 0 && skin.ActiveGroup < static_cast<int>(skin.Weights.Groups.size());
		}

		void Reorder(SkinWeightsComponent& skin, const std::vector<int>& order) {
			const std::string active = HasActive(skin) ? skin.Weights.Groups[static_cast<size_t>(skin.ActiveGroup)] : std::string();
			Anim::ReorderGroups(skin.Weights, skin.Locked, order);
			const int found = skin.Weights.FindGroup(active);
			skin.ActiveGroup = found >= 0 ? found : std::clamp(skin.ActiveGroup, 0, std::max(0, static_cast<int>(skin.Weights.Groups.size()) - 1));
			skin.Changed();
		}

		std::vector<int> Order(const SkinWeightsComponent& skin) {
			std::vector<int> order(skin.Weights.Groups.size());
			std::iota(order.begin(), order.end(), 0);
			return order;
		}

		// A made group: a new one with the name, or in place of the active one's weights
		void Make(SkinWeightsComponent& skin, const Model& model, const char* name, const Anim::GroupLayer& values) {
			Anim::Shape(skin.Weights, Anim::VertexCounts(model));
			if (!s_Make.ReplaceActive || !HasActive(skin)) skin.ActiveGroup = skin.Weights.AddGroup(Anim::FreeGroupName(skin.Weights, name));
			else if (skin.IsLocked(skin.ActiveGroup)) return;
			skin.Locked.resize(skin.Weights.Groups.size(), 0);
			Anim::WriteGroup(skin.Weights, skin.ActiveGroup, values);
			skin.Changed();
		}

		// Blender's Mirror Vertex Group: the active group's other side ("Arm.L" makes "Arm.R"), or itself mirrored
		void MirrorActive(SkinWeightsComponent& skin, const Model& model) {
			const auto maps = MirrorMaps(model);
			const Anim::GroupLayer from = Anim::ReadGroup(skin.Weights, skin.ActiveGroup);
			Anim::GroupLayer to = from;
			for (size_t m = 0; m < to.size() && m < maps.size(); m++)
				for (size_t v = 0; v < to[m].size() && v < maps[m].size(); v++)
					if (maps[m][v] >= 0) to[m][v] = from[m][static_cast<size_t>(maps[m][v])];
			const std::string name = skin.Weights.Groups[static_cast<size_t>(skin.ActiveGroup)];
			const int target = skin.Weights.AddGroup(Anim::MirrorBoneName(name));
			skin.Locked.resize(skin.Weights.Groups.size(), 0);
			if (skin.IsLocked(target)) return;
			Anim::WriteGroup(skin.Weights, target, to);
			skin.ActiveGroup = target;
			skin.Changed();
		}

		void DrawList(SkinWeightsComponent& skin, uint64_t id) {
			ImGui::SetNextItemWidth(-1.0f);
			ImGui::InputTextWithHint("##GroupFilter", "Search groups", s_Tools.Filter, sizeof(s_Tools.Filter));
			const std::string filter = Lower(s_Tools.Filter);
			if (ImGui::BeginChild("##Groups", ImVec2(0.0f, 190.0f), ImGuiChildFlags_Borders)) {
				for (int g = 0; g < static_cast<int>(skin.Weights.Groups.size()); g++) {
					const std::string name = skin.Weights.Groups[static_cast<size_t>(g)];
					if (!filter.empty() && Lower(name).find(filter) == std::string::npos) continue;
					ImGui::PushID(g);
					bool locked = skin.Locked[static_cast<size_t>(g)] != 0;
					if (UI::Checkbox("##Lock", &locked)) skin.Locked[static_cast<size_t>(g)] = locked ? 1 : 0;
					if (ImGui::IsItemHovered()) ImGui::SetTooltip("Lock: painting and the tools leave this group alone");
					ImGui::SameLine();
					if (s_RenameOf == id && s_Rename == g) {
						if (s_RenameFocus) ImGui::SetKeyboardFocusHere();
						s_RenameFocus = false;
						ImGui::SetNextItemWidth(-1.0f);
						const bool enter = ImGui::InputText("##Name", s_Name, sizeof(s_Name), ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
						if (enter || ImGui::IsItemDeactivated()) {
							if (!ImGui::IsKeyPressed(ImGuiKey_Escape) && s_Name[0] && name != s_Name) {
								skin.Weights.RenameGroup(g, Anim::FreeGroupName(skin.Weights, s_Name));
								skin.Changed();
							}
							s_Rename = -1;
						}
					}
					else {
						if (ImGui::Selectable(name.c_str(), g == skin.ActiveGroup, ImGuiSelectableFlags_AllowDoubleClick)) {
							skin.ActiveGroup = g;
							if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
								s_RenameOf = id;
								s_Rename = g;
								s_RenameFocus = true;
								std::snprintf(s_Name, sizeof(s_Name), "%s", name.c_str());
							}
						}
					}
					ImGui::PopID();
				}
			}
			ImGui::EndChild();
		}

		void DrawListButtons(SkinWeightsComponent& skin, const Model& model) {
			using namespace UI;
			if (Button("+", ButtonVariant::Default, ButtonSize::Small)) {
				Anim::Shape(skin.Weights, Anim::VertexCounts(model));
				skin.ActiveGroup = skin.Weights.AddGroup(Anim::FreeGroupName(skin.Weights, "Group"));
				skin.Locked.resize(skin.Weights.Groups.size(), 0);
				skin.Changed();
			}
			ImGui::SameLine();
			if (Button("-", ButtonVariant::Default, ButtonSize::Small) && HasActive(skin)) {
				std::vector<int> order = Order(skin);
				order.erase(order.begin() + skin.ActiveGroup);
				const int next = std::max(0, skin.ActiveGroup - 1);
				Reorder(skin, order);
				skin.ActiveGroup = std::min(next, std::max(0, static_cast<int>(skin.Weights.Groups.size()) - 1));
			}
			for (const int step : { -1, 1 }) {
				ImGui::SameLine();
				if (!Button(step < 0 ? "Up" : "Down", ButtonVariant::Default, ButtonSize::Small) || !HasActive(skin)) continue;
				const int to = skin.ActiveGroup + step;
				if (to < 0 || to >= static_cast<int>(skin.Weights.Groups.size())) continue;
				std::vector<int> order = Order(skin);
				std::swap(order[static_cast<size_t>(skin.ActiveGroup)], order[static_cast<size_t>(to)]);
				Reorder(skin, order);
			}
			ImGui::SameLine();
			if (Button("Menu", ButtonVariant::Default, ButtonSize::Small)) ImGui::OpenPopup("##GroupMenu");
			if (!ImGui::BeginPopup("##GroupMenu")) return;
			if (ImGui::MenuItem("Sort by Name")) {
				std::vector<int> order = Order(skin);
				std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return Lower(skin.Weights.Groups[static_cast<size_t>(a)]) < Lower(skin.Weights.Groups[static_cast<size_t>(b)]); });
				Reorder(skin, order);
			}
			if (ImGui::MenuItem("Copy Group", nullptr, false, HasActive(skin))) {
				skin.ActiveGroup = Anim::CopyGroup(skin.Weights, skin.ActiveGroup);
				skin.Locked.resize(skin.Weights.Groups.size(), 0);
				skin.Changed();
			}
			if (ImGui::MenuItem("Mirror Group", nullptr, false, HasActive(skin))) MirrorActive(skin, model);
			if (ImGui::MenuItem("Invert All Unlocked")) {
				for (int g = 0; g < static_cast<int>(skin.Weights.Groups.size()); g++) {
					if (skin.IsLocked(g)) continue;
					Anim::GroupLayer values = Anim::ReadGroup(skin.Weights, g);
					for (auto& mesh : values) for (float& w : mesh) w = 1.0f - w;
					Anim::WriteGroup(skin.Weights, g, values);
				}
				skin.Changed();
			}
			ImGui::Separator();
			if (ImGui::MenuItem("Lock All")) std::fill(skin.Locked.begin(), skin.Locked.end(), static_cast<uint8_t>(1));
			if (ImGui::MenuItem("Unlock All")) std::fill(skin.Locked.begin(), skin.Locked.end(), static_cast<uint8_t>(0));
			ImGui::Separator();
			if (ImGui::MenuItem("Remove Unlocked")) {
				std::vector<int> order;
				for (int g = 0; g < static_cast<int>(skin.Weights.Groups.size()); g++) if (skin.IsLocked(g)) order.push_back(g);
				Reorder(skin, order);
			}
			if (ImGui::MenuItem("Remove All")) Reorder(skin, {});
			ImGui::EndPopup();
		}

		// What acts on every vertex of the active group (without mesh edit mode there is no selection)
		void DrawGroupTools(SkinWeightsComponent& skin, const Model& model) {
			using namespace UI;
			ImGui::BeginDisabled(!HasActive(skin) || skin.IsLocked(skin.ActiveGroup));
			PropertySlider("Weight", s_Make.Weight, 0.0f, 1.0f, "%.3f", "What Fill sets every vertex to");
			const auto apply = [&](auto&& change) {
				Anim::Shape(skin.Weights, Anim::VertexCounts(model));
				Anim::GroupLayer values = Anim::ReadGroup(skin.Weights, skin.ActiveGroup);
				change(values);
				Anim::WriteGroup(skin.Weights, skin.ActiveGroup, values);
				skin.Changed();
			};
			const auto each = [&](auto&& f) { apply([&](Anim::GroupLayer& values) { for (auto& mesh : values) for (float& w : mesh) w = f(w); }); };
			if (Button("Fill", ButtonVariant::Default, ButtonSize::Small)) each([](float) { return s_Make.Weight; });
			ImGui::SameLine();
			if (Button("Invert", ButtonVariant::Default, ButtonSize::Small)) each([](float w) { return 1.0f - w; });
			ImGui::SameLine();
			if (Button("Smooth", ButtonVariant::Default, ButtonSize::Small)) apply([&](Anim::GroupLayer& values) { Anim::SmoothLayer(values, Anim::GroupMeshes(model), 1); });
			ImGui::SameLine();
			if (Button("Clean", ButtonVariant::Default, ButtonSize::Small)) each([](float w) { return w <= s_Tools.CleanThreshold ? 0.0f : w; });
			ImGui::SameLine();
			if (Button("Normalize", ButtonVariant::Default, ButtonSize::Small)) apply([](Anim::GroupLayer& values) {
				float most = 0.0f;
				for (const auto& mesh : values) for (const float w : mesh) most = std::max(most, w);
				if (most > 0.0f) for (auto& mesh : values) for (float& w : mesh) w /= most;
			});
			PropertyFloat("Clean Below", s_Tools.CleanThreshold, 0.001f, 0.0f, 0.5f);
			ImGui::EndDisabled();
		}

		void DrawMakers(SkinWeightsComponent& skin, const Model& model) {
			using namespace UI;
			PropertyCheckbox("Replace Active", s_Make.ReplaceActive, "Writes over the active group instead of adding one");
			static const char* kAxes[] = { "X", "Y", "Z" };
			static const char* kChannels[] = { "Red", "Green", "Blue", "Alpha" };
			PropertyDropdown("Axis", s_Make.Axis, kAxes, 3, "0 at the lowest point of the mesh along it, 1 at the highest");
			if (Button("From Height", ButtonVariant::Default, ButtonSize::Small)) Make(skin, model, "Height", Anim::LayerFromHeight(Anim::GroupMeshes(model), s_Make.Axis));
			ImGui::SameLine();
			if (Button("From Slope", ButtonVariant::Default, ButtonSize::Small)) Make(skin, model, "Slope", Anim::LayerFromSlope(Anim::GroupMeshes(model)));
			PropertyDropdown("Channel", s_Make.Channel, kChannels, 4);
			if (Button("From Vertex Color", ButtonVariant::Default, ButtonSize::Small)) Make(skin, model, "Color", Anim::LayerFromColor(Anim::GroupMeshes(model), s_Make.Channel));
			PropertyFloat("Noise Size", s_Make.NoiseSize, 0.01f, 0.001f, 1000.0f, "Size of the patches, mesh units");
			PropertyFloat("Contrast", s_Make.Contrast, 0.05f, 0.0f, 20.0f);
			if (Button("From Noise", ButtonVariant::Default, ButtonSize::Small)) Make(skin, model, "Noise", Anim::LayerFromNoise(Anim::GroupMeshes(model), s_Make.NoiseSize, s_Make.Contrast));
			PropertyInt("Material Slot", s_Make.Slot, 0.1f, 0, 255);
			if (Button("By Material", ButtonVariant::Default, ButtonSize::Small)) Make(skin, model, "Material", Anim::LayerFromMaterial(Anim::GroupMeshes(model), static_cast<uint32_t>(s_Make.Slot)));
		}
	}

	void DrawSkinWeights(Entity entity, InspectorContext&) {
		using namespace UI;

		ComponentDrawer::Draw<SkinWeightsComponent>("Vertex Groups", entity, [entity](auto& skin) mutable {
			const Ref<Model> source = VertexGroupModel(entity);
			const Model* model = source.get();
			if (!model) {
				TextWrapped("Vertex groups of a mesh: the entity needs a Mesh Renderer with a model.", TextVariant::Muted);
				return;
			}
			const bool rigged = model->IsSkinned();
			for (const auto& e : skin.Errors) TextWrapped(e.c_str(), TextVariant::Muted);
			if (!skin.Weights.Meshes.empty() && !Anim::Fits(skin.Weights, *model)) {
				size_t now = 0;
				for (const size_t count : Anim::VertexCounts(*model)) now += count;
				char text[200];
				std::snprintf(text, sizeof(text), "These groups were made for another mesh (%zu vertices, this one has %zu): they are kept, but not used.", skin.Weights.VertexCount(), now);
				TextWrapped(text, TextVariant::Warning);
				if (Button("Clear", ButtonVariant::Default, ButtonSize::Small)) {
					skin.Weights = {};
					skin.Locked.clear();
					skin.ActiveGroup = 0;
					skin.Changed();
				}
				return;
			}

			// Mode
			SculptSession& session = SculptSession::Get();
			if (session.IsWeightPainting() && WeightPaintSession::Get().GetEntity() == entity) {
				if (ButtonBlock("Back to Object Mode")) session.SetMode(InteractionMode::Object, entity);
			}
			else {
				const bool paints = WeightPaintSession::CanPaint(entity);
				ImGui::BeginDisabled(!paints);
				if (ButtonBlock("Weight Paint", ButtonVariant::Primary)) session.SetMode(InteractionMode::WeightPaint, entity);
				ImGui::EndDisabled();
				if (!paints) TextWrapped("This mesh is made again (terrain, Nature, geometry nodes, a cloth grid): it cannot be painted.", TextVariant::Muted);
			}

			const int maxInfluences = skin.Weights.MaxInfluences();
			char info[200];
			std::snprintf(info, sizeof(info), "%zu groups, %zu vertices, %zu weights, up to %d per vertex%s", skin.Weights.Groups.size(),
				skin.Weights.VertexCount(), skin.Weights.InfluenceCount(), maxInfluences, maxInfluences > 8 ? " (the 8 largest deform)" : "");
			TextWrapped(info, TextVariant::Muted);

			// ---- Groups ----
			ComponentDrawer::DrawSectionHeader("", "Vertex Groups");
			ComponentDrawer::BeginIndent();
			skin.Locked.resize(skin.Weights.Groups.size(), 0);
			DrawList(skin, static_cast<uint64_t>(entity.GetUUID()));
			DrawListButtons(skin, *model);

			// Add a group for a node of the skeleton that has none
			std::vector<std::string> candidates;
			if (rigged) for (const auto& node : model->GetSkeleton()->Nodes)
				if (!Anim::IsHelperNode(node.Name) && skin.Weights.FindGroup(node.Name) < 0) candidates.push_back(node.Name);
			if (!candidates.empty()) {
				s_Tools.AddChoice = std::clamp(s_Tools.AddChoice, 0, static_cast<int>(candidates.size()) - 1);
				PropertyDropdown("New Group", s_Tools.AddChoice, candidates, "A group for this node (it becomes a bone of the skin when painted)");
				if (Button("Add Group", ButtonVariant::Default, ButtonSize::Small)) {
					skin.ActiveGroup = skin.Weights.AddGroup(candidates[static_cast<size_t>(s_Tools.AddChoice)]);
					skin.Locked.resize(skin.Weights.Groups.size(), 0);
					skin.Changed();
				}
			}
			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "Active Group");
			ComponentDrawer::BeginIndent();
			DrawGroupTools(skin, *model);
			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "Make Group");
			ComponentDrawer::BeginIndent();
			DrawMakers(skin, *model);
			ComponentDrawer::EndIndent();
			if (!rigged) return;

			// ---- Automatic weights ----
			ComponentDrawer::DrawSectionHeader("", "Automatic Weights");
			ComponentDrawer::BeginIndent();
			static const char* kModes[] = { "Bone Heat", "Distance", "Nearest Bone" };
			PropertyDropdown("Method", s_Auto.Mode, kModes, 3,
				"Bone Heat: Blender's 'With Automatic Weights', heat spreading over the surface from each bone.\n"
				"Distance: smooth by distance to the bones. Nearest Bone: each vertex all to one bone (rigid parts)");
			if (s_Auto.Mode == 0) PropertyCheckbox("Bone Visibility", s_Auto.Visibility, "A bone warms only the vertices it sees without crossing the surface (a hand does not take the thigh)");
			PropertyCheckbox("All Nodes", s_Auto.AllNodes, "Every node of the skeleton, not only the bones the model was skinned to");
			PropertyInt("Max Influences", s_Auto.MaxInfluences, 0.1f, 1, 16);
			if (ButtonBlock("Generate Weights", ButtonVariant::Primary)) Generate(skin, *model);
			ComponentDrawer::EndIndent();

			// ---- Tools ----
			ComponentDrawer::DrawSectionHeader("", "Weight Tools");
			ComponentDrawer::BeginIndent();
			if (Button("Normalize All", ButtonVariant::Default, ButtonSize::Small)) {
				const auto locks = skin.LockMask();
				skin.Weights.NormalizeAll(&locks);
				skin.Changed();
				s_Message = "Every vertex adds up to 1";
			}
			if (Button("Clean All", ButtonVariant::Default, ButtonSize::Small)) {
				s_Message = std::to_string(skin.Weights.Clean(s_Tools.CleanThreshold)) + " small weights removed";
				const auto locks = skin.LockMask();
				skin.Weights.NormalizeAll(&locks);
				skin.Changed();
			}
			PropertyInt("Limit", s_Tools.Limit, 0.1f, 1, 16);
			if (Button("Limit Total", ButtonVariant::Default, ButtonSize::Small)) {
				s_Message = std::to_string(skin.Weights.LimitTotal(s_Tools.Limit)) + " weights over the limit removed";
				const auto locks = skin.LockMask();
				skin.Weights.NormalizeAll(&locks);
				skin.Changed();
			}
			PropertyInt("Steps", s_Tools.Steps, 0.1f, 1, 100);
			if (Button("Quantize", ButtonVariant::Default, ButtonSize::Small)) {
				skin.Weights.Quantize(s_Tools.Steps);
				skin.Changed();
				s_Message = "Weights in steps of 1/" + std::to_string(s_Tools.Steps);
			}
			if (Button("Mirror (flip)", ButtonVariant::Default, ButtonSize::Small)) Mirror(skin, *model, 0);
			ImGui::SameLine();
			if (Button("-X to +X", ButtonVariant::Default, ButtonSize::Small)) Mirror(skin, *model, +1);
			ImGui::SameLine();
			if (Button("+X to -X", ButtonVariant::Default, ButtonSize::Small)) Mirror(skin, *model, -1);
			if (!s_Message.empty()) TextWrapped(s_Message.c_str(), TextVariant::Muted);
			ComponentDrawer::EndIndent();
		});
	}

}
