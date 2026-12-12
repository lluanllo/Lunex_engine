#include "stpch.h"
#include "GeometryEvaluationInputs.h"

#include "Scene/Components.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Resources/Mesh/Model.h"
#include "Geometry/Asset/GeometryNodesAsset.h"
#include "Geometry/Conversion/ModelConversion.h"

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

		// Entity names Object Info nodes have written in, in the graph and its groups
		void NamesInGraph(const Graph::NodeGraph& graph, std::set<std::string>& names) {
			for (const Graph::Node& node : graph.GetNodes()) {
				if (node.Subgraph) NamesInGraph(*node.Subgraph, names);
				if (node.TypeName != "Geo.ObjectInfo") continue;
				if (const Graph::Pin* pin = node.FindInput("Object"); pin && !pin->StringValue.empty()) names.insert(pin->StringValue);
			}
		}

		GeometryObject ObjectNamed(Scene& scene, entt::registry& registry, entt::entity self, const std::string& selfName, const std::string& name, bool withGeometry) {
			GeometryObject object;
			object.Entity = FindByName(registry, name);
			if (object.Entity == entt::null) return object;
			object.Transform = scene.GetWorldTransform(Entity{ object.Entity, &scene });
			const auto* mesh = registry.try_get<MeshComponent>(object.Entity);
			object.MeshIdentity = mesh ? mesh->MeshModel.get() : nullptr;
			if (!withGeometry || object.Entity == self) return object;
			// Two graphs reading each other would evaluate forever
			if (const auto* nodes = registry.try_get<GeometryNodesComponent>(object.Entity)) {
				const auto& deps = nodes->State.Dependencies;
				object.ReadsBack = std::find(deps.begin(), deps.end(), selfName) != deps.end();
			}
			if (!object.ReadsBack && mesh && mesh->MeshModel) object.Geometry = GeometryOf(mesh->MeshModel, mesh->SubmeshMaterials());
			return object;
		}
	}

	std::shared_ptr<const Geo::GeometrySet> GeometryOf(const Ref<Model>& model, const std::vector<Ref<MaterialAsset>>& materials) {
		auto set = std::make_shared<Geo::GeometrySet>();
		if (model) set->SetMesh(Geo::ModelConversion::FromModel(*model, MaterialPaths(materials)));
		return set;
	}

	GeometryEvaluationInputs Gather(Scene& scene, entt::registry& registry, entt::entity entity, const GeometryNodesComponent& component,
		const GeometryNodes::GeometryNodesAsset& asset, const std::vector<std::string>& dependencies, bool forRun) {
		const GeometryNodesState& state = component.State;
		GeometryEvaluationInputs in;
		in.GraphIdentity = asset.Graph.get();
		in.GraphVersion = asset.Graph->GetVersion();
		in.Source = state.Source.get();
		in.Values = component.Values;
		in.Texts = component.Texts;
		in.Time = state.Time;
		in.Self = scene.GetWorldTransform(Entity{ entity, &scene });

		std::set<std::string> names(dependencies.begin(), dependencies.end());
		if (forRun) {
			in.Graph = std::make_shared<const Graph::NodeGraph>(*asset.Graph);
			in.SourceGeometry = state.SourceGeometry;
			// Names that may reach Object Info: written in the graph, or given as the entity's text values
			NamesInGraph(*in.Graph, names);
			for (const auto& [socket, text] : component.Texts) if (!text.empty()) names.insert(text);
		}
		const auto* tag = registry.try_get<TagComponent>(entity);
		const std::string selfName = tag ? tag->Tag : std::string();
		for (const std::string& name : names) {
			GeometryObject object = ObjectNamed(scene, registry, entity, selfName, name, forRun);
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
				if (object.Entity == entt::null) continue;
				h.Add(object.Transform);
				h.Add(object.MeshIdentity);
			}
		}
		return h.Value;
	}

}
