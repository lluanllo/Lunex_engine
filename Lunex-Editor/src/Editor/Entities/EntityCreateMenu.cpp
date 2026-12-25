#include "stpch.h"
#include "EntityCreateMenu.h"
#include "InterfaceElements.h"

#include "EntityOperations.h"
#include "Editor/Selection/EntitySelection.h"

#include "Scene/Scene.h"
#include "Scene/Components.h"
#include "Scene/Components/ParticlePresets.h"
#include "Scene/World/World.h"
#include "Editor/Sculpt/TerrainActions.h"
#include "Terrain/TerrainPresets.h"
#include "Scene/Systems/RouteSystem.h"
#include "Viewport/CurveTool.h"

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

		bool HasDirectionalLight(Scene& scene) {
			for (auto e : scene.GetAllEntitiesWith<LightComponent>())
				if (Entity{ e, &scene }.GetComponent<LightComponent>().GetType() == LightType::Directional) return true;
			return false;
		}

		// A square around the active entity that every selected one walks, spread along it
		Entity PatrolRoute(Scene& scene, EntityOperations& ops, EntitySelection& selection) {
			Entity curve = scene.CreateEntity(ops.UniqueName(selection.GetActive().GetName() + " Route"));
			auto& c = curve.AddComponent<CurveComponent>();
			c.Closed = true;
			c.Points.clear();
			for (const glm::vec3& p : { glm::vec3(0.0f), glm::vec3(4.0f, 0.0f, 0.0f), glm::vec3(4.0f, 0.0f, 4.0f), glm::vec3(0.0f, 0.0f, 4.0f) }) {
				Math::SplinePoint point;
				point.Position = p;
				c.Points.push_back(point);
			}
			curve.GetComponent<TransformComponent>().Translation = glm::vec3(scene.GetWorldTransform(selection.GetActive())[3]);
			const std::vector<Entity> walkers(selection.GetAll().begin(), selection.GetAll().end());
			for (size_t i = 0; i < walkers.size(); i++) {
				Entity walker = walkers[i];
				auto& route = walker.HasComponent<RouteComponent>() ? walker.GetComponent<RouteComponent>() : walker.AddComponent<RouteComponent>();
				route.Curve = curve.GetUUID();
				route.Start = static_cast<float>(i) / static_cast<float>(walkers.size());
				glm::mat4 start;
				if (RouteSystem::StartOf(scene, walker, start)) scene.SetWorldTransform(walker, start);
			}
			return curve;
		}

		template<typename T>
		Entity With(Scene& scene, EntityOperations& ops, const char* name) {
			Entity e = Named(scene, ops, name);
			e.AddComponent<T>();
			return e;
		}
	}

	Entity EntityCreateMenu::Draw(Scene& scene, EntitySelection& selection, EntityOperations& ops, std::optional<glm::vec3> placeAt) {
		Entity created;
		bool grouped = false, placed = false;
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
		if (ImGui::BeginMenu("Environment")) {
			World& world = World::Get();
			if (ImGui::MenuItem("Day and Night Sky", nullptr, world.FindDaySky() != nullptr)) {
				const bool add = !world.FindDaySky();
				world.SetDaySkyEnabled(add);
				// It needs a light to be the sun
				if (add && !HasDirectionalLight(scene)) {
					created = LightEntity(scene, ops, "Sun", LightType::Directional);
					created.GetComponent<LightComponent>().SetIsSunLight(true);
					created.GetComponent<LightComponent>().SetLinkToSkyboxRotation(false);
				}
			}
			if (ImGui::MenuItem("Volumetric Clouds", nullptr, world.FindClouds() != nullptr)) world.SetCloudsEnabled(!world.FindClouds());
			if (ImGui::MenuItem("Fog", nullptr, world.FindVolume() != nullptr)) world.SetVolumeEnabled(!world.FindVolume());
			ImGui::Separator();
			ImGui::TextDisabled("Edited in Settings > World");
			ImGui::EndMenu();
		}
		if (ImGui::MenuItem("Camera")) created = With<CameraComponent>(scene, ops, "Camera");
		if (ImGui::MenuItem("3D Text")) created = With<TextComponent>(scene, ops, "Text");
		if (ImGui::BeginMenu("2D")) {
			if (ImGui::MenuItem("Sprite")) created = With<SpriteRendererComponent>(scene, ops, "Sprite");
			if (ImGui::MenuItem("Circle")) created = With<CircleRendererComponent>(scene, ops, "Circle");
			ImGui::EndMenu();
		}
		if (ImGui::BeginMenu("Path")) {
			if (ImGui::MenuItem("Curve")) {
				created = With<CurveComponent>(scene, ops, "Curve");
				created.GetComponent<CurveComponent>().Points.clear();
				CurveTool::DrawNext();   // click on the floor to draw it
			}
			// The selected characters get a Route along a new one
			if (ImGui::MenuItem("Patrol Route for Selection", nullptr, false, !selection.IsEmpty())) { created = PatrolRoute(scene, ops, selection); placed = true; }
			ImGui::EndMenu();
		}
		if (ImGui::BeginMenu("Effects")) {
			if (ImGui::MenuItem("Particle System")) created = With<ParticleSystemComponent>(scene, ops, "Particle System");
			if (ImGui::BeginMenu("Particle Effect")) {
				for (const auto& preset : ParticlePresets::All()) {
					if (ImGui::MenuItem(preset.Name)) {
						created = With<ParticleSystemComponent>(scene, ops, preset.Name);
						if (created) ParticlePresets::Apply(created.GetComponent<ParticleSystemComponent>(), preset);
					}
					ImGui::SetItemTooltip("%s", preset.Help);
				}
				ImGui::EndMenu();
			}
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
			if (ImGui::MenuItem("Audio Zone")) created = With<AudioReverbZoneComponent>(scene, ops, "Audio Zone");
			ImGui::SetItemTooltip("Ambience and reverb of a place: a cave, a house, a forest");
			if (ImGui::MenuItem("Music")) created = With<MusicComponent>(scene, ops, "Music");
			ImGui::EndMenu();
		}
		if (ImGui::BeginMenu("UI")) {
			created = InterfaceElements::Menu(scene, ops, selection.GetActive());
			ImGui::EndMenu();
		}
		if (grouped) return selection.GetActive();
		if (!created) return {};
		if (placeAt && !InterfaceElements::IsInterface(created) && !placed) created.GetComponent<TransformComponent>().Translation = *placeAt;
		selection.Select(created);
		return created;
	}

}
