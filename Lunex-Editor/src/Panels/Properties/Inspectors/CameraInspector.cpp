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

// Camera

namespace Lunex::Inspectors {

	void DrawCamera(Entity entity, InspectorContext&) {
		using namespace UI;
		
		ComponentDrawer::Draw<CameraComponent>("Camera", entity, [](auto& component) {
			auto& camera = component.Camera;

			PropertyCheckbox("Primary", component.Primary, "This camera will be used for rendering");

			ComponentDrawer::DrawSectionHeader("", "Projection");
			ComponentDrawer::BeginIndent();

			const char* projectionTypes[] = { "Perspective", "Orthographic" };
			int currentType = (int)camera.GetProjectionType();

			if (PropertyDropdown("Type", currentType, projectionTypes, 2)) {
				camera.SetProjectionType((SceneCamera::ProjectionType)currentType);
			}

			AddSpacing(SpacingValues::XS);

			if (camera.GetProjectionType() == SceneCamera::ProjectionType::Perspective) {
				float fov = glm::degrees(camera.GetPerspectiveVerticalFOV());
				if (PropertySlider("FOV", fov, 1.0f, 120.0f, "%.1f", "Field of View")) {
					camera.SetPerspectiveVerticalFOV(glm::radians(fov));
				}

				float nearClip = camera.GetPerspectiveNearClip();
				float farClip = camera.GetPerspectiveFarClip();

				if (PropertyFloat("Near", nearClip, 0.01f, 0.01f, farClip - 0.01f)) {
					camera.SetPerspectiveNearClip(nearClip);
				}

				if (PropertyFloat("Far", farClip, 0.1f, nearClip + 0.01f, 10000.0f)) {
					camera.SetPerspectiveFarClip(farClip);
				}
			}
			else {
				float orthoSize = camera.GetOrthographicSize();
				if (PropertyFloat("Size", orthoSize, 0.1f, 0.1f, 100.0f)) {
					camera.SetOrthographicSize(orthoSize);
				}

				float nearClip = camera.GetOrthographicNearClip();
				float farClip = camera.GetOrthographicFarClip();

				if (PropertyFloat("Near", nearClip, 0.1f, -1000.0f, farClip - 0.1f)) {
					camera.SetOrthographicNearClip(nearClip);
				}

				if (PropertyFloat("Far", farClip, 0.1f, nearClip + 0.1f, 1000.0f)) {
					camera.SetOrthographicFarClip(farClip);
				}

				PropertyCheckbox("Fixed Aspect", component.FixedAspectRatio);
			}

			ComponentDrawer::EndIndent();

			if (camera.GetProjectionType() == SceneCamera::ProjectionType::Perspective) {
				ComponentDrawer::DrawSectionHeader("", "Depth of Field");
				ComponentDrawer::BeginIndent();
				PropertyCheckbox("Enabled##dof", component.DepthOfField, "Blur what is out of focus (Vulkan: real lens in the path tracer, post-process in the raster engine)");
				if (component.DepthOfField) {
					PropertyFloat("Focus Distance", component.FocusDistance, 0.05f, 0.01f, 100000.0f, "Distance from the camera that is sharp");
					PropertyFloat("F-Stop", component.FStop, 0.05f, 0.05f, 64.0f, "Aperture: lower values blur more");
					PropertyInt("Blades", component.ApertureBlades, 0.1f, 0, 12, "Shape of the blur (0 = round)");
				}
				ComponentDrawer::EndIndent();
			}
		});
	}

}
