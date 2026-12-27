#include "stpch.h"
#include "BehaviorSystem.h"

#include "AI/BehaviorRun.h"
#include "AI/Steering.h"
#include "Gameplay/DebugDraw.h"
#include "Log/Log.h"
#include "Project/Project.h"
#include "Scene/Components.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"

namespace Lunex {

	namespace {
		// With where its tree came from: the component may name another one later
		struct Runtime { std::string Tree; AI::BehaviorRun Run; Runtime(const std::string& path, Ref<AI::BehaviorTree> tree) : Tree(path), Run(std::move(tree)) {} };
		std::shared_ptr<Runtime> RuntimeOf(const BehaviorTreeComponent& c) { return std::static_pointer_cast<Runtime>(c.Runtime); }
	}

	AI::BehaviorRun* BehaviorSystem::Of(Entity entity) {
		if (!entity || !entity.HasComponent<BehaviorTreeComponent>()) return nullptr;
		const auto runtime = RuntimeOf(entity.GetComponent<BehaviorTreeComponent>());
		return runtime ? &runtime->Run : nullptr;
	}

	void BehaviorSystem::Prepare(entt::entity entity) {
		auto& c = m_Context->Registry->get<BehaviorTreeComponent>(entity);
		const auto runtime = RuntimeOf(c);
		if (runtime && runtime->Tree == c.Tree) return;
		if (runtime) { runtime->Run.Abort(*m_Context->OwningScene, Entity{ entity, m_Context->OwningScene }); c.Runtime.reset(); }
		if (c.Tree.empty()) return;
		const auto tree = AI::BehaviorTree::GetOrLoad(Project::ResolveAssetPath(c.Tree));
		if (!tree) {
			if (m_Missing.insert(c.Tree).second) LNX_LOG_WARN("Behavior tree not found: {0}", c.Tree);
			return;
		}
		const auto fresh = std::make_shared<Runtime>(c.Tree, tree);
		for (const auto& [name, text] : c.Values)
			if (const AI::BlackboardKey* key = tree->FindKey(name)) {
				if (text.empty()) fresh->Run.Board().Clear(name);
				else fresh->Run.Board().Set(name, key->Type, Blueprint::ParseValue(key->Type, text));
			}
		c.Runtime = fresh;
		// A tree that says when it follows its route: until then it does not walk
		if (tree->Graph && tree->Graph->FindNodeByType("BT.FollowRoute") && m_Context->Registry->all_of<RouteComponent>(entity)) Route::Hold(m_Context->Registry->get<RouteComponent>(entity).Run);
	}

	void BehaviorSystem::OnRuntimeStart(SceneMode mode) {
		if (!IsActiveInMode(mode) || !m_Context || !m_Context->Registry) return;
		m_Running = true;
		m_Missing.clear();
		// (before the Start of the scripts: they can write in the blackboard)
		for (const auto e : m_Context->Registry->view<BehaviorTreeComponent>()) Prepare(e);
	}

	void BehaviorSystem::OnRuntimeStop() {
		if (!m_Running) return;
		m_Running = false;
		if (!m_Context || !m_Context->Registry) return;
		for (const auto e : m_Context->Registry->view<BehaviorTreeComponent>()) m_Context->Registry->get<BehaviorTreeComponent>(e).Runtime.reset();
	}

	void BehaviorSystem::OnUpdate(Timestep ts, SceneMode mode) {
		if (!m_Running || !IsActiveInMode(mode) || !m_Context || !m_Context->Registry) return;
		auto& registry = *m_Context->Registry;
		Scene& scene = *m_Context->OwningScene;
		const float dt = static_cast<float>(ts);
		if (dt <= 0.0f) return;

		// Collected first: what a tree sends may create and destroy entities
		std::vector<entt::entity> all;
		for (const auto e : registry.view<BehaviorTreeComponent>()) all.push_back(e);
		for (const auto e : all) {
			if (!registry.valid(e) || !registry.all_of<BehaviorTreeComponent>(e)) continue;
			Prepare(e);
			const auto& c = registry.get<BehaviorTreeComponent>(e);
			const auto runtime = RuntimeOf(c);   // (held while it runs)
			if (!runtime) continue;
			const bool show = c.ShowState;
			const Entity self{ e, &scene };
			if (!c.Enabled) { runtime->Run.Abort(scene, self); continue; }
			runtime->Run.Update(scene, self, dt);
			if (show && registry.valid(e)) DebugDraw::Text(AI::Steering::PositionOf(scene, self) + glm::vec3(0.0f, 1.3f, 0.0f), runtime->Run.Current(), { 0.55f, 0.95f, 0.65f });
		}
	}

}
