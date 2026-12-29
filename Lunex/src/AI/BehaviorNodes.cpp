#include "stpch.h"
#include "BehaviorActions.h"

#include "AI/Steering.h"
#include "Audio/AudioEngine.h"
#include "Gameplay/GameEvents.h"
#include "Gameplay/GameplayTags.h"
#include "Log/Log.h"
#include "Project/Project.h"
#include "Scene/Components.h"
#include "Scene/Scene.h"

#include <algorithm>

// The nodes of behavior trees: their settings and which action runs them (BehaviorActions.cpp)

namespace Lunex::AI {

	using namespace Graph;

	namespace {
		using Kind = Param::Kind;

		std::map<std::string, NodeDef>& Defs() { static std::map<std::string, NodeDef> defs; return defs; }

		// ---- Settings ----
		Param Make(Kind kind, const char* name, const char* def, const char* help) { Param p; p.Name = name; p.Type = kind; p.Default = def; p.Help = help; return p; }
		Param Num(const char* name, const char* def, const char* help, float min = 0.0f, float max = 0.0f) { Param p = Make(Kind::Number, name, def, help); p.Min = min; p.Max = max; return p; }
		Param Flag(const char* name, bool def, const char* help) { return Make(Kind::Flag, name, def ? "1" : "0", help); }
		Param Str(const char* name, const char* def, const char* help, Kind kind = Kind::Text) { return Make(kind, name, def, help); }
		Param Pick(const char* name, std::vector<std::string> options, const char* help) { Param p = Make(Kind::Choice, name, options[0].c_str(), help); p.Options = std::move(options); return p; }
		Param Key(const char* name, const char* def, const char* help, std::vector<std::string> types = {}) { Param p = Make(Kind::Key, name, def, help); p.Options = std::move(types); return p; }
		Param ValueOf(const char* key) { Param p = Make(Kind::Value, "Value", "", ""); p.Of = key; return p; }
		// Only with these values of another setting
		Param When(Param p, const char* other, std::vector<std::string> values) {
			p.Visible = [other = std::string(other), values = std::move(values)](const Node& n) { return std::find(values.begin(), values.end(), ParamText(n, other)) != values.end(); };
			return p;
		}
		Param Interrupts() {
			Param p = Pick("Interrupts", { "Nothing", "Itself", "Lower ones", "Both" },
				"Itself: the branch stops when this is no longer true. Lower ones: when it becomes true, it takes the turn from the branches below it (of a Selector)");
			p.Default = "Both";
			return p;
		}
		Param Not() { return Flag("Not", false, "True when it is not"); }

		const std::vector<std::string> kPlace = { "Entity", "Vector" }, kEntity = { "Entity" }, kVector = { "Vector" };
		const std::vector<std::string> kTests = { "Is set", "Is not set", "=", "!=", ">", ">=", "<", "<=" }, kWithValue = { "=", "!=", ">", ">=", "<", "<=" };

		// ---- Words for the canvas ----
		std::string Named(const Node& n, const char* param) { const std::string v = ParamText(n, param); return v.empty() ? "itself" : v; }
		std::string KeyOr(const Node& n, const char* param) { const std::string v = ParamText(n, param); return v.empty() ? "(no key)" : v; }
		std::string NotWord(const Node& n) { return ParamText(n, "Not") == "1" ? "not " : ""; }
		std::string FileWord(const Node& n, const char* param, const char* none) { const std::string f = ParamText(n, param); return f.empty() ? none : std::filesystem::path(f).stem().string(); }
		std::string CompareText(const Node& n) {
			const std::string test = ParamText(n, "Test"), value = ParamText(n, "Value");
			return NotWord(n) + KeyOr(n, "Key") + (test == "Is set" ? " is set" : test == "Is not set" ? " is not set" : " " + test + " " + (value.empty() ? "0" : value));
		}

		// ---- Registry ----
		struct Builder {
			NodeRegistry Registry;

