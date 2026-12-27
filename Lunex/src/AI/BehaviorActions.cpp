#include "stpch.h"
#include "BehaviorActions.h"

#include "AI/Steering.h"
#include "Gameplay/GameEvents.h"
#include "Gameplay/GameplayTags.h"
#include "Log/Log.h"
#include "Physics/PhysicsQuery.h"
#include "Resources/Mesh/Model.h"
#include "Scene/Components.h"
#include "Scene/Scene.h"
#include "Scene/Systems/AnimatorClips.h"
#include "Scene/Systems/NavigationSystem.h"
#include "Scene/Systems/PerceptionSystem.h"
#include "Scene/Systems/RouteSystem.h"

#include <glm/gtc/constants.hpp>

#include <algorithm>
#include <random>

namespace Lunex::AI::Actions {

	namespace {
		int RandomIndex(int count) { return std::min(static_cast<int>(Random(0.0f, static_cast<float>(count))), count - 1); }
		Status Done(bool ok) { return ok ? Status::Success : Status::Failure; }
	}

	float Random(float a, float b) {
		static std::mt19937 engine{ std::random_device{}() };
		return std::uniform_real_distribution<float>(std::min(a, b), std::max(a, b))(engine);
	}

	// ============================================================================
	// COMPOSITES
	// ============================================================================

	Status InOrder(Step& s, bool untilSuccess) {
		const int count = s.Children();
		// A condition above the one that runs has become true
		if (untilSuccess && !s.M.Fresh)
			for (int i = 0; i < s.M.Child; i++)
				if (s.WantsTurn(i)) { s.AbortChild(s.M.Child); s.M.Child = i; break; }
		for (; s.M.Child < count; s.M.Child++) {
			const Status r = s.TickChild(s.M.Child);
			if (r == Status::Running || r == (untilSuccess ? Status::Success : Status::Failure)) return r;
		}
		return Done(!untilSuccess);
	}

	Status AtOnce(Step& s) {
		const int count = s.Children();
		s.M.Results.resize(static_cast<size_t>(count), Status::Idle);
		const std::string ends = s.Text("Ends");
		int running = 0, failed = 0;
		for (int i = 0; i < count; i++) {
			Status& r = s.M.Results[static_cast<size_t>(i)];
			if (r == Status::Idle || r == Status::Running) r = s.TickChild(i);
			if (r == Status::Running) { running++; continue; }
			if (r == Status::Failure) failed++;
			const bool end = ends == "With the first child" ? i == 0 : ends == "When one succeeds" ? r == Status::Success : ends == "When one fails" && r == Status::Failure;
			if (!end) continue;
			for (int k = 0; k < count; k++) s.AbortChild(k);
			return r;
		}
		if (running) return Status::Running;
		return Done(ends != "When one succeeds" && !failed);
	}

	Status AnyOf(Step& s) {
		const int count = s.Children();
		if (s.M.Fresh) {
			for (int i = 0; i < count; i++) s.M.Order.push_back(i);
			for (int i = count - 1; i > 0; i--) std::swap(s.M.Order[static_cast<size_t>(i)], s.M.Order[static_cast<size_t>(RandomIndex(i + 1))]);
		}
		const bool others = s.Text("If It Fails") == "Try another";
		for (; s.M.Child < count; s.M.Child++) {
			const Status r = s.TickChild(s.M.Order[static_cast<size_t>(s.M.Child)]);
			if (r != Status::Failure || !others) return r;
		}
		return Status::Failure;
	}

	// ============================================================================
	// BLACKBOARD
	// ============================================================================

	bool Compare(Step& s) {
		const std::string key = s.Text("Key"), test = s.Text("Test"), text = s.Text("Value");
		if (test == "Is set") return s.Board.IsSet(s.World, key);
		if (test == "Is not set") return !s.Board.IsSet(s.World, key);
		const Blackboard::Entry* entry = s.Board.Find(key);
		if (!entry) return false;
		if (entry->Type == "String" || entry->Type == "Entity" || entry->Type == "Vector") {
			bool same = false;
			if (entry->Type == "String") same = entry->Data.S == text;
			else if (entry->Type == "Vector") same = entry->Filled && glm::length(glm::vec3(entry->Data.V) - s.Vector("Value")) < 0.01f;
			else if (Entity e = s.Board.EntityOf(s.World, key)) {
				// Another key, or a name
				const Blackboard::Entry* other = s.Board.Find(text);
				same = other && other->Type == "Entity" ? other->Data.Entity == entry->Data.Entity : e.GetName() == text;
			}
			return test == "=" ? same : test == "!=" && !same;
		}
		const float a = entry->Data.V.x, b = text == "true" ? 1.0f : s.Number("Value");
		if (test == "=") return std::abs(a - b) < 1e-5f;
		if (test == "!=") return std::abs(a - b) >= 1e-5f;
		return test == ">" ? a > b : test == ">=" ? a >= b : test == "<" ? a < b : a <= b;
	}

