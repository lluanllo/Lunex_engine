#include "stpch.h"
#include "BlueprintExec.h"

#include "Scene/Components.h"
#include "Scene/Systems/NavigationSystem.h"
#include "Scene/Systems/PerceptionSystem.h"
#include "Scene/Systems/RouteSystem.h"

// Blueprint nodes of navigation (paths, Nav Agents) and perception

namespace Lunex::Blueprint::Detail {

	namespace {
		NavigationSystem* Nav(Exec& x) { return x.SceneRef ? NavigationSystem::Of(*x.SceneRef) : nullptr; }
		Navigation::NavMesh* Mesh(Exec& x) { NavigationSystem* nav = Nav(x); return nav ? nav->GetNavMesh() : nullptr; }
		// Of the pin "Curve" (nothing linked: this entity), or the one that its Route follows
		Math::Spline CurveOf(Exec& x, const Node& n) {
			Entity e = x.E(n, "Curve");
			if (!e || !x.SceneRef) return {};
			return RouteSystem::CurveOf(*x.SceneRef, e.HasComponent<RouteComponent>() && !e.HasComponent<CurveComponent>() ? RouteSystem::CurveEntity(*x.SceneRef, e) : e);
		}
		PerceptionSystem* Perception(Exec& x) { return x.SceneRef ? PerceptionSystem::Of(*x.SceneRef) : nullptr; }
	}

