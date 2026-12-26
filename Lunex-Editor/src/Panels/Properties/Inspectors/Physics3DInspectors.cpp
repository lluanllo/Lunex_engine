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
#include "Physics/PhysicsLayers.h"

#include <glm/gtc/type_ptr.hpp>
#include <imgui.h>

#include <algorithm>
#include <filesystem>

// 3D physics: rigidbody, colliders and character controller

namespace Lunex::Inspectors {

	void PropertyLayer(int& layer) {
		std::vector<std::string> names;
		std::vector<int> layers;
		int index = 0;
		for (int i = 0; i < PhysicsLayers::kCount; i++) {
			if (PhysicsLayers::Get().Names[i].empty() && i != layer) continue;
			if (i == layer) index = static_cast<int>(layers.size());
			names.push_back(PhysicsLayers::Name(i));
			layers.push_back(i);
		}
		if (UI::PropertyDropdown("Layer", index, names, "Collision layer: which ones it collides with is in Project Settings > Physics")) layer = layers[static_cast<size_t>(index)];
	}

	void DrawRigidbody3D(Entity entity, InspectorContext&) {
		using namespace UI;
		
		ComponentDrawer::Draw<Rigidbody3DComponent>("Rigidbody 3D", entity, [](auto& component) {
			ComponentDrawer::DrawSectionHeader("", "Body Configuration");
			ComponentDrawer::BeginIndent();

			const char* bodyTypes[] = { "Static", "Dynamic", "Kinematic" };
			int currentType = (int)component.Type;

			if (PropertyDropdown("Type", currentType, bodyTypes, 3, "Defines how the body responds to physics")) {
				component.Type = (Rigidbody3DComponent::BodyType)currentType;
			}
			PropertyLayer(component.Layer);

			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "Physics Material");
			ComponentDrawer::BeginIndent();

			PropertyFloat("Mass", component.Mass, 0.1f, 0.0f, 10000.0f, "Object mass (kg)");
			PropertyFloat("Friction", component.Friction, 0.01f, 0.0f, 1.0f, "Surface friction coefficient");
			PropertyFloat("Restitution", component.Restitution, 0.01f, 0.0f, 1.0f, "Bounciness (0 = no bounce, 1 = perfect bounce)");

			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "Damping");
			ComponentDrawer::BeginIndent();

			PropertyFloat("Linear Damping", component.LinearDamping, 0.01f, 0.0f, 1.0f, "Velocity damping (air resistance)");
			PropertyFloat("Angular Damping", component.AngularDamping, 0.01f, 0.0f, 1.0f, "Rotation damping");

			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "Constraints");
			ComponentDrawer::BeginIndent();

			PropertyVec3("Linear Factor", component.LinearFactor, 0.1f, "Lock movement on axes (0 = locked, 1 = free)");
			PropertyVec3("Angular Factor", component.AngularFactor, 0.1f, "Lock rotation on axes (0 = locked, 1 = free)");

			ComponentDrawer::EndIndent();

			if (component.Type == Rigidbody3DComponent::BodyType::Dynamic) {
				ComponentDrawer::DrawSectionHeader("", "At The Start");
				ComponentDrawer::BeginIndent();
				PropertyVec3("Velocity", component.StartVelocity, 0.1f, "Meters per second it is thrown with");
				PropertyVec3("Spin", component.StartSpin, 0.1f, "Radians per second around each axis");
				ComponentDrawer::EndIndent();
			}

			ComponentDrawer::DrawSectionHeader("", "Advanced");
			ComponentDrawer::BeginIndent();

			PropertyCheckbox("Is Trigger", component.IsTrigger, "Detect collisions without physical response");
			PropertyCheckbox("Use CCD", component.UseCCD, "Continuous Collision Detection (prevents tunneling)");

			if (component.UseCCD) {
				PropertyFloat("CCD Motion Threshold", component.CcdMotionThreshold, 0.01f, 0.0f, 10.0f, "Minimum motion to trigger CCD");
				PropertyFloat("CCD Swept Sphere Radius", component.CcdSweptSphereRadius, 0.01f, 0.0f, 10.0f, "Radius for swept sphere test");
			}

