#include "stpch.h"
#include "GeometryEvaluationInputs.h"

#include "Scene/Components.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Resources/Mesh/Model.h"
#include "Geometry/Asset/GeometryNodesAsset.h"
#include "Geometry/Conversion/ModelConversion.h"
#include "Nature/NatureGeometry.h"
#include "Math/Spline.h"

#include <algorithm>
#include <set>

namespace Lunex::GeometryEvaluation {

	namespace {
		// FNV-1a over the values a result depends on
		struct Hasher {
			uint64_t Value = 1469598103934665603ull;
			void Bytes(const void* data, size_t size) {
				const auto* p = static_cast<const uint8_t*>(data);
				for (size_t i = 0; i < size; i++) { Value ^= p[i]; Value *= 1099511628211ull; }
			}
			template<typename T> void Add(const T& v) { Bytes(&v, sizeof(T)); }
			void Add(const std::string& s) { Bytes(s.data(), s.size()); Add(s.size()); }
		};

		std::vector<std::string> MaterialPaths(const std::vector<Ref<MaterialAsset>>& materials) {
			std::vector<std::string> paths;
			for (const auto& m : materials) paths.push_back(m && !m->GetPath().empty() ? m->GetPath().string() : std::string());
			return paths;
		}

		entt::entity FindByName(entt::registry& registry, const std::string& name) {
			for (auto e : registry.view<TagComponent>())
				if (registry.get<TagComponent>(e).Tag == name) return e;
			return entt::null;
		}

		// Entity names written in the nodes that ask for one, in the graph and its groups. `ownTerrain`: a Sample
		// Terrain may ask for the one of the entity
		void NamesInGraph(const Graph::NodeGraph& graph, std::set<std::string>& names, bool& ownTerrain) {
			for (const Graph::Node& node : graph.GetNodes()) {
				if (node.Subgraph) NamesInGraph(*node.Subgraph, names, ownTerrain);
				if (node.TypeName == "Geo.Nature")
					if (const Graph::Pin* recipe = node.FindInput("Recipe"); recipe && !recipe->StringValue.empty()) names.insert(recipe->StringValue);
				const bool terrain = node.TypeName == "Geo.SampleTerrain";
				if (!terrain && node.TypeName != "Geo.ObjectInfo") continue;
				const Graph::Pin* pin = node.FindInput("Object");
				if (pin && !pin->StringValue.empty()) names.insert(pin->StringValue);
				else ownTerrain = ownTerrain || terrain;
			}
		}

		std::shared_ptr<const Terrain::Heightfield> HeightsOf(entt::registry& registry, entt::entity e) {
			const auto* terrain = registry.try_get<TerrainComponent>(e);
			return terrain ? std::make_shared<const Terrain::Heightfield>(terrain->Heights) : nullptr;
		}

		GeometryObject ObjectNamed(Scene& scene, entt::registry& registry, entt::entity self, const std::string& selfName, const std::string& name, bool withGeometry) {
			GeometryObject object;
			object.Entity = FindByName(registry, name);
			if (object.Entity == entt::null) return object;
			object.Transform = scene.GetWorldTransform(Entity{ object.Entity, &scene });
			const auto* mesh = registry.try_get<MeshComponent>(object.Entity);
			object.MeshIdentity = mesh ? mesh->MeshModel.get() : nullptr;
			const auto* curve = registry.try_get<CurveComponent>(object.Entity);
			Hasher version;
			version.Add(VersionOf(curve));
			if (const auto* terrain = registry.try_get<TerrainComponent>(object.Entity)) version.Add(terrain->Heights.GetRevision());
			const auto* groups = registry.try_get<SkinWeightsComponent>(object.Entity);
			if (groups) version.Add(groups->Revision);
			object.Version = version.Value;
			if (!withGeometry) return object;
			object.Heights = HeightsOf(registry, object.Entity);
			if (object.Entity == self) return object;
			// Two graphs reading each other would evaluate forever
			if (const auto* nodes = registry.try_get<GeometryNodesComponent>(object.Entity)) {
				const auto& deps = nodes->State.Dependencies;
				object.ReadsBack = std::find(deps.begin(), deps.end(), selfName) != deps.end();
			}
			if (object.ReadsBack) return object;
			if (mesh && mesh->MeshModel) object.Geometry = GeometryOf(mesh->MeshModel, mesh->SubmeshMaterials(), groups ? &groups->Weights : nullptr);
			if (curve) {
				auto set = object.Geometry ? std::make_shared<Geo::GeometrySet>(*object.Geometry) : std::make_shared<Geo::GeometrySet>();
				set->SetCurves(CurvesOf(*curve));
				object.Geometry = std::move(set);
			}
			return object;
		}
	}

	std::shared_ptr<const Geo::GeometrySet> GeometryOf(const Ref<Model>& model, const std::vector<Ref<MaterialAsset>>& materials,
		const Anim::SkinWeights* groups) {
		auto set = std::make_shared<Geo::GeometrySet>();
		if (model) set->SetMesh(Geo::ModelConversion::FromModel(*model, MaterialPaths(materials), groups));
		return set;
	}

