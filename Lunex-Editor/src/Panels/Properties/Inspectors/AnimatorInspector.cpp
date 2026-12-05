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

#include <glm/gtc/type_ptr.hpp>
#include <imgui.h>

#include <algorithm>
#include <filesystem>

// Animator

namespace Lunex::Inspectors {

	void DrawAnimator(Entity entity, InspectorContext&) {
		using namespace UI;

		ComponentDrawer::Draw<AnimatorComponent>("Animator", entity, [entity](auto& component) mutable {
			Ref<Model> model;
			if (entity.HasComponent<MeshComponent>())
				model = entity.GetComponent<MeshComponent>().MeshModel;

			if (!model || !model->IsSkinned()) {
				TextWrapped("The Mesh Renderer on this entity has no skeleton. Import a rigged model (FBX/glTF with bones) to animate it.", TextVariant::Muted);
				return;
			}

			const auto& clips = model->GetAnimations();
			ComponentDrawer::DrawSectionHeader("", "Clip");
			ComponentDrawer::BeginIndent();

			// Combined list: model clips, then authored .luanim clips
			auto resolveAsset = [](const std::string& stored) {
				std::filesystem::path p(stored);
				if (p.is_relative() && Project::GetActive()) p = Project::GetActiveAssetDirectory() / p;
				return p;
			};
			std::vector<std::string> names;
			std::vector<float> durations;
			for (const auto& clip : clips) { names.push_back(clip->Name); durations.push_back(clip->GetDurationSeconds()); }
			for (const auto& stored : component.AnimationAssets) {
				auto asset = AnimationAsset::GetOrLoad(resolveAsset(stored));
				names.push_back(std::filesystem::path(stored).stem().string() + " (.luanim)");
				durations.push_back(asset ? asset->Duration : 0.0f);
			}

			if (names.empty()) {
				TextWrapped("No clips yet. Open the Animation Editor to author a .luanim clip.", TextVariant::Muted);
			}
			else {
				int index = glm::clamp(component.ClipIndex, 0, static_cast<int>(names.size()) - 1);
				if (PropertyDropdown("Animation", index, names, "Clip to play (crossfades while playing)")) {
					if (component.Playing) component.Play(index);   // smooth transition
					else { component.ClipIndex = index; component.Time = 0.0f; }
				}

				const float duration = durations[index];
				float time = duration > 0.0f ? std::fmod(component.Time, duration) : 0.0f;
				if (PropertySlider("Time", time, 0.0f, std::max(duration, 0.001f), "%.2f s", "Scrub the animation")) {
					component.Time = time;
				}
				Text("Bones: %d   Duration: %.2f s", model->GetSkeleton()->GetBoneCount(), duration);

				// Remove an authored clip from the list (the file stays on disk)
				int assetIndex = index - static_cast<int>(clips.size());
				if (assetIndex >= 0 && Button("Remove Clip From Animator", ButtonVariant::Default, ButtonSize::Small)) {
					component.AnimationAssets.erase(component.AnimationAssets.begin() + assetIndex);
					component.ClipIndex = 0;
				}
			}
			if (ButtonBlock("Edit Animation", ButtonVariant::Primary)) {
				AnimationEditorPanel::OpenFor(entity);
			}
			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "Playback");
			ComponentDrawer::BeginIndent();
			PropertyFloat("Speed", component.Speed, 0.01f, -5.0f, 5.0f, "Playback speed multiplier");
			PropertyCheckbox("Loop", component.Loop);
			PropertyCheckbox("Play On Start", component.PlayOnStart, "Start playing when entering Play mode");
			PropertyCheckbox("Preview In Editor", component.PreviewInEditor, "Animate in Edit mode");
			PropertyFloat("Blend Time", component.BlendDuration, 0.01f, 0.0f, 2.0f, "Crossfade duration when switching clips (seconds)");
			ComponentDrawer::EndIndent();

			// ---- Rig debugging ----
			ComponentDrawer::DrawSectionHeader("", "Rig");
			ComponentDrawer::BeginIndent();
			PropertyCheckbox("Show Skeleton", component.ShowSkeleton, "Draw the bones in the viewport");

			auto skeleton = model->GetSkeleton();
			std::vector<std::string> boneNames(skeleton->GetBoneCount() + 1);
			boneNames[0] = "None";
			for (const auto& [name, idx] : skeleton->BoneIndexByName)
				if (idx >= 0 && idx + 1 < static_cast<int>(boneNames.size())) boneNames[idx + 1] = name;
			int selected = component.DebugWeightsBone + 1;
			if (PropertyDropdown("Weights View", selected, boneNames,
				"Heatmap of the selected bone's vertex weights (blue = 0, red = 1)")) {
				component.DebugWeightsBone = selected - 1;
			}
			ComponentDrawer::EndIndent();

			// ---- Runtime IK ----
			ComponentDrawer::DrawSectionHeader("", "IK Chains");
			ComponentDrawer::BeginIndent();
			TextWrapped("Each chain bends its bones so the end bone reaches the target entity (applied after the animation).", TextVariant::Muted);

			std::vector<std::string> nodeNames;
			for (const auto& n : skeleton->Nodes)
				if (n.BoneIndex >= 0) nodeNames.push_back(n.Name);

			// Target candidates: every entity in the scene except this one
			std::vector<std::string> targetNames{ "None" };
			std::vector<uint64_t> targetIDs{ 0 };
			if (Scene* scene = entity.GetScene()) {
				auto view = scene->GetAllEntitiesWith<IDComponent, TagComponent>();
				for (auto e : view) {
					if (e == static_cast<entt::entity>(entity)) continue;
					targetIDs.push_back(static_cast<uint64_t>(view.template get<IDComponent>(e).ID));
					targetNames.push_back(view.template get<TagComponent>(e).Tag);
				}
			}

			int removeChain = -1;
			for (size_t i = 0; i < component.IKChains.size(); i++) {
				auto& chain = component.IKChains[i];
				ImGui::PushID(static_cast<int>(i));
				ImGui::Separator();
				PropertyCheckbox("Enabled", chain.Enabled);

				int boneIdx = 0;
				for (size_t b = 0; b < nodeNames.size(); b++) if (nodeNames[b] == chain.EndBone) boneIdx = static_cast<int>(b);
				if (!nodeNames.empty() && PropertyDropdown("End Bone", boneIdx, nodeNames, "Bone that reaches the target (hand, foot...)"))
					chain.EndBone = nodeNames[boneIdx];

				int targetIdx = 0;
				for (size_t t = 0; t < targetIDs.size(); t++) if (targetIDs[t] == chain.TargetEntity) targetIdx = static_cast<int>(t);
				if (PropertyDropdown("Target", targetIdx, targetNames, "Entity whose position the end bone follows"))
					chain.TargetEntity = targetIDs[targetIdx];

				float chainLen = static_cast<float>(chain.ChainLength);
				if (PropertyFloat("Chain Length", chainLen, 0.05f, 1.0f, 10.0f, "Joints above the end bone that bend (2 = arm / leg)"))
					chain.ChainLength = std::max(1, static_cast<int>(chainLen + 0.5f));
				PropertySlider("Weight", chain.Weight, 0.0f, 1.0f, "%.2f");
				if (Button("Remove Chain", ButtonVariant::Default, ButtonSize::Small)) removeChain = static_cast<int>(i);
				ImGui::PopID();
			}
			if (removeChain >= 0) component.IKChains.erase(component.IKChains.begin() + removeChain);

			if (ButtonBlock("+ Add IK Chain")) {
				AnimatorComponent::IKChain chain;
				auto it = std::find_if(nodeNames.begin(), nodeNames.end(), [](const std::string& n) { return n.find("Hand") != std::string::npos; });
				if (it != nodeNames.end()) chain.EndBone = *it;
				else if (!nodeNames.empty()) chain.EndBone = nodeNames.back();
				component.IKChains.push_back(chain);
			}
			ComponentDrawer::EndIndent();
		});
	}

}
