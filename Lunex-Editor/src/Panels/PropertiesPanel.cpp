/**
 * @file PropertiesPanel.cpp
 * @brief Properties Panel Implementation using Lunex UI Framework
 */

#include "stpch.h"
#include "Scripting/ScriptingEngine.h"
#include "Scripting/ScriptBuild.h"
#include "Scripting/ScriptReflection.h"
#include "PropertiesPanel.h"
#include "../UI/Graph/MaterialSurfaceUI.h"
#include "../UI/Graph/NodeWidgets.h"
#include "Assets/Materials/MaterialRegistry.h"
#include "Project/ProjectManager.h"
#include "ContentBrowserPanel.h"
#include "AnimationEditorPanel.h"
#include "BlueprintEditorPanel.h"
#include "AudioEditorPanel.h"
#include "Assets/Animation/AnimationAsset.h"
#include "Project/Project.h"

#include <glm/gtc/type_ptr.hpp>
#include <filesystem>

#include "Scene/Components.h"
#include "Assets/Mesh/MeshAsset.h"
#include "ImGui/ImGuiLayer.h"

namespace Lunex {
	extern const std::filesystem::path g_AssetPath;

	// ============================================================================
	// CONSTRUCTOR & SETUP
	// ============================================================================
	
	PropertiesPanel::PropertiesPanel(const Ref<Scene>& context) {
		SetContext(context);
	}

	void PropertiesPanel::SetContext(const Ref<Scene>& context) {
		m_Context = context;
		m_SelectedEntity = {};
	}

	void PropertiesPanel::SetSelectedEntity(Entity entity) {
		m_SelectedEntity = entity;
	}

	// ============================================================================
	// THUMBNAIL SYSTEM
	// ============================================================================

	Ref<Texture2D> PropertiesPanel::GetOrGenerateThumbnail(const Ref<MaterialAsset>& asset) {
		if (!asset) return nullptr;

		UUID assetID = asset->GetID();

		auto it = m_ThumbnailCache.find(assetID);
		if (it != m_ThumbnailCache.end() && it->second) {
			return it->second;
		}

		if (!m_PreviewRenderer) {
			LNX_LOG_INFO("MaterialPreviewRenderer initializing (lazy)...");
			try {
				m_PreviewRenderer = CreateScope<MaterialPreviewRenderer>();
				m_PreviewRenderer->SetResolution(128, 128);
				m_PreviewRenderer->SetAutoRotate(false);
			}
			catch (const std::exception& e) {
				LNX_LOG_ERROR("Failed to initialize MaterialPreviewRenderer: {0}", e.what());
				return nullptr;
			}
		}

		try {
			Ref<Texture2D> thumbnail = m_PreviewRenderer->RenderToTexture(asset);
			if (thumbnail) {
				m_ThumbnailCache[assetID] = thumbnail;
				return thumbnail;
			}
		}
		catch (const std::exception& e) {
			LNX_LOG_ERROR("Failed to generate thumbnail for material {0}: {1}", asset->GetName(), e.what());
		}

		return nullptr;
	}

	void PropertiesPanel::InvalidateMaterialThumbnail(UUID assetID) {
		auto it = m_ThumbnailCache.find(assetID);
		if (it != m_ThumbnailCache.end()) {
			m_ThumbnailCache.erase(it);
		}
	}

	void PropertiesPanel::ClearThumbnailCache() {
		m_ThumbnailCache.clear();
		LNX_LOG_TRACE("Cleared material thumbnail cache");
	}

	// ============================================================================
	// MAIN RENDER
	// ============================================================================

	void PropertiesPanel::OnImGuiRender() {
		using namespace UI;
		
		if (!BeginPanel("Properties")) {
			EndPanel();
			return;
		}
		
		if (m_SelectedEntity && m_SelectedEntity.GetScene() == m_Context.get()) {
			DrawComponents(m_SelectedEntity);
		}
		else {
			if (m_SelectedEntity && m_SelectedEntity.GetScene() != m_Context.get()) {
				m_SelectedEntity = {};
			}
			DrawEmptyState();
		}

		EndPanel();
	}
	
	void PropertiesPanel::DrawEmptyState() {
		using namespace UI;
		
		float windowWidth = ImGui::GetContentRegionAvail().x;
		float windowHeight = ImGui::GetWindowHeight();
		
		ImGui::SetCursorPosX((windowWidth - ImGui::CalcTextSize("No entity selected").x) * 0.5f);
		ImGui::SetCursorPosY(windowHeight * 0.4f);
		
		TextStyled("No entity selected", TextVariant::Muted);
	}

	// ============================================================================
	// DRAW COMPONENTS
	// ============================================================================

	void PropertiesPanel::DrawComponents(Entity entity) {
		using namespace UI;
		
		// Name + Add button
		const float h = ImGui::GetFrameHeight() + 6.0f;
		{
			ScopedStyle padding(ImGuiStyleVar_FramePadding, ImVec2(10.0f, ImGui::GetStyle().FramePadding.y + 3.0f));
			const float addWidth = ImGui::CalcTextSize("+  Add").x + 26.0f;
			if (entity.HasComponent<TagComponent>()) {
				auto& tag = entity.GetComponent<TagComponent>().Tag;
				char buffer[256];
				memset(buffer, 0, sizeof(buffer));
				strcpy_s(buffer, sizeof(buffer), tag.c_str());
				ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - addWidth - 6.0f);
				ImGui::PushFont(ImGuiLayer::Fonts().SemiBold, 0.0f);
				if (ImGui::InputText("##Tag", buffer, sizeof(buffer))) tag = std::string(buffer);
				ImGui::PopFont();
				ImGui::SameLine(0.0f, 6.0f);
			}
			if (Button("+  Add", ButtonVariant::Primary, ButtonSize::Medium, Size(addWidth, h))) {
				m_AddSearch[0] = 0;
				OpenPopup("AddComponent");
			}
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("Add a component");
		}

		ImGui::SetNextWindowSize(ImVec2(290.0f, 440.0f));
		if (ImGui::BeginPopup("AddComponent")) {
			if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
			ImGui::SetNextItemWidth(-FLT_MIN);
			ImGui::InputTextWithHint("##addsearch", "Search", m_AddSearch, sizeof(m_AddSearch));
			ImGui::Spacing();
			if (ImGui::BeginChild("##addlist")) {
				m_AddCategory = ComponentCategory::All;
				DisplayAddComponentEntry<CameraComponent>("Camera");
				DisplayAddComponentEntry<MeshComponent>("Mesh Renderer");
				DisplayAddComponentEntry<LightComponent>("Light");
				DisplayAddComponentEntry<ParticleSystemComponent>("Particle System");
				DisplayAddComponentEntry<SpriteRendererComponent>("Sprite Renderer");
				DisplayAddComponentEntry<CircleRendererComponent>("Circle Renderer");
				DisplayAddComponentEntry<AnimatorComponent>("Animator");
				DisplayAddComponentEntry<ScriptComponent>("C++ Script");
				DisplayAddComponentEntry<BlueprintComponent>("Blueprint");
				DisplayAddComponentEntry<AudioSourceComponent>("Audio Source");
				DisplayAddComponentEntry<AudioListenerComponent>("Audio Listener");
				DisplayAddComponentEntry<AudioReverbZoneComponent>("Audio Reverb Zone");
				DisplayAddComponentEntry<UIElementComponent>("UI Element");
				DisplayAddComponentEntry<Rigidbody3DComponent>("Rigidbody 3D");
				DisplayAddComponentEntry<BoxCollider3DComponent>("Box Collider 3D");
				DisplayAddComponentEntry<SphereCollider3DComponent>("Sphere Collider 3D");
				DisplayAddComponentEntry<CapsuleCollider3DComponent>("Capsule Collider 3D");
				DisplayAddComponentEntry<CylinderCollider3DComponent>("Cylinder Collider 3D");
				DisplayAddComponentEntry<ConeCollider3DComponent>("Cone Collider 3D");
				DisplayAddComponentEntry<MeshCollider3DComponent>("Mesh Collider 3D");
				DisplayAddComponentEntry<CharacterController3DComponent>("Character Controller 3D");
				DisplayAddComponentEntry<JointComponent>("Joint");
				DisplayAddComponentEntry<ClothComponent>("Cloth");
				DisplayAddComponentEntry<Rigidbody2DComponent>("Rigidbody 2D");
				DisplayAddComponentEntry<BoxCollider2DComponent>("Box Collider 2D");
				DisplayAddComponentEntry<CircleCollider2DComponent>("Circle Collider 2D");
			}
			ImGui::EndChild();
			ImGui::EndPopup();
		}

