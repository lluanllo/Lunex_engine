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

// Transform

namespace Lunex::Inspectors {

	void DrawTransform(Entity entity, InspectorContext&) {
		using namespace UI;
		
		ComponentDrawer::Draw<TransformComponent>("Transform", entity, [](auto& component) {
			Vec3Control("Translation", component.Translation);
			glm::vec3 rotation = glm::degrees(component.Rotation);
			if (Vec3Control("Rotation", rotation)) {
				component.Rotation = glm::radians(rotation);
			}
			Vec3Control("Scale", component.Scale, 1.0f);
		}, false); // Transform cannot be removed
	}

}