			NodeDef& Add(const char* type, const char* title, NodeKind kind, const char* help, std::vector<Param> params, float width = 200.0f) {
				NodeTypeInfo info;
				info.TypeName = type;
				info.Title = title;
				info.Description = help;
				info.Width = width;
				info.Unique = info.HiddenInMenu = kind == NodeKind::Root;
				info.PropertiesInDetails = true;
				static const struct { const char* Category; glm::vec4 Color; } kinds[] = {
					{ "Root", { 0.36f, 0.36f, 0.40f, 1.0f } }, { "Composites", { 0.20f, 0.34f, 0.60f, 1.0f } }, { "Conditions", { 0.60f, 0.40f, 0.10f, 1.0f } },
					{ "Decorators", { 0.45f, 0.24f, 0.54f, 1.0f } }, { "Services", { 0.10f, 0.44f, 0.42f, 1.0f } }, { "Tasks", { 0.18f, 0.45f, 0.22f, 1.0f } } };
				info.Category = kinds[static_cast<size_t>(kind)].Category;
				info.HeaderColor = kinds[static_cast<size_t>(kind)].Color;
				info.Build = [kind](Node& n) {
					auto pin = [](const char* name, const char* label) { Pin p; p.Name = name; p.Label = label; p.Type = PinType::Behavior; p.HideValue = true; return p; };
					if (kind != NodeKind::Root) n.Inputs = { pin("Parent", " ") };
					if (kind == NodeKind::Composite) n.Outputs = { pin("Children", "children") };
					else if (kind != NodeKind::Task) n.Outputs = { pin("Child", " ") };
				};
				Registry.Register(info);
				NodeDef& def = Defs()[type];
				def.Kind = kind;
				def.Params = std::move(params);
				return def;
			}
		};

		void AddComposites(Builder& b) {
			b.Add("BT.Selector", "Selector", NodeKind::Composite, "Tries its children from top to bottom until one succeeds", {}, 160.0f).Run = [](Step& s) { return Actions::InOrder(s, true); };
			b.Add("BT.Sequence", "Sequence", NodeKind::Composite, "Runs its children from top to bottom while they succeed", {}, 160.0f).Run = [](Step& s) { return Actions::InOrder(s, false); };

			NodeDef& parallel = b.Add("BT.Parallel", "Parallel", NodeKind::Composite, "Runs all its children at the same time",
				{ Pick("Ends", { "With the first child", "When all end", "When one succeeds", "When one fails" }, "The children that are still running stop then") });
			parallel.Run = Actions::AtOnce;
			parallel.Summary = [](const Node& n) { return "Ends: " + ParamText(n, "Ends"); };

			NodeDef& random = b.Add("BT.Random", "Random", NodeKind::Composite, "Runs one of its children, any of them", { Pick("If It Fails", { "Try another", "Fail" }, "") }, 160.0f);
			random.Run = Actions::AnyOf;
			random.Summary = [](const Node& n) { return std::string(ParamText(n, "If It Fails") == "Try another" ? "until one succeeds" : "only one"); };
		}

		void AddConditions(Builder& b) {
			NodeDef& test = b.Add("BT.If", "If", NodeKind::Condition, "Compares a value of the blackboard", {
				Key("Key", "", "Value to look at"), Pick("Test", kTests, "Is set: true, not zero, not empty, or an entity that exists"),
				When(ValueOf("Key"), "Test", kWithValue), Not(), Interrupts() });
			test.Test = Actions::Compare;
			test.Summary = CompareText;

			NodeDef& near_ = b.Add("BT.Near", "Is Near", NodeKind::Condition, "How far a place or an entity is", {
				Key("Target", "Target", "", kPlace), Num("Distance", "3", "Meters", 0.0f, 1000.0f),
				Num("Margin", "0.5", "Once it is near, it goes on being near until it is this much further (so that it does not doubt at the edge)", 0.0f, 100.0f), Not(), Interrupts() });
			near_.Test = Actions::IsNear;
			near_.Summary = [](const Node& n) { return NotWord(n) + Named(n, "Target") + " within " + ParamText(n, "Distance") + " m"; };

			NodeDef& sees = b.Add("BT.Sees", "Can See", NodeKind::Condition, "An entity is in front of its eyes, with nothing solid in between", {
				Key("Target", "Target", "", kEntity), Num("Range", "15", "Meters; 0: however far", 0.0f, 10000.0f), Num("View Angle", "120", "Degrees, the whole cone", 1.0f, 360.0f),
				Str("Eyes", "0 0.5 0", "From the entity", Kind::Vector), Num("Remember", "0", "Seconds that it stays true after losing sight", 0.0f, 600.0f), Not(), Interrupts() });
			sees.Test = Actions::CanSee;
			sees.Summary = [](const Node& n) { return NotWord(n) + Named(n, "Target") + ", " + ParamText(n, "Range") + " m, " + ParamText(n, "View Angle") + " deg"; };

			NodeDef& reach = b.Add("BT.CanReach", "Can Reach", NodeKind::Condition, "There is a whole way on the navigation mesh to a place or an entity (true without a mesh)", {
				Key("Target", "Target", "", kPlace), Not(), Interrupts() });
			reach.Test = Actions::CanReach;
			reach.Summary = [](const Node& n) { return NotWord(n) + Named(n, "Target"); };

			NodeDef& tag = b.Add("BT.HasTag", "Has Tag", NodeKind::Condition, "Gameplay tags of an entity", {
				Key("Entity", "", "Empty: this one", kEntity), Str("Tag", "Player", "Several separated by commas: any of them", Kind::Tag), Not(), Interrupts() });
			tag.Test = [](Step& s) { return GameplayTags::Has(s.Who("Entity"), s.Text("Tag")); };
			tag.Summary = [](const Node& n) { return Named(n, "Entity") + (ParamText(n, "Not") == "1" ? " is not " : " is ") + ParamText(n, "Tag"); };
		}