		// Categories in use
		std::vector<ComponentCategory> present;
		auto note = [&](bool has, ComponentCategory c) { if (has && std::find(present.begin(), present.end(), c) == present.end()) present.push_back(c); };
		note(entity.HasComponent<TransformComponent>(), ComponentCategory::Object);
		note(entity.HasComponent<CameraComponent>() || entity.HasComponent<MeshComponent>() || entity.HasComponent<LightComponent>() || entity.HasComponent<MaterialComponent>() ||
			entity.HasComponent<ParticleSystemComponent>() || entity.HasComponent<SpriteRendererComponent>() || entity.HasComponent<CircleRendererComponent>(), ComponentCategory::Rendering);
		note(entity.HasComponent<AnimatorComponent>(), ComponentCategory::Animation);
		note(entity.HasComponent<Rigidbody3DComponent>() || entity.HasComponent<BoxCollider3DComponent>() || entity.HasComponent<SphereCollider3DComponent>() ||
			entity.HasComponent<CapsuleCollider3DComponent>() || entity.HasComponent<CylinderCollider3DComponent>() || entity.HasComponent<ConeCollider3DComponent>() ||
			entity.HasComponent<MeshCollider3DComponent>() || entity.HasComponent<CharacterController3DComponent>() || entity.HasComponent<JointComponent>() ||
			entity.HasComponent<ClothComponent>() || entity.HasComponent<Rigidbody2DComponent>() || entity.HasComponent<BoxCollider2DComponent>() ||
			entity.HasComponent<CircleCollider2DComponent>(), ComponentCategory::Physics);
		note(entity.HasComponent<ScriptComponent>() || entity.HasComponent<BlueprintComponent>(), ComponentCategory::Logic);
		note(entity.HasComponent<AudioSourceComponent>() || entity.HasComponent<AudioListenerComponent>() || entity.HasComponent<AudioReverbZoneComponent>(), ComponentCategory::Audio);
		note(entity.HasComponent<UIElementComponent>(), ComponentCategory::Interface);
		ComponentDrawer::DrawFilterBar(present);
		AddSpacing(SpacingValues::XS);