	void RegisterNavigationNodes(NodeRegistry& r) {
		const Pin target = Target();

		// ---- Events ----
		NodeTypeInfo& perceived = Define(r, "BP.OnPerceived", "On Perceived", "Events", 190.0f,
			[](Node& n) { n.Outputs = { FlowOut(), P("Who", PinType::Entity), P("Sense", PinType::String), P("Where", PinType::Vec3) }; n.Properties["Sense"] = "Any"; },
			[](Exec& x, const Node& n, const std::string&) { x.Then(n); });
		perceived.Enums = { { "Sense", { "Any", "Sight", "Hearing" } } };
		perceived.Description = "The Perception of this entity sees or hears something it did not perceive yet";
		Define(r, "BP.OnForgotten", "On Forgotten", "Events", 180.0f,
			[](Node& n) { n.Outputs = { FlowOut(), P("Who", PinType::Entity), P("Where", PinType::Vec3) }; },
			[](Exec& x, const Node& n, const std::string&) { x.Then(n); })
			.Description = "The Perception of this entity has not perceived it for longer than its Memory. Where: the last place it was";

		// ---- Agents ----
		DefineAction(r, "BP.NavMoveTo", "AI Move To", "Navigation", 190.0f, { target, P("Destination", PinType::Vec3) }, { P("Accepted", PinType::Bool) }, [](Exec& x, const Node& n) {
			NavigationSystem* nav = Nav(x);
			x.SetB(n, "Accepted", nav && nav->MoveAgent(x.E(n), x.V3(n, "Destination")));
		}).Description = "The Nav Agent walks there on the navigation mesh, around obstacles and the other agents. Get Agent State tells when it gets there";
		DefineAction(r, "BP.NavStop", "AI Stop Moving", "Navigation", 170.0f, { target }, {}, [](Exec& x, const Node& n) {
			if (NavigationSystem* nav = Nav(x)) nav->StopAgent(x.E(n));
		});
		DefineAction(r, "BP.NavWarp", "AI Warp", "Navigation", 170.0f, { target, P("Position", PinType::Vec3) }, {}, [](Exec& x, const Node& n) {
			if (NavigationSystem* nav = Nav(x)) nav->WarpAgent(x.E(n), x.V3(n, "Position"));
		}).Description = "Puts the agent somewhere else at once";
		DefinePure(r, "BP.NavState", "Get Agent State", "Navigation", 180.0f, { target },
			{ P("Moving", PinType::Bool), P("Arrived", PinType::Bool), P("Failed", PinType::Bool), P("Remaining", PinType::Float), P("Velocity", PinType::Vec3) },
			[](Exec& x, const Node& n) {
				NavigationSystem::AgentInfo info;
				if (NavigationSystem* nav = Nav(x)) nav->GetAgent(x.E(n), info);
				using S = NavigationSystem::AgentState;
				x.SetB(n, "Moving", info.State == S::Moving || info.State == S::OffMesh);
				x.SetB(n, "Arrived", info.State == S::Arrived);
				x.SetB(n, "Failed", info.State == S::Failed);
				x.SetF(n, "Remaining", info.Remaining);
				x.SetV(n, "Velocity", info.Velocity);
			}).Description = "Arrived and Failed stay until it is sent somewhere else. Failed: it could not get there (only as close as it could)";

		// ---- The mesh ----
		DefinePure(r, "BP.FindPath", "Find Path", "Navigation", 190.0f, { P("From", PinType::Vec3), P("To", PinType::Vec3) },
			{ P("Found", PinType::Bool), P("Complete", PinType::Bool), P("Length", PinType::Float), P("Next Corner", PinType::Vec3), P("Corners", PinType::Int) },
			[](Exec& x, const Node& n) {
				std::vector<glm::vec3> way;
				bool complete = false;
				Navigation::NavMesh* mesh = Mesh(x);
				const bool found = mesh && mesh->FindPath(x.V3(n, "From"), x.V3(n, "To"), way, &complete);
				x.SetB(n, "Found", found);
				x.SetB(n, "Complete", found && complete);
				x.SetF(n, "Length", found ? mesh->PathLength(way) : 0.0f);
				x.SetV(n, "Next Corner", way.size() > 1 ? way[1] : way.empty() ? x.V3(n, "To") : way[0]);
				x.SetF(n, "Corners", static_cast<float>(way.size()));
			}).Description = "A way on the navigation mesh. Complete off: it only gets as close as it can";
		DefineAction(r, "BP.RandomNavPoint", "Random Reachable Point", "Navigation", 200.0f, { P("Center", PinType::Vec3), PF("Radius", 8.0f, 0.0f, 10000.0f) },
			{ P("Found", PinType::Bool), P("Point", PinType::Vec3) }, [](Exec& x, const Node& n) {
				glm::vec3 p = x.V3(n, "Center");
				Navigation::NavMesh* mesh = Mesh(x);
				x.SetB(n, "Found", mesh && mesh->RandomPoint(x.V3(n, "Center"), x.F(n, "Radius"), p));
				x.SetV(n, "Point", p);
			}).Description = "A place of the mesh that can be walked to from the center";
		DefinePure(r, "BP.ClosestNavPoint", "Closest Navigable Point", "Navigation", 200.0f, { P("Point", PinType::Vec3), PF("Range", 2.0f, 0.0f, 1000.0f) },
			{ P("Found", PinType::Bool), P("On Mesh", PinType::Vec3) }, [](Exec& x, const Node& n) {
				glm::vec3 p = x.V3(n, "Point");
				Navigation::NavMesh* mesh = Mesh(x);
				x.SetB(n, "Found", mesh && mesh->ClosestPoint(x.V3(n, "Point"), x.F(n, "Range"), p));
				x.SetV(n, "On Mesh", p);
			});

		// ---- Routes ----
		DefineAction(r, "BP.PauseRoute", "Pause Route", "Navigation", 170.0f, { target }, {}, [](Exec& x, const Node& n) {
			if (Entity e = x.E(n); e && e.HasComponent<RouteComponent>()) Route::Pause(e.GetComponent<RouteComponent>().Run);
		});
		DefineAction(r, "BP.ResumeRoute", "Resume Route", "Navigation", 170.0f, { target }, {}, [](Exec& x, const Node& n) {
			if (Entity e = x.E(n); e && e.HasComponent<RouteComponent>()) Route::Resume(e.GetComponent<RouteComponent>().Run);
		}).Description = "Ends a pause or an attention: it goes back to the closest point of its curve and goes on";
		DefinePure(r, "BP.RouteState", "Get Route State", "Navigation", 190.0f, { target },
			{ P("Walking", PinType::Bool), P("Attending", PinType::Bool), P("Finished", PinType::Bool) }, [](Exec& x, const Node& n) {
				Entity e = x.E(n);
				const bool has = e && e.HasComponent<RouteComponent>();
				const Route::State run = has ? e.GetComponent<RouteComponent>().Run : Route::State{};
				x.SetB(n, "Walking", has && Route::IsWalking(run));
				x.SetB(n, "Attending", run.Now == Route::Status::Attending);
				x.SetB(n, "Finished", run.Now == Route::Status::Finished);
			});
		DefineAction(r, "BP.SetRouteSpeed", "Set Route Speed", "Navigation", 180.0f, { target, PF("Speed", 1.5f, 0.0f, 1000.0f) }, {}, [](Exec& x, const Node& n) {
			if (Entity e = x.E(n); e && e.HasComponent<RouteComponent>()) e.GetComponent<RouteComponent>().Run.SpeedOverride = std::max(x.F(n, "Speed"), 0.0f);
		}).Description = "Meters per second. 0: the speeds of the component and its stops";
		DefineAction(r, "BP.PlaceOnCurve", "Place on Curve", "Navigation", 180.0f, { target, PF("At", 0.0f, 0.0f, 1.0f) }, {}, [](Exec& x, const Node& n) {
			if (Entity e = x.E(n); e && e.HasComponent<RouteComponent>()) e.GetComponent<RouteComponent>().Start = std::clamp(x.F(n, "At"), 0.0f, 1.0f);
		}).Description = "Where a Route in the mode Held keeps this entity, 0 to 1 of the curve";
		DefinePure(r, "BP.PointOnCurve", "Get Point on Curve", "Navigation", 200.0f, { P("Curve", PinType::Entity), PF("At", 0.5f, 0.0f, 1.0f) },
			{ P("Found", PinType::Bool), P("Point", PinType::Vec3), P("Direction", PinType::Vec3), P("Length", PinType::Float) }, [](Exec& x, const Node& n) {
				const Math::Spline curve = CurveOf(x, n);
				const float at = std::clamp(x.F(n, "At"), 0.0f, 1.0f) * curve.Length();
				x.SetB(n, "Found", !curve.Empty());
				x.SetV(n, "Point", curve.Empty() ? glm::vec3(0.0f) : curve.PositionAt(at));
				x.SetV(n, "Direction", curve.Empty() ? glm::vec3(0.0f) : curve.TangentAt(at));
				x.SetF(n, "Length", curve.Length());
			}).Description = "Of an entity with a Curve, or of the curve that a Route follows. At: 0 to 1 of its length";
		DefinePure(r, "BP.ClosestOnCurve", "Get Closest Point on Curve", "Navigation", 220.0f, { P("Curve", PinType::Entity), P("To", PinType::Vec3) },
			{ P("Found", PinType::Bool), P("Point", PinType::Vec3), P("At", PinType::Float), P("Distance", PinType::Float) }, [](Exec& x, const Node& n) {
				const Math::Spline curve = CurveOf(x, n);
				const glm::vec3 to = x.V3(n, "To");
				const float along = curve.Empty() ? 0.0f : curve.Closest(to);
				const glm::vec3 point = curve.Empty() ? to : curve.PositionAt(along);
				x.SetB(n, "Found", !curve.Empty());
				x.SetV(n, "Point", point);
				x.SetF(n, "At", curve.Length() > 0.0f ? along / curve.Length() : 0.0f);
				x.SetF(n, "Distance", glm::length(point - to));
			}).Description = "At: 0 to 1 of its length. Distance: from the point given to the curve";

		// ---- Perception ----
		DefineAction(r, "BP.MakeNoise", "Make Noise", "Perception", 180.0f, { P("Where", PinType::Vec3), PF("Loudness", 1.0f, 0.0f, 100.0f), P("Who", PinType::Entity) }, {}, [](Exec& x, const Node& n) {
			if (PerceptionSystem* perception = Perception(x)) perception->MakeNoise(x.V3(n, "Where"), x.F(n, "Loudness"), x.Linked(n, "Who") ? x.E(n, "Who") : x.Self);
		}).Description = "Heard by the Perceptions whose Hearing Range times the loudness reaches it, when they detect who made it (empty: this entity)";
		DefinePure(r, "BP.GetPerceived", "Get Perceived", "Perception", 190.0f, { target },
			{ P("Who", PinType::Entity), P("Seen", PinType::Bool), P("Heard", PinType::Bool), P("Where", PinType::Vec3), P("Count", PinType::Int) },
			[](Exec& x, const Node& n) {
				PerceptionSystem* perception = Perception(x);
				const auto known = perception ? perception->GetKnown(x.E(n)) : std::vector<PerceptionSystem::Known>{};
				x.SetE(n, "Who", known.empty() ? Entity{} : known[0].Target);
				x.SetB(n, "Seen", !known.empty() && known[0].Seen);
				x.SetB(n, "Heard", !known.empty() && known[0].Heard);
				x.SetV(n, "Where", known.empty() ? glm::vec3(0.0f) : known[0].LastPosition);
				x.SetF(n, "Count", static_cast<float>(known.size()));
			}).Description = "The most recent of what its Perception perceives or remembers";
		DefinePure(r, "BP.Perceives", "Perceives", "Perception", 180.0f, { target, P("Other", PinType::Entity) },
			{ P("Perceives", PinType::Bool), P("Sees", PinType::Bool), P("Where", PinType::Vec3) }, [](Exec& x, const Node& n) {
				PerceptionSystem* perception = Perception(x);
				const Entity other = x.E(n, "Other");
				bool perceives = false, sees = false;
				glm::vec3 where(0.0f);
				if (perception && other)
					for (const auto& k : perception->GetKnown(x.E(n)))
						if (k.Target == other) { perceives = true; sees = k.Seen; where = k.LastPosition; break; }
				x.SetB(n, "Perceives", perceives);
				x.SetB(n, "Sees", sees);
				x.SetV(n, "Where", where);
			}).Description = "Does its Perception perceive or remember the other one? Where: the last place it was";
	}

}
