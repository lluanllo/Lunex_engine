#include "stpch.h"
#include "BlueprintExec.h"

#include "AI/BehaviorRun.h"
#include "Scene/Systems/BehaviorSystem.h"

// Blueprint nodes of behavior trees: their tasks and their blackboard

namespace Lunex::Blueprint::Detail {

	namespace {
		const std::vector<std::string>& Types() { return AI::BlackboardTypes(); }

		std::string TypeOf(const Node& n) { return Prop(n, "Type", "Float"); }

		// One pin per type; only the one of the node is seen
		Pins TypedPins() {
			Pins pins;
			for (const std::string& type : Types()) {
				Pin p = P(type.c_str(), AI::PinTypeOf(type));
				p.Label = "Value";
				pins.push_back(p);
			}
			return pins;
		}
		bool PinSeen(const Node& n, const Pin& p) { return std::find(Types().begin(), Types().end(), p.Name) == Types().end() || p.Name == TypeOf(n); }

		AI::BehaviorRun* RunOf(Exec& x, const Node& n) { return BehaviorSystem::Of(x.E(n)); }
	}

	void RegisterAINodes(NodeRegistry& r) {
		NodeTypeInfo& task = Define(r, "BP.OnBehaviorTask", "On Behavior Task", "Events", 190.0f,
			[](Node& n) { n.Outputs = { FlowOut("Started"), FlowOut("Stopped"), P("Task", PinType::String) }; n.Properties["Name"] = "Attack"; },
			[](Exec& x, const Node& n, const std::string& entered) { x.Then(n, entered == "Stopped" ? "Stopped" : "Started"); });
		task.Description = "The behavior tree of this entity runs a Script Task with this name (empty: any). End it with Finish Behavior Task. Stopped: the tree does something else now";

		DefineAction(r, "BP.FinishBehaviorTask", "Finish Behavior Task", "AI", 190.0f, { P("Success", PinType::Bool, glm::vec4(1.0f)), Str("Task") }, {}, [](Exec& x, const Node& n) {
			if (AI::BehaviorRun* run = BehaviorSystem::Of(x.Self)) run->FinishTask(x.B(n, "Success"), x.S(n, "Task"));
		}).Description = "Task empty: the one that is running";

		NodeTypeInfo& set = Define(r, "BP.SetBlackboard", "Set Blackboard Value", "AI", 200.0f,
			[](Node& n) {
				n.Inputs = { FlowIn(), Target(), Str("Key", "Alert") };
				for (const Pin& p : TypedPins()) n.Inputs.push_back(p);
				n.Outputs = { FlowOut() };
				n.Properties["Type"] = "Float";
			},
			[](Exec& x, const Node& n, const std::string&) {
				if (AI::BehaviorRun* run = RunOf(x, n)) {
					const std::string type = TypeOf(n), key = x.S(n, "Key");
					if (type == "Entity") run->Board().SetEntity(key, x.Linked(n, "Entity") ? x.E(n, "Entity") : Entity{});
					else if (!run->Board().Set(key, type, x.In(n, type.c_str()))) LNX_LOG_WARN("[Blueprint] the key '{0}' of the blackboard is not a {1}", key, type);
				}
				x.Then(n);
			});
		set.Enums = { { "Type", Types() } };
		set.PinVisible = PinSeen;
		set.Description = "A value of the behavior tree of an entity. An entity without a link: none";

		NodeTypeInfo& get = Define(r, "BP.GetBlackboard", "Get Blackboard Value", "AI", 200.0f,
			[](Node& n) {
				n.Inputs = { Target(), Str("Key", "Alert") };
				n.Outputs = TypedPins();
				n.Outputs.push_back(P("Is Set", PinType::Bool));
				n.Properties["Type"] = "Float";
			},
			[](Exec& x, const Node& n, const std::string&) {
				AI::BehaviorRun* run = RunOf(x, n);
				const std::string type = TypeOf(n), key = x.S(n, "Key");
				const auto* entry = run ? run->Board().Find(key) : nullptr;
				x.Set(n, type.c_str(), entry ? entry->Data : Value{});
				x.SetB(n, "Is Set", run && run->Board().IsSet(*x.SceneRef, key));
			});
		get.Enums = { { "Type", Types() } };
		get.PinVisible = PinSeen;

		DefineAction(r, "BP.ClearBlackboard", "Clear Blackboard Value", "AI", 200.0f, { Target(), Str("Key", "Target") }, {}, [](Exec& x, const Node& n) {
			if (AI::BehaviorRun* run = RunOf(x, n)) run->Board().Clear(x.S(n, "Key"));
		});
		DefineAction(r, "BP.RestartBehavior", "Restart Behavior Tree", "AI", 190.0f, { Target() }, {}, [](Exec& x, const Node& n) {
			if (AI::BehaviorRun* run = RunOf(x, n)) run->Restart();
		}).Description = "From the root, in the next frame";
		DefineAction(r, "BP.EnableBehavior", "Enable Behavior Tree", "AI", 190.0f, { Target(), P("Enabled", PinType::Bool, glm::vec4(1.0f)) }, {}, [](Exec& x, const Node& n) {
			if (auto* c = Get<BehaviorTreeComponent>(x.E(n))) c->Enabled = x.B(n, "Enabled");
		});
		DefinePure(r, "BP.BehaviorState", "Get Behavior State", "AI", 180.0f, { Target() }, { P("Doing", PinType::String) }, [](Exec& x, const Node& n) {
			AI::BehaviorRun* run = RunOf(x, n);
			x.SetS(n, "Doing", run ? run->Current() : std::string());
		}).Description = "The tasks that are running";
	}

}