	Status SetKey(Step& s) {
		const std::string key = s.Text("Key"), what = s.Text("Do");
		const Blackboard::Entry* entry = s.Board.Find(key);
		if (!entry) return Status::Failure;
		const std::string type = entry->Type;
		const float now = entry->Data.V.x;
		if (what == "Clear") { s.Board.Clear(key); return Status::Success; }
		if (what == "Toggle") return Done(s.Board.SetNumber(key, now != 0.0f ? 0.0f : 1.0f));
		if (what == "Add") return Done(s.Board.SetNumber(key, now + s.Number("Value")));
		if (what == "Copy") {
			const Blackboard::Entry* from = s.Board.Find(s.Text("From"));
			if (!from) return Status::Failure;
			glm::vec3 place;
			if (type == "Vector" && from->Type == "Entity") return Done(s.Place("From", place) && s.Board.SetVector(key, place));
			if (!from->Filled) { s.Board.Clear(key); return Status::Success; }
			const Blackboard::Entry copy = *from;
			return Done(s.Board.Set(key, copy.Type, copy.Data));
		}
		return Done(s.Board.Set(key, type, Blueprint::ParseValue(type, s.Text("Value"))));
	}

	Status FindEntity(Step& s) {
		Entity found;
		if (s.Text("By") == "Name") {
			const std::string name = s.Text("Called");
			for (const auto h : s.World.GetAllEntitiesWith<TagComponent>())
				if (Entity e{ h, &s.World }; e.GetComponent<TagComponent>().Tag == name) { found = e; break; }
		}
		else found = GameplayTags::Nearest(s.World, s.Text("Tag"), Steering::PositionOf(s.World, s.Self), s.Number("Range"), s.Self);
		return Done(found && s.Board.SetEntity(s.Text("Save In"), found));
	}

	// ============================================================================
	// SENSES
	// ============================================================================

	static Steering::Sight SightOf(Step& s) {
		Steering::Sight sight;
		sight.Eyes = s.Vector("Eyes");
		sight.Range = s.Number("Range");
		sight.Angle = s.Number("View Angle");
		return sight;
	}

	bool IsNear(Step& s) {
		glm::vec3 to;
		if (!s.Place("Target", to)) return false;
		const bool was = s.M.Seen != s.Flag("Not");
		return Steering::DistanceTo(s.World, s.Self, to, false) <= s.Number("Distance") + (was ? s.Number("Margin") : 0.0f);
	}

	bool CanSee(Step& s) {
		const Entity target = s.Board.EntityOf(s.World, s.Text("Target"));
		if (!target) { s.M.LastSeen = -1000.0f; return false; }
		if (Steering::Sees(s.World, s.Self, target, SightOf(s))) { s.M.LastSeen = s.Now(); return true; }
		return s.Now() - s.M.LastSeen < s.Number("Remember");
	}

	void LookForTarget(Step& s) {
		const std::string key = s.Text("Save In"), last = s.Text("Last Seen In");
		const Steering::Sight sight = SightOf(s);
		const bool needsSight = s.Flag("Needs Sight");
		const glm::vec3 at = Steering::PositionOf(s.World, s.Self);
		Entity best;
		float nearest = sight.Range > 0.0f ? sight.Range : 1e30f;
		for (const Entity e : GameplayTags::Find(s.World, s.Text("Tag"))) {
			if (e == s.Self) continue;
			const float d = glm::length(Steering::PositionOf(s.World, e) - at);
			if (d > nearest || (needsSight && !Steering::Sees(s.World, s.Self, e, sight))) continue;
			best = e;
			nearest = d;
		}
		if (best) {
			s.M.LastSeen = s.Now();
			s.Board.SetEntity(key, best);
			if (!last.empty()) s.Board.SetVector(last, Steering::PositionOf(s.World, best));
		}
		else if (s.Now() - s.M.LastSeen > s.Number("Forget After")) s.Board.Clear(key);
	}

	// ============================================================================
	// MOVEMENT
	// ============================================================================

