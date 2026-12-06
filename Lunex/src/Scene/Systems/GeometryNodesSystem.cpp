#include "stpch.h"
#include "GeometryNodesSystem.h"

#include "Scene/Components.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Project/Project.h"
#include "Resources/Mesh/Model.h"
#include "Geometry/Asset/GeometryNodesAsset.h"
#include "Geometry/Conversion/ModelConversion.h"
#include "Geometry/Evaluation/GeometryEvaluator.h"

#include <algorithm>
#include <cstring>

namespace Lunex {

	namespace {
		constexpr float kAssetCheckInterval = 1.0f;   // seconds between checks of a .lugeo on disk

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

		Ref<MaterialAsset> MaterialAt(const std::string& path) {
			if (path.empty()) return nullptr;
			const std::filesystem::path resolved = Project::ResolveAssetPath(path);
			auto& registry = MaterialRegistry::Get();
			if (Ref<MaterialAsset> m = registry.GetMaterialByPath(resolved)) return m;
			return std::filesystem::exists(resolved) ? registry.LoadMaterial(resolved) : nullptr;
		}

		std::shared_ptr<const Geo::GeometrySet> GeometryOf(const Ref<Model>& model, const std::vector<Ref<MaterialAsset>>& materials) {
			auto set = std::make_shared<Geo::GeometrySet>();
			if (model) set->SetMesh(Geo::ModelConversion::FromModel(*model, MaterialPaths(materials)));
			return set;
		}

		// Shows the entity's own model again
		void Restore(GeometryNodesState& state, MeshComponent& mesh) {
			if (state.Result && mesh.MeshModel == state.Result) mesh.MeshModel = state.Source;
			mesh.Generated = false;
			mesh.GeneratedMaterials.clear();
			state.Result.reset();
			state.Key = 0;
		}
	}

	void GeometryNodesSystem::OnAttach(SceneContext& context) {
		m_Context = &context;
		if (m_Context->Registry) m_Context->Registry->on_destroy<GeometryNodesComponent>().connect<&GeometryNodesSystem::OnRemoved>(this);
	}

	void GeometryNodesSystem::OnDetach() {
		if (m_Context && m_Context->Registry) m_Context->Registry->on_destroy<GeometryNodesComponent>().disconnect<&GeometryNodesSystem::OnRemoved>(this);
		m_Context = nullptr;
		m_Assets.clear();
	}

	void GeometryNodesSystem::OnRemoved(entt::registry& registry, entt::entity e) {
		auto& component = registry.get<GeometryNodesComponent>(e);
		if (auto* mesh = registry.try_get<MeshComponent>(e)) Restore(component.State, *mesh);
	}

	void GeometryNodesSystem::OnRuntimeStart(SceneMode mode) {
		if (!m_Context || !m_Context->Registry) return;
		for (auto e : m_Context->Registry->view<GeometryNodesComponent>()) m_Context->Registry->get<GeometryNodesComponent>(e).State.Time = 0.0f;
	}

	void GeometryNodesSystem::OnUpdate(Timestep ts, SceneMode mode) {
		if (!m_Context || !m_Context->Registry) return;
		for (auto& [path, cached] : m_Assets) cached.Age += ts;
		auto& registry = *m_Context->Registry;
		for (auto e : registry.view<GeometryNodesComponent, MeshComponent>()) {
			auto& component = registry.get<GeometryNodesComponent>(e);
			// Scene Time runs in play mode only: the edited scene shows the first frame
			if (mode == SceneMode::Edit) component.State.Time = 0.0f;
			else component.State.Time += ts;
			Update(e, component, registry.get<MeshComponent>(e), mode);
		}
	}

	Ref<GeometryNodes::GeometryNodesAsset> GeometryNodesSystem::AssetOf(const std::string& path) {
		CachedAsset& cached = m_Assets[path];
		if (!cached.Asset || cached.Age >= kAssetCheckInterval) {
			cached.Asset = GeometryNodes::GeometryNodesAsset::GetOrLoad(Project::ResolveAssetPath(path));
			cached.Age = 0.0f;
		}
		return cached.Asset;
	}

	entt::entity GeometryNodesSystem::FindByName(const std::string& name) const {
		for (auto e : m_Context->Registry->view<TagComponent>())
			if (m_Context->Registry->get<TagComponent>(e).Tag == name) return e;
		return entt::null;
	}

	void GeometryNodesSystem::Update(entt::entity e, GeometryNodesComponent& component, MeshComponent& mesh, SceneMode mode) {
		GeometryNodesState& state = component.State;

		// The mesh shows something we did not make: the user changed it (edit mode), or nothing ran yet.
		// In play mode another system may own it now (cloth): left alone
		const bool ours = state.Result && mesh.MeshModel == state.Result;
		if (!ours) {
			if (state.Result && mode != SceneMode::Edit) return;
			if (mesh.MeshModel != state.Source || !state.SourceGeometry) {
				state.Source = mesh.MeshModel;
				state.SourceGeometry = GeometryOf(state.Source, mesh.ImportedMaterials);
			}
			mesh.Generated = false;
			mesh.GeneratedMaterials.clear();
			state.Result.reset();
			state.Key = 0;
		}

		if (component.GraphPath.empty()) { Restore(state, mesh); state.Errors.clear(); return; }
		Ref<GeometryNodes::GeometryNodesAsset> asset = AssetOf(component.GraphPath);
		if (!asset || !asset->Graph) {
			Restore(state, mesh);
			state.Errors = { { 0, "Geometry nodes not found: " + component.GraphPath } };
			return;
		}
		if (!state.Result || KeyOf(e, component, *asset) != state.Key) Evaluate(e, component, mesh, *asset);
	}

