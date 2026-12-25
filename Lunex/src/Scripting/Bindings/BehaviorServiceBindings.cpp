#include "stpch.h"
#include "ScriptBindings.h"
#include "ScriptWarnings.h"

#include "AI/BehaviorRun.h"
#include "Project/Project.h"
#include "Scene/Systems/BehaviorSystem.h"

// "Lunex.Behavior": the behavior tree of an entity and its blackboard

namespace Lunex::ScriptBindings {

	namespace {
		const char* Safe(const char* text) { return text ? text : ""; }
		AI::BehaviorRun* RunOf(void* entity) { return BehaviorSystem::Of(EntityOf(entity)); }
		BehaviorTreeComponent* Component(void* entity) {
			Entity e = EntityOf(entity);
			return e && e.HasComponent<BehaviorTreeComponent>() ? &e.GetComponent<BehaviorTreeComponent>() : nullptr;
		}
		constexpr const char* kNoTreeComponent = "has no Behavior Tree component";
		BehaviorTreeComponent* ComponentToChange(void* entity, const char* function) {
			return ComponentFor<BehaviorTreeComponent>(entity, function, kNoTreeComponent);
		}
		// The running tree a function is going to change. One that could not be loaded was said by the system
		AI::BehaviorRun* RunFor(void* entity, const char* function) {
			AI::BehaviorRun* run = RunOf(entity);
			if (!run) {
				const auto* c = ComponentToChange(entity, function);
				if (c && c->Tree.empty()) Warn(function, entity, "names no behavior tree");
			}
			return run;
		}
		const AI::Blackboard::Entry* EntryOf(void* entity, const char* key) { AI::BehaviorRun* run = RunOf(entity); return run ? run->Board().Find(Safe(key)) : nullptr; }

		bool SetValue(void* entity, const char* key, int type, const float* xyz, const char* text, void* value) {
			AI::BehaviorRun* run = RunFor(entity, "behavior.Set...");
			if (!run || !xyz) return false;
			AI::Blackboard& board = run->Board();
			const auto set = [&] { switch (type) {
				case 0: return board.SetNumber(Safe(key), xyz[0]);
				case 1: return board.SetVector(Safe(key), { xyz[0], xyz[1], xyz[2] });
				case 2: { AI::Value v; v.S = Safe(text); return board.Set(Safe(key), "String", v); }
				case 3: return board.SetEntity(Safe(key), EntityOf(value));
				default: return false;
			} };
			if (set()) return true;
			Warn("behavior.Set...", entity, "has a blackboard key of another kind:", Safe(key));
			return false;
		}
	}

	void BindBehaviorService() {
		static BehaviorService t{};
		t.Size = sizeof(BehaviorService);
		t.Has = [](void* e) { return RunOf(e) != nullptr; };
		t.GetType = [](void* e, const char* key) {
			const auto* entry = EntryOf(e, key);
			return !entry ? -1 : entry->Type == "Vector" ? 1 : entry->Type == "String" ? 2 : entry->Type == "Entity" ? 3 : 0;
		};
		t.IsSet = [](void* e, const char* key) { AI::BehaviorRun* run = RunOf(e); return run && run->Board().IsSet(*CurrentScene(), Safe(key)); };
		t.GetValue = [](void* e, const char* key, float* xyz) { const auto* entry = EntryOf(e, key); for (int i = 0; xyz && i < 3; i++) xyz[i] = entry ? entry->Data.V[i] : 0.0f; };
		t.GetText = [](void* e, const char* key, char* out, int size) { const auto* entry = EntryOf(e, key); return CopyText(entry ? entry->Data.S : std::string(), out, size); };
		t.GetEntity = [](void* e, const char* key) -> void* {
			AI::BehaviorRun* run = RunOf(e);
			const Entity found = run ? run->Board().EntityOf(*CurrentScene(), Safe(key)) : Entity{};
			return found ? HandleOf(found) : nullptr;
		};
		t.SetValue = SetValue;
		t.Clear = [](void* e, const char* key) { if (AI::BehaviorRun* run = RunFor(e, "behavior.Clear")) run->Board().Clear(Safe(key)); };
		t.Finish = [](void* e, bool success, const char* task) {
			AI::BehaviorRun* run = RunOf(e);
			if (!run) ComponentToStop<BehaviorTreeComponent>(e, "behavior.Finish", kNoTreeComponent);
			return run && run->FinishTask(success, Safe(task));
		};
		t.Restart = [](void* e) { if (AI::BehaviorRun* run = RunFor(e, "behavior.Restart")) run->Restart(); };
		t.SetEnabled = [](void* e, bool enabled) { if (auto* c = ComponentToChange(e, "behavior.SetEnabled")) c->Enabled = enabled; };
		t.IsEnabled = [](void* e) { const auto* c = Component(e); return c && c->Enabled; };
		t.SetTree = [](void* e, const char* path) {
			auto* c = ComponentToChange(e, "behavior.SetTree");
			if (!c) return false;
			if (!AI::BehaviorTree::GetOrLoad(Project::ResolveAssetPath(Safe(path)))) {
				Warn("behavior.SetTree", e, "was given a behavior tree that cannot be loaded:", Safe(path));
				return false;
			}
			c->Tree = path;
			return true;
		};
		t.GetCurrent = [](void* e, char* out, int size) { AI::BehaviorRun* run = RunOf(e); return CopyText(run ? run->Current() : std::string(), out, size); };
		RegisterService("Lunex.Behavior", &t);
	}

}