	Status MoveTo(Step& s) {
		glm::vec3 to;
		if (!s.Place("Target", to)) return Status::Failure;
		const bool flat = !s.Flag("Fly");
		if (Steering::DistanceTo(s.World, s.Self, to, flat) <= std::max(s.Number("Stop Distance"), 0.01f)) return Status::Success;
		// Blocked: it wants to move and stays where it was
		const glm::vec3 at = Steering::PositionOf(s.World, s.Self);
		if (s.M.Fresh || glm::length(at - s.M.Point) > 0.25f) { s.M.Point = at; s.M.Timer = 0.0f; }
		else s.M.Timer += s.Dt;
		const float patience = s.Number("Give Up After"), turn = s.Number("Turn Speed");
		if (patience > 0.0f && s.M.Timer > patience) return Status::Failure;
		s.Shared.Moving = true;

		NavigationSystem* nav = flat && !s.Flag("Straight") ? NavigationSystem::Of(s.World) : nullptr;
		Navigation::NavMesh* mesh = nav ? nav->GetNavMesh() : nullptr;
		// A Nav Agent: the crowd takes it there, around the others
		if (mesh && s.Self.HasComponent<NavAgentComponent>()) {
			if (s.M.Fresh || glm::length(to - s.M.Goal) > 0.5f) {
				if (!nav->MoveAgent(s.Self, to)) return Status::Failure;
				s.M.Goal = to;
			}
			NavigationSystem::AgentInfo info;
			nav->GetAgent(s.Self, info);
			if (info.State == NavigationSystem::AgentState::Failed) return Status::Failure;
			if (info.State == NavigationSystem::AgentState::Arrived) return Status::Success;   // (as close as its own Stop Distance)
			return Status::Running;
		}

		// On the mesh without an agent: from corner to corner
		glm::vec3 next = to;
		if (mesh) {
			if (s.M.Fresh || s.M.Timer == 0.0f || glm::length(to - s.M.Goal) > 0.5f || s.M.Way.empty()) {
				bool complete = false;
				s.M.Goal = to;
				if (mesh->FindPath(at, to, s.M.Way, &complete) && s.M.Way.size() > 1) { s.M.Way.erase(s.M.Way.begin()); s.M.Partial = !complete; }
				else s.M.Way.clear();
			}
			auto flatDistance = [&](const glm::vec3& p) { return glm::length(glm::vec2(p.x - at.x, p.z - at.z)); };
			while (s.M.Way.size() > 1 && flatDistance(s.M.Way.front()) < 0.3f) s.M.Way.erase(s.M.Way.begin());
			if (!s.M.Way.empty()) {
				next = s.M.Way.front();
				if (s.M.Way.size() == 1 && s.M.Partial && flatDistance(next) < 0.3f) return Status::Failure;   // as close as it can get
			}
		}
		if (turn > 0.0f) Steering::TurnTo(s.World, s.Self, next, turn, s.Dt);
		Steering::Move(s.World, s.Self, next, s.Number("Speed"), flat, s.Dt);
		return Status::Running;
	}

	void StopMove(Step& s) {
		s.Shared.Moving = false;
		Steering::Halt(s.Self);
		if (s.Self.HasComponent<NavAgentComponent>())
			if (NavigationSystem* nav = NavigationSystem::Of(s.World)) nav->StopAgent(s.Self);
	}

	bool CanReach(Step& s) {
		glm::vec3 to;
		if (!s.Place("Target", to)) return false;
		NavigationSystem* nav = NavigationSystem::Of(s.World);
		Navigation::NavMesh* mesh = nav ? nav->GetNavMesh() : nullptr;
		if (!mesh) return true;   // (without a mesh everything is in a straight line)
		std::vector<glm::vec3> way;
		bool complete = false;
		return mesh->FindPath(Steering::PositionOf(s.World, s.Self), to, way, &complete) && complete;
	}

	void UsePerception(Step& s) {
		PerceptionSystem* perception = PerceptionSystem::Of(s.World);
		const std::string key = s.Text("Save In"), last = s.Text("Last Known In"), sense = s.Text("Sense");
		if (!perception || !s.Self.HasComponent<PerceptionComponent>()) { s.Board.Clear(key); return; }
		// What it sees first, then the most recent
		const PerceptionSystem::Known* best = nullptr;
		const auto known = perception->GetKnown(s.Self);
		for (const auto& k : known) {
			if ((sense == "Sight" && !k.BySight) || (sense == "Hearing" && k.BySight)) continue;
			if (!best || (k.Seen && !best->Seen)) best = &k;
		}
		if (!best) { s.Board.Clear(key); return; }
		s.Board.SetEntity(key, best->Target);
		if (!last.empty()) s.Board.SetVector(last, best->LastPosition);
	}