			ComponentDrawer::EndIndent();
		});
	}

	void DrawBoxCollider3D(Entity entity, InspectorContext&) {
		using namespace UI;
		
		ComponentDrawer::Draw<BoxCollider3DComponent>("Box Collider 3D", entity, [](auto& component) {
			ComponentDrawer::DrawSectionHeader("", "Shape");
			ComponentDrawer::BeginIndent();

			PropertyVec3("Offset", component.Offset, 0.01f, "Center offset from entity position");
			PropertyVec3("Half Extents", component.HalfExtents, 0.01f, "Half-size on each axis (full size = 2x this)");

			ComponentDrawer::EndIndent();
		});
	}

	void DrawSphereCollider3D(Entity entity, InspectorContext&) {
		using namespace UI;
		
		ComponentDrawer::Draw<SphereCollider3DComponent>("Sphere Collider 3D", entity, [](auto& component) {
			ComponentDrawer::DrawSectionHeader("", "Shape");
			ComponentDrawer::BeginIndent();

			PropertyVec3("Offset", component.Offset, 0.01f, "Center offset from entity position");
			PropertyFloat("Radius", component.Radius, 0.01f, 0.01f, 100.0f, "Sphere radius");

			ComponentDrawer::EndIndent();
		});
	}

	void DrawCapsuleCollider3D(Entity entity, InspectorContext&) {
		using namespace UI;
		
		ComponentDrawer::Draw<CapsuleCollider3DComponent>("Capsule Collider 3D", entity, [](auto& component) {
			ComponentDrawer::DrawSectionHeader("", "Shape");
			ComponentDrawer::BeginIndent();

			PropertyVec3("Offset", component.Offset, 0.01f, "Center offset from entity position");
			PropertyFloat("Radius", component.Radius, 0.01f, 0.01f, 100.0f, "Capsule radius");
			PropertyFloat("Height", component.Height, 0.01f, 0.01f, 100.0f, "Capsule cylinder height (excluding caps)");

			ComponentDrawer::EndIndent();
		});
	}

	void DrawCylinderCollider3D(Entity entity, InspectorContext&) {
		using namespace UI;
		
		ComponentDrawer::Draw<CylinderCollider3DComponent>("Cylinder Collider 3D", entity, [](auto& component) {
			ComponentDrawer::DrawSectionHeader("", "Shape");
			ComponentDrawer::BeginIndent();

			PropertyVec3("Offset", component.Offset, 0.01f, "Center offset from entity position");
			PropertyVec3("Half Extents", component.HalfExtents, 0.01f, "Half-size on each axis (x=radius, y=halfHeight, z=radius)");

			ComponentDrawer::EndIndent();
		});
	}

	void DrawConeCollider3D(Entity entity, InspectorContext&) {
		using namespace UI;
		
		ComponentDrawer::Draw<ConeCollider3DComponent>("Cone Collider 3D", entity, [](auto& component) {
			ComponentDrawer::DrawSectionHeader("", "Shape");
			ComponentDrawer::BeginIndent();

			PropertyVec3("Offset", component.Offset, 0.01f, "Center offset from entity position");
			PropertyFloat("Radius", component.Radius, 0.01f, 0.01f, 100.0f, "Cone base radius");
			PropertyFloat("Height", component.Height, 0.01f, 0.01f, 100.0f, "Cone height");

			ComponentDrawer::EndIndent();
		});
	}

	void DrawMeshCollider3D(Entity entity, InspectorContext&) {
		using namespace UI;
		
		ComponentDrawer::Draw<MeshCollider3DComponent>("Mesh Collider 3D", entity, [](auto& component) {
			ComponentDrawer::DrawSectionHeader("", "Collision Type");
			ComponentDrawer::BeginIndent();

			const char* collisionTypes[] = { "Convex", "Triangle Mesh" };
			int currentType = (int)component.Type;

			if (PropertyDropdown("Type", currentType, collisionTypes, 2, "Convex = fast, Triangle Mesh = accurate (static only)")) {
				component.Type = (MeshCollider3DComponent::CollisionType)currentType;
			}

			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "Mesh Source");
			ComponentDrawer::BeginIndent();

			PropertyCheckbox("Use Entity Mesh", component.UseEntityMesh, "Use the MeshComponent attached to this entity");

			if (!component.UseEntityMesh) {
				AddSpacing(SpacingValues::XS);
				TextWrapped("Custom mesh data can be assigned via script.", TextVariant::Muted);
			}

			ComponentDrawer::EndIndent();
		});
	}

	void DrawCharacterController3D(Entity entity, InspectorContext&) {
		using namespace UI;
		
		ComponentDrawer::Draw<CharacterController3DComponent>("Character Controller 3D", entity, [](auto& component) {
			ComponentDrawer::DrawSectionHeader("", "Capsule Shape");
			ComponentDrawer::BeginIndent();

			PropertyFloat("Radius", component.Radius, 0.01f, 0.01f, 10.0f, "Character capsule radius");
			PropertyFloat("Height", component.Height, 0.01f, 0.1f, 10.0f, "Character total height");
			PropertyLayer(component.Layer);

			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "Movement");
			ComponentDrawer::BeginIndent();

			PropertyFloat("Move Speed", component.MoveSpeed, 0.1f, 0.0f, 100.0f, "Default movement speed (m/s)");
			PropertyFloat("Jump Force", component.JumpForce, 0.1f, 0.0f, 50.0f, "Initial jump velocity (m/s)");
			PropertyFloat("Gravity Scale", component.GravityScale, 0.01f, 0.0f, 10.0f, "Multiplier for gravity");
			PropertyFloat("Ground Acceleration", component.GroundAcceleration, 0.1f, 0.1f, 100.0f, "How fast it reaches the speed it is asked for");
			PropertyFloat("Air Acceleration", component.AirAcceleration, 0.1f, 0.0f, 100.0f, "The same in the air");
			PropertyFloat("Push Mass", component.PushMass, 1.0f, 0.0f, 1000.0f, "Weight with which it pushes bodies and stands on them (kg)");
			PropertyFloat("Coyote Time", component.CoyoteTime, 0.01f, 0.0f, 1.0f, "Seconds after leaving the ground when it may still jump");

			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "In Water");
			ComponentDrawer::BeginIndent();

			PropertyCheckbox("Floats", component.Floats, "Water holds it up with its head out. Off: it walks on the bottom");
			if (component.Floats) PropertyFloat("Swim Speed", component.SwimSpeed, 0.01f, 0.0f, 3.0f, "Times the speed it is asked for, when it swims");

			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "Ground Detection");
			ComponentDrawer::BeginIndent();

			PropertyFloat("Step Height", component.StepHeight, 0.01f, 0.0f, 2.0f, "Max step the character can climb");
			PropertyFloat("Max Slope Angle", component.MaxSlopeAngle, 1.0f, 0.0f, 90.0f, "Max walkable slope in degrees");
			PropertyFloat("Skin Width", component.SkinWidth, 0.01f, 0.0f, 1.0f, "Small offset to prevent getting stuck");

			ComponentDrawer::EndIndent();
		});
	}

}