		// Draw all components
		DrawTransformComponent(entity);
		DrawScriptComponent(entity);
		DrawCameraComponent(entity);
		DrawSpriteRendererComponent(entity);
		DrawCircleRendererComponent(entity);
		DrawMeshComponent(entity);
		DrawAnimatorComponent(entity);
		DrawParticleSystemComponent(entity);
		DrawBlueprintComponent(entity);
		DrawUIElementComponent(entity);
		DrawAudioComponents(entity);
		DrawClothComponent(entity);
		DrawJointComponent(entity);
		DrawMaterialComponent(entity);
		DrawLightComponent(entity);
		DrawRigidbody2DComponent(entity);
		DrawBoxCollider2DComponent(entity);
		DrawCircleCollider2DComponent(entity);
		DrawRigidbody3DComponent(entity);
		DrawBoxCollider3DComponent(entity);
		DrawSphereCollider3DComponent(entity);
		DrawCapsuleCollider3DComponent(entity);
		DrawCylinderCollider3DComponent(entity);
		DrawConeCollider3DComponent(entity);
		DrawMeshCollider3DComponent(entity);
		DrawCharacterController3DComponent(entity);
	}

	// ============================================================================
	// TRANSFORM COMPONENT
	// ============================================================================
	
	void PropertiesPanel::DrawTransformComponent(Entity entity) {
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

	// ============================================================================
	// SCRIPT COMPONENT
	// ============================================================================
	

	// ============================================================================
	// SCRIPT PUBLIC VARIABLES (Unity-style inspector)
	// ============================================================================

	namespace {

		// Edit-mode field: value = inspector override, or the default parsed from the source
		bool DrawScriptField(const ScriptFieldInfo& field, std::unordered_map<std::string, ScriptFieldValue>& overrides) {
			using namespace UI;
			auto it = overrides.find(field.Name);
			const bool overridden = (it != overrides.end() && it->second.Type == field.Default.Type);
			ScriptFieldValue value = overridden ? it->second : field.Default;
			bool changed = false;
			const char* tip = field.Tooltip.empty() ? nullptr : field.Tooltip.c_str();

			ImGui::PushID(field.Name.c_str());
			switch (field.Default.Type) {
				case ScriptFieldType::Float:
					changed = field.HasRange
						? PropertySlider(field.Name, value.Number.x, field.Min, field.Max, "%.3f", tip)
						: PropertyFloat(field.Name, value.Number.x, 0.05f, 0.0f, 0.0f, tip);
					break;
				case ScriptFieldType::Int: {
					int v = static_cast<int>(value.Number.x);
					BeginPropertyRow(field.Name, tip);
					ImGui::SetNextItemWidth(-1);
					if (ImGui::DragInt("##int", &v)) { value.Number.x = static_cast<float>(v); changed = true; }
					EndPropertyRow();
					break;
				}
				case ScriptFieldType::Bool: {
					bool b = value.Number.x != 0.0f;
					if (PropertyCheckbox(field.Name, b, tip)) { value.Number.x = b ? 1.0f : 0.0f; changed = true; }
					break;
				}
				case ScriptFieldType::Vec2: {
					glm::vec2 v(value.Number.x, value.Number.y);
					if (PropertyVec2(field.Name, v, 0.05f, tip)) { value.Number.x = v.x; value.Number.y = v.y; changed = true; }
					break;
				}
				case ScriptFieldType::Vec3: {
					glm::vec3 v(value.Number);
					if (PropertyVec3(field.Name, v, 0.05f, tip)) { value.Number = glm::vec4(v, 0.0f); changed = true; }
					break;
				}
				case ScriptFieldType::String: {
					char buf[512];
					strncpy_s(buf, value.String.c_str(), _TRUNCATE);
					BeginPropertyRow(field.Name, tip);
					ImGui::SetNextItemWidth(-1);
					if (ImGui::InputText("##str", buf, sizeof(buf))) { value.String = buf; changed = true; }
					EndPropertyRow();
					break;
				}
			}

			// Overridden values are marked and can be reset to the script's default
			if (overridden) {
				if (ImGui::BeginPopupContextItem("##fieldctx")) {
					if (ImGui::MenuItem("Reset to script default")) { overrides.erase(field.Name); ImGui::EndPopup(); ImGui::PopID(); return true; }
					ImGui::EndPopup();
				}
			}
			ImGui::PopID();

			if (changed) overrides[field.Name] = value;
			return changed;
		}

		// Play-mode field: edits the live variable inside the running script
		void DrawLiveScriptVariable(const VarMetadata& var) {
			using namespace UI;
			if (!var.DataPtr) return;
			const char* tip = var.Tooltip.empty() ? nullptr : var.Tooltip.c_str();
			ImGui::PushID(var.Name.c_str());
			switch (var.Type) {
				case VarType::Float: {
					float& f = *static_cast<float*>(var.DataPtr);
					if (var.HasRange) PropertySlider(var.Name, f, var.MinValue, var.MaxValue, "%.3f", tip);
					else PropertyFloat(var.Name, f, 0.05f, 0.0f, 0.0f, tip);
					break;
				}
				case VarType::Int: {
					BeginPropertyRow(var.Name, tip);
					ImGui::SetNextItemWidth(-1);
					ImGui::DragInt("##int", static_cast<int*>(var.DataPtr));
					EndPropertyRow();
					break;
				}
				case VarType::Bool: PropertyCheckbox(var.Name, *static_cast<bool*>(var.DataPtr), tip); break;
				case VarType::Vec2: {
					auto* v = static_cast<Lunex::Vec2*>(var.DataPtr);
					glm::vec2 g(v->x, v->y);
					if (PropertyVec2(var.Name, g, 0.05f, tip)) { v->x = g.x; v->y = g.y; }
					break;
				}
				case VarType::Vec3: {
					auto* v = static_cast<Lunex::Vec3*>(var.DataPtr);
					glm::vec3 g(v->x, v->y, v->z);
					if (PropertyVec3(var.Name, g, 0.05f, tip)) { v->x = g.x; v->y = g.y; v->z = g.z; }
					break;
				}
				case VarType::String: {
					auto* s = static_cast<std::string*>(var.DataPtr);
					char buf[512];
					strncpy_s(buf, s->c_str(), _TRUNCATE);
					BeginPropertyRow(var.Name, tip);
					ImGui::SetNextItemWidth(-1);
					if (ImGui::InputText("##str", buf, sizeof(buf))) *s = buf;
					EndPropertyRow();
					break;
				}
			}
			ImGui::PopID();
		}
	}

	void PropertiesPanel::DrawBlueprintComponent(Entity entity) {
		using namespace UI;
		ComponentDrawer::Draw<BlueprintComponent>("Blueprint", entity, [entity](auto& component) mutable {
			ComponentDrawer::BeginIndent();
			{
				auto resolve = [](const std::string& stored) {
					std::filesystem::path p(stored);
					if (p.is_relative() && Project::GetActive()) p = Project::GetActiveAssetDirectory() / p;
					return p;
				};
				if (component.BlueprintPath.empty()) {
					TextWrapped("Script this entity with nodes (events, flow, transform, physics, materials, particles...).", TextVariant::Muted);
					if (ButtonBlock("Create Blueprint", ButtonVariant::Primary)) {
						std::filesystem::path path = BlueprintEditorPanel::CreateForEntity(entity.GetComponent<TagComponent>().Tag);
						std::filesystem::path stored = path;
						if (Project::GetActive()) {
							std::error_code ec;
							auto rel = std::filesystem::relative(path, Project::GetActiveAssetDirectory(), ec);
							if (!ec && !rel.empty()) stored = rel;
						}
						component.BlueprintPath = stored.generic_string();
						if (auto* editor = BlueprintEditorPanel::Get()) editor->Open(path);
					}
				}
				else {
					TextStyled(std::filesystem::path(component.BlueprintPath).filename().string(), TextVariant::Primary);
					if (ButtonBlock("Edit Blueprint", ButtonVariant::Primary)) {
						if (auto* editor = BlueprintEditorPanel::Get()) editor->Open(resolve(component.BlueprintPath));
					}
					if (Button("Remove Blueprint", ButtonVariant::Default, ButtonSize::Small)) component.BlueprintPath.clear();

					// Exposed variables
					if (auto asset = component.BlueprintPath.empty() ? nullptr : Blueprint::BlueprintAsset::GetOrLoad(resolve(component.BlueprintPath))) {
						bool header = false;
						for (const auto& v : asset->Variables) {
							if (!v.Exposed) continue;
							if (!header) { ComponentDrawer::DrawSectionHeader("", "Variables"); header = true; }
							auto it = component.Values.find(v.Name);
							std::string text = it != component.Values.end() ? it->second : v.Default;
							BeginPropertyRow(v.Name, it != component.Values.end() ? "Changed on this entity (right-click to reset)" : nullptr);
							ImGui::SetNextItemWidth(-FLT_MIN);
							if (VariableField(("##" + v.Name).c_str(), v.Type, text)) component.Values[v.Name] = text;
							if (it != component.Values.end() && ImGui::BeginPopupContextItem(("##reset" + v.Name).c_str())) {
								if (ImGui::MenuItem("Reset to the blueprint value")) component.Values.erase(v.Name);
								ImGui::EndPopup();
							}
							EndPropertyRow();
						}
					}
				}
				// Drop an existing .lublueprint from the Content Browser
				if (ImGui::BeginDragDropTarget()) {
					if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("CONTENT_BROWSER_ITEM")) {
						auto* data = static_cast<const ContentBrowserPayload*>(payload->Data);
						if (std::string(data->Extension) == ".lublueprint") {
							std::filesystem::path p(data->FilePath);
							if (Project::GetActive()) {
								std::error_code ec;
								auto rel = std::filesystem::relative(p, Project::GetActiveAssetDirectory(), ec);
								if (!ec && !rel.empty()) p = rel;
							}
							component.BlueprintPath = p.generic_string();
						}
					}
					ImGui::EndDragDropTarget();
				}
			}
			ComponentDrawer::EndIndent();

		});
	}

	void PropertiesPanel::DrawScriptComponent(Entity entity) {
		using namespace UI;
		
		ComponentDrawer::Draw<ScriptComponent>("Script", entity, [](auto& component) {
			ComponentDrawer::DrawSectionHeader("", "C++ Scripts");
			ComponentDrawer::BeginIndent();

			for (size_t i = 0; i < component.GetScriptCount(); i++) {
				ScopedID scriptID((int)i);

				const std::string& scriptPath = component.GetScriptPath(i);
				std::filesystem::path path(scriptPath);
				std::string filename = path.filename().string();
				bool isLoaded = component.IsScriptLoaded(i);

				if (ComponentDrawer::BeginInfoCard("##ScriptCard" + std::to_string(i), 100.0f)) {
					{
						ScopedColor textColor(ImGuiCol_Text, ComponentStyle::HintColor());
						Text("Script #%d", (int)i + 1);
					}
					
					SameLine(ImGui::GetContentRegionAvail().x - 65);
					
					if (Button("Remove", ButtonVariant::Danger, ButtonSize::Small, Size(65, 0))) {
						component.RemoveScript(i);
						ComponentDrawer::EndInfoCard();
						break;
					}
					
					Separator();
					AddSpacing(SpacingValues::XS);
					
					{
						ScopedColor textColor(ImGuiCol_Text, ComponentStyle::AccentColor());
						Text("File:");
					}
					SameLine();
					TextWrapped(filename, TextVariant::Primary);
					
					AddSpacing(SpacingValues::XS);
					
					const auto resolved = ScriptBuild::ResolveScriptPath(scriptPath);
					const auto build = ScriptBuild::GetStatus(resolved);

					Text("Status:");
					SameLine();
					if (isLoaded) {
						TextStyled("Running", TextVariant::Success);
					}
					else if (build.State == ScriptBuildState::Compiling) {
						TextStyled("Compiling...", TextVariant::Warning);
					}
					else if (build.State == ScriptBuildState::Failed) {
						TextStyled(std::to_string(build.Errors.size()) + " error(s)", TextVariant::Danger);
					}
					else if (!ScriptBuild::NeedsCompile(resolved)) {
						TextStyled(build.Seconds > 0.0f ? "Compiled (" + std::to_string((int)(build.Seconds * 10) / 10.0f).substr(0, 4) + " s)" : "Up to date",
							TextVariant::Success);
					}
					else {
						TextStyled("Needs compile", TextVariant::Warning);
					}

					SameLine(ImGui::GetContentRegionAvail().x - 70);
					ImGui::BeginDisabled(build.State == ScriptBuildState::Compiling);
					if (Button("Compile", ButtonVariant::Default, ButtonSize::Small, Size(70, 0))) {
						ScriptBuild::CompileAsync(resolved);
					}
					ImGui::EndDisabled();
				}
				ComponentDrawer::EndInfoCard();

				// Compiler errors (first few lines; the full output is in the Console)
				{
					const auto build = ScriptBuild::GetStatus(ScriptBuild::ResolveScriptPath(scriptPath));
					if (build.State == ScriptBuildState::Failed) {
						ScopedColor errColor(ImGuiCol_Text, Colors::Danger());
						for (size_t e = 0; e < build.Errors.size() && e < 6; e++) {
							std::string line = build.Errors[e];
							auto pos = line.find_last_of("\\/");
							if (pos != std::string::npos && pos < line.find(':', 3)) line = line.substr(pos + 1);
							TextWrapped(line, TextVariant::Primary);
						}
					}
				}

				// Public variables
				if (i >= component.FieldOverrides.size()) component.FieldOverrides.resize(component.GetScriptCount());
				ScriptPlugin* plugin = (i < component.ScriptPluginInstances.size())
					? static_cast<ScriptPlugin*>(component.ScriptPluginInstances[i]) : nullptr;

				if (plugin && plugin->IsLoaded() && plugin->GetModule()) {
					auto vars = plugin->GetModule()->GetPublicVariables();
					if (!vars.empty()) {
						ComponentDrawer::DrawSectionHeader("", "Variables (live)");
						for (const auto& var : vars) DrawLiveScriptVariable(var);
					}
				}
				else {
					const auto& fields = ScriptReflection::GetFields(ScriptBuild::ResolveScriptPath(scriptPath));
					if (!fields.empty()) {
						ComponentDrawer::DrawSectionHeader("", "Variables");
						for (const auto& field : fields) DrawScriptField(field, component.FieldOverrides[i]);
					}
				}
				AddSpacing(SpacingValues::XS);
			}

			// Add Script button
			{
				ScopedColor colors({
					{ImGuiCol_Button, ComponentStyle::BgMedium()},
					{ImGuiCol_Border, ComponentStyle::AccentColor()}
				});
				ScopedStyle borderSize(ImGuiStyleVar_FrameBorderSize, 1.0f);
				
				if (Button("+ Add Script", ButtonVariant::Default, ButtonSize::Large, Size(-1, 35))) {
					// Drag & drop zone
				}
			}

			// Drag and drop
			void* payloadData = nullptr;
			if (ComponentDrawer::AcceptDropPayload("CONTENT_BROWSER_ITEM", &payloadData)) {
				ContentBrowserPayload* data = (ContentBrowserPayload*)payloadData;
				std::string ext = data->Extension;
				if (ext == ".cpp" || ext == ".h") {
					component.AddScript(data->RelativePath);
					LNX_LOG_INFO("Added script: {0}", data->RelativePath);
				}
				else {
					LNX_LOG_WARN("Only .cpp files are valid C++ scripts");
				}
			}

			ComponentDrawer::EndIndent();

			if (component.GetScriptCount() > 0) {
				AddSpacing(SpacingValues::XS);
				TextWrapped("Expose variables with RegisterVar(\"Name\", &member) in Start(). Right-click an edited value to reset it.", TextVariant::Muted);
			}
		});
	}

	// ============================================================================
	// CAMERA COMPONENT
	// ============================================================================
	
	void PropertiesPanel::DrawCameraComponent(Entity entity) {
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

	// ============================================================================
	// SPRITE RENDERER COMPONENT
	// ============================================================================
	
	void PropertiesPanel::DrawSpriteRendererComponent(Entity entity) {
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

	// ============================================================================
	// CIRCLE RENDERER COMPONENT
	// ============================================================================
	
	// ============================================================================
	// PARTICLE SYSTEM COMPONENT
	// ============================================================================

	namespace {
		// Asset slot: shows the file name, accepts a drop from the Content Browser
		bool ParticleAssetField(const char* label, std::string& path, std::initializer_list<const char*> extensions) {
			using namespace UI;
			bool changed = false;
			BeginPropertyRow(label);
			const std::string shown = path.empty() ? std::string("(drop asset)") : std::filesystem::path(path).filename().string();
			ImGui::PushID(label);
			const float clearW = path.empty() ? 0.0f : ImGui::GetFrameHeight();
			ImGui::Button(shown.c_str(), ImVec2(ImGui::GetContentRegionAvail().x - clearW - (clearW > 0 ? 4.0f : 0.0f), 0));
			if (ImGui::BeginDragDropTarget()) {
				if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("CONTENT_BROWSER_ITEM")) {
					auto* data = static_cast<const ContentBrowserPayload*>(payload->Data);
					std::string ext = data->Extension;
					std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
					for (const char* e : extensions) {
						if (ext != e) continue;
						std::filesystem::path p(data->FilePath);
						if (Project::GetActive()) {
							std::error_code ec;
							auto rel = std::filesystem::relative(p, Project::GetActiveAssetDirectory(), ec);
							if (!ec && !rel.empty() && rel.native()[0] != '.') p = rel;
						}
						path = p.generic_string();
						changed = true;
					}
				}
				ImGui::EndDragDropTarget();
			}
			if (!path.empty()) {
				ImGui::SameLine(0, 4);
				if (ImGui::Button("x", ImVec2(clearW, 0))) { path.clear(); changed = true; }
			}
			ImGui::PopID();
			EndPropertyRow();
			return changed;
		}

		bool PropertyRange(const char* label, glm::vec2& range, float speed, const char* tooltip) {
			using namespace UI;
			glm::vec2 v = range;
			if (PropertyVec2(label, v, speed, tooltip)) { range = glm::vec2(std::min(v.x, v.y), std::max(v.x, v.y)); return true; }
			return false;
		}

		bool PropertyRGBA(const char* label, glm::vec4& color) {
			UI::Color c(color);
			if (UI::PropertyColor4(label, c)) { color = glm::vec4(c.r, c.g, c.b, c.a); return true; }
			return false;
		}
	}

	void PropertiesPanel::DrawParticleSystemComponent(Entity entity) {
		using namespace UI;
		using PSC = ParticleSystemComponent;

		ComponentDrawer::Draw<PSC>("Particle System", entity, [](auto& ps) {
			// Live controls
			{
				if (Button(ps.Playing ? "Stop" : "Play", ButtonVariant::Primary, ButtonSize::Small)) { if (ps.Playing) ps.Stop(); else ps.Play(); }
				SameLine();
				if (Button("Burst x10", ButtonVariant::Default, ButtonSize::Small)) ps.Emit(10);
				SameLine();
				if (Button("Clear", ButtonVariant::Default, ButtonSize::Small)) ps.Clear();
				SameLine();
				TextStyled(std::to_string(ps.Particles.size()) + " alive", TextVariant::Muted);
			}

			ComponentDrawer::DrawSectionHeader("", "Emission");
			ComponentDrawer::BeginIndent();
			PropertyCheckbox("Play On Start", ps.PlayOnStart);
			PropertyCheckbox("Preview In Editor", ps.PreviewInEditor, "Simulate in Edit mode (simple simulation, no entities)");
			PropertyCheckbox("Looping", ps.Looping);
			PropertyFloat("Duration", ps.Duration, 0.05f, 0.1f, 600.0f, "Seconds per emission cycle");
			PropertyFloat("Rate", ps.Rate, 0.5f, 0.0f, 10000.0f, "Particles per second");
			float burst = static_cast<float>(ps.Burst);
			if (PropertyFloat("Burst", burst, 1.0f, 0.0f, 10000.0f, "Particles emitted when each cycle starts")) ps.Burst = static_cast<int>(burst);
			float maxP = static_cast<float>(ps.MaxParticles);
			if (PropertyFloat("Max Particles", maxP, 10.0f, 1.0f, 100000.0f)) ps.MaxParticles = std::max(1, static_cast<int>(maxP));
			PropertyCheckbox("World Space", ps.WorldSpace, "Particles stay where they were born when the emitter moves");
			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "Shape");
			ComponentDrawer::BeginIndent();
			static const char* shapes[] = { "Point", "Sphere", "Box", "Cone" };
			int shape = static_cast<int>(ps.Shape);
			if (PropertyDropdown("Shape", shape, shapes, 4)) ps.Shape = static_cast<PSC::EmitterShape>(shape);
			if (ps.Shape == PSC::EmitterShape::Box) PropertyVec3("Size", ps.BoxSize, 0.05f);
			else if (ps.Shape != PSC::EmitterShape::Point) PropertyFloat("Radius", ps.ShapeRadius, 0.01f, 0.0f, 1000.0f);
			if (ps.Shape == PSC::EmitterShape::Cone) PropertySlider("Angle", ps.ConeAngle, 0.0f, 90.0f, "%.0f deg");
			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "Particles");
			ComponentDrawer::BeginIndent();
			PropertyRange("Lifetime", ps.Lifetime, 0.05f, "Min / max seconds");
			PropertyRange("Speed", ps.Speed, 0.05f, "Min / max initial speed");
			PropertyRange("Start Size", ps.StartSize, 0.01f, "Min / max size");
			PropertySlider("End Size", ps.EndSizeScale, 0.0f, 3.0f, "%.2fx", "Size multiplier at the end of the life");
			PropertyRange("Spin", ps.AngularSpeed, 1.0f, "Min / max degrees per second");
			PropertyRGBA("Start Color", ps.StartColor);
			PropertyRGBA("End Color", ps.EndColor);
			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "Forces");
			ComponentDrawer::BeginIndent();
			PropertyFloat("Gravity Scale", ps.GravityScale, 0.01f, -10.0f, 10.0f);
			PropertyFloat("Drag", ps.Drag, 0.01f, 0.0f, 20.0f);
			PropertyCheckbox("Collide With Ground", ps.CollideWithGround, "Simple simulation: bounce on a horizontal plane");
			if (ps.CollideWithGround) {
				PropertyFloat("Ground Height", ps.GroundHeight, 0.05f, -10000.0f, 10000.0f);
				PropertySlider("Bounce", ps.Bounce, 0.0f, 1.0f);
			}
			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "Render");
			ComponentDrawer::BeginIndent();
			static const char* modes[] = { "Billboard", "Mesh (.lumesh)", "Prefab (.luprefab)" };
			int mode = static_cast<int>(ps.Mode);
			if (PropertyDropdown("Particle", mode, modes, 3, "What every particle is")) ps.Mode = static_cast<PSC::RenderMode>(mode);
			static const char* sims[] = { "Simple (CPU)", "Physics (Rigidbody)" };
			int sim = static_cast<int>(ps.Simulation);
			if (PropertyDropdown("Simulation", sim, sims, 2, "Physics spawns real Rigidbody entities (Play mode)")) ps.Simulation = static_cast<PSC::SimulationMode>(sim);
			if (ps.Mode == PSC::RenderMode::Billboard) {
				ParticleAssetField("Texture", ps.TexturePath, { ".png", ".jpg", ".jpeg", ".tga" });
				PropertyCheckbox("Additive", ps.AdditiveBlend, "Additive blending (fire, sparks, magic)");
			}
			else if (ps.Mode == PSC::RenderMode::Mesh) {
				ParticleAssetField("Mesh", ps.MeshPath, { ".lumesh" });
				ParticleAssetField("Material", ps.MaterialPath, { ".lumat" });
			}
			else {
				ParticleAssetField("Prefab", ps.PrefabPath, { ".luprefab" });
				TextWrapped("Each particle instantiates the prefab (with its rigidbodies, colliders and scripts) in Play mode.", TextVariant::Muted);
			}
			if (ps.Simulation == PSC::SimulationMode::Physics) PropertyFloat("Particle Mass", ps.ParticleMass, 0.01f, 0.001f, 1000.0f);
			ComponentDrawer::EndIndent();
		});
	}

	void PropertiesPanel::DrawAnimatorComponent(Entity entity) {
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

			// Combined list: model clips, then authored .luanim clips
			auto resolveAsset = [](const std::string& stored) {
				std::filesystem::path p(stored);
				if (p.is_relative() && Project::GetActive()) p = Project::GetActiveAssetDirectory() / p;
				return p;
			};
			std::vector<std::string> names;
			std::vector<float> durations;
			for (const auto& clip : clips) { names.push_back(clip->Name); durations.push_back(clip->GetDurationSeconds()); }
			for (const auto& stored : component.AnimationAssets) {
				auto asset = AnimationAsset::GetOrLoad(resolveAsset(stored));
				names.push_back(std::filesystem::path(stored).stem().string() + " (.luanim)");
				durations.push_back(asset ? asset->Duration : 0.0f);
			}

			if (names.empty()) {
				TextWrapped("No clips yet. Open the Animation Editor to author a .luanim clip.", TextVariant::Muted);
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

				// Remove an authored clip from the list (the file stays on disk)
				int assetIndex = index - static_cast<int>(clips.size());
				if (assetIndex >= 0 && Button("Remove Clip From Animator", ButtonVariant::Default, ButtonSize::Small)) {
					component.AnimationAssets.erase(component.AnimationAssets.begin() + assetIndex);
					component.ClipIndex = 0;
				}
			}
			if (ButtonBlock("Edit Animation", ButtonVariant::Primary)) {
				AnimationEditorPanel::OpenFor(entity);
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

			// ---- Rig debugging ----
			ComponentDrawer::DrawSectionHeader("", "Rig");
			ComponentDrawer::BeginIndent();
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

	void PropertiesPanel::DrawCircleRendererComponent(Entity entity) {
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

	// ============================================================================
	// MESH COMPONENT
	// ============================================================================
	
	void PropertiesPanel::DrawMeshComponent(Entity entity) {
		using namespace UI;
		
		ComponentDrawer::Draw<MeshComponent>("Mesh Renderer", entity, [](auto& component) {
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
							auto meshAsset = MeshAsset::LoadFromFile(data->FilePath);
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

	// ============================================================================
	// MATERIAL COMPONENT
	// ============================================================================
	
	void PropertiesPanel::DrawMaterialComponent(Entity entity) {
		using namespace UI;

		ComponentDrawer::Draw<MaterialComponent>("Material", entity, [&](auto& component) {
			MeshComponent* mesh = entity.HasComponent<MeshComponent>() ? &entity.GetComponent<MeshComponent>() : nullptr;
			const bool isDefault = component.IsDefaultMaterial();
			const bool perSubmesh = mesh && mesh->HasPerSubmeshMaterials() && isDefault;

			// New material file next to the project's other materials, based on `source` (or empty)
			auto createMaterial = [&](const Ref<MaterialAsset>& source, const std::string& baseName) -> Ref<MaterialAsset> {
				std::filesystem::path folder;
				if (auto project = ProjectManager::GetActiveProject()) folder = project->GetAssetDirectory() / "Materials";
				if (folder.empty()) { LNX_LOG_WARN("Open a project to create materials"); return nullptr; }
				std::error_code ec;
				std::filesystem::create_directories(folder, ec);
				std::string safe;
				for (char c : baseName) safe += (std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-' || c == ' ') ? c : '_';
				if (safe.empty()) safe = "Material";
				std::filesystem::path path = folder / (safe + ".lumat");
				for (int i = 1; std::filesystem::exists(path); i++) path = folder / (safe + "." + (i < 10 ? "00" : i < 100 ? "0" : "") + std::to_string(i) + ".lumat");
				Ref<MaterialAsset> material = source ? source->Clone() : MaterialRegistry::Get().CreateNewMaterial(path.stem().string());
				material->SetName(path.stem().string());
				material->EnsureNodeGraph();
				if (!material->SaveToFile(path)) return nullptr;
				return MaterialRegistry::Get().LoadMaterial(path);
			};

			// ---- Slots: one per imported submesh material, or the entity's material ----
			Ref<MaterialAsset> current;
			if (perSubmesh) {
				static std::unordered_map<uint64_t, int> s_Slots;
				int& slot = s_Slots[static_cast<uint64_t>(entity.GetUUID())];
				std::vector<Ref<MaterialAsset>> slots;
				for (uint32_t i = 0; i < mesh->MeshModel->GetMeshes().size(); i++) {
					Ref<MaterialAsset> m = mesh->GetSubmeshMaterial(i);
					if (m && std::find(slots.begin(), slots.end(), m) == slots.end()) slots.push_back(m);
				}
				slot = std::clamp(slot, 0, std::max(0, static_cast<int>(slots.size()) - 1));
				const float rows = std::clamp(static_cast<float>(slots.size()), 2.0f, 6.0f);
				if (ImGui::BeginListBox("##slots", ImVec2(-FLT_MIN, rows * ImGui::GetTextLineHeightWithSpacing() + 6.0f))) {
					for (int i = 0; i < static_cast<int>(slots.size()); i++) {
						ImGui::PushID(i);
						if (ImGui::Selectable(slots[i]->GetName().c_str(), slot == i)) slot = i;
						ImGui::PopID();
					}
					ImGui::EndListBox();
				}
				if (!slots.empty()) current = slots[slot];
			}
			else if (!isDefault && component.Instance) current = component.Instance->GetBaseAsset();

			// ---- Data block row: browse, name, new, single user copy, unlink, node editor ----
			const float h = ImGui::GetFrameHeight();
			if (ImGui::Button("v##browse", ImVec2(h, h))) ImGui::OpenPopup("##materials");
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("Browse materials");
			if (ImGui::BeginPopup("##materials")) {
				auto all = MaterialRegistry::Get().GetAllMaterials();
				std::sort(all.begin(), all.end(), [](const auto& a, const auto& b) { return a->GetName() < b->GetName(); });
				for (const auto& m : all) {
					if (!m || m == MaterialRegistry::Get().GetDefaultMaterial() || m->GetPath().empty()) continue;
					ImGui::PushID(m.get());
					if (ImGui::MenuItem(m->GetName().c_str(), nullptr, m == current)) component.SetMaterialAsset(m);
					ImGui::PopID();
				}
				ImGui::EndPopup();
			}
			ImGui::SameLine(0.0f, 2.0f);
			if (current) {
				const float buttons = (h + 2.0f) * (perSubmesh ? 2.0f : 3.0f) + 62.0f;
				char name[128];
				strncpy_s(name, current->GetName().c_str(), sizeof(name) - 1);
				ImGui::SetNextItemWidth(std::max(60.0f, ImGui::GetContentRegionAvail().x - buttons));
				if (ImGui::InputText("##matname", name, sizeof(name), ImGuiInputTextFlags_EnterReturnsTrue) && name[0]) {
					current->SetName(name);
					if (!current->GetPath().empty()) current->Save();
				}
				ImGui::SameLine(0.0f, 2.0f);
				if (ImGui::Button("2##copy", ImVec2(h, h))) {
					if (auto copy = createMaterial(current, current->GetName())) component.SetMaterialAsset(copy);
				}
				if (ImGui::IsItemHovered()) ImGui::SetTooltip("Make a copy for this object (edits stop affecting the others)");
				ImGui::SameLine(0.0f, 2.0f);
				if (!perSubmesh) {
					if (ImGui::Button("x##unlink", ImVec2(h, h))) component.SetMaterialAsset(MaterialRegistry::Get().GetDefaultMaterial());
					if (ImGui::IsItemHovered()) ImGui::SetTooltip("Unlink the material");
					ImGui::SameLine(0.0f, 2.0f);
				}
				if (ImGui::Button("Nodes", ImVec2(60.0f, h)) && m_OnMaterialEditCallback) m_OnMaterialEditCallback(current);
				if (ImGui::IsItemHovered()) ImGui::SetTooltip("Open the node editor");
			}
			else if (ImGui::Button("+ New", ImVec2(-FLT_MIN, h))) {
				if (auto created = createMaterial(nullptr, entity.GetName())) component.SetMaterialAsset(created);
			}

			void* payloadData = nullptr;
			if (ComponentDrawer::AcceptDropPayload("CONTENT_BROWSER_ITEM", &payloadData)) {
				ContentBrowserPayload* data = (ContentBrowserPayload*)payloadData;
				if (std::string(data->Extension) == ".lumat") component.SetMaterialAsset(data->FilePath);
				else LNX_LOG_WARN("Only .lumat files are valid materials");
			}

			if (component.HasLocalOverrides()) {
				TextStyled("Values overridden by scripts on this entity", TextVariant::Warning);
				ImGui::SameLine();
				if (ImGui::SmallButton("Reset")) component.ResetOverrides();
			}

			// ---- Surface (Principled BSDF and whatever feeds it) ----
			if (current) {
				if (ImGui::CollapsingHeader("Surface", ImGuiTreeNodeFlags_DefaultOpen)) {
					if (UI::DrawMaterialSurface(current)) InvalidateMaterialThumbnail(current->GetID());
				}
			}
			else if (!perSubmesh) TextWrapped("Default material. Press New to give this object its own.", TextVariant::Muted);
		}, false); // Material cannot be removed independently
	}

	// ============================================================================
	// CLOTH / JOINT / GAME UI
	// ============================================================================

	namespace {
		// Entity picker: drop from the hierarchy, or choose from the list
		bool EntityField(const char* label, Scene* scene, uint64_t& id, const char* none, bool onlyBodies) {
			bool changed = false;
			Entity current = id ? scene->GetEntityByUUID(UUID(id)) : Entity{};
			std::string name = current ? current.GetName() : (id ? "(missing)" : none);
			UI::BeginPropertyRow(label);
			ImGui::SetNextItemWidth(-FLT_MIN);
			if (ImGui::BeginCombo((std::string("##") + label).c_str(), name.c_str())) {
				if (ImGui::Selectable(none, id == 0)) { id = 0; changed = true; }
				for (auto e : scene->GetAllEntitiesWith<TagComponent, IDComponent>()) {
					Entity entity{ e, scene };
					if (onlyBodies && !entity.HasComponent<Rigidbody3DComponent>()) continue;
					ImGui::PushID(static_cast<int>(static_cast<uint32_t>(e)));
					const uint64_t other = static_cast<uint64_t>(entity.GetUUID());
					if (ImGui::Selectable(entity.GetName().c_str(), other == id)) { id = other; changed = true; }
					ImGui::PopID();
				}
				ImGui::EndCombo();
			}
			if (ImGui::BeginDragDropTarget()) {
				if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("ENTITY_NODE")) {
					Entity dropped = *static_cast<const Entity*>(payload->Data);
					if (dropped) { id = static_cast<uint64_t>(dropped.GetUUID()); changed = true; }
				}
				ImGui::EndDragDropTarget();
			}
			UI::EndPropertyRow();
			return changed;
		}

		template<typename E>
		void EnumField(const char* label, E& value, const std::vector<std::string>& options) {
			int index = static_cast<int>(value);
			if (UI::PropertyDropdown(label, index, options)) value = static_cast<E>(index);
		}

		void Vec2Field(const char* label, glm::vec2& v, float speed) {
			UI::BeginPropertyRow(label);
			ImGui::SetNextItemWidth(-FLT_MIN);
			ImGui::DragFloat2((std::string("##") + label).c_str(), glm::value_ptr(v), speed);
			UI::EndPropertyRow();
		}
		void IntField(const char* label, int& v, int min, int max) {
			UI::BeginPropertyRow(label);
			ImGui::SetNextItemWidth(-FLT_MIN);
			ImGui::DragInt((std::string("##") + label).c_str(), &v, 0.2f, min, max);
			UI::EndPropertyRow();
		}
		void ColorField(const char* label, glm::vec4& c) {
			UI::BeginPropertyRow(label);
			ImGui::SetNextItemWidth(-FLT_MIN);
			ImGui::ColorEdit4((std::string("##") + label).c_str(), glm::value_ptr(c), ImGuiColorEditFlags_AlphaBar);
			UI::EndPropertyRow();
		}
		bool TextField(const char* label, std::string& text, bool multiline = false) {
			char buffer[2048];
			strncpy_s(buffer, text.c_str(), sizeof(buffer) - 1);
			UI::BeginPropertyRow(label);
			bool changed;
			if (multiline) changed = ImGui::InputTextMultiline((std::string("##") + label).c_str(), buffer, sizeof(buffer), ImVec2(-FLT_MIN, ImGui::GetTextLineHeight() * 3.5f));
			else {
				ImGui::SetNextItemWidth(-FLT_MIN);
				changed = ImGui::InputText((std::string("##") + label).c_str(), buffer, sizeof(buffer));
			}
			UI::EndPropertyRow();
			if (changed) text = buffer;
			return changed;
		}
	}

	void PropertiesPanel::DrawClothComponent(Entity entity) {
		using namespace UI;
		Scene* scene = m_Context.get();
		ComponentDrawer::Draw<ClothComponent>("Cloth", entity, [entity, scene](auto& c) mutable {
			ComponentDrawer::BeginIndent();
			PropertyCheckbox("Generate Grid", c.GenerateGrid, "Off: simulate the mesh of the Mesh component");
			if (c.GenerateGrid) {
				Vec2Field("Size", c.Size, 0.05f);
				IntField("Segments X", c.SegmentsX, 1, 128);
				IntField("Segments Y", c.SegmentsY, 1, 128);
			}
			EnumField("Pins", c.Pins, { "None", "Top Edge", "Top Corners", "Left Edge", "Four Corners", "All Edges" });
			if (c.Pins != ClothComponent::PinMode::None) EntityField("Pinned To", scene, c.PinTarget, "This entity", false);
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
			IntField("Substeps", c.Substeps, 1, 32);
			if (c.Runtime) TextStyled("Simulating", TextVariant::Success);
			ComponentDrawer::EndIndent();
		});
	}

	void PropertiesPanel::DrawJointComponent(Entity entity) {
		using namespace UI;
		Scene* scene = m_Context.get();
		ComponentDrawer::Draw<JointComponent>("Joint", entity, [entity, scene](auto& c) mutable {
			using JT = JointComponent::JointType;
			ComponentDrawer::BeginIndent();
			if (!entity.HasComponent<Rigidbody3DComponent>()) TextWrapped("Needs a Rigidbody 3D on this entity (and on the connected one).", TextVariant::Warning);
			EnumField("Type", c.Type, { "Fixed", "Ball Socket", "Hinge", "Slider", "Spring", "Rope" });
			EntityField("Connected To", scene, c.ConnectedEntity, "World", true);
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

	// ============================================================================
	// AUDIO
	// ============================================================================

	void PropertiesPanel::DrawAudioComponents(Entity entity) {
		using namespace UI;

		auto busRow = [](std::string& bus) {
			const auto buses = AudioEngine::GetBusNames();
			int index = 0;
			for (int i = 0; i < static_cast<int>(buses.size()); i++) if (buses[i] == bus) index = i;
			if (PropertyDropdown("Bus", index, buses)) bus = buses[index];
		};

		ComponentDrawer::Draw<AudioSourceComponent>("Audio Source", entity, [&](auto& c) {
			// Source: asset, file or event
			BeginPropertyRow("Source", "Audio asset (.luaudio), audio file, or event name");
			const float h = ImGui::GetFrameHeight();
			char buffer[260];
			strncpy_s(buffer, c.Source.c_str(), sizeof(buffer) - 1);
			ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - h - 4.0f);
			if (ImGui::InputTextWithHint("##source", "Drop a sound, or an event name", buffer, sizeof(buffer))) c.Source = buffer;
			if (ImGui::BeginDragDropTarget()) {
				if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("CONTENT_BROWSER_ITEM")) {
					const auto* data = static_cast<const ContentBrowserPayload*>(payload->Data);
					if (std::string(data->Extension) == ".luaudio" || AudioAsset::IsAudioFile(data->Extension)) c.Source = AudioAsset::MakeRelative(data->FilePath);
					else LNX_LOG_WARN("{0} is not a sound", data->FilePath);
				}
				ImGui::EndDragDropTarget();
			}
			ImGui::SameLine(0.0f, 4.0f);
			if (ImGui::Button("v##sources", ImVec2(h, h))) ImGui::OpenPopup("##sourcelist");
			if (ImGui::BeginPopup("##sourcelist")) {
				const auto events = AudioEngine::GetEventNames();
				if (events.empty()) ImGui::TextDisabled("No audio assets in the project");
				for (const std::string& name : events)
					if (ImGui::MenuItem(name.c_str())) c.Source = AudioAsset::MakeRelative(AudioEngine::FindEvent(name));
				ImGui::EndPopup();
			}
			EndPropertyRow();

			const auto file = AudioAsset::Resolve(c.Source);
			std::error_code ec;
			const bool exists = !c.Source.empty() && file.has_extension() && std::filesystem::exists(file, ec);
			static AudioVoice s_Preview = 0;
			const bool playing = AudioEngine::IsPlaying(s_Preview);
			if (Button(playing ? "Stop" : "Play", ButtonVariant::Primary, ButtonSize::Small, Size(70, 22))) {
				if (playing) AudioEngine::Stop(s_Preview, 0.05f);
				else {
					AudioPlayParams p;
					p.Preview = true;
					p.Volume = c.Volume;
					p.Pitch = c.Pitch;
					s_Preview = AudioEngine::Play(c.Source, p);
				}
			}
			if (exists) {
				SameLine();
				if (Button("Edit", ButtonVariant::Default, ButtonSize::Small, Size(60, 22))) if (auto* editor = AudioEditorPanel::Get()) editor->Open(file);
				if (file.extension() != ".luaudio") {
					SameLine();
					if (Button("Make asset", ButtonVariant::Default, ButtonSize::Small, Size(96, 22))) {
						const auto created = AudioEditorPanel::CreateFromFiles({ file });
						if (!created.empty()) c.Source = AudioAsset::MakeRelative(created);
					}
					if (ImGui::IsItemHovered()) ImGui::SetTooltip("Audio asset from this file: variations, bus, loop, 3D...");
				}
			}

			PropertyCheckbox("Play On Start", c.PlayOnStart);
			PropertySlider("Volume", c.Volume, 0.0f, 2.0f);
			PropertySlider("Pitch", c.Pitch, 0.1f, 3.0f);
			PropertyCheckbox("Mute", c.Mute);

			ComponentDrawer::DrawSectionHeader("", "Own settings");
			PropertyCheckbox("Override asset", c.Override, "Use the values below instead of the ones in the audio asset (plain files are 2D and play once by default)");
			if (c.Override) {
				busRow(c.Bus);
				PropertyCheckbox("Loop", c.Loop);
				PropertyCheckbox("Spatial", c.Spatial, "Heard from the place of the entity");
				if (c.Spatial) {
					PropertyDropdown("Attenuation", c.Rolloff, std::vector<std::string>{ "Inverse (natural)", "Linear", "Exponential", "None" });
					PropertyFloat("Min Distance", c.MinDistance, 0.05f, 0.01f, 10000.0f, "Full volume up to here");
					PropertyFloat("Max Distance", c.MaxDistance, 0.2f, 0.1f, 100000.0f, "Not heard past here");
					PropertySlider("Rolloff", c.RolloffFactor, 0.0f, 4.0f);
					PropertySlider("Doppler", c.Doppler, 0.0f, 3.0f);
					PropertySlider("Cone Inner", c.ConeInner, 0.0f, 360.0f, "%.0f deg");
					PropertySlider("Cone Outer", c.ConeOuter, 0.0f, 360.0f, "%.0f deg");
					if (c.ConeInner < 360.0f) PropertySlider("Outside Cone", c.ConeOuterGain, 0.0f, 1.0f);
					PropertyCheckbox("Occlusion", c.Occlusion, "Muffled when there are colliders in between");
				}
			}
		});

		ComponentDrawer::Draw<AudioListenerComponent>("Audio Listener", entity, [](auto& c) {
			PropertyCheckbox("Active", c.Active, "Without a listener the game is heard from the primary camera");
		});

		ComponentDrawer::Draw<AudioReverbZoneComponent>("Audio Reverb Zone", entity, [&](auto& c) {
			static const char* presets[] = { "Presets...", "Small room", "Hall", "Cave", "Cathedral", "Bathroom", "Forest" };
			static const float values[][3] = { { 0, 0, 0 }, { 0.25f, 0.35f, 0.6f }, { 0.4f, 0.75f, 0.45f }, { 0.65f, 0.88f, 0.25f }, { 0.7f, 0.97f, 0.35f }, { 0.5f, 0.45f, 0.1f }, { 0.12f, 0.6f, 0.9f } };
			int preset = 0;
			if (PropertyDropdown("Preset", preset, presets, 7) && preset > 0) { c.Wet = values[preset][0]; c.Room = values[preset][1]; c.Damp = values[preset][2]; }
			busRow(c.Bus);
			PropertyFloat("Radius", c.Radius, 0.1f, 0.1f, 10000.0f);
			PropertyFloat("Falloff", c.Falloff, 0.1f, 0.0f, 10000.0f, "Distance outside the radius where it fades");
			PropertySlider("Wet", c.Wet, 0.0f, 1.0f);
			PropertySlider("Room", c.Room, 0.0f, 1.0f);
			PropertySlider("Damping", c.Damp, 0.0f, 1.0f);
		});
	}

	void PropertiesPanel::DrawUIElementComponent(Entity entity) {
		using namespace UI;
		ComponentDrawer::Draw<UIElementComponent>("UI Element", entity, [](auto& c) {
			using ET = UIElementComponent::ElementType;
			ComponentDrawer::BeginIndent();
			EnumField("Type", c.Type, { "Panel", "Text", "Image", "Button", "Toggle", "Slider", "Progress Bar", "Input Field" });
			EnumField("Anchor", c.Anchor, { "Top Left", "Top", "Top Right", "Left", "Center", "Right", "Bottom Left", "Bottom", "Bottom Right", "Stretch" });
			const bool stretch = c.Anchor == UIElementComponent::AnchorPreset::Stretch;
			Vec2Field(stretch ? "Left / Top" : "Position", c.Position, 1.0f);
			Vec2Field(stretch ? "Right / Bottom" : "Size", c.Size, 1.0f);
			IntField("Order", c.Order, -1000, 1000);
			PropertyCheckbox("Visible", c.Visible);
			PropertyCheckbox("Interactable", c.Interactable);
			if (c.Type != ET::Image && c.Type != ET::Slider) {
				Separator();
				TextField("Text", c.Text, true);
				PropertyFloat("Font Size", c.FontSize, 0.5f, 4.0f, 400.0f);
				int align = c.TextAlign;
				if (PropertyDropdown("Align", align, std::vector<std::string>{ "Left", "Center", "Right" })) c.TextAlign = align;
				ColorField("Text Color", c.TextColor);
			}
			Separator();
			if (c.Type != ET::Text) ColorField("Color", c.Color);
			if (c.Type == ET::Button || c.Type == ET::InputField || c.Type == ET::Toggle) ColorField("Hover", c.HoverColor);
			if (c.Type == ET::Button) ColorField("Pressed", c.PressedColor);
			if (c.Type == ET::Slider || c.Type == ET::ProgressBar || c.Type == ET::Toggle) ColorField("Accent", c.AccentColor);
			if (c.Type != ET::Text) {
				PropertyFloat("Rounding", c.Rounding, 0.5f, 0.0f, 500.0f);
				PropertyFloat("Border", c.BorderSize, 0.1f, 0.0f, 50.0f);
				if (c.BorderSize > 0.0f) ColorField("Border Color", c.BorderColor);
			}
			if (c.Type == ET::Panel || c.Type == ET::Image || c.Type == ET::Button) {
				TextField("Image", c.ImagePath);
				if (ImGui::BeginDragDropTarget()) {
					if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("CONTENT_BROWSER_ITEM")) {
						const auto* data = static_cast<const ContentBrowserPayload*>(payload->Data);
						std::filesystem::path p(data->FilePath);
						if (Project::GetActive()) {
							std::error_code ec;
							auto rel = std::filesystem::relative(p, Project::GetActiveAssetDirectory(), ec);
							if (!ec && !rel.empty()) p = rel;
						}
						c.ImagePath = p.generic_string();
					}
					ImGui::EndDragDropTarget();
				}
			}
			if (c.Type == ET::Slider || c.Type == ET::ProgressBar) {
				Separator();
				PropertyFloat("Min", c.MinValue, 0.05f, -1e6f, 1e6f);
				PropertyFloat("Max", c.MaxValue, 0.05f, -1e6f, 1e6f);
				PropertyFloat("Value", c.Value, 0.01f, c.MinValue, c.MaxValue);
			}
			if (c.Type == ET::Toggle) PropertyCheckbox("Checked", c.Checked);
			if (c.Type == ET::Button || c.Type == ET::Toggle) {
				Separator();
				using CA = UIElementComponent::ClickAction;
				EnumField("On Click", c.Action, { "None (scripts)", "Load Scene", "Pause", "Resume", "Quit Game", "Save Game", "Load Game", "Show Element", "Hide Element", "Toggle Element" });
				if (c.Action == CA::LoadScene) TextField("Scene", c.ActionTarget);
				else if (c.Action == CA::SaveGame || c.Action == CA::LoadGame) TextField("Slot", c.ActionTarget);
				else if (c.Action == CA::ShowElement || c.Action == CA::HideElement || c.Action == CA::ToggleElement) TextField("Element", c.ActionTarget);
			}
			ComponentDrawer::EndIndent();
		});
	}

	// ============================================================================
	// LIGHT COMPONENT
	// ============================================================================
	
	void PropertiesPanel::DrawLightComponent(Entity entity) {
		using namespace UI;
		
		ComponentDrawer::Draw<LightComponent>("Light", entity, [](auto& component) {
			ComponentDrawer::DrawSectionHeader("", "Light Type");
			ComponentDrawer::BeginIndent();

			const char* lightTypes[] = { "Directional", "Point", "Spot" };
			int currentType = (int)component.GetType();

			if (PropertyDropdown("Type", currentType, lightTypes, 3, "Type of light source")) {
				component.SetType((LightType)currentType);
			}

			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "Appearance");
			ComponentDrawer::BeginIndent();

			glm::vec3 color = component.GetColor();
			if (PropertyColor("Color", color, "Light color")) {
				component.SetColor(color);
			}

			float intensity = component.GetIntensity();
			if (PropertyFloat("Intensity", intensity, 0.1f, 0.0f, 100.0f, "Light brightness")) {
				component.SetIntensity(intensity);
			}

			ComponentDrawer::EndIndent();

			if (component.GetType() == LightType::Point || component.GetType() == LightType::Spot) {
				ComponentDrawer::DrawSectionHeader("", "Range & Attenuation");
				ComponentDrawer::BeginIndent();

				float range = component.GetRange();
				if (PropertyFloat("Range", range, 0.1f, 0.1f, 1000.0f, "Maximum light distance")) {
					component.SetRange(range);
				}

				glm::vec3 attenuation = component.GetAttenuation();
				if (PropertyVec3("Attenuation", attenuation, 0.01f, "Constant, Linear, Quadratic")) {
					component.SetAttenuation(attenuation);
				}

				ComponentDrawer::EndIndent();
			}

			if (component.GetType() == LightType::Spot) {
				ComponentDrawer::DrawSectionHeader("", "Spotlight Cone");
				ComponentDrawer::BeginIndent();

				float innerAngle = component.GetInnerConeAngle();
				if (PropertySlider("Inner Angle", innerAngle, 0.0f, 90.0f, "%.1f", "Inner cone angle (full brightness)")) {
					component.SetInnerConeAngle(innerAngle);
				}

				float outerAngle = component.GetOuterConeAngle();
				if (PropertySlider("Outer Angle", outerAngle, 0.0f, 90.0f, "%.1f", "Outer cone angle (fades to zero)")) {
					component.SetOuterConeAngle(outerAngle);
				}

				ComponentDrawer::EndIndent();
			}
			
			if (component.GetType() == LightType::Directional) {
				ComponentDrawer::DrawSectionHeader("", "Sun / Sky");
				ComponentDrawer::BeginIndent();
				
				bool isSunLight = component.IsSunLight();
				if (PropertyCheckbox("Is Sun Light", isSunLight, "Mark this light as the primary sun that controls the skybox")) {
					component.SetIsSunLight(isSunLight);
				}
				
				if (isSunLight) {
					AddSpacing(SpacingValues::XS);
					
					bool linkToSkybox = component.GetLinkToSkyboxRotation();
					if (PropertyCheckbox("Link to Skybox", linkToSkybox, "Skybox rotation follows this light's direction")) {
						component.SetLinkToSkyboxRotation(linkToSkybox);
					}
					
					float skyboxMult = component.GetSkyboxIntensityMultiplier();
					if (PropertyFloat("Skybox Intensity", skyboxMult, 0.01f, 0.0f, 10.0f, "Multiplier for skybox brightness")) {
						component.SetSkyboxIntensityMultiplier(skyboxMult);
					}
					
					AddSpacing(SpacingValues::XS);
					Separator();
					AddSpacing(SpacingValues::XS);
					
					bool contributeAmbient = component.GetContributeToAmbient();
					if (PropertyCheckbox("Contribute to Ambient", contributeAmbient, "Add ambient light from sky")) {
						component.SetContributeToAmbient(contributeAmbient);
					}
					
					if (contributeAmbient) {
						float ambientContrib = component.GetAmbientContribution();
						if (PropertySlider("Ambient Amount", ambientContrib, 0.0f, 1.0f, "%.2f", "Amount of ambient light from sky")) {
							component.SetAmbientContribution(ambientContrib);
						}
						
						glm::vec3 groundColor = component.GetGroundColor();
						if (PropertyColor("Ground Color", groundColor, "Color for hemisphere ambient (bottom)")) {
							component.SetGroundColor(groundColor);
						}
					}
					
					AddSpacing(SpacingValues::XS);
					Separator();
					AddSpacing(SpacingValues::XS);
					
					TextWrapped("Sun Disk (Procedural Sky - Coming Soon)", TextVariant::Muted);
					
					BeginDisabled(true);
					bool renderSunDisk = component.GetRenderSunDisk();
					PropertyCheckbox("Render Sun Disk", renderSunDisk, "Show sun disk in procedural sky");
					
					if (renderSunDisk) {
						float diskSize = component.GetSunDiskSize();
						PropertyFloat("Disk Size", diskSize, 0.1f, 0.1f, 10.0f, "Size of the sun disk");
						
						float diskIntensity = component.GetSunDiskIntensity();
						PropertyFloat("Disk Intensity", diskIntensity, 0.1f, 0.0f, 100.0f, "Brightness of the sun disk");
					}
					EndDisabled();
					
					AddSpacing(SpacingValues::XS);
					Separator();
					AddSpacing(SpacingValues::XS);
					
					TextWrapped("Atmosphere (Procedural Sky - Coming Soon)", TextVariant::Muted);
					
					BeginDisabled(true);
					bool affectAtmo = component.GetAffectAtmosphere();
					PropertyCheckbox("Affect Atmosphere", affectAtmo, "Light affects atmospheric scattering");
					
					if (affectAtmo) {
						float atmoDensity = component.GetAtmosphericDensity();
						PropertyFloat("Density", atmoDensity, 0.01f, 0.0f, 5.0f, "Atmospheric density");
					}
					EndDisabled();
					
					AddSpacing(SpacingValues::XS);
					Separator();
					AddSpacing(SpacingValues::XS);
					
					TextWrapped("Time of Day (Coming Soon)", TextVariant::Muted);
					
					BeginDisabled(true);
					bool useTimeOfDay = component.GetUseTimeOfDay();
					PropertyCheckbox("Use Time of Day", useTimeOfDay, "Animate sun position based on time");
					
					if (useTimeOfDay) {
						float timeOfDay = component.GetTimeOfDay();
						PropertySlider("Time", timeOfDay, 0.0f, 24.0f, "%.1f h", "Current time (0-24 hours)");
						
						float timeSpeed = component.GetTimeOfDaySpeed();
						PropertyFloat("Speed", timeSpeed, 0.1f, 0.0f, 100.0f, "Time speed multiplier");
					}
					EndDisabled();
				}
				
				ComponentDrawer::EndIndent();
			}

			ComponentDrawer::DrawSectionHeader("", "Shadows");
			ComponentDrawer::BeginIndent();

			bool castShadows = component.GetCastShadows();
			if (PropertyCheckbox("Cast Shadows", castShadows, "Enable shadow casting")) {
				component.SetCastShadows(castShadows);
			}

			ComponentDrawer::EndIndent();
		});
	}

	// ============================================================================
	// RIGIDBODY 2D COMPONENT
	// ============================================================================
	
	void PropertiesPanel::DrawRigidbody2DComponent(Entity entity) {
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

	// ============================================================================
	// BOX COLLIDER 2D COMPONENT
	// ============================================================================
	
	void PropertiesPanel::DrawBoxCollider2DComponent(Entity entity) {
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

	// ============================================================================
	// CIRCLE COLLIDER 2D COMPONENT
	// ============================================================================
	
	void PropertiesPanel::DrawCircleCollider2DComponent(Entity entity) {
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

	// ============================================================================
	// RIGIDBODY 3D COMPONENT
	// ============================================================================
	
	void PropertiesPanel::DrawRigidbody3DComponent(Entity entity) {
		using namespace UI;
		
		ComponentDrawer::Draw<Rigidbody3DComponent>("Rigidbody 3D", entity, [](auto& component) {
			ComponentDrawer::DrawSectionHeader("", "Body Configuration");
			ComponentDrawer::BeginIndent();

			const char* bodyTypes[] = { "Static", "Dynamic", "Kinematic" };
			int currentType = (int)component.Type;

			if (PropertyDropdown("Type", currentType, bodyTypes, 3, "Defines how the body responds to physics")) {
				component.Type = (Rigidbody3DComponent::BodyType)currentType;
			}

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

	// ============================================================================
	// BOX COLLIDER 3D COMPONENT
	// ============================================================================
	
	void PropertiesPanel::DrawBoxCollider3DComponent(Entity entity) {
		using namespace UI;
		
		ComponentDrawer::Draw<BoxCollider3DComponent>("Box Collider 3D", entity, [](auto& component) {
			ComponentDrawer::DrawSectionHeader("", "Shape");
			ComponentDrawer::BeginIndent();

			PropertyVec3("Offset", component.Offset, 0.01f, "Center offset from entity position");
			PropertyVec3("Half Extents", component.HalfExtents, 0.01f, "Half-size on each axis (full size = 2x this)");

			ComponentDrawer::EndIndent();
		});
	}

	// ============================================================================
	// SPHERE COLLIDER 3D COMPONENT
	// ============================================================================
	
	void PropertiesPanel::DrawSphereCollider3DComponent(Entity entity) {
		using namespace UI;
		
		ComponentDrawer::Draw<SphereCollider3DComponent>("Sphere Collider 3D", entity, [](auto& component) {
			ComponentDrawer::DrawSectionHeader("", "Shape");
			ComponentDrawer::BeginIndent();

			PropertyVec3("Offset", component.Offset, 0.01f, "Center offset from entity position");
			PropertyFloat("Radius", component.Radius, 0.01f, 0.01f, 100.0f, "Sphere radius");

			ComponentDrawer::EndIndent();
		});
	}

	// ============================================================================
	// CAPSULE COLLIDER 3D COMPONENT
	// ============================================================================
	
	void PropertiesPanel::DrawCapsuleCollider3DComponent(Entity entity) {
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

	// ============================================================================
	// CYLINDER COLLIDER 3D COMPONENT
	// ============================================================================
	
	void PropertiesPanel::DrawCylinderCollider3DComponent(Entity entity) {
		using namespace UI;
		
		ComponentDrawer::Draw<CylinderCollider3DComponent>("Cylinder Collider 3D", entity, [](auto& component) {
			ComponentDrawer::DrawSectionHeader("", "Shape");
			ComponentDrawer::BeginIndent();

			PropertyVec3("Offset", component.Offset, 0.01f, "Center offset from entity position");
			PropertyVec3("Half Extents", component.HalfExtents, 0.01f, "Half-size on each axis (x=radius, y=halfHeight, z=radius)");

			ComponentDrawer::EndIndent();
		});
	}

	// ============================================================================
	// CONE COLLIDER 3D COMPONENT
	// ============================================================================
	
	void PropertiesPanel::DrawConeCollider3DComponent(Entity entity) {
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

	// ============================================================================
	// MESH COLLIDER 3D COMPONENT
	// ============================================================================
	
	void PropertiesPanel::DrawMeshCollider3DComponent(Entity entity) {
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

	// ============================================================================
	// CHARACTER CONTROLLER 3D COMPONENT
	// ============================================================================
	
	void PropertiesPanel::DrawCharacterController3DComponent(Entity entity) {
		using namespace UI;
		
		ComponentDrawer::Draw<CharacterController3DComponent>("Character Controller 3D", entity, [](auto& component) {
			ComponentDrawer::DrawSectionHeader("", "Capsule Shape");
			ComponentDrawer::BeginIndent();

			PropertyFloat("Radius", component.Radius, 0.01f, 0.01f, 10.0f, "Character capsule radius");
			PropertyFloat("Height", component.Height, 0.01f, 0.1f, 10.0f, "Character total height");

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

			ComponentDrawer::DrawSectionHeader("", "Ground Detection");
			ComponentDrawer::BeginIndent();

			PropertyFloat("Step Height", component.StepHeight, 0.01f, 0.0f, 2.0f, "Max step the character can climb");
			PropertyFloat("Max Slope Angle", component.MaxSlopeAngle, 1.0f, 0.0f, 90.0f, "Max walkable slope in degrees");
			PropertyFloat("Skin Width", component.SkinWidth, 0.01f, 0.0f, 1.0f, "Small offset to prevent getting stuck");

			ComponentDrawer::EndIndent();
		});
	}

	// ============================================================================
	// ADD COMPONENT ENTRY
	// ============================================================================

	template<typename T>
	void PropertiesPanel::DisplayAddComponentEntry(const std::string& entryName) {
		if (!m_SelectedEntity.HasComponent<T>()) {
			using UI::ComponentDrawer;
			const UI::ComponentCategory category = ComponentDrawer::CategoryOf(entryName);
			auto lower = [](std::string t) { for (char& c : t) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c))); return t; };
			if (m_AddSearch[0] && lower(entryName).find(lower(m_AddSearch)) == std::string::npos && lower(ComponentDrawer::CategoryName(category)).find(lower(m_AddSearch)) == std::string::npos) return;
			const ImVec4 tint = ComponentDrawer::CategoryColor(category);
			if (category != m_AddCategory) {
				m_AddCategory = category;
				ImGui::Dummy(ImVec2(0.0f, 2.0f));
				ImGui::TextColored(tint, "%s", ComponentDrawer::CategoryName(category));
			}
			const ImVec2 p = ImGui::GetCursorScreenPos();
			const float h = ImGui::GetTextLineHeight() + 8.0f;
			const bool picked = ImGui::Selectable(("##" + entryName).c_str(), false, 0, ImVec2(0.0f, h));
			ComponentDrawer::DrawIcon(ImGui::GetWindowDrawList(), entryName, ImVec2(p.x + 6.0f, p.y + (h - 16.0f) * 0.5f), 16.0f, ImGui::ColorConvertFloat4ToU32(tint));
			ImGui::GetWindowDrawList()->AddText(ImVec2(p.x + 32.0f, p.y + 4.0f), ImGui::GetColorU32(ImGuiCol_Text), entryName.c_str());
			if (picked) {
				m_SelectedEntity.AddComponent<T>();
				// Auto-add MaterialComponent when MeshComponent is created via UI
				if constexpr (std::is_same_v<T, MeshComponent>) {
					if (!m_SelectedEntity.HasComponent<MaterialComponent>()) {
						m_SelectedEntity.AddComponent<MaterialComponent>();
					}
				}
				ImGui::CloseCurrentPopup();
			}
		}
	}
}