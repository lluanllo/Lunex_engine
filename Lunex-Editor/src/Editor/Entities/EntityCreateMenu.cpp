#include "stpch.h"
#include "EntityCreateMenu.h"
#include "InterfaceElements.h"

#include "EntityOperations.h"
#include "Editor/Selection/EntitySelection.h"

#include "Scene/Scene.h"
#include "Scene/Components.h"
#include "Scene/Components/GasPresets.h"
#include "Scene/Components/ParticlePresets.h"
#include "Scene/World/World.h"
#include "Editor/Sculpt/TerrainActions.h"
#include "Terrain/TerrainPresets.h"
#include "Scene/Systems/RouteSystem.h"
#include "Viewport/CurveTool.h"
#include "Geometry/Asset/ParticleEffectGraphs.h"
#include "Panels/Geometry/GeometryNodesPanel.h"
#include "Project/Project.h"

#include <imgui.h>

#include <limits>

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

		// "Flames" and "Flame Size" for the mesh of the entity: as big as its middle side asks for, and enough to cover its surface
		void FitFlames(Scene& scene, Entity e, GeometryNodesComponent& nodes) {
			const Ref<Model> model = e.GetComponent<MeshComponent>().MeshModel;
			if (!model) return;
			const glm::mat4 world = scene.GetWorldTransform(e);
			glm::vec3 lo(std::numeric_limits<float>::max()), hi(-lo);
			float area = 0.0f;
			for (const auto& mesh : model->GetMeshes()) {
				if (!mesh) continue;
				const auto& vertices = mesh->GetVertices();
				const auto& indices = mesh->GetIndices();
				const auto at = [&](size_t i) { return glm::vec3(world * glm::vec4(vertices[indices[i]].Position, 1.0f)); };
				for (size_t i = 0; i + 2 < indices.size(); i += 3) {
					const glm::vec3 a = at(i), b = at(i + 1), c = at(i + 2);
					area += 0.5f * glm::length(glm::cross(b - a, c - a));
					lo = glm::min(lo, glm::min(a, glm::min(b, c)));
					hi = glm::max(hi, glm::max(a, glm::max(b, c)));
				}
			}
			if (area <= 0.0f) return;
			const glm::vec3 side = hi - lo;
			const float middle = side.x + side.y + side.z - glm::max(side.x, glm::max(side.y, side.z)) - glm::min(side.x, glm::min(side.y, side.z));
			const float size = glm::clamp(middle * 0.3f, 0.05f, 0.9f);
			nodes.Values["Flame Size"] = glm::vec4(size);
			nodes.Values["Flames"] = glm::vec4(glm::clamp(area / (size * size) * 8.0f, 20.0f, 8000.0f));
		}

		// An effect made with nodes, on the active entity when it is born from a mesh and that one has it; open to be edited
		Entity NodeEffect(Scene& scene, EntityOperations& ops, EntitySelection& selection, const GeometryNodes::ParticleEffectGraph& effect, bool& placed) {
			Entity e = selection.GetActive();
			placed = effect.OnMesh && e && e.HasComponent<MeshComponent>() && !e.HasComponent<GeometryNodesComponent>();
			if (!placed) {
				if (effect.OnMesh) e = MeshEntity(scene, ops, effect.Name, ModelType::Sphere);
				else {
					e = Named(scene, ops, effect.Name);
					e.AddComponent<MeshComponent>();   // (what the graph makes goes there: nothing but particles here)
				}
			}
			const std::filesystem::path path = GeometryNodesPanel::CreateForEntity(e.GetComponent<TagComponent>().Tag, effect.Build);
			std::error_code ec;
			const std::filesystem::path stored = std::filesystem::relative(path, Project::GetActiveAssetDirectory(), ec);
			auto& nodes = e.AddComponent<GeometryNodesComponent>();
			nodes.GraphPath = (ec ? path : stored).generic_string();
			if (effect.OnMesh) FitFlames(scene, e, nodes);
			if (auto* editor = GeometryNodesPanel::Get()) editor->Open(path);
			return e;
		}

		// A gas domain with its sources and particles as children, its floor at `at`
		Entity GasEffect(Scene& scene, EntityOperations& ops, const char* name, const GasPresets::Setup& setup, const glm::vec3& at) {
			Entity domain = Named(scene, ops, name);
			domain.AddComponent<GasDomainComponent>(setup.Domain);
			auto& place = domain.GetComponent<TransformComponent>();
			place.Scale = setup.Size;
			place.Translation = at + glm::vec3(0.0f, 0.5f * setup.Size.y, 0.0f);
			for (const GasPresets::Source& s : setup.Sources) {
				Entity source = Named(scene, ops, s.Name);
				source.AddComponent<GasSourceComponent>(s.Settings);
				auto& t = source.GetComponent<TransformComponent>();
				t.Translation = at + s.Position;
				t.Scale = s.Size;
				ops.Parent({ source }, domain);
			}
			for (const GasPresets::Emitter& e : setup.Emitters) {
				Entity emitter = Named(scene, ops, e.Name);
				emitter.AddComponent<ParticleSystemComponent>(e.Particles);
				if (e.Feeds) emitter.AddComponent<GasSourceComponent>(*e.Feeds);
				emitter.GetComponent<TransformComponent>().Translation = at + e.Position;
				ops.Parent({ emitter }, domain);
			}
			return domain;
		}

		// The active mesh on fire: a source as large as it, in a box with room for the flames
		Entity FireOn(Scene& scene, EntityOperations& ops, Entity mesh) {
			glm::vec3 lo(std::numeric_limits<float>::max()), hi(-lo);
			const glm::mat4 world = scene.GetWorldTransform(mesh);
			for (const auto& part : mesh.GetComponent<MeshComponent>().MeshModel->GetMeshes()) {
				glm::vec3 mn, mx;
				Mesh::TransformAABB(world, part->GetAABBMin(), part->GetAABBMax(), mn, mx);
				lo = glm::min(lo, mn);
				hi = glm::max(hi, mx);
			}
			const glm::vec3 size = glm::max(hi - lo, glm::vec3(0.05f));
			const float wide = std::max(size.x, size.z);
			GasPresets::Setup setup;
			setup.Size = { size.x + wide * 1.2f, size.y + std::max(wide, size.y) * 1.6f, size.z + wide * 1.2f };
			setup.Domain.Resolution = 144;
			GasPresets::Source fire{ "Flames", { 0.0f, 0.5f * size.y, 0.0f }, size * 1.16f, {} };
			fire.Settings.Shape = GasSourceComponent::SourceShape::Box;
			fire.Settings.BreakUp = 0.35f;
			fire.Settings.BreakUpSize = wide * 0.25f;
			setup.Sources.push_back(fire);
			return GasEffect(scene, ops, "Fire", setup, { 0.5f * (lo.x + hi.x), lo.y, 0.5f * (lo.z + hi.z) });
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
			if (ImGui::BeginMenu("Fire And Smoke")) {
				const glm::vec3 at = placeAt ? *placeAt : glm::vec3(0.0f);
				for (const auto& preset : GasPresets::All()) {
					if (ImGui::MenuItem(preset.Name)) {
						GasPresets::Setup setup;
						preset.Fill(setup);
						created = GasEffect(scene, ops, preset.Name, setup, at);
						placed = true;
					}
					ImGui::SetItemTooltip("%s", preset.Help);
				}
				ImGui::Separator();
				Entity active = selection.GetActive();
				if (ImGui::MenuItem("Fire On Selection", nullptr, false, active && active.HasComponent<MeshComponent>() && active.GetComponent<MeshComponent>().MeshModel)) { created = FireOn(scene, ops, active); placed = true; }
				ImGui::SetItemTooltip("The selected mesh in flames");
				ImGui::Separator();
				if (ImGui::MenuItem("Empty Gas Domain")) { created = GasEffect(scene, ops, "Gas Domain", {}, at); placed = true; }
				if (ImGui::MenuItem("Gas Source")) created = With<GasSourceComponent>(scene, ops, "Gas Source");
				ImGui::SetItemTooltip("Feeds the gas domains it is in");
				ImGui::EndMenu();
			}
			ImGui::SetItemTooltip("Fire, smoke and explosions simulated in a box of voxels");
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
			if (ImGui::BeginMenu("Node Effect", Project::GetActive() != nullptr)) {
				for (const auto& effect : GeometryNodes::ParticleEffectGraphs()) {
					if (ImGui::MenuItem(effect.Name)) created = NodeEffect(scene, ops, selection, effect, placed);
					ImGui::SetItemTooltip("%s", effect.Help);
				}
				ImGui::EndMenu();
			}
			ImGui::SetItemTooltip("Several emitters, forces and trails made with Geometry Nodes");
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
