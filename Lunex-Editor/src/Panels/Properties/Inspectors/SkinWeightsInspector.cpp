#include "stpch.h"
#include "Panels/Properties/Inspectors.h"

#include "UI/Controls/ValueSlider.h"
#include "UI/LunexUI.h"
#include "UI/Components/ComponentDrawer.h"
#include "UI/Controls/UIText.h"
#include "Animation/Skin/AutoWeights.h"
#include "Animation/Skin/SkinBinding.h"
#include "Editor/Sculpt/SculptSession.h"
#include "Editor/WeightPaint/WeightPaintSession.h"
#include "Resources/Mesh/Mesh.h"
#include "Resources/Mesh/Model.h"
#include "Scene/Components.h"

#include <imgui.h>

#include <algorithm>
#include <cctype>
#include <string>

// Skin Weights: Blender's vertex groups panel (lock, active, add / remove), the weight tools
// (normalize, clean, limit, quantize, mirror) and automatic weights from the bones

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
	}

	void DrawSkinWeights(Entity entity, InspectorContext&) {
		using namespace UI;

		ComponentDrawer::Draw<SkinWeightsComponent>("Skin Weights", entity, [entity](auto& skin) mutable {
			const MeshComponent* mesh = entity.HasComponent<MeshComponent>() ? &entity.GetComponent<MeshComponent>() : nullptr;
			const Model* model = mesh && mesh->MeshModel && mesh->MeshModel->IsSkinned() ? mesh->MeshModel.get() : nullptr;
			if (!model) {
				TextWrapped("Vertex groups of a skinned model: use a Mesh Renderer with a rigged model (FBX / glTF with bones).", TextVariant::Muted);
				return;
			}
			for (const auto& e : skin.Errors) TextWrapped(e.c_str(), TextVariant::Muted);

			// Mode
			SculptSession& session = SculptSession::Get();
			if (session.IsWeightPainting() && WeightPaintSession::Get().GetEntity() == entity) {
				if (ButtonBlock("Back to Object Mode")) session.SetMode(InteractionMode::Object, entity);
			}
			else if (ButtonBlock("Weight Paint", ButtonVariant::Primary)) session.SetMode(InteractionMode::WeightPaint, entity);

			const int maxInfluences = skin.Weights.MaxInfluences();
			char info[200];
			std::snprintf(info, sizeof(info), "%zu groups, %zu vertices, %zu weights, up to %d per vertex%s", skin.Weights.Groups.size(),
				skin.Weights.VertexCount(), skin.Weights.InfluenceCount(), maxInfluences, maxInfluences > 8 ? " (the 8 largest deform)" : "");
			TextWrapped(info, TextVariant::Muted);

			// ---- Groups ----
			ComponentDrawer::DrawSectionHeader("", "Vertex Groups");
			ComponentDrawer::BeginIndent();
			ImGui::SetNextItemWidth(-1.0f);
			ImGui::InputTextWithHint("##GroupFilter", "Search groups", s_Tools.Filter, sizeof(s_Tools.Filter));
			const std::string filter = Lower(s_Tools.Filter);
			skin.Locked.resize(skin.Weights.Groups.size(), 0);
			if (ImGui::BeginChild("##Groups", ImVec2(0.0f, 190.0f), ImGuiChildFlags_Borders)) {
				for (int g = 0; g < static_cast<int>(skin.Weights.Groups.size()); g++) {
					const std::string& name = skin.Weights.Groups[static_cast<size_t>(g)];
					if (!filter.empty() && Lower(name).find(filter) == std::string::npos) continue;
					ImGui::PushID(g);
					bool locked = skin.Locked[static_cast<size_t>(g)] != 0;
					if (UI::Checkbox("##Lock", &locked)) skin.Locked[static_cast<size_t>(g)] = locked ? 1 : 0;
					if (ImGui::IsItemHovered()) ImGui::SetTooltip("Lock: painting and normalizing leave this group alone");
					ImGui::SameLine();
					if (ImGui::Selectable(name.c_str(), g == skin.ActiveGroup)) skin.ActiveGroup = g;
					ImGui::PopID();
				}
			}
			ImGui::EndChild();

			// Add a group for a node of the skeleton that has none
			std::vector<std::string> candidates;
			for (const auto& node : model->GetSkeleton()->Nodes)
				if (!Anim::IsHelperNode(node.Name) && skin.Weights.FindGroup(node.Name) < 0) candidates.push_back(node.Name);
			if (!candidates.empty()) {
				s_Tools.AddChoice = std::clamp(s_Tools.AddChoice, 0, static_cast<int>(candidates.size()) - 1);
				PropertyDropdown("New Group", s_Tools.AddChoice, candidates, "A group for this node (it becomes a bone of the skin when painted)");
				if (Button("Add Group", ButtonVariant::Default, ButtonSize::Small)) {
					skin.ActiveGroup = skin.Weights.AddGroup(candidates[static_cast<size_t>(s_Tools.AddChoice)]);
					skin.Locked.resize(skin.Weights.Groups.size(), 0);
					skin.Changed();
				}
				ImGui::SameLine();
			}
			if (Button("Remove Group", ButtonVariant::Default, ButtonSize::Small) && skin.ActiveGroup >= 0 && skin.ActiveGroup < static_cast<int>(skin.Weights.Groups.size())) {
				skin.Locked.erase(skin.Locked.begin() + skin.ActiveGroup);
				skin.Weights.RemoveGroup(skin.ActiveGroup);
				skin.ActiveGroup = std::max(0, skin.ActiveGroup - 1);
				skin.Changed();
			}
			ImGui::SameLine();
			if (Button("Lock All", ButtonVariant::Default, ButtonSize::Small)) std::fill(skin.Locked.begin(), skin.Locked.end(), 1);
			ImGui::SameLine();
			if (Button("Unlock All", ButtonVariant::Default, ButtonSize::Small)) std::fill(skin.Locked.begin(), skin.Locked.end(), 0);
			ComponentDrawer::EndIndent();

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
			PropertyFloat("Clean Below", s_Tools.CleanThreshold, 0.001f, 0.0f, 0.5f);
			if (Button("Clean", ButtonVariant::Default, ButtonSize::Small)) {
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