		void AddDecorators(Builder& b) {
			NodeDef& cooldown = b.Add("BT.Cooldown", "Cooldown", NodeKind::Decorator, "Its branch cannot run again until some time after it ended", { Num("Seconds", "2", "", 0.0f, 3600.0f) }, 160.0f);
			cooldown.Test = [](Step& s) { return s.Now() >= s.M.Until; };
			cooldown.Leave = [](Step& s, bool) { if (s.M.Passed) s.M.Until = s.Now() + s.Number("Seconds"); };
			cooldown.Summary = [](const Node& n) { return ParamText(n, "Seconds") + " s"; };

			NodeDef& loop = b.Add("BT.Loop", "Loop", NodeKind::Decorator, "Runs its branch again and again", {
				Num("Times", "0", "0: forever", 0.0f, 100000.0f), Pick("Stop When", { "It fails", "It succeeds", "Never" }, "") }, 160.0f);
			loop.Run = [](Step& s) {
				if (!s.Children()) return Status::Failure;
				const Status r = s.TickChild(0);
				if (r == Status::Running) return r;
				const std::string stop = s.Text("Stop When");
				if ((stop == "It succeeds" && r == Status::Success) || (stop == "It fails" && r != Status::Success)) return r;
				const int times = static_cast<int>(s.Number("Times"));
				return times > 0 && ++s.M.Count >= times ? r : Status::Running;   // (the next one, in the next frame)
			};
			loop.Summary = [](const Node& n) { const std::string t = ParamText(n, "Times"); return t == "0" ? std::string("forever") : t + " times"; };

			NodeDef& limit = b.Add("BT.TimeLimit", "Time Limit", NodeKind::Decorator, "Stops its branch, and fails, when it takes too long", { Num("Seconds", "5", "", 0.0f, 3600.0f) }, 160.0f);
			limit.Run = [](Step& s) {
				if (!s.Children()) return Status::Failure;
				if (s.M.Time >= s.Number("Seconds")) { s.AbortChild(0); return Status::Failure; }
				return s.TickChild(0);
			};
			limit.Summary = [](const Node& n) { return ParamText(n, "Seconds") + " s"; };

			NodeDef& chance = b.Add("BT.Chance", "Chance", NodeKind::Decorator, "Runs its branch only some of the times", { Num("Percent", "50", "", 0.0f, 100.0f) }, 160.0f);
			chance.Run = [](Step& s) {
				if (s.M.Fresh && Actions::Random(0.0f, 100.0f) >= s.Number("Percent")) return Status::Failure;
				return s.Children() ? s.TickChild(0) : Status::Success;
			};
			chance.Summary = [](const Node& n) { return ParamText(n, "Percent") + " %"; };

			b.Add("BT.Invert", "Invert", NodeKind::Decorator, "Succeeds when its branch fails, and the other way round", {}, 140.0f).Run = [](Step& s) {
				const Status r = s.Children() ? s.TickChild(0) : Status::Success;
				return r == Status::Running ? r : r == Status::Success ? Status::Failure : Status::Success;
			};

			NodeDef& always = b.Add("BT.Always", "Always", NodeKind::Decorator, "Ends like this, whatever happens in its branch", { Pick("Result", { "Succeeds", "Fails" }, "") }, 150.0f);
			always.Run = [](Step& s) {
				if (s.Children() && s.TickChild(0) == Status::Running) return Status::Running;
				return s.Text("Result") == "Succeeds" ? Status::Success : Status::Failure;
			};
			always.Summary = [](const Node& n) { return ParamText(n, "Result"); };
		}

