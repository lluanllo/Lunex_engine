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

// Mesh renderer

namespace Lunex::Inspectors {

	void DrawMesh(Entity entity, InspectorContext&) {
		using namespace UI;
		
		ComponentDrawer::Draw<MeshComponent>("Mesh Renderer", entity, [entity](auto& component) mutable {
			if (entity.HasComponent<LooseGroundComponent>()) {
				TextStyled("Loose Ground makes this mesh: its size and look are there", TextVariant::Muted);
				return;
			}
			if (component.Generated && entity.HasComponent<NatureComponent>() && !entity.HasComponent<GeometryNodesComponent>()) {
				TextStyled("Nature makes this mesh, and its materials", TextVariant::Muted);
				return;
			}
			if (entity.HasComponent<HairComponent>()) {
				TextStyled("Hair makes this mesh, and its material", TextVariant::Muted);
				return;
			}
			ComponentDrawer::DrawSectionHeader("", "Model");
			ComponentDrawer::BeginIndent();

			const char* modelTypes[] = { "Cube", "Sphere", "Plane", "Cylinder", "Custom Model" };
			int currentType = (int)component.Type;

			if (PropertyDropdown("Type", currentType, modelTypes, 5)) {
				component.Type = (ModelType)currentType;
				if (component.Type != ModelType::FromFile) {
					component.ClearMeshAsset();
					component.CreatePrimitive(component.Type);
				}
			}

			if (component.Type == ModelType::FromFile) {
				AddSpacing(SpacingValues::XS);

				if (component.HasMeshAsset()) {
					auto meshAsset = component.GetMeshAsset();
					
					if (ComponentDrawer::BeginInfoCard("##MeshAssetInfo", 240.0f)) {
						TextStyled("MeshAsset", TextVariant::Success);
						
						SameLine(ImGui::GetContentRegionAvail().x - 50);
						TextStyled(".lumesh", TextVariant::Muted);

						std::filesystem::path assetPath(meshAsset->GetPath().string());
						{
							ScopedColor accentColor(ImGuiCol_Text, ComponentStyle::AccentColor());
							Text("%s", assetPath.filename().string().c_str());
						}

						AddSpacing(SpacingValues::XS);
						Separator();
						AddSpacing(SpacingValues::XS);

						const auto& metadata = meshAsset->GetMetadata();
						
						BeginColumns(2, false);
						SetColumnWidth(0, 100.0f);
						
						Label("Submeshes"); NextColumn();
						Text("%d", metadata.SubmeshCount); NextColumn();
						
						Label("Vertices"); NextColumn();
						Text("%d", metadata.VertexCount); NextColumn();
						
						Label("Triangles"); NextColumn();
						Text("%d", metadata.TriangleCount); NextColumn();
						
						Label("Source"); NextColumn();
						std::filesystem::path srcPath(meshAsset->GetSourcePath());
						Text("%s", srcPath.filename().string().c_str()); NextColumn();
						
						EndColumns();

						AddSpacing(SpacingValues::XS);
						
						if (Button("Remove Mesh", ButtonVariant::Danger, ButtonSize::Medium, Size(-1, 0))) {
							component.ClearMeshAsset();
						}
					}
					ComponentDrawer::EndInfoCard();
				}
				else if (component.MeshModel) {
					if (ComponentDrawer::BeginInfoCard("##ModelInfo", 220.0f)) {
						TextStyled("Legacy Model (not a MeshAsset)", TextVariant::Warning);
						
						std::filesystem::path modelPath(component.FilePath);
						{
							ScopedColor accentColor(ImGuiCol_Text, ComponentStyle::AccentColor());
							Text("%s", modelPath.filename().string().c_str());
						}

						AddSpacing(SpacingValues::XS);
						Separator();
						AddSpacing(SpacingValues::XS);

						uint32_t totalVertices = 0;
						uint32_t totalIndices = 0;
						for (const auto& mesh : component.MeshModel->GetMeshes()) {
							totalVertices += (uint32_t)mesh->GetVertices().size();
							totalIndices += (uint32_t)mesh->GetIndices().size();
						}

						BeginColumns(2, false);
						SetColumnWidth(0, 100.0f);
						
						Label("Submeshes"); NextColumn();
						Text("%zu", component.MeshModel->GetMeshes().size()); NextColumn();
						
						Label("Vertices"); NextColumn();
						Text("%d", totalVertices); NextColumn();
						
						Label("Triangles"); NextColumn();
						Text("%d", totalIndices / 3); NextColumn();
						
						EndColumns();

						AddSpacing(SpacingValues::XS);
						
						if (Button("Remove Model", ButtonVariant::Danger, ButtonSize::Medium, Size(-1, 0))) {
							component.FilePath.clear();
							component.MeshModel.reset();
						}
					}
					ComponentDrawer::EndInfoCard();
				}
				else {
					ComponentDrawer::DrawDropZone("Drop Mesh Asset Here\n(.lumesh, .obj, .fbx, .gltf, .glb, .dae)", Size(-1, 70));

					void* payloadData = nullptr;
					if (ComponentDrawer::AcceptDropPayload("CONTENT_BROWSER_ITEM", &payloadData)) {
						ContentBrowserPayload* data = (ContentBrowserPayload*)payloadData;
						std::string ext = data->Extension;
						
						if (ext == ".lumesh") {
							auto meshAsset = MeshAsset::LoadShared(data->FilePath);
							if (meshAsset) {
								component.SetMeshAsset(meshAsset);
								LNX_LOG_INFO("Loaded MeshAsset: {0}", data->FilePath);
							} else {
								LNX_LOG_ERROR("Failed to load MeshAsset: {0}", data->FilePath);
							}
						}
						else if (ext == ".obj" || ext == ".fbx" || ext == ".gltf" || ext == ".glb" || ext == ".dae") {
							component.LoadFromFile(data->FilePath);
							LNX_LOG_INFO("Loaded model (legacy): {0}", data->FilePath);
						}
						else if (ext == ".luprefab" || ext == ".lunex" || ext == ".lumat") {
							// Silently ignore non-mesh asset types dropped on mesh slot
						}
						else {
							LNX_LOG_WARN("Unsupported model format for Mesh Renderer: {0}", ext);
						}
					}
				}
			}

			ComponentDrawer::EndIndent();
		});
	}

}
