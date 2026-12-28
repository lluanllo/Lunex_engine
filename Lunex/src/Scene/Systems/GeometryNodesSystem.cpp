#include "stpch.h"
#include "GeometryNodesSystem.h"

#include "Scene/Components.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Scene/Systems/GeometryNodes/GeometryEvaluationJob.h"
#include "Project/Project.h"
#include "Resources/Mesh/Model.h"
#include "Geometry/Asset/GeometryNodesAsset.h"
#include "Nature/Grown.h"
#include "Nature/NatureGeometry.h"

#include <algorithm>

namespace Lunex {

	namespace {
		constexpr float kAssetCheckInterval = 1.0f;   // seconds between checks of a .lugeo on disk

		Ref<MaterialAsset> MaterialAt(const std::string& path) {
			if (path.empty()) return nullptr;
			if (Nature::IsLook(path)) return Nature::LookAt(path);
			const std::filesystem::path resolved = Project::ResolveAssetPath(path);
			auto& registry = MaterialRegistry::Get();
			if (Ref<MaterialAsset> m = registry.GetMaterialByPath(resolved)) return m;
			return std::filesystem::exists(resolved) ? registry.LoadMaterial(resolved) : nullptr;
		}

		// Shows the entity's own model again
		void Restore(GeometryNodesState& state, MeshComponent& mesh) {
			if (state.Result && mesh.MeshModel == state.Result) mesh.MeshModel = state.Source;
			mesh.Generated = false;
			mesh.GeneratedMaterials.clear();
			state.Result.reset();
			state.Particles.Set(nullptr);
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
		m_Running.clear();   // (jobs still running own their data and end alone)
	}

	void GeometryNodesSystem::OnRemoved(entt::registry& registry, entt::entity e) {
		m_Running.erase(e);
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

	void GeometryNodesSystem::Update(entt::entity e, GeometryNodesComponent& component, MeshComponent& mesh, SceneMode mode) {
		GeometryNodesState& state = component.State;

		// The mesh shows something we did not make: a new input (the user changed the mesh, a terrain was
		// sculpted), or nothing ran yet. In play mode another system may own it now (cloth): left alone
		const bool ours = state.Result && mesh.MeshModel == state.Result;
		if (!ours) {
			if (state.Result && mode != SceneMode::Edit) return;
			if (mesh.MeshModel != state.Source) {
				state.Source = mesh.MeshModel;
				state.SourceGeometry.reset();   // made when the next evaluation starts
			}
			// The last result stays on screen until the one of the new input is ready
			if (state.Result) mesh.MeshModel = state.Result;
			mesh.Generated = static_cast<bool>(state.Result);
			if (!state.Result) mesh.GeneratedMaterials.clear();
			state.Key = 0;
		}

		if (component.GraphPath.empty()) { m_Running.erase(e); Restore(state, mesh); state.Errors.clear(); return; }
		Ref<GeometryNodes::GeometryNodesAsset> asset = AssetOf(component.GraphPath);
		if (!asset || !asset->Graph) {
			m_Running.erase(e);
			Restore(state, mesh);
			state.Errors = { { 0, "Geometry nodes not found: " + component.GraphPath } };
			return;
		}

		// A finished evaluation is shown: it is newer than what is on screen, even when the input changed
		// meanwhile (its key then differs and the next one starts)
		if (auto running = m_Running.find(e); running != m_Running.end()) {
			if (!running->second->IsDone()) return;   // one at a time: the newest inputs go next
			std::shared_ptr<GeometryEvaluationJob> job = std::move(running->second);
			m_Running.erase(running);
			Install(component, mesh, *job);
		}

		Scene& scene = *m_Context->OwningScene;
		entt::registry& registry = *m_Context->Registry;
		// The vertex groups go with the input: other ones, other geometry
		const auto* groups = registry.try_get<SkinWeightsComponent>(e);
		if (const uint64_t revision = groups ? groups->Revision : 0; revision != state.SourceGroups) {
			state.SourceGroups = revision;
			state.SourceGeometry.reset();
		}
		const uint64_t key = GeometryEvaluation::Key(GeometryEvaluation::Gather(scene, registry, e, component, *asset, state.Dependencies, false),
			state.UsesTime, state.Dependencies);
		if (state.Result && key == state.Key) return;

		// The input as geometry: once per input, when it is first evaluated
		// (that of a plant knows its materials, its mesh does not)
		if (const auto* nature = registry.try_get<NatureComponent>(e); !state.SourceGeometry && nature && nature->Shown && nature->Shown->Shown == state.Source) {
			Nature::OpenModelsOf(nature->Recipe);
			state.SourceGeometry = Nature::GeometryOf(nature->Recipe, nature->Variation, 1.0f, 1.0f);
		}
		if (!state.SourceGeometry) state.SourceGeometry = GeometryEvaluation::GeometryOf(state.Source, mesh.ImportedMaterials, groups ? &groups->Weights : nullptr);
		// The first result is waited for: the entity never shows its bare mesh
		const bool wait = !state.Result;
		std::shared_ptr<GeometryEvaluationJob> job = GeometryEvaluationJob::Start(
			GeometryEvaluation::Gather(scene, registry, e, component, *asset, state.Dependencies, true), wait);
		if (job->IsDone()) Install(component, mesh, *job);
		else m_Running[e] = std::move(job);
	}

	void GeometryNodesSystem::Install(GeometryNodesComponent& component, MeshComponent& mesh, GeometryEvaluationJob& job) {
		GeometryNodesState& state = component.State;
		GeometryEvaluationJob::Output& out = job.Result();
		Geo::ModelConversion::ModelResult model = Geo::ModelConversion::CreateModel(std::move(out.Model));

		state.Result = model.Model ? model.Model : CreateRef<Model>();   // no faces: nothing drawn
		state.Triangles = model.Triangles;
		state.Particles.Set(out.Emitters.empty() ? nullptr : std::make_shared<const std::vector<Geo::ParticleEmitter>>(std::move(out.Emitters)));
		state.UsesTime = out.UsesTime;
		state.Dependencies = out.Dependencies;
		state.Errors.clear();
		for (const auto& m : out.Errors) state.Errors.push_back({ m.Node, m.Text });

		mesh.MeshModel = state.Result;
		mesh.Generated = true;
		mesh.GeneratedMaterials.clear();
		// Every slot the entity's own material: no per-submesh materials
		const bool anyMaterial = std::any_of(model.Materials.begin(), model.Materials.end(), [](const std::string& p) { return !p.empty(); });
		if (anyMaterial)
			for (const std::string& path : model.Materials) mesh.GeneratedMaterials.push_back(MaterialAt(path));

		// The key of the inputs it was made from, with the dependencies and time it found: when the
		// scene changed meanwhile, the next key differs and it runs again
		state.Key = GeometryEvaluation::Key(job.Inputs(), state.UsesTime, state.Dependencies);
	}

}
