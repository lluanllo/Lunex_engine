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
#include "Assets/Animation/ActionAsset.h"
#include "Assets/Animation/AnimGraphAsset.h"
#include "Panels/AnimGraphPanel.h"
#include "Scene/Systems/AnimatorClips.h"
#include "Animation/Retarget/Retarget.h"
#include "Scene/Scene.h"
#include "Assets/Mesh/MeshAsset.h"
#include "Project/ProjectManager.h"
#include "Project/Project.h"
#include "Scene/Components.h"

#include <glm/gtc/type_ptr.hpp>
#include <imgui.h>

#include <algorithm>
#include <cctype>
#include <filesystem>

// Animator

namespace Lunex::Inspectors {

	namespace {
		// Relative to the project's assets when inside them (scenes stay portable)
		std::string StoredAssetPath(const std::filesystem::path& p) {
			std::error_code ec;
			const auto& assets = Project::GetActiveAssetDirectory();
			if (!assets.empty()) {
				auto rel = std::filesystem::relative(p, assets, ec);
				if (!ec && !rel.empty() && rel.string().rfind("..", 0) != 0) return rel.generic_string();
			}
			return p.generic_string();
		}

		// Retarget: another humanoid's clip onto this one
		struct RetargetUI {
			uint64_t Source = 0;
			int Clip = 0;
			Anim::RetargetOptions Options;
			std::string Message;
		};
		RetargetUI s_Retarget;

		void DrawRetarget(Entity entity, AnimatorComponent& component, const Model& model) {
			using namespace UI;
			Scene* scene = entity.GetScene();
			PropertyEntity("Source", scene, s_Retarget.Source, "Pick a character", false);
			Entity source = s_Retarget.Source ? scene->GetEntityByUUID(UUID(s_Retarget.Source)) : Entity{};
			const Model* from = source && source.HasComponent<MeshComponent>() && source.GetComponent<MeshComponent>().MeshModel ? source.GetComponent<MeshComponent>().MeshModel.get() : nullptr;
			if (!from || !from->IsSkinned()) {
				TextWrapped("Retarget: a clip of another rigged character (Mixamo, Rigify, Unreal or other names, any proportions and rest pose) baked into an action for this one.", TextVariant::Muted);
				return;
			}
			const AnimatorComponent* sourceAnimator = source.HasComponent<AnimatorComponent>() ? &source.GetComponent<AnimatorComponent>() : nullptr;
			const AnimatorComponent none;
			std::vector<std::string> clips;
			for (int i = 0; i < AnimatorClips::Count(*from, sourceAnimator ? *sourceAnimator : none); i++)
				clips.push_back(AnimatorClips::Resolve(*from, sourceAnimator ? *sourceAnimator : none, i).Name);
			if (clips.empty()) { TextWrapped("The source has no clips.", TextVariant::Muted); return; }
			s_Retarget.Clip = std::clamp(s_Retarget.Clip, 0, static_cast<int>(clips.size()) - 1);
			PropertyDropdown("Clip", s_Retarget.Clip, clips);

			// What each side was recognised as
			const Anim::HumanoidMap sm = Anim::DetectHumanoid(*from->GetSkeleton()), tm = Anim::DetectHumanoid(*model.GetSkeleton());
			std::string missing;
			for (size_t b = 0; b < Anim::kHumanBoneCount; b++)
				if (sm.Node[b] >= 0 && tm.Node[b] < 0) missing += std::string(missing.empty() ? "" : ", ") + Anim::HumanBoneName(static_cast<Anim::HumanBone>(b));
			Text("Bones found: source %d, this %d of %d", sm.Count(), tm.Count(), static_cast<int>(Anim::kHumanBoneCount));
			if (!missing.empty()) TextWrapped(("Not on this skeleton (they stay at rest): " + missing).c_str(), TextVariant::Muted);
			if (ImGui::TreeNode("Bone Map")) {
				for (size_t b = 0; b < Anim::kHumanBoneCount; b++) {
					if (sm.Node[b] < 0 && tm.Node[b] < 0) continue;
					ImGui::Text("%-16s %s  ->  %s", Anim::HumanBoneName(static_cast<Anim::HumanBone>(b)),
						sm.Node[b] >= 0 ? from->GetSkeleton()->Nodes[static_cast<size_t>(sm.Node[b])].Name.c_str() : "-",
						tm.Node[b] >= 0 ? model.GetSkeleton()->Nodes[static_cast<size_t>(tm.Node[b])].Name.c_str() : "-");
				}
				ImGui::TreePop();
			}
			PropertyCheckbox("Match Rest Pose", s_Retarget.Options.MatchRestPose, "Bones point where the source's point (a T-pose source on an A-pose character)");
			PropertyCheckbox("Move Hips", s_Retarget.Options.MoveHips, "The hips follow the source's motion, scaled by the hip heights");
			PropertyCheckbox("Fingers", s_Retarget.Options.Fingers);
			if (ButtonBlock("Retarget to Action", ButtonVariant::Primary)) {
				const auto& mesh = entity.GetComponent<MeshComponent>();
				const std::string stem = mesh.FilePath.empty() ? entity.GetName() : std::filesystem::path(mesh.FilePath).stem().string();
				std::filesystem::path file;
				std::string message;
				const int index = AnimatorClips::Retarget(*from, sourceAnimator, s_Retarget.Clip, model, component, stem, s_Retarget.Options, file, message);
				s_Retarget.Message = index >= 0 ? message + " -> " + AnimatorClips::StoredPath(file) : message;
				LNX_LOG_INFO("Retarget: {0}", s_Retarget.Message);
			}
			if (!s_Retarget.Message.empty()) TextWrapped(s_Retarget.Message.c_str(), TextVariant::Muted);
		}
	}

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