	Geo::Curves CurvesOf(const CurveComponent& curve) {
		Geo::Curves out;
		std::vector<glm::vec3> points;
		if (curve.Kind == Math::SplineKind::Linear) for (const Math::SplinePoint& p : curve.Points) points.push_back(p.Position);
		else if (const Math::Spline spline(curve.Points, curve.Kind, curve.Closed); !spline.Empty()) {
			constexpr int kPerPoint = 16;
			const int count = std::max(static_cast<int>(curve.Points.size()) * kPerPoint, 2);
			// (closed: the last point would be the first one again)
			for (int i = 0; i < count; i++) points.push_back(spline.PositionAt(spline.Length() * static_cast<float>(i) / static_cast<float>(curve.Closed ? count : count - 1)));
		}
		if (!points.empty()) out.AddCurve(points, curve.Closed);
		return out;
	}

	uint64_t VersionOf(const CurveComponent* curve) {
		if (!curve) return 0;
		Hasher h;
		for (const Math::SplinePoint& p : curve->Points) h.Add(p);
		h.Add(curve->Kind);
		h.Add(curve->Closed);
		return h.Value;
	}

	GeometryEvaluationInputs Gather(Scene& scene, entt::registry& registry, entt::entity entity, const GeometryNodesComponent& component,
		const GeometryNodes::GeometryNodesAsset& asset, const std::vector<std::string>& dependencies, bool forRun) {
		const GeometryNodesState& state = component.State;
		GeometryEvaluationInputs in;
		in.GraphIdentity = asset.Graph.get();
		in.GraphVersion = asset.Graph->GetVersion();
		in.Source = state.Source.get();
		in.SourceVersion = VersionOf(registry.try_get<CurveComponent>(entity));
		if (const auto* groups = registry.try_get<SkinWeightsComponent>(entity)) in.SourceGroups = groups->Revision;
		in.Values = component.Values;
		in.Texts = component.Texts;
		in.Time = state.Time;
		in.Self = scene.GetWorldTransform(Entity{ entity, &scene });

		std::set<std::string> names(dependencies.begin(), dependencies.end());
		if (forRun) {
			in.Graph = std::make_shared<const Graph::NodeGraph>(*asset.Graph);
			in.SourceGeometry = state.SourceGeometry;
			if (const auto* curve = registry.try_get<CurveComponent>(entity)) {
				auto set = in.SourceGeometry ? std::make_shared<Geo::GeometrySet>(*in.SourceGeometry) : std::make_shared<Geo::GeometrySet>();
				set->SetCurves(CurvesOf(*curve));
				in.SourceGeometry = std::move(set);
			}
			// Names that may reach Object Info: written in the graph, or given as the entity's text values
			bool ownTerrain = false;
			NamesInGraph(*in.Graph, names, ownTerrain);
			if (ownTerrain) in.Heights = HeightsOf(registry, entity);
			for (const auto& [socket, text] : component.Texts) if (!text.empty()) names.insert(text);
		}
		const auto* tag = registry.try_get<TagComponent>(entity);
		const std::string selfName = tag ? tag->Tag : std::string();
		for (const std::string& name : names) {
			GeometryObject object;
			if (Nature::IsRecipe(name)) {
				object.Version = Nature::VersionOf(name);
				if (forRun) Nature::OpenModelsOf(name);   // (the worker cannot)
			}
			else object = ObjectNamed(scene, registry, entity, selfName, name, forRun);
			// Text values that name no entity are not objects (they are strings, material paths...)
			if (object.Entity == entt::null && std::find(dependencies.begin(), dependencies.end(), name) == dependencies.end()) continue;
			in.Objects.emplace(name, std::move(object));
		}
		return in;
	}

	uint64_t Key(const GeometryEvaluationInputs& in, bool usesTime, const std::vector<std::string>& dependencies) {
		Hasher h;
		h.Add(in.GraphIdentity);
		h.Add(in.GraphVersion);
		h.Add(in.Source);
		h.Add(in.SourceVersion);
		h.Add(in.SourceGroups);
		for (const auto& [name, value] : in.Values) { h.Add(name); h.Add(value); }
		for (const auto& [name, text] : in.Texts) { h.Add(name); h.Add(text); }
		if (usesTime) h.Add(in.Time);
		if (!dependencies.empty()) {
			h.Add(in.Self);
			for (const std::string& name : dependencies) {
				const auto it = in.Objects.find(name);
				const GeometryObject missing;
				const GeometryObject& object = it != in.Objects.end() ? it->second : missing;
				h.Add(object.Entity);
				h.Add(object.Version);
				if (object.Entity == entt::null) continue;
				h.Add(object.Transform);
				h.Add(object.MeshIdentity);
			}
		}
		return h.Value;
	}

}