	uint64_t GeometryNodesSystem::KeyOf(entt::entity e, const GeometryNodesComponent& component, const GeometryNodes::GeometryNodesAsset& asset) {
		const GeometryNodesState& state = component.State;
		Hasher h;
		h.Add(static_cast<const void*>(asset.Graph.get()));
		h.Add(asset.Graph->GetVersion());
		h.Add(static_cast<const void*>(state.Source.get()));
		for (const auto& [name, value] : component.Values) { h.Add(name); h.Add(value); }
		for (const auto& [name, text] : component.Texts) { h.Add(name); h.Add(text); }
		if (state.UsesTime) h.Add(state.Time);
		if (!state.Dependencies.empty()) {
			Scene& scene = *m_Context->OwningScene;
			h.Add(scene.GetWorldTransform(Entity{ e, &scene }));
			for (const std::string& name : state.Dependencies) {
				const entt::entity other = FindByName(name);
				h.Add(other);
				if (other == entt::null) continue;
				h.Add(scene.GetWorldTransform(Entity{ other, &scene }));
				const auto* otherMesh = m_Context->Registry->try_get<MeshComponent>(other);
				h.Add(static_cast<const void*>(otherMesh ? otherMesh->MeshModel.get() : nullptr));
			}
		}
		return h.Value;
	}

	void GeometryNodesSystem::Evaluate(entt::entity e, GeometryNodesComponent& component, MeshComponent& mesh, const GeometryNodes::GeometryNodesAsset& asset) {
		using namespace GeometryNodes;
		GeometryNodesState& state = component.State;
		Scene& scene = *m_Context->OwningScene;
		const std::string selfName = m_Context->Registry->get<TagComponent>(e).Tag;

		EvaluationSettings settings;
		settings.Time = state.Time;
		// The first Geometry input receives the entity's mesh; the others take this entity's values
		bool geometryGiven = false;
		for (const Graph::InterfaceSocket& socket : asset.Graph->GetInterfaceInputs()) {
			if (socket.Type == Graph::PinType::Geometry) {
				if (!geometryGiven && state.SourceGeometry) settings.Inputs[socket.Name].Geometry = *state.SourceGeometry;
				geometryGiven = true;
				continue;
			}
			const auto value = component.Values.find(socket.Name);
			const auto text = component.Texts.find(socket.Name);
			if (value == component.Values.end() && text == component.Texts.end()) continue;
			Graph::Pin pin;
			pin.Type = socket.Type;
			pin.DefaultValue = value != component.Values.end() ? value->second : socket.Default;
			if (text != component.Texts.end()) pin.StringValue = text->second;
			settings.Inputs[socket.Name] = DefaultValue(pin);
		}

		// Object Info: the mesh of another entity, its transform relative to this one
		std::vector<std::string> dependencies;
		std::vector<GeometryNodesState::Message> errors;
		const glm::mat4 selfInverse = glm::inverse(scene.GetWorldTransform(Entity{ e, &scene }));
		settings.ObjectGeometry = [&](const std::string& name, Geo::GeometrySet& geometry, glm::mat4& transform) {
			if (std::find(dependencies.begin(), dependencies.end(), name) == dependencies.end()) dependencies.push_back(name);
			const entt::entity other = FindByName(name);
			if (other == entt::null || other == e) return false;
			// Two graphs reading each other would evaluate forever
			if (const auto* otherNodes = m_Context->Registry->try_get<GeometryNodesComponent>(other)) {
				const auto& deps = otherNodes->State.Dependencies;
				if (std::find(deps.begin(), deps.end(), selfName) != deps.end()) {
					errors.push_back({ 0, "'" + name + "' reads this entity too (dependency cycle)" });
					return false;
				}
			}
			const auto* otherMesh = m_Context->Registry->try_get<MeshComponent>(other);
			if (!otherMesh || !otherMesh->MeshModel) return false;
			geometry = *GeometryOf(otherMesh->MeshModel, otherMesh->SubmeshMaterials());
			transform = selfInverse * scene.GetWorldTransform(Entity{ other, &scene });
			return true;
		};

		EvaluationResult result = GeometryNodes::Evaluate(*asset.Graph, settings);
		Geo::ModelConversion::ModelResult model = Geo::ModelConversion::ToModel(result.Geometry);

		state.Result = model.Model ? model.Model : CreateRef<Model>();   // no faces: nothing drawn
		state.Triangles = model.Triangles;
		state.UsesTime = result.UsesTime;
		state.Dependencies = std::move(dependencies);
		for (const NodeMessage& m : result.Errors) errors.push_back({ m.Node, m.Text });
		state.Errors = std::move(errors);

		mesh.MeshModel = state.Result;
		mesh.Generated = true;
		mesh.GeneratedMaterials.clear();
		// Every slot the entity's own material: no per-submesh materials
		const bool anyMaterial = std::any_of(model.Materials.begin(), model.Materials.end(), [](const std::string& p) { return !p.empty(); });
		if (anyMaterial)
			for (const std::string& path : model.Materials) mesh.GeneratedMaterials.push_back(MaterialAt(path));

		// The key with the dependencies and time this evaluation found
		state.Key = KeyOf(e, component, asset);
	}

}
