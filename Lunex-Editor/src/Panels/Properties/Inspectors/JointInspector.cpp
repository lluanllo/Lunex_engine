#include "stpch.h"
#include "Panels/Properties/Inspectors.h"

#include "Editor/Entities/JointSetup.h"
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

// Joint

namespace Lunex::Inspectors {

	void DrawJoint(Entity entity, InspectorContext& context) {
		using namespace UI;
		Scene* scene = context.ActiveScene;
		ComponentDrawer::Draw<JointComponent>("Joint", entity, [entity, scene](auto& c) mutable {
			using JT = JointComponent::JointType;
			ComponentDrawer::BeginIndent();
			Entity other = c.ConnectedEntity ? scene->GetEntityByUUID(c.ConnectedEntity) : Entity{};
			if (!entity.HasComponent<Rigidbody3DComponent>() || (other && !other.HasComponent<Rigidbody3DComponent>())) {
				TextWrapped("Both need a Rigidbody 3D and a collider.", TextVariant::Warning);
				if (Button("Add Them", ButtonVariant::Primary, ButtonSize::Small)) {
					JointSetup::EnsureBody(entity, true);
					if (other) JointSetup::EnsureBody(other, false);
				}
			}
			TextWrapped("In the viewport: drag its anchor, the end of its axis and its limits.", TextVariant::Muted);
			PropertyEnum("Type", c.Type, { "Fixed", "Ball Socket", "Hinge", "Slider", "Spring", "Rope" });
			PropertyEntity("Connected To", scene, c.ConnectedEntity, "World", true);
			PropertyVec3("Anchor", c.Anchor, 0.02f, "Local to this entity");
			if (c.Type == JT::Hinge || c.Type == JT::Slider || c.Type == JT::BallSocket) PropertyVec3("Axis", c.Axis, 0.02f, "Local to this entity");
			if (c.Type == JT::Hinge || c.Type == JT::Slider || c.Type == JT::BallSocket) {
				PropertyCheckbox("Limits", c.UseLimits);
				if (c.UseLimits) {
					PropertyFloat(c.Type == JT::Slider ? "Lower (m)" : "Lower (deg)", c.LowerLimit, 0.5f, -360.0f, 360.0f);
					PropertyFloat(c.Type == JT::Slider ? "Upper (m)" : "Upper (deg)", c.UpperLimit, 0.5f, -360.0f, 360.0f);
				}
			}
			if (c.Type == JT::Hinge || c.Type == JT::Slider) {
				PropertyCheckbox("Motor", c.UseMotor);
				if (c.UseMotor) {
					PropertyFloat(c.Type == JT::Slider ? "Speed (m/s)" : "Speed (deg/s)", c.MotorSpeed, 0.5f, -10000.0f, 10000.0f);
					PropertyFloat("Force", c.MotorForce, 0.5f, 0.0f, 100000.0f);
				}
			}
			if (c.Type == JT::Spring) {
				PropertyFloat("Stiffness", c.Stiffness, 1.0f, 0.0f, 100000.0f);
				PropertyFloat("Damping", c.SpringDamping, 0.05f, 0.0f, 1000.0f);
			}
			if (c.Type == JT::Rope) PropertyFloat("Length", c.RopeLength, 0.05f, 0.0f, 1000.0f, "0 = distance when the game starts");
			PropertyCheckbox("Collide Connected", c.CollideConnected);
			PropertyCheckbox("Breakable", c.Breakable);
			if (c.Breakable) PropertyFloat("Break Force (N)", c.BreakForce, 5.0f, 0.0f, 1000000.0f, "Force that breaks the joint");
			if (c.Broken) TextStyled("Broken", TextVariant::Danger);
			ComponentDrawer::EndIndent();
		});
	}

}