		void AddServices(Builder& b) {
			const Param every = Num("Every", "0.25", "Seconds between two times", 0.0f, 60.0f);

			NodeDef& look = b.Add("BT.LookFor", "Look For Target", NodeKind::Service, "While its branch runs, keeps in a key the closest entity with a tag that it can see", {
				Str("Tag", "Player", "Gameplay tag", Kind::Tag), Key("Save In", "Target", "Empty again when it is forgotten", kEntity), Key("Last Seen In", "", "Where the target was the last time (optional)", kVector),
				Num("Range", "15", "Meters; 0: however far", 0.0f, 10000.0f), Flag("Needs Sight", true, "In front of its eyes with nothing solid in between. Off: only the distance"),
				When(Num("View Angle", "120", "Degrees, the whole cone", 1.0f, 360.0f), "Needs Sight", { "1" }), When(Str("Eyes", "0 0.5 0", "From the entity", Kind::Vector), "Needs Sight", { "1" }),
				Num("Forget After", "3", "Seconds without finding it", 0.0f, 3600.0f), every });
			look.Work = Actions::LookForTarget;
			look.Summary = [](const Node& n) { return ParamText(n, "Tag") + " -> " + KeyOr(n, "Save In"); };

			NodeDef& perceive = b.Add("BT.UsePerception", "Use Perception", NodeKind::Service, "While its branch runs, keeps in a key what the Perception component of the entity perceives (what it sees first, then the most recent). Empty when it forgets it", {
				Key("Save In", "Target", "", kEntity), Key("Last Known In", "", "Where it was the last time it was perceived (optional)", kVector),
				Pick("Sense", { "Any", "Sight", "Hearing" }, "How it was perceived the last time"), every });
			perceive.Work = Actions::UsePerception;
			perceive.Summary = [](const Node& n) { return ParamText(n, "Sense") + " -> " + KeyOr(n, "Save In"); };

			NodeDef& measure = b.Add("BT.Measure", "Measure Distance", NodeKind::Service, "While its branch runs, keeps in a key how far something is", {
				Key("Target", "Target", "", kPlace), Key("Save In", "", "", { "Float" }), every });
			measure.Work = [](Step& s) { glm::vec3 to; if (s.Place("Target", to)) s.Board.SetNumber(s.Text("Save In"), Steering::DistanceTo(s.World, s.Self, to, false)); };
			measure.Summary = [](const Node& n) { return Named(n, "Target") + " -> " + KeyOr(n, "Save In"); };

			NodeDef& face = b.Add("BT.Face", "Keep Facing", NodeKind::Service, "While its branch runs, the entity turns towards something", {
				Key("Target", "Target", "", kPlace), Num("Turn Speed", "360", "Degrees per second", 0.0f, 3600.0f) });
			face.Work = [](Step& s) { glm::vec3 to; if (s.Place("Target", to)) Steering::TurnTo(s.World, s.Self, to, s.Number("Turn Speed"), s.Dt); };
			face.Summary = [](const Node& n) { return Named(n, "Target"); };

			NodeDef& script = b.Add("BT.ScriptService", "Script Service", NodeKind::Service, "While its branch runs, calls On Event (scripts) and Custom Event (blueprints) of this entity now and then", {
				Str("Event", "Think", "Name of the event"), every });
			script.Work = [](Step& s) { GameEvent e; e.Name = s.Text("Event"); e.Other = s.Self; GameEvents::Send(s.World, s.Self, e); };
			script.Summary = [](const Node& n) { return ParamText(n, "Event") + ", every " + ParamText(n, "Every") + " s"; };
		}

