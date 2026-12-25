#include "stpch.h"
#include "ScriptBindings.h"
#include "ScriptWarnings.h"

#include "AI/Steering.h"
#include "Scene/Components.h"
#include "Scene/Scene.h"
#include "Scene/Systems/NavigationSystem.h"
#include "Scene/Systems/PerceptionSystem.h"

#include <algorithm>

// "Lunex.Navigation" and "Lunex.Perception": paths, Nav Agents and what the AI perceives

namespace Lunex::ScriptBindings {

	namespace {
		glm::vec3 V(const float* p) { return p ? glm::vec3(p[0], p[1], p[2]) : glm::vec3(0.0f); }
		void Put(const glm::vec3& v, float* out) { if (out) { out[0] = v.x; out[1] = v.y; out[2] = v.z; } }

		NavigationSystem* Nav() { Scene* scene = CurrentScene(); return scene ? NavigationSystem::Of(*scene) : nullptr; }
		Navigation::NavMesh* Mesh() { NavigationSystem* nav = Nav(); return nav ? nav->GetNavMesh() : nullptr; }
		constexpr const char* kNoAgent = "has no Nav Agent component";
		NavAgentComponent* AgentFor(void* entity, const char* function) {
			return ComponentFor<NavAgentComponent>(entity, function, kNoAgent);
		}
		PerceptionSystem* Perception() { Scene* scene = CurrentScene(); return scene ? PerceptionSystem::Of(*scene) : nullptr; }
	}

	void BindNavigationService() {
		static NavigationService t{};
		t.Size = sizeof(NavigationService);
		t.HasMesh = [] { return Mesh() != nullptr; };
		t.FindPath = [](const float* from, const float* to, float* corners, int max, bool* complete) {
			if (complete) *complete = false;
			auto* mesh = Mesh();
			std::vector<glm::vec3> way;
			if (!mesh || !mesh->FindPath(V(from), V(to), way, complete)) return 0;
			const int n = std::min(static_cast<int>(way.size()), std::max(max, 0));
			for (int i = 0; i < n; i++) Put(way[static_cast<size_t>(i)], corners + i * 3);
			return n;
		};
		t.ClosestPoint = [](const float* at, float range, float* out) {
			auto* mesh = Mesh();
			glm::vec3 p;
			if (!mesh || !mesh->ClosestPoint(V(at), range, p)) return false;
			Put(p, out);
			return true;
		};
		t.RandomPoint = [](const float* center, float radius, float* out) {
			auto* mesh = Mesh();
			glm::vec3 p;
			if (!mesh || !mesh->RandomPoint(V(center), radius, p)) return false;
			Put(p, out);
			return true;
		};
		t.Raycast = [](const float* from, const float* to, float* hit) {
			auto* mesh = Mesh();
			glm::vec3 p = V(to);
			const bool blocked = mesh ? mesh->Raycast(V(from), V(to), p) : false;
			Put(p, hit);
			return blocked;
		};
		t.MoveTo = [](void* e, const float* target) {
			auto* nav = Nav();
			if (nav && nav->MoveAgent(EntityOf(e), V(target))) return true;
			// A target that cannot be reached is an answer; these are not
			if (const auto* agent = AgentFor(e, "nav.MoveTo")) {
				if (!agent->Enabled) Warn("nav.MoveTo", e, "has its Nav Agent disabled");
				else if (!Mesh()) Warn("nav.MoveTo", e, "has no navigation mesh to walk on");
			}
			return false;
		};
		t.Stop = [](void* e) {
			ComponentToStop<NavAgentComponent>(e, "nav.Stop", kNoAgent);
			if (auto* nav = Nav()) nav->StopAgent(EntityOf(e));
		};
		t.GetState = [](void* e) {
			auto* nav = Nav();
			NavigationSystem::AgentInfo info;
			return nav && nav->GetAgent(EntityOf(e), info) ? static_cast<int>(info.State) : -1;
		};
		t.GetRemaining = [](void* e) {
			auto* nav = Nav();
			NavigationSystem::AgentInfo info;
			return nav && nav->GetAgent(EntityOf(e), info) ? info.Remaining : 0.0f;
		};
		t.GetVelocity = [](void* e, float* out) {
			auto* nav = Nav();
			NavigationSystem::AgentInfo info;
			if (nav) nav->GetAgent(EntityOf(e), info);
			Put(info.Velocity, out);
		};
		// (an entity without a Nav Agent is moved too)
		t.Warp = [](void* e, const float* at) {
			if (!EntityFor(e, "nav.Warp")) return;
			if (auto* nav = Nav()) nav->WarpAgent(EntityOf(e), V(at));
			else Warn("nav.Warp", e, "cannot be warped: the scene has no navigation running");
		};
		static auto agentOf = [](void* e) -> NavAgentComponent* {
			Entity entity = EntityOf(e);
			return entity && entity.HasComponent<NavAgentComponent>() ? &entity.GetComponent<NavAgentComponent>() : nullptr;
		};
		t.SetSpeed = [](void* e, float speed) { if (auto* c = AgentFor(e, "nav.SetSpeed")) c->Speed = std::max(speed, 0.0f); };
		t.GetSpeed = [](void* e) { const auto* c = agentOf(e); return !c ? 0.0f : c->Speed > 0.0f ? c->Speed : AI::Steering::OwnSpeed(EntityOf(e)); };
		t.SetEnabled = [](void* e, bool enabled) { if (auto* c = AgentFor(e, "nav.SetEnabled")) c->Enabled = enabled; };
		t.IsEnabled = [](void* e) { const auto* c = agentOf(e); return c && c->Enabled; };
		t.IsOnMesh = [](void* e) { auto* nav = Nav(); return nav && nav->IsAgentOnMesh(EntityOf(e)); };
		RegisterService("Lunex.Navigation", &t);

		static PerceptionService p{};
		p.Size = sizeof(PerceptionService);
		p.GetPerceived = [](void* e, PerceivedInfo* out, int max) {
			auto* perception = Perception();
			if (!perception) return 0;
			const auto known = perception->GetKnown(EntityOf(e));
			const int n = std::min(static_cast<int>(known.size()), std::max(max, 0));
			for (int i = 0; i < n; i++) {
				const auto& k = known[static_cast<size_t>(i)];
				out[i].Entity = HandleOf(k.Target);
				out[i].Seen = k.Seen ? 1 : 0;
				out[i].Heard = k.Heard ? 1 : 0;
				Put(k.LastPosition, out[i].Position);
				out[i].Age = k.Age;
			}
			return static_cast<int>(known.size());
		};
		p.MakeNoise = [](const float* at, float loudness, void* who) { if (auto* perception = Perception()) perception->MakeNoise(V(at), loudness, EntityOf(who)); };
		p.CanSee = [](void* e, void* target) {
			Scene* scene = CurrentScene();
			Entity self = EntityOf(e), other = EntityOf(target);
			if (!scene || !self || !other || !self.HasComponent<PerceptionComponent>()) return false;
			const auto& c = self.GetComponent<PerceptionComponent>();
			AI::Steering::Sight sight;
			sight.Eyes = c.Eyes; sight.Range = c.SightRange; sight.Angle = c.SightAngle; sight.Blockers = c.Blockers;
			return c.SightRange > 0.0f && AI::Steering::Sees(*scene, self, other, sight);
		};
		p.Forget = [](void* e, void* target) { if (auto* perception = Perception()) perception->Forget(EntityOf(e), target ? EntityOf(target) : Entity{}); };
		RegisterService("Lunex.Perception", &p);
	}

}
