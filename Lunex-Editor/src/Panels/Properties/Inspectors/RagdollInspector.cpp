#include "stpch.h"
#include "Panels/Properties/Inspectors.h"

#include "UI/LunexUI.h"
#include "UI/Components/ComponentDrawer.h"
#include "UI/Controls/PropertyFields.h"
#include "Physics/Ragdoll/RagdollLayout.h"
#include "Resources/Mesh/Model.h"
#include "Scene/Components.h"
#include "Scene/Scene.h"

#include <imgui.h>

// Ragdoll

namespace Lunex::Inspectors {

	namespace {
		// The bones the ragdoll would choose now, at the pose the animator shows
		std::vector<std::string> ChosenBones(Entity entity, const RagdollComponent& ragdoll) {
			std::vector<std::string> names;
			const auto& mesh = entity.GetComponent<MeshComponent>();
			const Skeleton& skeleton = *mesh.MeshModel->GetSkeleton();
			std::vector<NodeTRS> pose;
			if (entity.HasComponent<AnimatorComponent>() && entity.GetComponent<AnimatorComponent>().Pose.size() == skeleton.Nodes.size())
				pose = entity.GetComponent<AnimatorComponent>().Pose;
			else AnimationSampler::SampleLocalPose(skeleton, nullptr, 0.0f, false, pose);

			const glm::mat4 world = entity.GetScene()->GetWorldTransform(entity);
			std::vector<glm::mat4> nodes, palette;
			AnimationSampler::NodeModelSpace(skeleton, pose, nodes);
			for (auto& m : nodes) m = world * m;
			AnimationSampler::ComputePalette(skeleton, pose, palette);

			RagdollFit fit = ragdoll.Fit();
			fit.Bones.clear();
			const RagdollLayout layout = Ragdoll::Fit(skeleton, nodes, mesh.MeshModel.get(), palette, world, fit);
			for (const auto& part : layout.Parts) names.push_back(skeleton.Nodes[part.Node].Name);
			return names;
		}
	}

	void DrawRagdoll(Entity entity, InspectorContext& context) {
		using namespace UI;
		ComponentDrawer::Draw<RagdollComponent>("Ragdoll", entity, [entity](auto& c) mutable {
			ComponentDrawer::BeginIndent();
			const bool skinned = entity.HasComponent<MeshComponent>() && entity.GetComponent<MeshComponent>().MeshModel &&
				entity.GetComponent<MeshComponent>().MeshModel->IsSkinned();
			if (!skinned) TextStyled("Needs a skinned mesh in the Mesh Renderer", TextVariant::Warning);

			PropertyCheckbox("Active", c.Active, "Physics moves the skeleton (scripts switch it while playing)");
			PropertyCheckbox("Hit Boxes", c.HitBoxes, "At rest the limbs follow the animation as bodies: rays and pushes reach them");
			PropertyCheckbox("Follow Body", c.FollowBody, "Active, the entity goes to the ground under the hips, so it gets up where it fell");
			Separator();
			PropertyFloat("Mass", c.Mass, 0.5f, 0.1f, 10000.0f, "Whole body, kg (shared by the parts by their volume)");
			PropertySlider("Swing Limit", c.SwingLimit, 0.0f, 150.0f, "%.0f deg", "How far a joint bends from the pose it had when the ragdoll took over");
			PropertySlider("Twist Limit", c.TwistLimit, 0.0f, 150.0f, "%.0f deg", "How far a bone turns around itself");
			PropertySlider("Hinge Range", c.HingeRange, 0.0f, 150.0f, "%.0f deg",
				"Knees and elbows (joints the animation always bends the same way) bend one way only: this far past what the animation showed");
			PropertySlider("Friction", c.Friction, 0.0f, 2.0f);
			PropertySlider("Bounce", c.Restitution, 0.0f, 1.0f);
			PropertySlider("Linear Damping", c.LinearDamping, 0.0f, 1.0f);
			PropertySlider("Angular Damping", c.AngularDamping, 0.0f, 1.0f, "%.2f", "Higher: limbs swing less");
			PropertyFloat("Blend Out", c.BlendOut, 0.02f, 0.0f, 5.0f, "Seconds back to the animation when it turns off");

			Separator();
			PropertySlider("Min Bone Length", c.MinBoneLength, 0.0f, 0.2f, "%.3f", "Share of the height: shorter bones (fingers, toes) ride on their parent");
			if (!skinned) { ComponentDrawer::EndIndent(); return; }

			const Skeleton& skeleton = *entity.GetComponent<MeshComponent>().MeshModel->GetSkeleton();
			std::vector<std::string> boneNames;
			for (const auto& n : skeleton.Nodes) if (n.BoneIndex >= 0) boneNames.push_back(n.Name);

			TextStyled(c.Bones.empty() ? "Bones: chosen from the skeleton" : "Bones with a body", TextVariant::Secondary);
			int remove = -1;
			for (size_t i = 0; i < c.Bones.size(); i++) {
				auto& bone = c.Bones[i];
				ImGui::PushID(static_cast<int>(i));
				ImGui::Separator();
				int index = 0;
				for (size_t b = 0; b < boneNames.size(); b++) if (boneNames[b] == bone.Name) index = static_cast<int>(b);
				if (!boneNames.empty() && PropertyDropdown("Bone", index, boneNames)) bone.Name = boneNames[index];
				PropertyFloat("Radius", bone.Radius, 0.002f, 0.0f, 10.0f, "0: fitted to the skin");
				PropertyFloat("Swing", bone.SwingLimit, 0.5f, -1.0f, 150.0f, "Degrees; below 0: the ragdoll's");
				PropertyFloat("Twist", bone.TwistLimit, 0.5f, -1.0f, 150.0f, "Degrees; below 0: the ragdoll's");
				PropertyEnum("Joint", bone.Joint, { "Auto", "Ball", "Hinge" });
				if (Button("Remove Bone", ButtonVariant::Default, ButtonSize::Small)) remove = static_cast<int>(i);
				ImGui::PopID();
			}
			if (remove >= 0) c.Bones.erase(c.Bones.begin() + remove);

			if (ButtonBlock("Choose From Skeleton")) {
				c.Bones.clear();
				for (const auto& name : ChosenBones(entity, c)) c.Bones.push_back(RagdollBone{ name });
			}
			if (!boneNames.empty() && ButtonBlock("+ Add Bone")) c.Bones.push_back(RagdollBone{ boneNames.front() });
			if (!c.Bones.empty() && ButtonBlock("Clear (choose them when playing)")) c.Bones.clear();

			if (c.Runtime) TextStyled(c.Active ? "Simulating" : "Following the animation", TextVariant::Success);
			ComponentDrawer::EndIndent();
		});
	}

}