		void AddMovementTasks(Builder& b) {
			NodeDef& move = b.Add("BT.MoveTo", "Move To", NodeKind::Task, "Goes to a place or after an entity: around what is in the way when there is a navigation mesh (with a Nav Agent, also around the others), else straight. Fails when it cannot get there", {
				Key("Target", "Target", "", kPlace), Num("Speed", "0", "Meters per second; 0: the one of the Character Controller", 0.0f, 1000.0f), Num("Stop Distance", "0.3", "Close enough", 0.0f, 1000.0f),
				Num("Turn Speed", "540", "Degrees per second that it turns towards where it goes; 0: it does not turn", 0.0f, 3600.0f), Num("Give Up After", "2", "Seconds blocked in the same place; 0: never", 0.0f, 600.0f),
				Flag("Fly", false, "Also up and down (only without a Character Controller or a dynamic body). Not on the navigation mesh"),
				Flag("Straight", false, "Not on the navigation mesh even when there is one"),
				Str("Animator Speed", "", "Parameter of the animation graph that gets the speed while it moves (optional; a Nav Agent has its own)") });
			move.Enter = [](Step& s) { Actions::AnimateMove(s, true); };
			move.Run = Actions::MoveTo;
			move.Leave = [](Step& s, bool) { Actions::StopMove(s); Actions::AnimateMove(s, false); };
			move.Summary = [](const Node& n) { const std::string speed = ParamText(n, "Speed"); return Named(n, "Target") + (speed == "0" ? "" : ", " + speed + " m/s"); };

			NodeDef& turn = b.Add("BT.TurnTo", "Turn To", NodeKind::Task, "Turns until it looks at something", {
				Key("Target", "Target", "", kPlace), Num("Turn Speed", "360", "Degrees per second", 1.0f, 3600.0f), Num("Close Enough", "5", "Degrees", 0.1f, 180.0f) });
			turn.Run = [](Step& s) {
				glm::vec3 to;
				if (!s.Place("Target", to)) return Status::Failure;
				return Steering::TurnTo(s.World, s.Self, to, s.Number("Turn Speed"), s.Dt) <= s.Number("Close Enough") ? Status::Success : Status::Running;
			};
			turn.Summary = [](const Node& n) { return Named(n, "Target"); };

			NodeDef& random = b.Add("BT.RandomPoint", "Random Point", NodeKind::Task, "Picks a place around that it can go to: on the navigation mesh when there is one, else in a straight line", {
				Pick("Around", { "Where it started", "This entity", "A key" }, ""), When(Key("Center", "", "", kPlace), "Around", { "A key" }), Num("Radius", "6", "Meters", 0.0f, 10000.0f),
				Num("At Least", "1.5", "Meters from the center", 0.0f, 10000.0f), Key("Save In", "", "", kVector) });
			random.Run = Actions::RandomPoint;
			random.Summary = [](const Node& n) { return ParamText(n, "Radius") + " m -> " + KeyOr(n, "Save In"); };

			NodeDef& patrol = b.Add("BT.Patrol", "Next Patrol Point", NodeKind::Task, "Puts in a key the next point of a route: the points of a curve, or the children of an entity, in their order", {
				Key("Route", "", "The entity with the curve, or whose children are the points", kEntity), Pick("Order", { "Around", "Back and forth", "Random" }, ""), Key("Save In", "", "", kVector) });
			patrol.Run = Actions::NextPatrolPoint;
			patrol.Summary = [](const Node& n) { return KeyOr(n, "Route") + " -> " + KeyOr(n, "Save In"); };

			NodeDef& follow = b.Add("BT.FollowRoute", "Follow Route", NodeKind::Task, "Walks along the curve of its Route, with its stops, only while this node runs. When something else in the tree takes over it stays where it is, and afterwards goes back to the closest point. Fails without a Route", {
				Pick("Until", { "The route ends", "It leaves a stop" }, "The route ends only with its Mode in Once") });
			follow.Enter = [](Step& s) {
				if (!s.Self.HasComponent<RouteComponent>()) return;
				auto& run = s.Self.GetComponent<RouteComponent>().Run;
				s.M.Count = static_cast<int>(run.Reached);
				Route::Release(run);
			};
			follow.Run = Actions::FollowRoute;
			follow.Leave = [](Step& s, bool) { if (s.Self.HasComponent<RouteComponent>()) Route::Hold(s.Self.GetComponent<RouteComponent>().Run); };
			follow.Summary = [](const Node& n) { return "until " + std::string(ParamText(n, "Until") == "It leaves a stop" ? "it leaves a stop" : "the route ends"); };
		}

