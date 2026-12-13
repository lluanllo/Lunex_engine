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

// Sprite and circle renderers

namespace Lunex::Inspectors {

	void DrawSpriteRenderer(Entity entity, InspectorContext&) {
		using namespace UI;
		
		ComponentDrawer::Draw<SpriteRendererComponent>("Sprite Renderer", entity, [](auto& component) {
			ComponentDrawer::DrawSectionHeader("", "Appearance");
			ComponentDrawer::BeginIndent();
			Color color(component.Color);
			if (PropertyColor4("Color", color)) {
				component.Color = glm::vec4(color);
			}
			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "Texture");
			ComponentDrawer::BeginIndent();

			if (component.Texture && component.Texture->IsLoaded()) {
				if (ComponentDrawer::BeginInfoCard("##TextureInfo", 90.0f)) {
					Image(component.Texture, Size(70, 70));
					
					SameLine();
					ImGui::BeginGroup();
					TextStyled("Loaded Texture", TextVariant::Primary);
					{
						ScopedColor hintColor(ImGuiCol_Text, ComponentStyle::HintColor());
						Text("Size: %dx%d", component.Texture->GetWidth(), component.Texture->GetHeight());
					}
					AddSpacing(SpacingValues::XS);
					if (Button("Remove", ButtonVariant::Danger, ButtonSize::Small, Size(80, 0))) {
						component.Texture.reset();
					}
					ImGui::EndGroup();
				}
				ComponentDrawer::EndInfoCard();
			}
			else {
				ComponentDrawer::DrawDropZone("Drop Texture Here\n(.png, .jpg, .bmp, .tga, .hdr)", Size(-1, 70));
			}

			void* payloadData = nullptr;
			if (ComponentDrawer::AcceptDropPayload("CONTENT_BROWSER_ITEM", &payloadData)) {
				ContentBrowserPayload* data = (ContentBrowserPayload*)payloadData;
				std::string ext = data->Extension;
				if (ext == ".png" || ext == ".jpg" || ext == ".jpeg" ||
					ext == ".bmp" || ext == ".tga" || ext == ".hdr") {
					Ref<Texture2D> texture = Texture2D::Create(data->FilePath);
					if (texture->IsLoaded())
						component.Texture = texture;
					else
						LNX_LOG_WARN("Could not load texture {0}", data->FilePath);
				}
				else {
					LNX_LOG_WARN("File is not a valid texture format");
				}
			}

			PropertyFloat("Tiling Factor", component.TilingFactor, 0.1f, 0.0f, 100.0f, "Texture repeat multiplier");

			ComponentDrawer::EndIndent();
		});
	}

	void DrawCircleRenderer(Entity entity, InspectorContext&) {
		using namespace UI;
		
		ComponentDrawer::Draw<CircleRendererComponent>("Circle Renderer", entity, [](auto& component) {
			ComponentDrawer::DrawSectionHeader("", "Appearance");
			ComponentDrawer::BeginIndent();

			Color color(component.Color);
			if (PropertyColor4("Color", color)) {
				component.Color = glm::vec4(color);
			}
			PropertySlider("Thickness", component.Thickness, 0.0f, 1.0f, "%.3f", "0 = Filled, 1 = Outline");
			PropertySlider("Fade", component.Fade, 0.0f, 1.0f, "%.3f", "Edge softness");

			ComponentDrawer::EndIndent();
		});
	}

}
