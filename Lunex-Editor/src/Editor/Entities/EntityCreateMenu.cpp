#include "stpch.h"
#include "EntityCreateMenu.h"

#include "EntityOperations.h"
#include "Editor/Selection/EntitySelection.h"

#include "Scene/Scene.h"
#include "Scene/Components.h"
#include "Editor/Sculpt/TerrainActions.h"
#include "Terrain/TerrainPresets.h"

#include <imgui.h>

namespace Lunex {

	namespace {
		Entity Named(Scene& scene, EntityOperations& ops, const char* name) {
			return scene.CreateEntity(ops.UniqueName(name));
		}

		Entity MeshEntity(Scene& scene, EntityOperations& ops, const char* name, ModelType type) {
			Entity e = Named(scene, ops, name);
			e.AddComponent<MeshComponent>().CreatePrimitive(type);
			e.AddComponent<MaterialComponent>();
			return e;
		}

		Entity LightEntity(Scene& scene, EntityOperations& ops, const char* name, LightType type) {
			Entity e = Named(scene, ops, name);
			e.AddComponent<LightComponent>().SetType(type);
			return e;
		}

		template<typename T>
		Entity With(Scene& scene, EntityOperations& ops, const char* name) {
			Entity e = Named(scene, ops, name);
			e.AddComponent<T>();
			return e;
		}

		Entity UIElement(Scene& scene, EntityOperations& ops, EntitySelection& selection) {
			using UE = UIElementComponent;
			struct Preset { const char* Name; UE::ElementType Type; glm::vec2 Size; const char* Text; };
			static const Preset presets[] = {
				{ "Panel", UE::ElementType::Panel, { 600, 400 }, "" }, { "Text", UE::ElementType::Text, { 400, 60 }, "Text" },
				{ "Image", UE::ElementType::Image, { 256, 256 }, "" }, { "Button", UE::ElementType::Button, { 320, 80 }, "Button" },
				{ "Toggle", UE::ElementType::Toggle, { 320, 48 }, "Option" }, { "Slider", UE::ElementType::Slider, { 400, 40 }, "" },
				{ "Progress Bar", UE::ElementType::ProgressBar, { 400, 32 }, "" }, { "Input Field", UE::ElementType::InputField, { 400, 64 }, "" },
			};
			for (const Preset& p : presets) {
				if (!ImGui::MenuItem(p.Name)) continue;
				Entity parent = selection.GetActive();
				Entity e = Named(scene, ops, p.Name);
				auto& ui = e.AddComponent<UIElementComponent>();
				ui.Type = p.Type;
				ui.Size = p.Size;
				ui.Text = p.Text;
				if (p.Type == UE::ElementType::Image) ui.Color = glm::vec4(1.0f);
				if (p.Type == UE::ElementType::Slider || p.Type == UE::ElementType::ProgressBar) ui.Color = glm::vec4(0.16f, 0.17f, 0.20f, 1.0f);
				// Inside the selected panel
				if (parent && parent.HasComponent<UIElementComponent>()) scene.SetParent(e, parent);
				return e;
			}
			return {};
		}
	}

	Entity EntityCreateMenu::Draw(Scene& scene, EntitySelection& selection, EntityOperations& ops, std::optional<glm::vec3> placeAt) {
		Entity created;
		bool grouped = false;
		if (ImGui::MenuItem("Empty")) created = Named(scene, ops, "Empty");
		if (ImGui::MenuItem(selection.IsEmpty() ? "Group" : "Group Selection", "Ctrl+G")) {
			if (!selection.IsEmpty()) { ops.GroupSelection(); grouped = true; }
			else { created = Named(scene, ops, "Group"); created.AddComponent<GroupComponent>(); }
		}
		ImGui::Separator();
		if (ImGui::BeginMenu("Mesh")) {
			if (ImGui::MenuItem("Cube")) created = MeshEntity(scene, ops, "Cube", ModelType::Cube);
			if (ImGui::MenuItem("Sphere")) created = MeshEntity(scene, ops, "Sphere", ModelType::Sphere);
			if (ImGui::MenuItem("Plane")) created = MeshEntity(scene, ops, "Plane", ModelType::Plane);
			if (ImGui::MenuItem("Cylinder")) created = MeshEntity(scene, ops, "Cylinder", ModelType::Cylinder);
			ImGui::Separator();
			if (ImGui::MenuItem("Terrain")) created = TerrainActions::Create(scene, ops.UniqueName("Terrain"));
			// Blender's A.N.T. Landscape: a terrain shaped by a preset's geometry nodes
			if (ImGui::BeginMenu("Landscape")) {
				for (const Terrain::TerrainPreset& preset : Terrain::Presets::All()) {
					if (!ImGui::MenuItem(preset.Name)) continue;
					created = TerrainActions::Create(scene, ops.UniqueName(preset.Name));
					TerrainActions::ApplyPreset(created, preset.Name);
				}
				ImGui::EndMenu();
			}
			ImGui::EndMenu();
		}
		if (ImGui::BeginMenu("Light")) {
			if (ImGui::MenuItem("Directional")) created = LightEntity(scene, ops, "Directional Light", LightType::Directional);
			if (ImGui::MenuItem("Point")) created = LightEntity(scene, ops, "Point Light", LightType::Point);
			if (ImGui::MenuItem("Spot")) created = LightEntity(scene, ops, "Spot Light", LightType::Spot);
			ImGui::EndMenu();
		}
		if (ImGui::MenuItem("Camera")) created = With<CameraComponent>(scene, ops, "Camera");
		if (ImGui::MenuItem("3D Text")) created = With<TextComponent>(scene, ops, "Text");
		if (ImGui::BeginMenu("2D")) {
			if (ImGui::MenuItem("Sprite")) created = With<SpriteRendererComponent>(scene, ops, "Sprite");
			if (ImGui::MenuItem("Circle")) created = With<CircleRendererComponent>(scene, ops, "Circle");
			ImGui::EndMenu();
		}
		if (ImGui::BeginMenu("Effects")) {
			if (ImGui::MenuItem("Particle System")) created = With<ParticleSystemComponent>(scene, ops, "Particle System");
			ImGui::EndMenu();
		}
		if (ImGui::BeginMenu("Physics")) {
			if (ImGui::MenuItem("Cloth")) {
				created = With<ClothComponent>(scene, ops, "Cloth");
				if (!placeAt) created.GetComponent<TransformComponent>().Translation = { 0.0f, 2.0f, 0.0f };
			}
			ImGui::EndMenu();
		}
		if (ImGui::BeginMenu("Audio")) {
			if (ImGui::MenuItem("Audio Source")) created = With<AudioSourceComponent>(scene, ops, "Audio Source");
			if (ImGui::MenuItem("Audio Listener")) created = With<AudioListenerComponent>(scene, ops, "Audio Listener");
			if (ImGui::MenuItem("Reverb Zone")) created = With<AudioReverbZoneComponent>(scene, ops, "Reverb Zone");
			ImGui::EndMenu();
		}
		if (ImGui::BeginMenu("UI")) {
			created = UIElement(scene, ops, selection);
			ImGui::EndMenu();
		}
		if (grouped) return selection.GetActive();
		if (!created) return {};
		if (placeAt && !created.HasComponent<UIElementComponent>()) created.GetComponent<TransformComponent>().Translation = *placeAt;
		selection.Select(created);
		return created;
	}

}