		void AddBlackboardTasks(Builder& b) {
			NodeDef& wait = b.Add("BT.Wait", "Wait", NodeKind::Task, "Does nothing for some time", {
				Num("Seconds", "1", "", 0.0f, 3600.0f), Num("Random", "0", "Seconds more or less, different every time", 0.0f, 3600.0f) }, 160.0f);
			wait.Enter = [](Step& s) { const float more = s.Number("Random"); s.M.Timer = s.Number("Seconds") + Actions::Random(-more, more); };
			wait.Run = [](Step& s) { return s.M.Time >= s.M.Timer ? Status::Success : Status::Running; };
			wait.Summary = [](const Node& n) { const std::string more = ParamText(n, "Random"); return ParamText(n, "Seconds") + " s" + (more == "0" ? "" : " +- " + more); };

			NodeDef& until = b.Add("BT.WaitUntil", "Wait Until", NodeKind::Task, "Waits for a value of the blackboard", {
				Key("Key", "", ""), Pick("Test", kTests, ""), When(ValueOf("Key"), "Test", kWithValue), Num("Time Limit", "0", "Seconds until it gives up and fails; 0: never", 0.0f, 3600.0f) });
			until.Run = [](Step& s) {
				const float limit = s.Number("Time Limit");
				return Actions::Compare(s) ? Status::Success : limit > 0.0f && s.M.Time > limit ? Status::Failure : Status::Running;
			};
			until.Summary = CompareText;

			NodeDef& set = b.Add("BT.SetKey", "Set Value", NodeKind::Task, "Changes a value of the blackboard", {
				Key("Key", "", ""), Pick("Do", { "Set", "Add", "Toggle", "Clear", "Copy" }, "Copy: from another key (an entity to a vector: its position)"),
				When(ValueOf("Key"), "Do", { "Set", "Add" }), When(Key("From", "", ""), "Do", { "Copy" }) });
			set.Run = Actions::SetKey;
			set.Summary = [](const Node& n) {
				const std::string what = ParamText(n, "Do"), key = KeyOr(n, "Key");
				return what == "Set" ? key + " = " + ParamText(n, "Value") : what == "Add" ? key + " + " + ParamText(n, "Value") : what == "Copy" ? key + " = " + KeyOr(n, "From") : what + " " + key;
			};

			NodeDef& find = b.Add("BT.FindEntity", "Find Entity", NodeKind::Task, "Puts an entity in a key. Fails when there is none", {
				Pick("By", { "Nearest with tag", "Name" }, ""), When(Str("Tag", "Player", "Gameplay tag", Kind::Tag), "By", { "Nearest with tag" }), When(Str("Called", "Player", "Name of the entity"), "By", { "Name" }),
				When(Num("Range", "0", "Meters; 0: however far", 0.0f, 100000.0f), "By", { "Nearest with tag" }), Key("Save In", "Target", "", kEntity) });
			find.Run = Actions::FindEntity;
			find.Summary = [](const Node& n) { return ParamText(n, ParamText(n, "By") == "Name" ? "Called" : "Tag") + " -> " + KeyOr(n, "Save In"); };
		}

