#include "stpch.h"
#include "Panels/Properties/Inspectors.h"

#include "UI/LunexUI.h"
#include "UI/Components/ComponentDrawer.h"
#include "UI/Controls/PropertyFields.h"
#include "UI/Controls/VertexGroupField.h"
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

// Cloth

namespace Lunex::Inspectors {

	void DrawCloth(Entity entity, InspectorContext& context) {
		using namespace UI;
		Scene* scene = context.ActiveScene;
		ComponentDrawer::Draw<ClothComponent>("Cloth", entity, [entity, scene](auto& c) mutable {
			ComponentDrawer::BeginIndent();
			PropertyCheckbox("Generate Grid", c.GenerateGrid, "Off: simulate the mesh of the Mesh component");
			if (c.GenerateGrid) {
				PropertyDragVec2("Size", c.Size, 0.05f);
				PropertyDragInt("Segments X", c.SegmentsX, 1, 128);
				PropertyDragInt("Segments Y", c.SegmentsY, 1, 128);
			}
			PropertyEnum("Pins", c.Pins, { "None", "Top Edge", "Top Corners", "Left Edge", "Four Corners", "All Edges", "Vertex Group" });
			if (c.Pins == ClothComponent::PinMode::Group) {
				if (c.GenerateGrid) TextWrapped("A vertex group pins the mesh of the Mesh component: turn Generate Grid off.", TextVariant::Warning);
				else VertexGroupField("Pin Group", c.PinGroup, nullptr, entity, "Weight 1 is pinned, less is held softly", entity);
			}
			if (c.Pins != ClothComponent::PinMode::None) PropertyEntity("Pinned To", scene, c.PinTarget, "This entity", false);
			Separator();
			PropertyFloat("Mass", c.Mass, 0.05f, 0.01f, 1000.0f, "Whole cloth, kg");
			PropertyFloat("Stretch", c.StretchCompliance, 0.00001f, 0.0f, 0.1f, "0 = does not stretch");
			PropertyFloat("Softness", c.BendCompliance, 0.0005f, 0.0f, 10.0f, "Bending: higher = softer folds");
			PropertyFloat("Damping", c.Damping, 0.02f, 0.0f, 10.0f);
			PropertyFloat("Thickness", c.Thickness, 0.002f, 0.001f, 1.0f, "Distance kept to the colliders");
			PropertySlider("Friction", c.Friction, 0.0f, 1.0f);
			Separator();
			PropertyFloat("Gravity Scale", c.GravityScale, 0.02f, -5.0f, 5.0f);
			PropertyVec3("Wind", c.Wind, 0.05f);
			PropertySlider("Turbulence", c.WindTurbulence, 0.0f, 2.0f);
			PropertyFloat("Air Drag", c.AirDrag, 0.02f, 0.0f, 10.0f);
			Separator();
			PropertyCheckbox("Push Bodies", c.PushBodies, "Dynamic rigid bodies feel the cloth");
			PropertyCheckbox("Self Collision", c.SelfCollision);
			PropertyCheckbox("Tearable", c.Tearable, "Edges stretched too much open up");
			if (c.Tearable) PropertySlider("Tear At", c.TearStretch, 1.05f, 4.0f, "x%.2f", "Length of an edge relative to its rest length");
			PropertyDragInt("Substeps", c.Substeps, 1, 32);
			if (c.Runtime) TextStyled("Simulating", TextVariant::Success);
			ComponentDrawer::EndIndent();
		});
	}

}