	void AnimateMove(Step& s, bool moving) {
		const std::string parameter = s.Text("Animator Speed");
		if (parameter.empty() || !s.Self.HasComponent<AnimatorComponent>()) return;
		float speed = s.Number("Speed");
		if (speed <= 0.0f) speed = Steering::OwnSpeed(s.Self);
		s.Self.GetComponent<AnimatorComponent>().SetParameter(parameter, moving ? speed : 0.0f);
	}

	Status RandomPoint(Step& s) {
		const std::string around = s.Text("Around");
		const glm::vec3 from = Steering::PositionOf(s.World, s.Self);
		glm::vec3 center = around == "This entity" ? from : s.Shared.Home;
		if (around == "A key" && !s.Place("Center", center)) return Status::Failure;
		const float radius = std::max(s.Number("Radius"), 0.0f), nearest = std::clamp(s.Number("At Least"), 0.0f, radius);
		// On the navigation mesh: a place it can walk to
		NavigationSystem* nav = NavigationSystem::Of(s.World);
		if (Navigation::NavMesh* mesh = nav ? nav->GetNavMesh() : nullptr) {
			for (int attempt = 0; attempt < 12; attempt++) {
				glm::vec3 to;
				if (!mesh->RandomPoint(center, radius, to)) break;
				if (glm::length(glm::vec2(to.x - center.x, to.z - center.z)) < nearest) continue;
				return Done(s.Board.SetVector(s.Text("Save In"), to));
			}
			return Status::Failure;
		}
		PhysicsQuery::Filter filter;
		filter.Ignore = s.Self;
		const bool walks = Steering::Walks(s.Self);
		for (int attempt = 0; attempt < 12; attempt++) {
			const float angle = Random(0.0f, glm::two_pi<float>()), away = std::sqrt(Random(nearest * nearest, radius * radius));
			glm::vec3 to = center + glm::vec3(std::cos(angle), 0.0f, std::sin(angle)) * away;
			to.y = from.y;
			// Nothing on the way and, for what walks, ground to stand on
			const glm::vec3 d = to - from;
			const float length = glm::length(d);
			if (length > 0.05f && !PhysicsQuery::Cast(s.World, PhysicsQuery::Shape::Sphere(0.3f), from, d, length + 0.3f, filter).empty()) continue;
			if (walks && PhysicsQuery::Cast(s.World, {}, to, { 0.0f, -1.0f, 0.0f }, 4.0f, filter).empty()) continue;
			return Done(s.Board.SetVector(s.Text("Save In"), to));
		}
		return Status::Failure;
	}

	Status NextPatrolPoint(Step& s) {
		Entity route = s.Board.EntityOf(s.World, s.Text("Route"));
		std::vector<glm::vec3> points;
		if (route && route.HasComponent<CurveComponent>()) {
			const glm::mat4 world = s.World.GetWorldTransform(route);
			for (const auto& p : route.GetComponent<CurveComponent>().Points) points.push_back(glm::vec3(world * glm::vec4(p.Position, 1.0f)));
		}
		else if (route) for (const Entity& e : s.World.GetChildren(route)) points.push_back(Steering::PositionOf(s.World, e));
		const int count = static_cast<int>(points.size());
		if (!count) return Status::Failure;
		const std::string order = s.Text("Order");
		int& i = s.M.Index;
		if (i < 0 || i >= count) {
			// From the closest one
			const glm::vec3 at = Steering::PositionOf(s.World, s.Self);
			float best = 1e30f;
			for (int k = 0; k < count; k++)
				if (const float d = glm::length(points[static_cast<size_t>(k)] - at); d < best) { best = d; i = k; }
		}
		else if (order == "Random") { if (count > 1) i = (i + 1 + RandomIndex(count - 1)) % count; }
		else if (order == "Back and forth") {
			if (i + s.M.Direction < 0 || i + s.M.Direction >= count) s.M.Direction = -s.M.Direction;
			i = std::clamp(i + s.M.Direction, 0, count - 1);
		}
		else i = (i + 1) % count;
		return Done(s.Board.SetVector(s.Text("Save In"), points[static_cast<size_t>(i)]));
	}