		void AddOtherTasks(Builder& b) {
			NodeDef& play = b.Add("BT.PlayAnimation", "Play Animation", NodeKind::Task, "A clip of the Animator; with an animation graph, as a montage on a slot", {
				Str("Clip", "Attack", "Name of the clip"), Flag("Wait", true, "Until it ends"), Num("Rate", "1", "Speed (animation graphs)", 0.01f, 10.0f), Str("Slot", "DefaultSlot", "Slot of the animation graph") });
			play.Run = Actions::PlayAnimation;
			play.Leave = [](Step& s, bool aborted) {
				if (!aborted || !s.Self.HasComponent<AnimatorComponent>()) return;
				if (auto& animator = s.Self.GetComponent<AnimatorComponent>(); !animator.Graph.empty()) animator.StopMontage(s.Text("Slot"));
			};
			play.Summary = [](const Node& n) { return ParamText(n, "Clip"); };

			NodeDef& parameter = b.Add("BT.AnimParameter", "Set Anim Parameter", NodeKind::Task, "A parameter of the animation graph (yes or no: 1 or 0; a trigger: 1)", { Str("Parameter", "attack", ""), Num("Value", "1", "") });
			parameter.Run = [](Step& s) {
				if (!s.Self.HasComponent<AnimatorComponent>()) return Status::Failure;
				s.Self.GetComponent<AnimatorComponent>().SetParameter(s.Text("Parameter"), s.Number("Value"));
				return Status::Success;
			};
			parameter.Summary = [](const Node& n) { return ParamText(n, "Parameter") + " = " + ParamText(n, "Value"); };

			NodeDef& sound = b.Add("BT.PlaySound", "Play Sound", NodeKind::Task, "From where the entity is", { Str("Sound", "", "Audio asset, file or event name", Kind::Sound), Num("Volume", "1", "", 0.0f, 2.0f) });
			sound.Run = [](Step& s) {
				const glm::mat4 world = s.World.GetWorldTransform(s.Self);
				AudioPlayParams p;
				p.Entity = static_cast<uint64_t>(s.Self.GetUUID());
				p.Position = glm::vec3(world[3]);
				p.Direction = -glm::vec3(world[2]);
				p.Volume = s.Number("Volume");
				AudioEngine::Play(s.Text("Sound"), p);
				return Status::Success;
			};
			sound.Summary = [](const Node& n) { return FileWord(n, "Sound", "(no sound)"); };

			NodeDef& send = b.Add("BT.SendEvent", "Send Event", NodeKind::Task, "On Event of the scripts and Custom Event of the blueprint", {
				Str("Event", "Damage", "Its name"), Pick("To", { "This entity", "An entity", "Everyone" }, ""), When(Key("Target", "Target", "", kEntity), "To", { "An entity" }),
				Num("Value", "0", "Number that goes with it"), Str("Text", "", "{Key} writes its value") });
			send.Run = Actions::SendEvent;
			send.Summary = [](const Node& n) { const std::string to = ParamText(n, "To"); return ParamText(n, "Event") + " -> " + (to == "An entity" ? KeyOr(n, "Target") : to == "Everyone" ? "everyone" : "itself"); };

			NodeDef& script = b.Add("BT.ScriptTask", "Script Task", NodeKind::Task,
				"Done by a script (OnBehaviorTask) or a blueprint (On Behavior Task) of this entity, that says when it ends (behavior.Finish, Finish Behavior Task)", {
				Str("Task", "Attack", "Its name"), Num("Time Limit", "0", "Seconds until it fails; 0: none", 0.0f, 3600.0f) });
			script.Enter = Actions::AskScript;
			script.Run = Actions::WaitScript;
			script.Leave = Actions::EndScript;
			script.Summary = [](const Node& n) { return ParamText(n, "Task"); };

			NodeDef& tree = b.Add("BT.Subtree", "Run Tree", NodeKind::Task, "Another behavior tree, with the same blackboard", { Str("Tree", "", "", Kind::Tree) });
			tree.Enter = [](Step& s) {
				const std::string file = s.Text("Tree");
				const auto other = file.empty() ? nullptr : BehaviorTree::GetOrLoad(Project::ResolveAssetPath(file));
				if (other && s.Run.Depth() < 16) s.M.Sub = std::make_shared<BehaviorRun>(other, s.Run.SharedState(), s.Run.Depth() + 1);
				else if (!s.M.Seen) LNX_LOG_WARN("Behavior tree {0}: {1}", s.Run.Tree()->Name, other ? "too many trees inside each other" : "there is no tree '" + file + "'");
				s.M.Seen = true;
			};
			tree.Run = [](Step& s) { const auto sub = s.M.Sub; return sub ? sub->Update(s.World, s.Self, s.Dt) : Status::Failure; };
			tree.Summary = [](const Node& n) { return FileWord(n, "Tree", "(no tree)"); };

			NodeDef& log = b.Add("BT.Log", "Log", NodeKind::Task, "Writes in the console", { Str("Text", "Here", "{Key} writes its value") });
			log.Run = [](Step& s) { LNX_LOG_INFO("[Behavior] {0}: {1}", s.Self.GetName(), s.Board.Format(s.World, s.Text("Text"))); return Status::Success; };
			log.Summary = [](const Node& n) { return ParamText(n, "Text"); };
		}
	}

	const NodeRegistry& BehaviorRegistry() {
		static const NodeRegistry registry = [] {
			Builder b;
			b.Add(RootType, "Root", NodeKind::Root, "The tree starts here, every frame", {}, 110.0f).Run = [](Step& s) { return s.Children() ? s.TickChild(0) : Status::Failure; };
			AddComposites(b);
			AddConditions(b);
			AddDecorators(b);
			AddServices(b);
			AddMovementTasks(b);
			AddBlackboardTasks(b);
			AddOtherTasks(b);
			return b.Registry;
		}();
		return registry;
	}

	const NodeDef* FindBehavior(const std::string& type) {
		BehaviorRegistry();
		const auto it = Defs().find(type);
		return it != Defs().end() ? &it->second : nullptr;
	}

}