			// Combined list: model clips, then .luanim clips and .luaction actions
			const int clipCount = AnimatorClips::Count(*model, component);
			std::vector<std::string> names;
			std::vector<float> durations;
			for (int i = 0; i < clipCount; i++) {
				const AnimatorClip clip = AnimatorClips::Resolve(*model, component, i);
				const int assetIndex = i - static_cast<int>(clips.size());
				std::string label = clip.Name;
				if (assetIndex >= 0) label += AnimatorClips::IsAction(component.AnimationAssets[assetIndex]) ? " (.luaction)" : " (.luanim)";
				names.push_back(label);
				durations.push_back(clip.Duration);
			}

			if (names.empty()) {
				TextWrapped("No clips yet. Open the Animation Editor to author a .luanim clip, or drop a .luaction here.", TextVariant::Muted);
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

				int assetIndex = index - static_cast<int>(clips.size());
				// An imported clip becomes a Blender-style action: F-curves per bone channel, editable and shareable
				if (assetIndex < 0 && Button("Convert to Action (.luaction)", ButtonVariant::Default, ButtonSize::Small)) {
					std::string stem = entity.GetComponent<MeshComponent>().FilePath.empty() ? std::string("Model")
						: std::filesystem::path(entity.GetComponent<MeshComponent>().FilePath).stem().string();
					Ref<ActionAsset> action;
					std::filesystem::path file;
					const int converted = AnimatorClips::EditableAction(*model, component, index, stem, action, file);
					if (converted >= 0) {
						component.ClipIndex = converted;
						component.Time = 0.0f;
						LNX_LOG_INFO("Clip '{0}' converted to {1} ({2} curves)", clips[index]->Name, AnimatorClips::StoredPath(file), action->Data.Curves.size());
					}
				}
				// Remove an authored clip from the list (the file stays on disk)
				if (assetIndex >= 0 && Button("Remove Clip From Animator", ButtonVariant::Default, ButtonSize::Small)) {
					component.AnimationAssets.erase(component.AnimationAssets.begin() + assetIndex);
					component.ClipIndex = 0;
				}
			}
			// Drop a .luanim or .luaction from the Content Browser to add it
			ImGui::Button("Drop a .luanim / .luaction here", ImVec2(-1.0f, 0.0f));
			if (ImGui::BeginDragDropTarget()) {
				if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("CONTENT_BROWSER_ITEM")) {
					const auto* data = static_cast<const ContentBrowserPayload*>(payload->Data);
					const std::string ext = data->Extension;
					if (ext == ".luanim" || ext == ".luaction") {
						const std::string stored = StoredAssetPath(data->FilePath);
						if (std::find(component.AnimationAssets.begin(), component.AnimationAssets.end(), stored) == component.AnimationAssets.end())
							component.AnimationAssets.push_back(stored);
						auto it = std::find(component.AnimationAssets.begin(), component.AnimationAssets.end(), stored);
						component.ClipIndex = static_cast<int>(clips.size() + (it - component.AnimationAssets.begin()));
						component.Time = 0.0f;
					}
				}
				ImGui::EndDragDropTarget();
			}
			if (ButtonBlock("Edit Animation", ButtonVariant::Primary)) {
				AnimationEditorPanel::OpenFor(entity);
			}
			ComponentDrawer::EndIndent();

			// ---- Animation graph ----
			ComponentDrawer::DrawSectionHeader("", "Graph");
			ComponentDrawer::BeginIndent();
			if (component.Graph.empty()) {
				TextWrapped("No graph: the clip above plays. A graph (.luanimgraph) is a node graph of state machines, blends and bone "
					"controllers that picks and mixes the clips, driven by parameters that scripts and blueprints set.", TextVariant::Muted);
				auto create = [&](Anim::AnimGraphDocument document) {
					const std::string stem = entity.GetComponent<MeshComponent>().FilePath.empty() ? std::string("Character")
						: std::filesystem::path(entity.GetComponent<MeshComponent>().FilePath).stem().string();
					const auto dir = Project::GetActiveAssetDirectory().empty() ? std::filesystem::path("Animations") : Project::GetActiveAssetDirectory() / "Animations";
					auto file = dir / (stem + ".luanimgraph");
					for (int n = 2; std::filesystem::exists(file); n++) file = dir / (stem + "_" + std::to_string(n) + ".luanimgraph");
					AnimGraphAsset asset(file.stem().string());
					asset.Set(std::move(document));
					if (asset.SaveToFile(file)) {
						component.Graph = StoredAssetPath(file);
						AnimGraphPanel::Open(file, entity);
					}
				};
				if (Button("New Graph", ButtonVariant::Primary, ButtonSize::Small)) create(Anim::NewDocument());
				if (ImGui::IsItemHovered()) ImGui::SetTooltip("Output Pose <- a Locomotion state machine with an Idle state");
				ImGui::SameLine();
				if (Button("Graph From Clips", ButtonVariant::Default, ButtonSize::Small)) {
					std::vector<std::string> clipNames;
					for (int i = 0; i < AnimatorClips::Count(*model, component); i++) clipNames.push_back(AnimatorClips::Resolve(*model, component, i).Name);
					create(Anim::FromClips(clipNames));
				}
				if (ImGui::IsItemHovered()) ImGui::SetTooltip("A state per clip and an Int parameter \"clip\" that picks it");
			}
			else {
				Text("Graph: %s", component.Graph.c_str());
				ImGui::SameLine();
				if (ImGui::SmallButton("Unlink")) { component.Graph.clear(); component.GraphRun = {}; }
				if (ButtonBlock("Open Graph Editor", ButtonVariant::Primary))
					AnimGraphPanel::Open(Project::ResolveAssetPath(component.Graph), entity);
				const auto& run = component.GraphRun;
				if (run.Instance && run.Instance->Document()) {
					const auto& doc = *run.Instance->Document();
					for (const auto& m : run.Instance->Messages()) TextWrapped(("! " + m.Text).c_str(), TextVariant::Muted);
					// What each state machine is doing
					for (const auto& m : run.Instance->Machines())
						Text("%s: %s%s  (%.2f s)", m.Name.c_str(), m.State.c_str(), m.InTransition ? "  (blending)" : "", m.StateTime);
					// Parameters: what scripts and blueprints set, here to try the graph by hand
					for (size_t i = 0; i < doc.Parameters.size(); i++) {
						const auto& p = doc.Parameters[i];
						ImGui::PushID(p.Name.c_str());
						float v = run.Instance->Get(p.Name);
						switch (p.Type) {
							case Anim::ParamType::Float: if (PropertyFloat(p.Name.c_str(), v, 0.01f)) component.SetParameter(p.Name, v); break;
							case Anim::ParamType::Int: { int k = int(v); if (PropertyInt(p.Name.c_str(), k)) component.SetParameter(p.Name, float(k)); break; }
							case Anim::ParamType::Bool: { bool b = v != 0.0f; if (PropertyCheckbox(p.Name.c_str(), b)) component.SetParameter(p.Name, b ? 1.0f : 0.0f); break; }
							case Anim::ParamType::Trigger:
								if (Button((std::string("Fire ") + p.Name).c_str(), ButtonVariant::Default, ButtonSize::Small)) component.SetParameter(p.Name, 1.0f);
								if (v != 0.0f) { ImGui::SameLine(); ImGui::TextDisabled("(set)"); }
								break;
							case Anim::ParamType::Vector: {
								glm::vec3 vec = run.Instance->GetVector(p.Name);
								if (PropertyVec3(p.Name.c_str(), vec, 0.05f)) component.SetVectorParameter(p.Name, vec);
								break;
							}
						}
						ImGui::PopID();
					}
				}
				else TextWrapped("The graph runs when the Animator plays (Play, or Preview In Editor).", TextVariant::Muted);

				// Root motion
				int mode = int(component.RootMotion);
				static const char* modes[] = { "Off", "In Place", "Apply" };
				if (PropertyDropdown("Root Motion", mode, modes, 3, "Off: the clips move the hips. In Place: their horizontal motion is taken off "
					"the root bone. Apply: it moves the entity instead (scripts read it either way)")) component.RootMotion = Anim::RootMotionMode(mode);
				if (component.RootMotion != Anim::RootMotionMode::Off) {
					PropertyText("Root Bone", component.RootMotionBone);
					if (ImGui::IsItemHovered()) ImGui::SetTooltip("Empty: the first bone (the hips of most rigs)");
					PropertyCheckbox("Root Rotation", component.RootMotionRotation, "Turning about the up axis turns the entity too");
				}
			}
			ImGui::Button("Drop a .luanimgraph here", ImVec2(-1.0f, 0.0f));
			if (ImGui::BeginDragDropTarget()) {
				if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("CONTENT_BROWSER_ITEM")) {
					const auto* data = static_cast<const ContentBrowserPayload*>(payload->Data);
					if (std::string(data->Extension) == ".luanimgraph") { component.Graph = StoredAssetPath(data->FilePath); component.GraphRun = {}; }
				}
				ImGui::EndDragDropTarget();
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

			ComponentDrawer::DrawSectionHeader("", "Retarget");
			ComponentDrawer::BeginIndent();
			DrawRetarget(entity, component, *model);
			ComponentDrawer::EndIndent();

			// ---- Rig debugging ----
			ComponentDrawer::DrawSectionHeader("", "Rig");
			ComponentDrawer::BeginIndent();
			PropertyCheckbox("Preserve Volume", component.PreserveVolume, "Dual quaternion skinning (Blender's Preserve Volume): twisted wrists, shoulders and necks keep their thickness");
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