	Status FollowRoute(Step& s) {
		if (!s.Self.HasComponent<RouteComponent>() || !RouteSystem::CurveEntity(s.World, s.Self)) return Status::Failure;
		const auto& route = s.Self.GetComponent<RouteComponent>();
		if (!route.Enabled || route.Mode == Route::Mode::Held) return Status::Failure;
		if (route.Run.Now == Route::Status::Finished) return Status::Success;
		const bool there = static_cast<uint32_t>(s.M.Count) != route.Run.Reached && (route.Run.Now == Route::Status::Walking || route.Run.Now == Route::Status::Returning);
		return there && s.Text("Until") == "It leaves a stop" ? Status::Success : Status::Running;
	}

	// ============================================================================
	// ANIMATION, EVENTS, SCRIPTS
	// ============================================================================

	bool PlayClip(Entity entity, const std::string& clip, const std::string& slot, float rate, float& duration) {
		duration = 0.0f;
		if (!entity.HasComponent<AnimatorComponent>()) return false;
		auto& animator = entity.GetComponent<AnimatorComponent>();
		if (!animator.Graph.empty()) {
			Anim::MontageSettings settings;
			settings.Slot = slot;
			settings.Rate = std::max(rate, 0.01f);
			return static_cast<bool>(animator.PlayMontage(clip, settings));
		}
		const Ref<Model> model = entity.HasComponent<MeshComponent>() ? entity.GetComponent<MeshComponent>().MeshModel : nullptr;
		if (!model) return false;
		for (int i = 0; i < AnimatorClips::Count(*model, animator); i++) {
			const AnimatorClip c = AnimatorClips::Resolve(*model, animator, i);
			if (!c || c.Name != clip) continue;
			duration = c.Duration / std::max(animator.Speed, 0.01f);
			animator.Play(i);
			return true;
		}
		return false;
	}

	Status PlayAnimation(Step& s) {
		if (!s.Self.HasComponent<AnimatorComponent>()) return Status::Failure;
		auto& animator = s.Self.GetComponent<AnimatorComponent>();
		const bool graph = !animator.Graph.empty();
		const std::string slot = s.Text("Slot");
		if (!s.M.Fresh) return (graph ? animator.IsMontagePlaying(slot) : s.M.Time < s.M.Timer) ? Status::Running : Status::Success;
		float duration = 0.0f;
		if (!PlayClip(s.Self, s.Text("Clip"), slot, s.Number("Rate"), duration)) return Status::Failure;
		if (!graph) s.M.Timer = duration;
		return s.Flag("Wait") ? Status::Running : Status::Success;
	}

	Status SendEvent(Step& s) {
		GameEvent event;
		event.Name = s.Text("Event");
		event.Value = glm::vec4(s.Number("Value"));
		event.Text = s.Board.Format(s.World, s.Text("Text"));
		event.Other = s.Self;
		const std::string whom = s.Text("To");
		if (whom == "Everyone") { GameEvents::Broadcast(s.World, event); return Status::Success; }
		const Entity to = whom == "An entity" ? s.Board.EntityOf(s.World, s.Text("Target")) : s.Self;
		if (!to) return Status::Failure;
		GameEvents::Send(s.World, to, event);
		return Status::Success;
	}

	void TellScript(Step& s, bool start) {
		GameEvent event;
		event.What = start ? GameEvent::Kind::TaskStart : GameEvent::Kind::TaskStop;
		event.Name = s.Text("Task");
		event.Other = s.Self;
		GameEvents::Send(s.World, s.Self, event);
	}

	void AskScript(Step& s) {
		const std::string task = s.Text("Task");
		s.Shared.Answers.erase(task);
		s.Shared.Asked.insert(task);
		TellScript(s, true);   // (a blueprint may finish it right now)
	}

	Status WaitScript(Step& s) {
		const std::string task = s.Text("Task");
		if (const auto it = s.Shared.Answers.find(task); it != s.Shared.Answers.end()) return Done(it->second);
		if (!s.Self.HasComponent<ScriptComponent>() && !s.Self.HasComponent<BlueprintComponent>()) {
			if (!s.M.Seen) LNX_LOG_WARN("Behavior tree {0}: the task '{1}' needs a script or a blueprint on {2}", s.Run.Tree()->Name, task, s.Self.GetName());
			s.M.Seen = true;
			return Status::Failure;
		}
		const float limit = s.Number("Time Limit");
		if (limit <= 0.0f || s.M.Time <= limit) return Status::Running;
		s.M.Passed = true;   // it has to be told
		return Status::Failure;
	}

	void EndScript(Step& s, bool aborted) {
		const std::string task = s.Text("Task");
		s.Shared.Asked.erase(task);
		s.Shared.Answers.erase(task);
		if (aborted || s.M.Passed) TellScript(s, false);
	}

}
