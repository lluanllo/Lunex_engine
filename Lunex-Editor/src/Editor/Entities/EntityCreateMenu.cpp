#include "stpch.h"
#include "Nature/HairPresets.h"
#include "Nature/Presets.h"
#include "Panels/Hair/HairStudioPanel.h"
#include "Panels/Simulation/SimulationPanel.h"
#include "Simulation/SimAsset.h"
#include "Scene/Components/HairAsset.h"
#include "Panels/Nature/NaturePanel.h"
#include "EntityCreateMenu.h"
#include "InterfaceElements.h"

#include "EntityOperations.h"
#include "Editor/Selection/EntitySelection.h"

#include "Scene/Scene.h"
#include "Editor/Entities/JointSetup.h"
#include "Scene/Components.h"
#include "Scene/Components/GasPresets.h"
#include "Scene/Components/ParticlePresets.h"
#include "Scene/World/World.h"
#include "Editor/Sculpt/TerrainActions.h"
#include "Terrain/TerrainPresets.h"
#include "Scene/Systems/RouteSystem.h"
#include "Scene/Systems/TerrainSystem.h"
#include "Panels/ContentBrowser/DecalMaterials.h"
#include "Renderer/Decals/DecalList.h"
#include "Viewport/CableTool.h"
#include "Viewport/CurveTool.h"
#include "Editor/Entities/PostProcessLooks.h"
#include "Viewport/DecalTool.h"
#include "Geometry/Asset/CurveGraphs.h"
#include "Geometry/Asset/ParticleEffectGraphs.h"
#include "Panels/Geometry/GeometryNodesPanel.h"
#include "Project/Project.h"
#include "Panels/ContentBrowser/ShaderTemplates.h"
#include "UI/Controls/PickerMenu.h"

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

		// Curves with nothing made along them yet
		bool CanGoAlong(Entity e) { return e && e.HasComponent<CurveComponent>() && !e.HasComponent<GeometryNodesComponent>() && !e.HasComponent<WaterComponent>(); }

		void GiveGraph(Entity e, const std::function<void(Graph::NodeGraph&)>& build) {
			const std::filesystem::path path = GeometryNodesPanel::CreateForEntity(e.GetComponent<TagComponent>().Tag, build);
			std::error_code ec;
			const std::filesystem::path stored = std::filesystem::relative(path, Project::GetActiveAssetDirectory(), ec);
			e.AddComponent<GeometryNodesComponent>().GraphPath = (ec ? path : stored).generic_string();
		}

		// Along the active curve, or along a new one that is drawn next. On the terrain when the scene has one
		Entity AlongCurve(Scene& scene, EntityOperations& ops, EntitySelection& selection, const GeometryNodes::CurveGraph& made, bool& placed) {
			Entity e = selection.GetActive();
			placed = CanGoAlong(e);
			if (!placed) {
				e = Named(scene, ops, made.Name);
				e.AddComponent<CurveComponent>().Points.clear();
				CurveTool::DrawNext();
			}
			if (!e.HasComponent<MeshComponent>()) e.AddComponent<MeshComponent>();
			if (!made.Burns && !e.HasComponent<MaterialComponent>()) e.AddComponent<MaterialComponent>();
			const auto terrains = scene.GetAllEntitiesWith<TerrainComponent>();
			const bool onTerrain = !terrains.empty();
			GiveGraph(e, [&](Graph::NodeGraph& graph) { made.Build(graph, onTerrain); });
			if (onTerrain) e.GetComponent<GeometryNodesComponent>().Texts["Terrain"] = Entity{ *terrains.begin(), &scene }.GetName();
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

		// The selected curve in flames, in a box with room for them
		Entity FireAlong(Scene& scene, EntityOperations& ops, EntitySelection& selection, const GeometryNodes::CurveGraph& made) {
			Entity curve = selection.GetActive();
			const Math::Spline spline = RouteSystem::CurveOf(scene, curve);
			if (spline.Empty()) return curve;
			glm::vec3 lo(std::numeric_limits<float>::max()), hi(-lo);
			constexpr int kSteps = 200;
			for (int i = 0; i <= kSteps; i++) {
				glm::vec3 p = spline.PositionAt(spline.Length() * static_cast<float>(i) / static_cast<float>(kSteps));
				if (TerrainSystem::Place ground; TerrainSystem::Find(scene, p, ground)) p.y = ground.Surface.y;   // (it is laid there)
				lo = glm::min(lo, p);
				hi = glm::max(hi, p);
			}
			bool placed = false;
			AlongCurve(scene, ops, selection, made, placed);
			curve.GetComponent<GeometryNodesComponent>().Values["Amount"] = glm::vec4(glm::clamp(spline.Length() * 60.0f, 60.0f, 8000.0f));
			GasPresets::Setup setup;
			setup.Size = hi - lo + glm::vec3(1.6f, 2.6f, 1.6f);
			setup.Domain.Resolution = 192;
			return GasEffect(scene, ops, "Fire", setup, { 0.5f * (lo.x + hi.x), lo.y - 0.2f, 0.5f * (lo.z + hi.z) });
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

		// On the selected curve, which it travels as its Place says
		Entity CameraOnRail(Scene& scene, EntityOperations& ops, EntitySelection& selection) {
			Entity curve = selection.GetActive();
			Entity camera = scene.CreateEntity(ops.UniqueName("Rail Camera"));
			camera.AddComponent<CameraComponent>().Primary = false;
			auto& route = camera.AddComponent<RouteComponent>();
			route.Curve = curve.GetUUID();
			route.Mode = Route::Mode::Held;
			return camera;
		}

		template<typename T>
		Entity With(Scene& scene, EntityOperations& ops, const char* name) {
			Entity e = Named(scene, ops, name);
			e.AddComponent<T>();
			return e;
		}
	}

	namespace {
		using UI::Icon;
		using UI::PickerItem;

		// What the entries do while the menu is open
		struct Creation {
			Scene& World;
			EntitySelection& Selection;
			EntityOperations& Operations;
			glm::vec3 At{ 0.0f };
			std::optional<glm::vec3> Facing;   // the surface that the mouse pointed at
			Entity Created;
			bool Placed = false;   // it is where it goes already
		};

		// One colour per kind of thing, the same as the icons of the hierarchy where there is one
		const ImU32 kBasic = IM_COL32(196, 199, 206, 255), kMesh = IM_COL32(108, 176, 232, 255), kLight = IM_COL32(245, 200, 92, 255),
			kSky = IM_COL32(126, 200, 227, 255), kFire = IM_COL32(240, 128, 64, 255), kPath = IM_COL32(120, 210, 150, 255),
			kPhysics = IM_COL32(170, 150, 240, 255), kAudio = IM_COL32(92, 208, 196, 255), k2D = IM_COL32(232, 140, 184, 255),
			kInterface = IM_COL32(150, 170, 245, 255);

		void AddBasics(std::vector<PickerItem>& items, Creation& c) {
			const char* group = "Basic";
			items.push_back({ group, "Empty", "Only a place: to group, to mark a point or to add components", Icon::EntityEmpty, kBasic, [&c] { c.Created = Named(c.World, c.Operations, "Empty"); } });
			if (c.Selection.IsEmpty())
				items.push_back({ group, "Group", "Holds other entities and moves them together", Icon::EntityGroup, kBasic, [&c] {
					c.Created = Named(c.World, c.Operations, "Group");
					c.Created.AddComponent<GroupComponent>();
				}, "Ctrl+G" });
			else
				items.push_back({ group, "Group Selection", "Puts what is selected inside a new group", Icon::EntityGroup, kBasic, [&c] {
					c.Operations.GroupSelection();
					c.Created = c.Selection.GetActive();
					c.Placed = true;
				}, "Ctrl+G" });
			items.push_back({ group, "Camera", "What the game sees through", Icon::EntityCamera, kBasic, [&c] { c.Created = With<CameraComponent>(c.World, c.Operations, "Camera"); } });
			items.push_back({ group, "3D Text", "Letters in the world", Icon::AssetFont, kBasic, [&c] { c.Created = With<TextComponent>(c.World, c.Operations, "Text"); } });
		}

		void AddMeshes(std::vector<PickerItem>& items, Creation& c) {
			struct Shape { const char* Name; const char* Help; ModelType Type; };
			static constexpr Shape shapes[] = {
				{ "Cube", "A box of one metre", ModelType::Cube },
				{ "Sphere", "A ball", ModelType::Sphere },
				{ "Plane", "A flat square, for floors and walls", ModelType::Plane },
				{ "Cylinder", "A column or a wheel", ModelType::Cylinder },
			};
			for (const Shape& shape : shapes)
				items.push_back({ "Shapes", shape.Name, shape.Help, Icon::EntityMesh, kMesh, [&c, &shape] { c.Created = MeshEntity(c.World, c.Operations, shape.Name, shape.Type); } });

			// (one file of each preset: the next ones are more of the same)
			for (const Nature::Preset& preset : Nature::Presets())
				items.push_back({ "Nature", preset.Name, preset.Help, Icon::Child, kPath, [&c, &preset] {
					const std::filesystem::path folder = Project::GetActiveAssetDirectory() / "Nature";
					std::filesystem::path path = folder / (std::string(preset.Name) + Nature::kAssetExtension);
					if (!std::filesystem::exists(path)) { const Nature::Recipe recipe = preset.Make(); path = NaturePanel::CreateIn(folder, preset.Name, &recipe); }
					if (!path.empty()) c.Created = c.Operations.CreateNatureEntity(path);
				} });

			// On the mesh that is selected, or on a ball
			for (const Nature::HairPreset& preset : Nature::HairPresets())
				items.push_back({ "Hair", preset.Name, preset.Help, Icon::Wind, kPath, [&c, &preset] {
					const std::filesystem::path folder = Project::GetActiveAssetDirectory() / "Hair";
					std::filesystem::path path = folder / (std::string(preset.Name) + kHairExtension);
					if (!std::filesystem::exists(path)) path = HairStudioPanel::CreateIn(folder, preset.Name, preset.Name);
					if (path.empty()) return;
					Entity host = c.Selection.GetActive();
					if (host && host.HasComponent<HairComponent>()) host = c.World.GetParent(host);
					if (!host || !host.HasComponent<MeshComponent>()) {
						host = MeshEntity(c.World, c.Operations, "Head", ModelType::Sphere);
						auto& at = host.GetComponent<TransformComponent>();
						at.Translation = c.At + glm::vec3(0.0f, 0.1f, 0.0f);
						at.Scale = glm::vec3(0.2f);
					}
					c.Created = c.Operations.CreateHairEntity(host, path);
					c.Placed = true;
				} });

			items.push_back({ "Terrain", "Terrain", "Flat ground to sculpt and paint", Icon::Raster, kPath, [&c] { c.Created = TerrainActions::Create(c.World, c.Operations.UniqueName("Terrain")); } });
			// Blender's A.N.T. Landscape: a terrain shaped by a preset's geometry nodes
			for (const Terrain::TerrainPreset& preset : Terrain::Presets::All())
				items.push_back({ "Terrain", preset.Name, "A landscape made with nodes, to change and sculpt", Icon::Raster, kPath, [&c, &preset] {
					c.Created = TerrainActions::Create(c.World, c.Operations.UniqueName(preset.Name));
					TerrainActions::ApplyPreset(c.Created, preset.Name);
				} });
		}

		void AddLights(std::vector<PickerItem>& items, Creation& c) {
			items.push_back({ "Light", "Directional Light", "The sun or the moon: the same everywhere", Icon::EntitySun, kLight, [&c] { c.Created = LightEntity(c.World, c.Operations, "Directional Light", LightType::Directional); } });
			items.push_back({ "Light", "Point Light", "A bulb: from a point to every side", Icon::EntityPointLight, kLight, [&c] { c.Created = LightEntity(c.World, c.Operations, "Point Light", LightType::Point); } });
			items.push_back({ "Light", "Spot Light", "A torch or a lamp: a cone", Icon::EntitySpotLight, kLight, [&c] { c.Created = LightEntity(c.World, c.Operations, "Spot Light", LightType::Spot); } });

			World& world = World::Get();
			items.push_back({ "Environment", "Day and Night Sky", "Sun, moon and stars by the hour. Edited in Settings > World", Icon::EntityEnvironment, kSky, [&c, &world] {
				const bool add = !world.FindDaySky();
				world.SetDaySkyEnabled(add);
				// It needs a light to be the sun
				if (!add || HasDirectionalLight(c.World)) return;
				c.Created = LightEntity(c.World, c.Operations, "Sun", LightType::Directional);
				c.Created.GetComponent<LightComponent>().SetIsSunLight(true);
				c.Created.GetComponent<LightComponent>().SetLinkToSkyboxRotation(false);
			}, nullptr, true, world.FindDaySky() != nullptr });
			items.push_back({ "Environment", "Volumetric Clouds", "Clouds with shadows, moved by the wind. Edited in Settings > World", Icon::EntityEnvironment, kSky,
				[&world] { world.SetCloudsEnabled(!world.FindClouds()); }, nullptr, true, world.FindClouds() != nullptr });
			items.push_back({ "Environment", "Fog", "Air that the lights are seen in. Edited in Settings > World", Icon::EntityEnvironment, kSky,
				[&world] { world.SetVolumeEnabled(!world.FindVolume()); }, nullptr, true, world.FindVolume() != nullptr });
		}

		void AddEffects(std::vector<PickerItem>& items, Creation& c) {
			const char* fire = "Fire And Smoke";
			const auto simulations = [&](bool liquids) {
				if (!Project::GetActive()) return;
				for (const Sim::Preset& preset : Sim::Presets())
					if ((std::string_view(preset.Group) == "Liquids") == liquids) items.push_back({ liquids ? "Liquids" : fire, preset.Name, preset.Help, Icon::Burst, kFire, [&c, &preset] {
						// (one file of each preset: the next ones are more of the same)
						const std::filesystem::path folder = SimulationPanel::ProjectFolder();
						std::filesystem::path path = folder / (std::string(preset.Name) + Sim::kAssetExtension);
						if (!std::filesystem::exists(path)) path = SimulationPanel::CreateIn(folder, preset.Name, preset.Name);
						if (path.empty()) return;
						c.Created = c.Operations.CreateSimulationEntity(path, c.At);
						c.Placed = true;
					} });
			};
			simulations(false);
			// (the ones no simulation takes the place of)
			const auto replaced = [](std::string_view name) {
				for (const Sim::Preset& sim : Sim::Presets()) if (name == sim.Name) return Project::GetActive() != nullptr;
				return false;
			};
			for (const auto& preset : GasPresets::All())
				if (!replaced(preset.Name)) items.push_back({ fire, preset.Name, preset.Help, Icon::EntityParticles, kFire, [&c, &preset] {
					GasPresets::Setup setup;
					preset.Fill(setup);
					c.Created = GasEffect(c.World, c.Operations, preset.Name, setup, c.At);
					c.Placed = true;
				} });
			Entity active = c.Selection.GetActive();
			const bool mesh = active && active.HasComponent<MeshComponent>() && active.GetComponent<MeshComponent>().MeshModel;
			items.push_back({ fire, "Fire On Selection", "The selected mesh in flames", Icon::EntityParticles, kFire, [&c, active] { c.Created = FireOn(c.World, c.Operations, active); c.Placed = true; }, nullptr, mesh });
			items.push_back({ fire, "Empty Gas Domain", "The box of voxels alone, to put sources in it", Icon::BoxSelect, kFire, [&c] { c.Created = GasEffect(c.World, c.Operations, "Gas Domain", {}, c.At); c.Placed = true; } });
			items.push_back({ fire, "Gas Source", "Feeds the gas domains it is in", Icon::EntityPointLight, kFire, [&c] { c.Created = With<GasSourceComponent>(c.World, c.Operations, "Gas Source"); } });
			simulations(true);

			items.push_back({ "Particles", "Particle System", "One emitter, from the start", Icon::EntityParticles, k2D, [&c] { c.Created = With<ParticleSystemComponent>(c.World, c.Operations, "Particle System"); } });
			for (const auto& preset : ParticlePresets::All())
				items.push_back({ "Particles", preset.Name, preset.Help, Icon::EntityParticles, k2D, [&c, &preset] {
					c.Created = With<ParticleSystemComponent>(c.World, c.Operations, preset.Name);
					ParticlePresets::Apply(c.Created.GetComponent<ParticleSystemComponent>(), preset);
				} });
			if (Project::GetActive())
				for (const auto& effect : GeometryNodes::ParticleEffectGraphs())
					items.push_back({ "Node Effects", effect.Name, effect.Help, Icon::AssetBlueprint, kPath, [&c, &effect] { c.Created = NodeEffect(c.World, c.Operations, c.Selection, effect, c.Placed); } });
		}

		// On the surface that was pointed at; else it goes with the mouse until a click
		void AddDecals(std::vector<PickerItem>& items, Creation& c) {
			const auto make = [&c](const char* name, const glm::vec3& size) -> DecalComponent& {
				c.Created = With<DecalComponent>(c.World, c.Operations, name);
				c.World.SetWorldTransform(c.Created, DecalList::OnSurface(c.At, c.Facing.value_or(glm::vec3(0.0f, 1.0f, 0.0f)), size, 0.0f));
				if (!c.Facing) DecalTool::PlaceNext();
				c.Placed = true;
				return c.Created.GetComponent<DecalComponent>();
			};
			items.push_back({ "Decals", "Decal", "Any material painted over what is there: signs, stains, cracks", Icon::AssetMaterial, kMesh, [make] { make("Decal", glm::vec3(1.0f, 0.5f, 1.0f)); } });
			if (Project::GetActive())
				for (const DecalLooks::Look& look : DecalLooks::All())
					items.push_back({ "Decals", look.Name, look.Help, Icon::AssetMaterial, kMesh, [make, &look] { make(look.Name, look.Size).Material = DecalMaterials::OfProject(look); } });
		}

		// The look of the whole scene, with shaders of the project: added to the one that is there
		void AddLooks(std::vector<PickerItem>& items, Creation& c) {
			struct Look { const char* Name; const char* Help; std::vector<const char*> Shaders; };
			static const std::vector<Look> looks = {
				{ "Cartoon Style", "Flat tones, coloured shadows, lines in the shade and ink round things", { "Cartoon", "Outline" } },
				{ "Comic Style", "Cartoon with its shadows printed with dots", { "Cartoon", "Comic Dots", "Outline" } },
				{ "Watercolour Style", "Soft light and patches of colour on paper", { "Soft Light", "Watercolour" } },
				{ "Pixel Art Style", "Big pixels and few colours", { "Pixel Art" } },
				{ "Old Screen Style", "A curved tube with lines", { "Old Screen" } },
			};
			if (!Project::GetActive()) return;
			for (const Look& look : looks)
				items.push_back({ "Look", look.Name, look.Help, Icon::AssetShader, kLight, [&c, &look] {
					const auto there = c.World.GetAllEntitiesWith<RenderStyleComponent>();
					Entity e = there.empty() ? With<RenderStyleComponent>(c.World, c.Operations, "Render Style") : Entity(*there.begin(), &c.World);
					auto& style = e.GetComponent<RenderStyleComponent>();
					style = {};
					for (const char* name : look.Shaders)
						for (const auto& t : ShaderTemplates::All()) {
							if (std::string_view(t.Name) != name) continue;
							ShaderUse use{ ShaderTemplates::OfProject(t) };
							if (t.Kind == ShaderKind::Lighting) style.Lighting = use;
							else style.Effects.push_back(use);
						}
					c.Created = e;
					c.Placed = true;
				} });
		}

		void AddTheRest(std::vector<PickerItem>& items, Creation& c, bool pointed) {
			items.push_back({ "Path", "Curve", "Click on the floor to draw it: roads, rails, routes", Icon::Pencil, kPath, [&c] {
				c.Created = With<CurveComponent>(c.World, c.Operations, "Curve");
				c.Created.GetComponent<CurveComponent>().Points.clear();
				CurveTool::DrawNext();
			} });
			if (Project::GetActive())
				for (const auto& made : GeometryNodes::CurveGraphs()) {
					if (made.Burns)
						items.push_back({ "Path", "Fire Along Selected Curve", "The selected curve in flames, in a Gas Domain as large as it", Icon::EntityParticles, kFire,
							[&c, &made] { c.Created = FireAlong(c.World, c.Operations, c.Selection, made); c.Placed = true; }, nullptr, CanGoAlong(c.Selection.GetActive()) });
					else
						items.push_back({ "Path", made.Name, made.Help, Icon::AssetBlueprint, kPath, [&c, &made] { c.Created = AlongCurve(c.World, c.Operations, c.Selection, made, c.Placed); } });
				}
			items.push_back({ "Path", "Patrol Route for Selection", "A route around what is selected, which walks it", Icon::Loop, kPath, [&c] { c.Created = PatrolRoute(c.World, c.Operations, c.Selection); c.Placed = true; }, nullptr, !c.Selection.IsEmpty() });
			items.push_back({ "Path", "Camera on Selected Curve", "A camera on a rail: key its Place on Curve in the Sequencer", Icon::EntityCamera, kPath, [&c] { c.Created = CameraOnRail(c.World, c.Operations, c.Selection); c.Placed = true; }, nullptr,
				c.Selection.GetActive() && c.Selection.GetActive().HasComponent<CurveComponent>() });
			items.push_back({ "Water", "Lake", "Still water in a rectangle: the ground gives it its shore, and light things float", Icon::Physics, kPhysics, [&c] {
				c.Created = With<WaterComponent>(c.World, c.Operations, "Lake");
				ApplyWaterPreset(c.Created.GetComponent<WaterComponent>(), WaterPreset::Clear);
			} });
			items.push_back({ "Water", "River", "Click on the ground to draw where it goes: its current goes round what is in its way", Icon::Physics, kPhysics, [&c] {
				c.Created = With<CurveComponent>(c.World, c.Operations, "River");
				c.Created.GetComponent<CurveComponent>().Points.clear();
				auto& water = c.Created.AddComponent<WaterComponent>();
				water.Kind = WaterComponent::Shape::River;
				water.Depth = 1.0f;
				water.Waves = 0.01f;
				ApplyWaterPreset(water, WaterPreset::River);
				CurveTool::DrawNext();
			} });
			items.push_back({ "Water", "Spill", "Click where it goes: a thread of water that lies on the ground and falls where there is none", Icon::Physics, kPhysics, [&c] {
				c.Created = With<CurveComponent>(c.World, c.Operations, "Spill");
				c.Created.GetComponent<CurveComponent>().Points.clear();
				auto& water = c.Created.AddComponent<WaterComponent>();
				water.Kind = WaterComponent::Shape::Spill;
				water.Width = 0.6f;
				water.Radius = 0.04f;
				ApplyWaterPreset(water, WaterPreset::Clear);
				CurveTool::DrawNext();
			} });
			items.push_back({ "Water", "Water Jet", "A pipe or a fountain: it pushes what it hits and falls into the water below", Icon::Physics, kPhysics, [&c] {
				c.Created = With<WaterComponent>(c.World, c.Operations, "Water Jet");
				auto& water = c.Created.GetComponent<WaterComponent>();
				water.Kind = WaterComponent::Shape::Jet;
				water.Speed = 6.0f;
				ApplyWaterPreset(water, WaterPreset::Clear);
				auto& place = c.Created.GetComponent<TransformComponent>();
				place.Translation = c.At + glm::vec3(0.0f, 1.0f, 0.0f);
				place.Rotation.x = glm::radians(35.0f);
				c.Placed = true;
			} });
			struct Ground { const char* Name; const char* Help; LooseGroundPreset Of; bool Heap; glm::vec2 Size; float Thickness; };
			static const Ground grounds[] = {
				{ "Snow Layer", "A layer on the ground that keeps the prints of feet and things", LooseGroundPreset::Snow, false, { 10.0f, 10.0f }, 0.25f },
				{ "Sand Layer", "Things sink a little in it and it makes room round them", LooseGroundPreset::Sand, false, { 10.0f, 10.0f }, 0.2f },
				{ "Heap Of Sand", "It stands at its angle, and falls when what holds it goes away", LooseGroundPreset::Sand, true, { 5.0f, 5.0f }, 1.2f },
				{ "Heap Of Snow", "A drift to go through", LooseGroundPreset::Snow, true, { 4.0f, 4.0f }, 1.0f },
				{ "Ash Layer", "Light and dark, it flies when something moves in it", LooseGroundPreset::Ash, false, { 10.0f, 10.0f }, 0.08f },
				{ "Mud Layer", "It holds the feet back, and fills their prints little by little", LooseGroundPreset::Mud, false, { 6.0f, 6.0f }, 0.18f },
				{ "Gravel Layer", "Small stones that hold most things", LooseGroundPreset::Gravel, false, { 8.0f, 8.0f }, 0.12f },
			};
			for (const Ground& g : grounds)
				items.push_back({ "Snow And Sand", g.Name, g.Help, Icon::Raster, kPath, [&c, &g] {
					c.Created = With<LooseGroundComponent>(c.World, c.Operations, g.Name);
					auto& ground = c.Created.GetComponent<LooseGroundComponent>();
					ApplyLooseGroundPreset(ground, g.Of);
					ground.Kind = g.Heap ? LooseGroundComponent::Shape::Heap : LooseGroundComponent::Shape::Layer;
					ground.Size = g.Size;
					ground.Thickness = g.Thickness;
				} });
			struct Breakable { const char* Name; const char* Help; DestructiblePreset Of; glm::vec3 Size; float Moves; };
			static const Breakable breakables[] = {
				{ "Breakable Wall", "Concrete that opens where it is hit and falls where nothing holds it", DestructiblePreset::Concrete, { 4.0f, 3.0f, 0.25f }, 0.0f },
				{ "Breakable Pillar", "Hit it low enough and the rest comes down", DestructiblePreset::Rock, { 0.6f, 3.0f, 0.6f }, 0.0f },
				{ "Breakable Window", "A pane that shatters", DestructiblePreset::Glass, { 1.6f, 1.6f, 0.02f }, 0.0f },
				{ "Breakable Crate", "Wood that breaks when it falls or is hit", DestructiblePreset::Wood, { 1.0f, 1.0f, 1.0f }, 30.0f },
			};
			for (const Breakable& b : breakables)
				items.push_back({ "Physics", b.Name, b.Help, Icon::Physics, kPhysics, [&c, &b] {
					c.Created = MeshEntity(c.World, c.Operations, b.Name, ModelType::Cube);
					ApplyDestructiblePreset(c.Created.AddComponent<DestructibleComponent>(), b.Of);
					auto& place = c.Created.GetComponent<TransformComponent>();
					place.Scale = b.Size;
					place.Translation = c.At + glm::vec3(0.0f, 0.5f * b.Size.y, 0.0f);
					if (b.Moves > 0.0f) {
						auto& body = c.Created.AddComponent<Rigidbody3DComponent>();
						body.Mass = b.Moves;
						c.Created.AddComponent<BoxCollider3DComponent>();
					}
					c.Placed = true;   // (it stands on the floor)
				} });
			const bool mesh = c.Selection.GetActive() && c.Selection.GetActive().HasComponent<MeshComponent>();
			items.push_back({ "Physics", "Make Selection Breakable", "What is selected breaks where it is hit", Icon::Physics, kPhysics, [&c] {
				for (Entity e : c.Selection.GetAll())
					if (e.HasComponent<MeshComponent>() && !e.HasComponent<DestructibleComponent>()) { ApplyDestructiblePreset(e.AddComponent<DestructibleComponent>(), DestructiblePreset::Concrete); }
			}, nullptr, mesh });
			struct Soft { const char* Name; const char* Help; SoftBodyPreset Of; ModelType Shape; glm::vec3 Size; };
			static const Soft softs[] = {
				{ "Jelly Cube", "Gives way under what falls on it, and wobbles", SoftBodyPreset::Jelly, ModelType::Cube, glm::vec3(1.0f) },
				{ "Soft Ball", "A rubber ball that flattens and bounces", SoftBodyPreset::Rubber, ModelType::Sphere, glm::vec3(1.0f) },
				{ "Cushion", "Foam: what falls on it stops there", SoftBodyPreset::Cushion, ModelType::Cube, { 2.0f, 0.5f, 2.0f } },
			};
			for (const Soft& soft : softs)
				items.push_back({ "Physics", soft.Name, soft.Help, Icon::Physics, kPhysics, [&c, &soft] {
					c.Created = MeshEntity(c.World, c.Operations, soft.Name, soft.Shape);
					ApplySoftBodyPreset(c.Created.AddComponent<SoftBodyComponent>(), soft.Of);
					auto& place = c.Created.GetComponent<TransformComponent>();
					place.Scale = soft.Size;
					place.Translation = c.At + glm::vec3(0.0f, 0.5f * soft.Size.y + 0.02f, 0.0f);
					c.Placed = true;   // (it stands on the floor)
				} });
			items.push_back({ "Physics", "Make Selection Soft", "What is selected gives way like jelly", Icon::Physics, kPhysics, [&c] {
				for (Entity e : c.Selection.GetAll()) {
					if (!e.HasComponent<MeshComponent>() || e.HasComponent<SoftBodyComponent>()) continue;
					if (e.HasComponent<Rigidbody3DComponent>()) e.RemoveComponent<Rigidbody3DComponent>();
					ApplySoftBodyPreset(e.AddComponent<SoftBodyComponent>(), SoftBodyPreset::Jelly);
				}
			}, nullptr, mesh });
			items.push_back({ "Physics", "Cloth", "A flag or a curtain that the wind and the bodies move", Icon::Physics, kPhysics, [&c, pointed] {
				c.Created = With<ClothComponent>(c.World, c.Operations, "Cloth");
				if (!pointed) c.Created.GetComponent<TransformComponent>().Translation = { 0.0f, 2.0f, 0.0f };
			} });
			struct Rope { const char* Name; const char* Help; float Radius, Slack, Stiffness; glm::vec3 Color; };
			static const Rope ropes[] = {
				{ "Rope", "Click where it begins and where it ends: it hangs between them and holds what is tied to it", 0.025f, 0.1f, 0.0f, { 0.45f, 0.34f, 0.2f } },
				{ "Electric Cable", "Thick and stiff, along walls and between poles", 0.02f, 0.15f, 0.35f, { 0.02f, 0.02f, 0.022f } },
				{ "Steel Cable", "Nearly tight: cranes, lifts, bridges", 0.015f, 0.02f, 0.2f, { 0.35f, 0.36f, 0.38f } },
			};
			for (const Rope& rope : ropes)
				items.push_back({ "Physics", rope.Name, rope.Help, Icon::Link, kPhysics, [&c, &rope] {
					c.Created = With<CableComponent>(c.World, c.Operations, rope.Name);
					auto& cable = c.Created.GetComponent<CableComponent>();
					cable.Radius = rope.Radius;
					cable.Slack = rope.Slack;
					cable.Stiffness = rope.Stiffness;
					auto& material = c.Created.GetComponent<MaterialComponent>();
					material.SetAlbedo(glm::vec4(rope.Color, 1.0f));
					material.SetRoughness(rope.Color.r > 0.4f ? 0.95f : 0.45f);
					CableTool::PlaceNext();
				} });
			for (const JointSetup::Kind& kind : JointSetup::Kinds())
				items.push_back({ "Joints", std::string(kind.Name) + " Joint", kind.Help, Icon::Link, kPhysics, [&c, &kind] {
					// What is selected hangs from the active one, or from the world when it is alone
					Entity active = c.Selection.GetActive(), last = active;
					const std::vector<Entity> all = c.Selection.GetTopLevel();
					if (all.size() < 2) JointSetup::Join(c.World, active, {}, kind.Type);
					else for (Entity e : all) if (e != active) { JointSetup::Join(c.World, e, active, kind.Type); last = e; }
					c.Selection.Select(last);
				}, nullptr, !c.Selection.IsEmpty() });
			// The image settings of a place, empty or with a look to start from
			const auto zone = [&c](const char* name, const std::vector<PostProcessOverride>& values) {
				c.Created = With<PostProcessZoneComponent>(c.World, c.Operations, name);
				c.Created.GetComponent<PostProcessZoneComponent>().Values = values;
				auto& place = c.Created.GetComponent<TransformComponent>();
				place.Scale = { 10.0f, 5.0f, 10.0f };
				place.Translation = c.At + glm::vec3(0.0f, place.Scale.y * 0.5f, 0.0f);   // (standing on the floor)
				c.Placed = true;
			};
			items.push_back({ "Post Process", "Post Process Zone", "Exposure, colour and effects of the image where the camera enters", Icon::Palette, kSky, [zone] { zone("Post Process Zone", {}); } });
			for (const PostProcessLooks::Look& look : PostProcessLooks::All())
				items.push_back({ "Post Process", std::string(look.Name) + " Look", look.Help, Icon::Palette, kSky, [zone, &look] { zone(look.Name, look.Values); } });
			struct Field { const char* Name; const char* Help; ForceFieldComponent::FieldKind Kind; ForceFieldComponent::FieldArea Area; glm::vec3 Size; float Strength, Grip, Falloff, Over; };
			using FK = ForceFieldComponent::FieldKind;
			using FA = ForceFieldComponent::FieldArea;
			static const Field fields[] = {
				{ "Wind", "Air that blows through a box: flags, smoke, leaves and light things go with it", FK::Wind, FA::Box, { 8.0f, 4.0f, 8.0f }, 9.0f, 1.0f, 0.3f, 2.0f },
				{ "Wind Everywhere", "The same wind in all the scene, with gusts", FK::Wind, FA::Everywhere, { 1.0f, 1.0f, 1.0f }, 6.0f, 1.0f, 0.0f, 1.0f },
				{ "Fan", "A cone of air: turn it to where it has to blow", FK::Wind, FA::Cone, { 2.5f, 2.5f, 6.0f }, 18.0f, 2.0f, 0.4f, 1.0f },
				{ "Tornado", "Air that turns, goes in and lifts what it catches", FK::Vortex, FA::Box, { 10.0f, 14.0f, 10.0f }, 24.0f, 5.0f, 0.4f, 7.0f },
				{ "Magnet", "Pulls everything to its middle", FK::Attract, FA::Sphere, { 8.0f, 8.0f, 8.0f }, 25.0f, 1.0f, 0.5f, 1.5f },
				{ "Repeller", "Keeps everything away from its middle", FK::Attract, FA::Sphere, { 6.0f, 6.0f, 6.0f }, -30.0f, 1.0f, 0.6f, 1.0f },
				{ "Weightless Zone", "Nothing weighs in it", FK::Push, FA::Box, { 6.0f, 4.0f, 6.0f }, 9.81f, 1.0f, 0.0f, 2.0f },
				{ "Turbulence", "Eddies that shake smoke, particles and cloth", FK::Turbulence, FA::Box, { 8.0f, 5.0f, 8.0f }, 4.0f, 1.0f, 0.4f, 2.5f },
				{ "Thick Air", "Holds back what goes through it", FK::Thick, FA::Box, { 5.0f, 3.0f, 5.0f }, 3.0f, 1.0f, 0.0f, 1.5f },
			};
			for (const Field& f : fields)
				items.push_back({ "Forces", f.Name, f.Help, Icon::Wind, kPhysics, [&c, &f] {
					c.Created = With<ForceFieldComponent>(c.World, c.Operations, f.Name);
					auto& field = c.Created.GetComponent<ForceFieldComponent>();
					field.Kind = f.Kind;
					field.Area = f.Area;
					field.Strength = f.Strength;
					field.Grip = f.Grip;
					field.Falloff = f.Falloff;
					if (f.Kind == FK::Vortex) { field.Pull = 7.0f; field.Lift = 16.0f; }
					if (f.Kind == FK::Turbulence) field.DetailSize = 2.0f;
					auto& place = c.Created.GetComponent<TransformComponent>();
					place.Translation = c.At + glm::vec3(0.0f, f.Over, 0.0f);   // (standing on the floor)
					place.Scale = f.Size;
					if (f.Kind == FK::Push) place.Rotation.x = glm::half_pi<float>();   // (its forward axis, up)
					if (f.Kind == FK::Push) place.Scale = { f.Size.x, f.Size.z, f.Size.y };
					c.Placed = true;
				} });
			items.push_back({ "Audio", "Audio Source", "A sound that comes from a place", Icon::AssetAudio, kAudio, [&c] { c.Created = With<AudioSourceComponent>(c.World, c.Operations, "Audio Source"); } });
			items.push_back({ "Audio", "Audio Listener", "Where the game hears from, when it is not the camera", Icon::AssetAudio, kAudio, [&c] { c.Created = With<AudioListenerComponent>(c.World, c.Operations, "Audio Listener"); } });
			items.push_back({ "Audio", "Audio Zone", "Ambience and reverb of a place: a cave, a house, a forest", Icon::AssetAudio, kAudio, [&c] { c.Created = With<AudioReverbZoneComponent>(c.World, c.Operations, "Audio Zone"); } });
			items.push_back({ "Audio", "Music", "Music in layers that follows the game", Icon::AssetAudio, kAudio, [&c] { c.Created = With<MusicComponent>(c.World, c.Operations, "Music"); } });
			items.push_back({ "2D", "Sprite", "A picture", Icon::EntitySprite, k2D, [&c] { c.Created = With<SpriteRendererComponent>(c.World, c.Operations, "Sprite"); } });
			items.push_back({ "2D", "Circle", "A disc or a ring", Icon::Record, k2D, [&c] { c.Created = With<CircleRendererComponent>(c.World, c.Operations, "Circle"); } });
			for (size_t i = 0; i < InterfaceElements::Kinds().size(); i++) {
				const InterfaceElements::Kind& kind = InterfaceElements::Kinds()[i];
				items.push_back({ "Interface", kind.Name, kind.Description, kind.Template ? Icon::Grid : Icon::BoxSelect, kInterface, [&c, i] { c.Created = InterfaceElements::Create(c.World, c.Operations, i, c.Selection.GetActive()); } });
			}
		}
	}

	Entity EntityCreateMenu::Draw(Scene& scene, EntitySelection& selection, EntityOperations& ops, std::optional<glm::vec3> placeAt, std::optional<glm::vec3> facing) {
		Creation creation{ scene, selection, ops, placeAt.value_or(glm::vec3(0.0f)), facing };
		std::vector<PickerItem> items;
		items.reserve(96);
		AddBasics(items, creation);
		AddMeshes(items, creation);
		AddLights(items, creation);
		AddEffects(items, creation);
		AddDecals(items, creation);
		AddLooks(items, creation);
		AddTheRest(items, creation, placeAt.has_value());
		UI::PickerMenu::Draw("CreateEntity", placeAt ? "Create where the mouse points..." : "What do you want to create?", items);

		Entity created = creation.Created;
		if (!created) return {};
		if (placeAt && !InterfaceElements::IsInterface(created) && !creation.Placed) created.GetComponent<TransformComponent>().Translation = *placeAt;
		selection.Select(created);
		return created;
	}

}
