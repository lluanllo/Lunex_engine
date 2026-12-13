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

// 2D physics: rigidbody and colliders

namespace Lunex::Inspectors {

	void DrawRigidbody2D(Entity entity, InspectorContext&) {
		using namespace UI;
		
		ComponentDrawer::Draw<Rigidbody2DComponent>("Rigidbody 2D", entity, [](auto& component) {
			ComponentDrawer::DrawSectionHeader("", "Body Configuration");
			ComponentDrawer::BeginIndent();

			const char* bodyTypes[] = { "Static", "Dynamic", "Kinematic" };
			int currentType = (int)component.Type;

			if (PropertyDropdown("Type", currentType, bodyTypes, 3, "Defines how the body responds to physics")) {
				component.Type = (Rigidbody2DComponent::BodyType)currentType;
			}

			PropertyCheckbox("Fixed Rotation", component.FixedRotation, "Prevent rotation from physics");

			ComponentDrawer::EndIndent();
		});
	}

	void DrawBoxCollider2D(Entity entity, InspectorContext&) {
		using namespace UI;
		
		ComponentDrawer::Draw<BoxCollider2DComponent>("Box Collider 2D", entity, [](auto& component) {
			ComponentDrawer::DrawSectionHeader("", "Shape");
			ComponentDrawer::BeginIndent();

			PropertyVec2("Offset", component.Offset, 0.01f);
			PropertyVec2("Size", component.Size, 0.01f);

			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "Physics Material");
			ComponentDrawer::BeginIndent();

			PropertyFloat("Density", component.Density, 0.01f, 0.0f, 100.0f, "Mass per unit area");
			PropertyFloat("Friction", component.Friction, 0.01f, 0.0f, 1.0f, "Surface friction coefficient");
			PropertyFloat("Restitution", component.Restitution, 0.01f, 0.0f, 1.0f, "Bounciness (0 = no bounce, 1 = perfect bounce)");
			PropertyFloat("Restitution Threshold", component.RestitutionThreshold, 0.01f, 0.0f, 10.0f, "Minimum velocity for bounce");

			ComponentDrawer::EndIndent();
		});
	}

	void DrawCircleCollider2D(Entity entity, InspectorContext&) {
		using namespace UI;
		
		ComponentDrawer::Draw<CircleCollider2DComponent>("Circle Collider 2D", entity, [](auto& component) {
			ComponentDrawer::DrawSectionHeader("", "Shape");
			ComponentDrawer::BeginIndent();

			PropertyVec2("Offset", component.Offset, 0.01f);
			PropertyFloat("Radius", component.Radius, 0.01f, 0.01f);

			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "Physics Material");
			ComponentDrawer::BeginIndent();

			PropertyFloat("Density", component.Density, 0.01f, 0.0f, 100.0f, "Mass per unit area");
			PropertyFloat("Friction", component.Friction, 0.01f, 0.0f, 1.0f, "Surface friction coefficient");
			PropertyFloat("Restitution", component.Restitution, 0.01f, 0.0f, 1.0f, "Bounciness");
			PropertyFloat("Restitution Threshold", component.RestitutionThreshold, 0.01f, 0.0f, 10.0f);

			ComponentDrawer::EndIndent();
		});
	}

}
