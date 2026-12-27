#include "stpch.h"
#include "BlueprintExec.h"

#include "Asset/Prefab.h"
#include "Audio/AudioEngine.h"
#include "Audio/AudioWwise.h"
#include "Audio/AudioMusic.h"
#include "Gameplay/GameEvents.h"
#include "Physics/PhysicsCore.h"
#include "Physics/BodyOwner.h"
#include "Project/Project.h"
#include "Scene/SaveGame.h"
#include "Physics/PhysicsExplosion.h"
#include "Scene/Systems/AudioSystem.h"
#include "Scene/Systems/DecalSystem.h"
#include "Scene/Systems/DestructionSystem.h"
#include "Scene/Systems/FootstepSystem.h"
#include "Scene/Systems/ForceFieldSystem.h"
#include "Scene/Systems/LooseGroundSystem.h"
#include "Scene/Systems/TerrainSystem.h"
#include "Scene/Systems/SoftBodySystem.h"
#include "Scene/Systems/CableSystem.h"
#include "Scene/Systems/WaterSystem.h"
#include "Scene/Systems/RagdollSystem.h"
#include "Scene/Systems/UISystem.h"
#include "Interface/UIText.h"
#include "Input/Gamepad.h"
#include "Scripting/ScriptingEngine.h"
#include "Scene/SceneLoader.h"

#include <glm/gtc/quaternion.hpp>

#include <algorithm>

// Blueprint nodes that act on the engine: events, flow, entities, physics, audio, interface, scenes...

namespace Lunex::Blueprint::Detail {

	namespace {
		glm::vec3 WorldPosition(Exec& x, Entity e) { return e ? glm::vec3(x.SceneRef->GetWorldTransform(e)[3]) : glm::vec3(0.0f); }
		glm::vec3 LookAngles(const glm::vec3& d) {
			const float l = glm::length(d);
			if (l < 1e-6f) return glm::vec3(0.0f);
			const glm::vec3 n = d / l;
			return { std::asin(std::clamp(n.y, -1.0f, 1.0f)), std::atan2(-n.x, -n.z), 0.0f };
		}
		// Edge of a condition, for events that are polled every frame
		bool Rising(Exec& x, const Node& n, bool now) { bool& was = x.Inst.Flags[n.NodeID]; const bool fire = now && !was; was = now; return fire; }
		AudioPlayParams AudioAt(Exec& x, Entity e) {
			AudioPlayParams p;
			if (!e) return p;
			const glm::mat4 world = x.SceneRef->GetWorldTransform(e);
			p.Entity = static_cast<uint64_t>(e.GetUUID());
			p.Position = glm::vec3(world[3]);
			p.Direction = -glm::vec3(world[2]);
			return p;
		}
	}

	void RegisterEngineNodes(NodeRegistry& r) {
		auto def = [&](const char* type, const char* title, const char* category, float width, std::function<void(Node&)> build, RunFn run) -> NodeTypeInfo& {
			return Define(r, type, title, category, width, std::move(build), std::move(run));
		};
		auto action = [&](const char* type, const char* title, const char* category, float width, Pins inputs, Pins outputs, ActFn run) -> NodeTypeInfo& {
			return DefineAction(r, type, title, category, width, std::move(inputs), std::move(outputs), std::move(run));
		};
		auto pure = [&](const char* type, const char* title, const char* category, float width, Pins inputs, Pins outputs, ActFn run) -> NodeTypeInfo& {
			return DefinePure(r, type, title, category, width, std::move(inputs), std::move(outputs), std::move(run));
		};

		// ================ EVENTS ================
		def("BP.OnEnd", "On End", "Events", 150.0f, [](Node& n) { n.Outputs = { FlowOut() }; }, [](Exec& x, const Node& n, const std::string&) { x.Then(n); }).Description = "When the game stops or the entity is destroyed by a blueprint";
		def("BP.OnCustomEvent", "Custom Event", "Events", 180.0f,
			[](Node& n) { n.Outputs = { FlowOut(), P("Value", PinType::Float), P("Vector", PinType::Vec3), P("Text", PinType::String), P("Sender", PinType::Entity) }; n.Properties["Name"] = "Event"; },
			[](Exec& x, const Node& n, const std::string&) { x.Then(n); }).Description = "Runs when Call Event / Broadcast Event uses this name";
		def("BP.OnCollision", "On Collision", "Events", 170.0f,
			[](Node& n) { n.Outputs = { FlowOut("Begin"), FlowOut("End"), P("Other", PinType::Entity), P("Other Name", PinType::String), P("Point", PinType::Vec3), P("Normal", PinType::Vec3) }; },
			[](Exec& x, const Node& n, const std::string& entered) { x.Then(n, entered == "End" ? "End" : "Begin"); }).Description = "This entity (with a Rigidbody 3D) starts or stops touching another body";
		{
			static const std::vector<std::string> buttons = { "Left", "Right", "Middle" };
			auto button = [](const Node& n) { const std::string b = Prop(n, "Button", "Left"); return static_cast<MouseCode>(b == "Right" ? 1 : b == "Middle" ? 2 : 0); };
			def("BP.OnMousePressed", "On Mouse Button", "Events", 170.0f, [](Node& n) { n.Outputs = { FlowOut("Pressed"), FlowOut("Released") }; n.Properties["Button"] = "Left"; },
				[button](Exec& x, const Node& n, const std::string&) {
					const bool now = Input::IsMouseButtonPressed(button(n));
					bool& was = x.Inst.Flags[n.NodeID];
					const bool change = now != was;
					was = now;
					if (change) x.Then(n, now ? "Pressed" : "Released");
				}).Enums = { { "Button", buttons } };
			def("BP.IsMouseDown", "Is Mouse Down", "Input Devices", 160.0f, [](Node& n) { n.Outputs = { P("Down", PinType::Bool) }; n.Properties["Button"] = "Left"; },
				[button](Exec& x, const Node& n, const std::string&) { x.SetB(n, "Down", Input::IsMouseButtonPressed(button(n))); }).Enums = { { "Button", buttons } };
		}
		pure("BP.MousePosition", "Mouse Position", "Input Devices", 160.0f, {}, { P("Position", PinType::Vec3), P("X", PinType::Float), P("Y", PinType::Float) },
			[](Exec& x, const Node& n) { const auto [mx, my] = Input::GetMousePosition(); x.SetV(n, "Position", { mx, my, 0.0f }); x.SetF(n, "X", mx); x.SetF(n, "Y", my); });
		pure("BP.MouseDelta", "Mouse Delta", "Input Devices", 150.0f, {}, { P("X", PinType::Float), P("Y", PinType::Float) },
			[](Exec& x, const Node& n) { const auto [dx, dy] = Input::GetMouseDelta(); const bool on = Input::IsCursorLocked(); x.SetF(n, "X", on ? dx : 0.0f); x.SetF(n, "Y", on ? dy : 0.0f); })
			.Description = "Movement of the mouse this frame in pixels, while the mouse is locked";
		pure("BP.MouseWheel", "Mouse Wheel", "Input Devices", 150.0f, {}, { P("Up", PinType::Float), P("Right", PinType::Float) },
			[](Exec& x, const Node& n) { const auto [wx, wy] = Input::GetMouseWheel(); x.SetF(n, "Up", wy); x.SetF(n, "Right", wx); })
			.Description = "Notches the wheel turned this frame: 1 away from you, -1 towards you, 0 while it is still";
		action("BP.LockMouse", "Lock Mouse", "Input Devices", 150.0f, { P("Locked", PinType::Bool, glm::vec4(1.0f)) }, {}, [](Exec& x, const Node& n) { Input::SetCursorLocked(x.B(n, "Locked")); })
			.Description = "Hides the cursor and keeps it in the window (Escape gives it back in the editor, a click on the viewport takes it again)";
		pure("BP.IsMouseLocked", "Is Mouse Locked", "Input Devices", 160.0f, {}, { P("Locked", PinType::Bool) }, [](Exec& x, const Node& n) { x.SetB(n, "Locked", Input::IsCursorLocked()); });
		action("BP.MoveCharacter", "Move Character", "Physics", 190.0f, { Target(), P("Direction", PinType::Vec3), PF("Speed", 0.0f) }, {}, [](Exec& x, const Node& n) {
			auto* c = Get<CharacterController3DComponent>(x.E(n));
			if (!c) return;
			glm::vec3 d = x.V3(n, "Direction");
			d.y = 0.0f;
			const float l = glm::length(d), speed = x.F(n, "Speed");
			c->MoveInput = d * ((speed > 0.0f ? speed : c->MoveSpeed) / std::max(l, 1.0f));
		}).Description = "Horizontal direction in the world (up to length 1), every frame. Speed 0: the one of the component";
		action("BP.JumpCharacter", "Jump Character", "Physics", 180.0f, { Target(), PF("Speed", 0.0f) }, {}, [](Exec& x, const Node& n) {
			if (auto* c = Get<CharacterController3DComponent>(x.E(n))) c->JumpRequest = x.F(n, "Speed") > 0.0f ? x.F(n, "Speed") : c->JumpForce;
		}).Description = "From the ground (or just after leaving it). Speed 0: the one of the component";
		action("BP.SwimCharacter", "Swim Character", "Physics", 180.0f, { Target(), PF("Up", 1.0f) }, {}, [](Exec& x, const Node& n) {
			if (auto* c = Get<CharacterController3DComponent>(x.E(n))) c->SwimInput = x.F(n, "Up");
		}).Description = "In the water: up or down (negative) at so many m/s, every frame. When it is not asked for it floats up";
		pure("BP.GetCharacter", "Get Character", "Physics", 170.0f, { Target() }, { P("Grounded", PinType::Bool), P("Velocity", PinType::Vec3), P("Speed", PinType::Float), P("Ground Normal", PinType::Vec3), P("In Water", PinType::Float), P("Swimming", PinType::Bool) }, [](Exec& x, const Node& n) {
			auto* c = Get<CharacterController3DComponent>(x.E(n));
			x.SetB(n, "Grounded", c && c->IsGrounded);
			x.SetV(n, "Velocity", c ? c->Velocity : glm::vec3(0.0f));
			x.SetF(n, "Speed", c ? glm::length(glm::vec2(c->Velocity.x, c->Velocity.z)) : 0.0f);
			x.SetV(n, "Ground Normal", c ? c->GroundNormal : glm::vec3(0.0f, 1.0f, 0.0f));
			x.SetF(n, "In Water", c ? c->InWater : 0.0f);
			x.SetB(n, "Swimming", c && c->Swimming);
		});
		def("BP.OnUIClicked", "On UI Clicked", "Events", 180.0f, [](Node& n) { n.Inputs = { Str("Element", "Button") }; n.Outputs = { FlowOut() }; },
			[](Exec& x, const Node& n, const std::string&) { const auto* e = UISystem::Find(*x.SceneRef, x.S(n, "Element")); if (e && e->Clicked) x.Then(n); });
		def("BP.OnUIChanged", "On UI Changed", "Events", 180.0f, [](Node& n) { n.Inputs = { Str("Element", "Slider") }; n.Outputs = { FlowOut(), P("Value", PinType::Float), P("Checked", PinType::Bool), P("Text", PinType::String) }; },
			[](Exec& x, const Node& n, const std::string&) {
				const auto* e = UISystem::Find(*x.SceneRef, x.S(n, "Element"));
				if (!e || !e->Changed) return;
				x.SetF(n, "Value", e->Value); x.SetB(n, "Checked", e->Checked); x.SetS(n, "Text", e->Text);
				x.Then(n);
			});
		def("BP.OnUISubmitted", "On UI Submitted", "Events", 180.0f, [](Node& n) { n.Inputs = { Str("Element", "Input") }; n.Outputs = { FlowOut(), P("Text", PinType::String) }; },
			[](Exec& x, const Node& n, const std::string&) {
				const auto* e = UISystem::Find(*x.SceneRef, x.S(n, "Element"));
				if (!e || !e->Submitted) return;
				x.SetS(n, "Text", e->Text);
				x.Then(n);
			}).Description = "Enter in an Input Field";
		def("BP.OnUIDropped", "On UI Dropped", "Events", 180.0f, [](Node& n) { n.Inputs = { Str("Element", "Slot") }; n.Outputs = { FlowOut(), P("What", PinType::String) }; },
			[](Exec& x, const Node& n, const std::string&) {
				const auto* e = UISystem::Find(*x.SceneRef, x.S(n, "Element"));
				if (!e || e->Dropped.empty()) return;
				x.SetS(n, "What", e->Dropped);
				x.Then(n);
			}).Description = "A Draggable element was dropped on this Drop Target";
		{
			auto pad = [](const Node& n) {
				const auto& names = Gamepad::ButtonNames();
				const auto at = std::find(names.begin(), names.end(), Prop(n, "Button", "A"));
				return static_cast<GamepadButton>(at == names.end() ? 0 : at - names.begin());
			};
			def("BP.OnGamepadButton", "On Gamepad Button", "Events", 180.0f, [](Node& n) { n.Outputs = { FlowOut("Pressed"), FlowOut("Released") }; n.Properties["Button"] = "A"; },
				[pad](Exec& x, const Node& n, const std::string&) {
					const bool now = Gamepad::IsDown(pad(n));
					bool& was = x.Inst.Flags[n.NodeID];
					const bool change = now != was;
					was = now;
					if (change) x.Then(n, now ? "Pressed" : "Released");
				}).Enums = { { "Button", Gamepad::ButtonNames() } };
			def("BP.IsGamepadDown", "Is Gamepad Button Down", "Input Devices", 200.0f, [](Node& n) { n.Outputs = { P("Down", PinType::Bool) }; n.Properties["Button"] = "A"; },
				[pad](Exec& x, const Node& n, const std::string&) { x.SetB(n, "Down", Gamepad::IsDown(pad(n))); }).Enums = { { "Button", Gamepad::ButtonNames() } };
			pure("BP.GamepadSticks", "Gamepad Sticks", "Input Devices", 170.0f, {}, { P("Connected", PinType::Bool), P("Left X", PinType::Float), P("Left Y", PinType::Float), P("Right X", PinType::Float), P("Right Y", PinType::Float), P("Left Trigger", PinType::Float), P("Right Trigger", PinType::Float) },
				[](Exec& x, const Node& n) {
					x.SetB(n, "Connected", Gamepad::IsConnected());
					for (size_t i = 0; i < Gamepad::AxisNames().size(); i++) x.SetF(n, Gamepad::AxisNames()[i].c_str(), Gamepad::Axis(static_cast<GamepadAxis>(i)));
				}).Description = "Sticks from -1 to 1 (right and up are positive), triggers from 0 to 1";
		}
		def("BP.OnJointBroken", "On Joint Broken", "Events", 170.0f, [](Node& n) { n.Inputs = { Target() }; n.Outputs = { FlowOut() }; },
			[](Exec& x, const Node& n, const std::string&) { const auto* j = Get<JointComponent>(x.E(n)); if (Rising(x, n, j && j->Broken)) x.Then(n); });
		def("BP.OnCondition", "On Condition", "Events", 170.0f, [](Node& n) { n.Inputs = { P("Condition", PinType::Bool) }; n.Outputs = { FlowOut("Became True"), FlowOut("Became False") }; },
			[](Exec& x, const Node& n, const std::string&) {
				const bool now = x.B(n, "Condition");
				bool& was = x.Inst.Flags[n.NodeID];
				const bool change = now != was;
				was = now;
				if (change) x.Then(n, now ? "Became True" : "Became False");
			}).Description = "Watches a condition every frame";
		def("BP.OnDistance", "On Near Entity", "Events", 180.0f, [](Node& n) { Pin other = Str("Name", "Player"); n.Inputs = { other, PF("Distance", 3.0f) }; n.Outputs = { FlowOut("Enter"), FlowOut("Exit"), P("Entity", PinType::Entity) }; },
			[](Exec& x, const Node& n, const std::string&) {
				Entity other = FindByName(*x.SceneRef, x.S(n, "Name"));
				const bool now = other && glm::distance(WorldPosition(x, other), WorldPosition(x, x.Self)) <= x.F(n, "Distance");
				bool& was = x.Inst.Flags[n.NodeID];
				const bool change = now != was;
				was = now;
				if (!change) return;
				x.SetE(n, "Entity", other);
				x.Then(n, now ? "Enter" : "Exit");
			}).Description = "An entity comes closer than Distance or goes away (no collider needed)";
		{
			auto payload = [](Exec& x, const Node& n) {
				GameEvent e;
				e.Name = x.S(n, "Event");
				e.Value = x.Linked(n, "Vector") ? x.In(n, "Vector").V : glm::vec4(x.F(n, "Value"));
				e.Text = x.S(n, "Text");
				e.Other = x.Self;
				return e;
			};
			action("BP.CallEvent", "Call Event", "Events", 180.0f, { Target(), Str("Event", "Event"), PF("Value"), P("Vector", PinType::Vec3), Str("Text") }, {},
				[payload](Exec& x, const Node& n) { Entity e = x.E(n); if (e) GameEvents::Send(*x.SceneRef, e, payload(x, n)); }).Description = "Runs a Custom Event of this blueprint or another entity's (and OnEvent of its C++ script)";
			action("BP.BroadcastEvent", "Broadcast Event", "Events", 190.0f, { Str("Event", "Event"), PF("Value"), P("Vector", PinType::Vec3), Str("Text") }, {},
				[payload](Exec& x, const Node& n) { GameEvents::Broadcast(*x.SceneRef, payload(x, n)); }).Description = "Runs the Custom Events with this name in every blueprint (and OnEvent of every C++ script)";
		}

		// ================ FLOW ================
		def("BP.WhileLoop", "While Loop", "Flow", 150.0f, [](Node& n) { n.Inputs = { FlowIn(), P("Condition", PinType::Bool) }; n.Outputs = { FlowOut("Loop Body"), FlowOut("Completed") }; },
			[](Exec& x, const Node& n, const std::string&) { x.Break = false; for (int i = 0; i < 10000 && x.Budget > 0 && !x.Break && x.B(n, "Condition"); i++) x.Then(n, "Loop Body"); x.Break = false; x.Then(n, "Completed"); });
		def("BP.Break", "Break Loop", "Flow", 130.0f, [](Node& n) { n.Inputs = { FlowIn() }; }, [](Exec& x, const Node&, const std::string&) { x.Break = true; });
		def("BP.FlipFlop", "Flip Flop", "Flow", 140.0f, [](Node& n) { n.Inputs = { FlowIn() }; n.Outputs = { FlowOut("A"), FlowOut("B"), P("Is A", PinType::Bool) }; },
			[](Exec& x, const Node& n, const std::string&) { bool& b = x.Inst.Flags[n.NodeID]; b = !b; x.SetB(n, "Is A", b); x.Then(n, b ? "A" : "B"); });
		def("BP.Gate", "Gate", "Flow", 140.0f, [](Node& n) { n.Inputs = { FlowIn(), FlowIn("Open"), FlowIn("Close"), FlowIn("Toggle"), P("Start Closed", PinType::Bool) }; n.Outputs = { FlowOut() }; },
			[](Exec& x, const Node& n, const std::string& entered) {
				auto [it, fresh] = x.Inst.Flags.try_emplace(n.NodeID, false);
				if (fresh) it->second = !x.B(n, "Start Closed");
				if (entered == "Open") it->second = true;
				else if (entered == "Close") it->second = false;
				else if (entered == "Toggle") it->second = !it->second;
				else if (it->second) x.Then(n);
			});
		def("BP.DoN", "Do N Times", "Flow", 150.0f, [](Node& n) { n.Inputs = { FlowIn(), FlowIn("Reset"), P("N", PinType::Int, glm::vec4(3.0f)) }; n.Outputs = { FlowOut(), P("Count", PinType::Int) }; },
			[](Exec& x, const Node& n, const std::string& entered) {
				int& c = x.Inst.Counters[n.NodeID];
				if (entered == "Reset") { c = 0; return; }
				if (c < x.I(n, "N")) { c++; x.SetF(n, "Count", static_cast<float>(c)); x.Then(n); }
			});
		def("BP.MultiGate", "Multi Gate", "Flow", 150.0f, [](Node& n) { n.Inputs = { FlowIn(), FlowIn("Reset"), P("Random", PinType::Bool), P("Loop", PinType::Bool, glm::vec4(1.0f)) }; n.Outputs = { FlowOut("Out 0"), FlowOut("Out 1"), FlowOut("Out 2"), FlowOut("Out 3") }; },
			[](Exec& x, const Node& n, const std::string& entered) {
				int& c = x.Inst.Counters[n.NodeID];
				if (entered == "Reset") { c = 0; return; }
				static const char* out[4] = { "Out 0", "Out 1", "Out 2", "Out 3" };
				// Only the outputs in use take turns
				std::vector<int> used;
				for (int i = 0; i < 4; i++) if (const Pin* p = n.FindOutput(out[i]); p && !x.GraphOf(n).GetTargets(p->PinID).empty()) used.push_back(i);
				if (used.empty()) return;
				if (x.B(n, "Random")) { x.Then(n, out[used[static_cast<size_t>(rand()) % used.size()]]); return; }
				if (c >= static_cast<int>(used.size())) { if (!x.B(n, "Loop")) return; c = 0; }
				x.Then(n, out[used[c++]]);
			}).Description = "Each time, the next output";
		def("BP.SwitchInt", "Switch Number", "Flow", 150.0f, [](Node& n) { n.Inputs = { FlowIn(), P("Value", PinType::Int) }; n.Outputs = { FlowOut("0"), FlowOut("1"), FlowOut("2"), FlowOut("3"), FlowOut("Default") }; },
			[](Exec& x, const Node& n, const std::string&) { const int v = x.I(n, "Value"); static const char* out[4] = { "0", "1", "2", "3" }; x.Then(n, v >= 0 && v < 4 ? out[v] : "Default"); });
		def("BP.SwitchString", "Switch Text", "Flow", 180.0f, [](Node& n) { n.Inputs = { FlowIn(), Str("Value"), Str("Case A"), Str("Case B"), Str("Case C") }; n.Outputs = { FlowOut("A"), FlowOut("B"), FlowOut("C"), FlowOut("Default") }; },
			[](Exec& x, const Node& n, const std::string&) { const std::string v = x.S(n, "Value"); x.Then(n, v == x.S(n, "Case A") ? "A" : v == x.S(n, "Case B") ? "B" : v == x.S(n, "Case C") ? "C" : "Default"); });
		def("BP.RetriggerDelay", "Retriggerable Delay", "Flow", 180.0f, [](Node& n) { n.Inputs = { FlowIn(), PF("Duration", 1.0f) }; n.Outputs = { FlowOut("Completed") }; },
			[](Exec& x, const Node& n, const std::string& entered) {
				if (entered == "__resume") { x.Then(n, "Completed"); return; }
				std::erase_if(x.Inst.Delays, [&](const auto& d) { return d.Node == n.NodeID; });
				x.Inst.Delays.push_back({ n.NodeID, std::max(0.0f, x.F(n, "Duration")), "__resume" });
			}).Description = "Starts counting again every time it is reached";
		def("BP.Cooldown", "Cooldown", "Flow", 150.0f, [](Node& n) { n.Inputs = { FlowIn(), PF("Seconds", 0.5f) }; n.Outputs = { FlowOut(), FlowOut("Blocked") }; },
			[](Exec& x, const Node& n, const std::string&) {
				const float now = x.Inst.Variables["__time"].V.x;
				auto [it, fresh] = x.Inst.Timers.try_emplace(n.NodeID, -1e9f);
				if (now - it->second >= x.F(n, "Seconds")) { it->second = now; x.Then(n); }
				else x.Then(n, "Blocked");
			}).Description = "Lets the execution through once every Seconds";
		def("BP.ForEachEntity", "For Each Entity", "Flow", 190.0f, [](Node& n) { n.Inputs = { FlowIn(), Str("Name Contains") }; n.Outputs = { FlowOut("Loop Body"), P("Entity", PinType::Entity), P("Index", PinType::Int), FlowOut("Completed") }; },
			[](Exec& x, const Node& n, const std::string&) {
				const std::string part = x.S(n, "Name Contains");
				std::vector<Entity> found;
				for (auto e : x.SceneRef->GetAllEntitiesWith<TagComponent, IDComponent>()) { Entity t{ e, x.SceneRef }; if (t.GetComponent<TagComponent>().Tag.find(part) != std::string::npos) found.push_back(t); }
				x.Break = false;
				for (size_t i = 0; i < found.size() && x.Budget > 0 && !x.Break; i++) { if (!x.SceneRef->IsEntityValid(found[i])) continue; x.SetE(n, "Entity", found[i]); x.SetF(n, "Index", static_cast<float>(i)); x.Then(n, "Loop Body"); }
				x.Break = false;
				x.Then(n, "Completed");
			});

		// ================ ENTITY ================
		def("BP.IsValid", "Is Valid", "Entity", 150.0f, [](Node& n) { n.Inputs = { FlowIn(), P("Entity", PinType::Entity) }; n.Outputs = { FlowOut("Valid"), FlowOut("Not Valid") }; },
			[](Exec& x, const Node& n, const std::string&) { const Value v = x.In(n, "Entity"); x.Then(n, v.Entity && x.SceneRef->GetEntityByUUID(UUID(v.Entity)) ? "Valid" : "Not Valid"); });
		action("BP.SpawnEntity", "Create Entity", "Entity", 180.0f, { Str("Name", "Entity"), P("Position", PinType::Vec3) }, { P("Entity", PinType::Entity) },
			[](Exec& x, const Node& n) { Entity e = x.SceneRef->CreateEntity(x.S(n, "Name")); e.GetComponent<TransformComponent>().Translation = x.V3(n, "Position"); x.SetE(n, "Entity", e); });
		action("BP.SpawnPrefab", "Spawn Prefab", "Entity", 200.0f, { Str("Prefab", "Prefabs/Enemy.luprefab"), P("Position", PinType::Vec3), P("Rotation", PinType::Vec3) }, { P("Entity", PinType::Entity) },
			[](Exec& x, const Node& n) {
				x.SetE(n, "Entity", Prefab::Spawn(*x.SceneRef, x.S(n, "Prefab"), x.V3(n, "Position"), x.V3(n, "Rotation")));
			});
		action("BP.DestroyEntity", "Destroy Entity", "Entity", 170.0f, { Target() }, {}, [](Exec& x, const Node& n) { if (Entity e = x.E(n)) PendingDestroy().push_back(static_cast<uint64_t>(e.GetUUID())); }).Description = "With its children, at the end of the frame";
		pure("BP.GetName", "Get Name", "Entity", 150.0f, { Target() }, { P("Name", PinType::String) }, [](Exec& x, const Node& n) { Entity e = x.E(n); x.SetS(n, "Name", e ? e.GetName() : std::string()); });
		action("BP.SetParent", "Set Parent", "Entity", 160.0f, { Target(), P("Parent", PinType::Entity) }, {}, [](Exec& x, const Node& n) {
			Entity e = x.E(n);
			const Value p = x.In(n, "Parent");
			Entity parent = p.Entity ? x.SceneRef->GetEntityByUUID(UUID(p.Entity)) : Entity{};
			if (e && parent && e != parent) x.SceneRef->SetParent(e, parent);
		});
		pure("BP.GetChild", "Get Child", "Entity", 150.0f, { Target(), P("Index", PinType::Int) }, { P("Child", PinType::Entity), P("Count", PinType::Int) }, [](Exec& x, const Node& n) {
			Entity e = x.E(n);
			const auto children = e ? x.SceneRef->GetChildren(e) : std::vector<Entity>{};
			const int i = x.I(n, "Index");
			x.SetE(n, "Child", i >= 0 && i < static_cast<int>(children.size()) ? children[i] : Entity{});
			x.SetF(n, "Count", static_cast<float>(children.size()));
		});
		pure("BP.EntityEquals", "Same Entity", "Entity", 150.0f, { P("A", PinType::Entity), P("B", PinType::Entity) }, { P("Equal", PinType::Bool) }, [](Exec& x, const Node& n) { x.SetB(n, "Equal", x.E(n, "A") == x.E(n, "B")); });
		action("BP.SetName", "Set Name", "Entity", 160.0f, { Target(), Str("Name", "Entity") }, {}, [](Exec& x, const Node& n) {
			if (auto* tag = Get<TagComponent>(x.E(n))) tag->Tag = x.S(n, "Name");
		});
		pure("BP.GetParent", "Get Parent", "Entity", 150.0f, { Target() }, { P("Parent", PinType::Entity), P("Has Parent", PinType::Bool) }, [](Exec& x, const Node& n) {
			Entity e = x.E(n);
			Entity parent = e ? x.SceneRef->GetParent(e) : Entity{};
			x.SetE(n, "Parent", parent);
			x.SetB(n, "Has Parent", static_cast<bool>(parent));
		});
		action("BP.DuplicateEntity", "Duplicate Entity", "Entity", 170.0f, { Target() }, { P("Copy", PinType::Entity) }, [](Exec& x, const Node& n) {
			Entity e = x.E(n);
			x.SetE(n, "Copy", e ? x.SceneRef->DuplicateEntity(e) : Entity{});
		}).Description = "With its children";

		// ================ TRANSFORM ================
		pure("BP.GetWorldPosition", "Get World Position", "Transform", 180.0f, { Target() }, { P("Position", PinType::Vec3) }, [](Exec& x, const Node& n) { x.SetV(n, "Position", WorldPosition(x, x.E(n))); });
		pure("BP.GetAxes", "Get Directions", "Transform", 160.0f, { Target() }, { P("Forward", PinType::Vec3), P("Right", PinType::Vec3), P("Up", PinType::Vec3) }, [](Exec& x, const Node& n) {
			Entity e = x.E(n);
			const glm::mat4 w = e ? x.SceneRef->GetWorldTransform(e) : glm::mat4(1.0f);
			x.SetV(n, "Forward", -glm::normalize(glm::vec3(w[2]))); x.SetV(n, "Right", glm::normalize(glm::vec3(w[0]))); x.SetV(n, "Up", glm::normalize(glm::vec3(w[1])));
		});
		pure("BP.DistanceTo", "Distance To", "Transform", 160.0f, { Target(), P("Other", PinType::Entity) }, { P("Distance", PinType::Float), P("Direction", PinType::Vec3) }, [](Exec& x, const Node& n) {
			const glm::vec3 d = WorldPosition(x, x.E(n, "Other")) - WorldPosition(x, x.E(n));
			const float l = glm::length(d);
			x.SetF(n, "Distance", l);
			x.SetV(n, "Direction", l > 1e-6f ? d / l : glm::vec3(0.0f));
		});
		action("BP.LookAt", "Look At", "Transform", 160.0f, { Target(), P("Position", PinType::Vec3), PF("Speed", 0.0f) }, {}, [](Exec& x, const Node& n) {
			Entity e = x.E(n);
			if (!e) return;
			auto& tc = e.GetComponent<TransformComponent>();
			const glm::vec3 d = x.V3(n, "Position") - WorldPosition(x, e);
			if (glm::length(d) < 1e-5f) return;
			glm::quat to(LookAngles(d));
			if (Entity parent = x.SceneRef->GetParent(e)) to = glm::inverse(glm::quat(x.SceneRef->GetWorldPose(parent).Rotation)) * to;
			const float speed = x.F(n, "Speed");
			tc.Rotation = speed > 0.0f ? glm::eulerAngles(glm::slerp(glm::quat(tc.Rotation), to, 1.0f - std::exp(-speed * x.DeltaTime))) : glm::eulerAngles(to);
		}).Description = "Speed 0 = at once";
		action("BP.MoveTo", "Move To", "Transform", 160.0f, { Target(), P("Position", PinType::Vec3), PF("Speed", 2.0f) }, { P("Arrived", PinType::Bool) }, [](Exec& x, const Node& n) {
			Entity e = x.E(n);
			if (!e) return;
			const glm::vec3 p = WorldPosition(x, e);
			const glm::vec3 d = x.V3(n, "Position") - p;
			const float l = glm::length(d), step = x.F(n, "Speed") * x.DeltaTime;
			x.SceneRef->SetWorldPosition(e, l <= step ? x.V3(n, "Position") : p + d * (step / l));
			x.SetB(n, "Arrived", l <= step);
		}).Description = "Straight towards a point (call it every frame)";
		action("BP.MoveLocal", "Move Local", "Transform", 160.0f, { Target(), P("Delta", PinType::Vec3) }, {}, [](Exec& x, const Node& n) {
			if (Entity e = x.E(n)) { auto& tc = e.GetComponent<TransformComponent>(); tc.Translation += glm::quat(tc.Rotation) * x.V3(n, "Delta"); }
		}).Description = "Along its own axes (-Z is forward)";

		// ================ PHYSICS ================
		def("BP.Raycast", "Raycast", "Physics", 180.0f,
			[](Node& n) { n.Inputs = { FlowIn(), P("From", PinType::Vec3), P("Direction", PinType::Vec3, glm::vec4(0, -1, 0, 0)), PF("Distance", 10.0f) }; n.Outputs = { FlowOut("Hit"), FlowOut("Miss"), P("Entity", PinType::Entity), P("Point", PinType::Vec3), P("Normal", PinType::Vec3), P("Hit Distance", PinType::Float), P("Surface", PinType::String) }; },
			[](Exec& x, const Node& n, const std::string&) {
				PhysicsWorld* world = PhysicsCore::Get().GetWorld();
				const glm::vec3 from = x.V3(n, "From"), d = x.V3(n, "Direction");
				const float l = glm::length(d);
				if (world && l > 1e-6f) {
					const auto hit = world->Raycast(from, from + d * (x.F(n, "Distance") / l));
					if (hit.Hit) {
						Entity e;
						if (hit.HitBody) {
							Entity t{ BodyOwner::Of(hit.HitBody), x.SceneRef };
							if (x.SceneRef->IsEntityValid(t)) e = t;
						}
						x.SetE(n, "Entity", e); x.SetV(n, "Point", hit.HitPoint); x.SetV(n, "Normal", hit.HitNormal); x.SetF(n, "Hit Distance", glm::distance(from, hit.HitPoint)); x.SetS(n, "Surface", FootstepSystem::SurfaceAt(e, hit.Triangle));
						x.Then(n, "Hit");
						return;
					}
				}
				x.SetE(n, "Entity", {});
				x.Then(n, "Miss");
			});
		action("BP.AddTorque", "Add Torque", "Physics", 160.0f, { Target(), P("Torque", PinType::Vec3), P("Impulse", PinType::Bool) }, {}, [](Exec& x, const Node& n) {
			if (auto* b = Body(x.E(n))) { b->Activate(); if (x.B(n, "Impulse")) b->ApplyTorqueImpulse(x.V3(n, "Torque")); else b->ApplyTorque(x.V3(n, "Torque")); }
		});
		action("BP.AddForceAt", "Add Force At", "Physics", 170.0f, { Target(), P("Force", PinType::Vec3), P("Offset", PinType::Vec3), P("Impulse", PinType::Bool) }, {}, [](Exec& x, const Node& n) {
			if (auto* b = Body(x.E(n))) { b->Activate(); if (x.B(n, "Impulse")) b->ApplyImpulse(x.V3(n, "Force"), x.V3(n, "Offset")); else b->ApplyForce(x.V3(n, "Force"), x.V3(n, "Offset")); }
		});
		action("BP.SetAngularVelocity", "Set Angular Velocity", "Physics", 190.0f, { Target(), P("Velocity", PinType::Vec3) }, {}, [](Exec& x, const Node& n) { if (auto* b = Body(x.E(n))) { b->Activate(); b->SetAngularVelocity(x.V3(n, "Velocity")); } });
		pure("BP.GetAngularVelocity", "Get Angular Velocity", "Physics", 190.0f, { Target() }, { P("Velocity", PinType::Vec3) }, [](Exec& x, const Node& n) { auto* b = Body(x.E(n)); x.SetV(n, "Velocity", b ? b->GetAngularVelocity() : glm::vec3(0.0f)); });
		action("BP.Explosion", "Explosion", "Physics", 170.0f, { P("Position", PinType::Vec3), PF("Radius", 5.0f), PF("Force", 10.0f), PF("Upwards", 0.5f) }, { P("Bodies", PinType::Int) }, [](Exec& x, const Node& n) {
			const int count = PhysicsExplosion::Push(*x.SceneRef, x.V3(n, "Position"), x.F(n, "Radius"), x.F(n, "Force"), x.F(n, "Upwards"));
			x.SetF(n, "Bodies", static_cast<float>(count));
		});
		action("BP.BreakObject", "Break Object", "Physics", 170.0f, { Target() }, {}, [](Exec& x, const Node& n) {
			if (auto* system = x.SceneRef->GetSystem<DestructionSystem>()) system->Shatter(x.E(n));
		});
		action("BP.HitObject", "Hit Object", "Physics", 180.0f, { Target(), P("Point", PinType::Vec3), P("Impulse", PinType::Vec3) }, {}, [](Exec& x, const Node& n) {
			if (auto* system = x.SceneRef->GetSystem<DestructionSystem>()) system->Hit(x.E(n), x.V3(n, "Point"), x.V3(n, "Impulse"));
		});
		pure("BP.IsBroken", "Is Broken", "Physics", 170.0f, { Target() }, { P("Broken", PinType::Bool), P("In Place", PinType::Float) }, [](Exec& x, const Node& n) {
			auto* d = Get<DestructibleComponent>(x.E(n));
			const auto status = d ? DestructionSystem::StatusOf(*d) : DestructionSystem::Status{};
			x.SetF(n, "Broken", status.Broken ? 1.0f : 0.0f);
			x.SetF(n, "In Place", status.Pieces ? static_cast<float>(status.Holding) / static_cast<float>(status.Pieces) : 1.0f);
		});
		pure("BP.WaterAt", "Water At", "Physics", 190.0f, { P("Point", PinType::Vec3) }, { P("In Water", PinType::Bool), P("Under", PinType::Float), P("Surface", PinType::Vec3), P("Current", PinType::Vec3), P("Water", PinType::Entity) }, [](Exec& x, const Node& n) {
			WaterSystem::Place place;
			auto* water = x.SceneRef->GetSystem<WaterSystem>();
			const bool found = water && water->Find(x.V3(n, "Point"), place);
			x.SetB(n, "In Water", found && place.Under > 0.0f);
			x.SetF(n, "Under", place.Under);
			x.SetV(n, "Surface", place.Surface);
			x.SetV(n, "Current", place.Velocity);
			x.SetE(n, "Water", place.Of);
		}).Description = "The water that a point is in or over. Under: metres up to its surface, negative over it";
		action("BP.SplashWater", "Splash Water", "Physics", 190.0f, { P("Point", PinType::Vec3), PF("Radius", 0.5f), PF("Height", 0.15f), PF("Foam", 0.6f) }, {}, [](Exec& x, const Node& n) {
			if (auto* water = x.SceneRef->GetSystem<WaterSystem>()) water->Splash(x.V3(n, "Point"), x.F(n, "Radius"), x.F(n, "Height"), x.F(n, "Foam"));
		});
		action("BP.SetWater", "Set Water", "Physics", 180.0f, { Target(), PF("Speed", 1.0f), PF("Waves", 0.03f) }, {}, [](Exec& x, const Node& n) {
			if (auto* w = Get<WaterComponent>(x.E(n))) { w->Speed = x.F(n, "Speed"); w->Waves = x.F(n, "Waves"); }
		}).Description = "Speed: m/s of a river or a jet. Waves: metres, those of the wind";
		action("BP.OpenWaterTap", "Open Water Tap", "Physics", 180.0f, { Target(), P("Open", PinType::Bool, glm::vec4(1.0f)) }, {}, [](Exec& x, const Node& n) {
			if (auto* w = Get<WaterComponent>(x.E(n))) w->Flowing = x.B(n, "Open");
		}).Description = "Opens or closes a jet or a spill. What already came out goes on";
		pure("BP.AirAt", "Air At", "Physics", 170.0f, { P("Point", PinType::Vec3) }, { P("Air", PinType::Vec3), P("Push", PinType::Vec3), P("Any", PinType::Bool) }, [](Exec& x, const Node& n) {
			const FieldEffect at = ForceFieldSystem::At(*x.SceneRef, x.V3(n, "Point"));
			x.SetV(n, "Air", at.Air);
			x.SetV(n, "Push", at.Push);
			x.SetB(n, "Any", at.Any());
		}).Description = "What the force fields of the scene do at a point. Air: m/s. Push: m/s2";
		action("BP.SetForceField", "Set Force Field", "Physics", 190.0f, { Target(), P("Enabled", PinType::Bool, glm::vec4(1.0f)), PF("Strength", 8.0f) }, {}, [](Exec& x, const Node& n) {
			if (auto* f = Get<ForceFieldComponent>(x.E(n))) { f->Enabled = x.B(n, "Enabled"); f->Strength = x.F(n, "Strength"); }
		}).Description = "Strength: m/s of the air, or m/s2 of a push or a magnet";
		action("BP.SetPostZone", "Set Post Process Zone", "Rendering", 210.0f, { Target(), P("Enabled", PinType::Bool, glm::vec4(1.0f)), PF("Weight", 1.0f) }, {}, [](Exec& x, const Node& n) {
			if (auto* zone = Get<PostProcessZoneComponent>(x.E(n))) { zone->Enabled = x.B(n, "Enabled"); zone->Weight = glm::clamp(x.F(n, "Weight"), 0.0f, 1.0f); }
		}).Description = "Weight: how much of its settings the image takes, 0 to 1";
		action("BP.SetPostValue", "Set Post Process Value", "Rendering", 220.0f, { Target(), Str("Setting", "Saturation"), P("Value", PinType::Vec3) }, {}, [](Exec& x, const Node& n) {
			auto* zone = Get<PostProcessZoneComponent>(x.E(n));
			if (zone && !zone->Set(x.S(n, "Setting"), x.V3(n, "Value"))) LNX_LOG_WARN("Set Post Process Value: there is no setting '{0}'", x.S(n, "Setting"));
		}).Description = "A setting of a Post Process Zone by its name (Exposure, Saturation, BloomIntensity...). X alone but for a colour";
		action("BP.LeaveDecal", "Leave Decal", "Rendering", 210.0f, { Str("Material", "Materials/Decals/BulletHole.lumat"), P("Point", PinType::Vec3), P("Normal", PinType::Vec3, glm::vec4(0, 1, 0, 0)), PF("Size", 0.2f), PF("Turn", 0.0f), PF("Life", 0.0f), P("On", PinType::Entity) }, { P("Mark", PinType::Int) }, [](Exec& x, const Node& n) {
			auto* decals = x.SceneRef->GetSystem<DecalSystem>();
			if (!decals) return;
			DecalSystem::Request request;
			request.Material = x.S(n, "Material");
			request.Point = x.V3(n, "Point");
			request.Normal = x.V3(n, "Normal");
			const float size = x.F(n, "Size");
			request.Size = { size, size * 0.5f, size };
			request.Turn = glm::radians(x.F(n, "Turn"));
			request.Life = x.F(n, "Life");
			if (x.Linked(n, "On")) if (Entity on = x.E(n, "On")) request.On = on;   // (nothing there would be this entity)
			x.SetF(n, "Mark", static_cast<float>(decals->Spawn(request)));
		}).Description = "A mark on what is there: a bullet hole, blood, a scorch. Size: metres. Turn: degrees. Life: seconds, 0 for ever. On: what it goes with, if it moves";
		action("BP.RemoveDecal", "Remove Decal", "Rendering", 170.0f, { P("Mark", PinType::Int), P("All", PinType::Bool) }, {}, [](Exec& x, const Node& n) {
			auto* decals = x.SceneRef->GetSystem<DecalSystem>();
			if (!decals) return;
			if (x.B(n, "All")) decals->Clear(); else decals->Remove(static_cast<uint32_t>(x.F(n, "Mark")));
		}).Description = "Takes away a mark of Leave Decal, or all of them";
		action("BP.SetDecal", "Set Decal", "Rendering", 180.0f, { Target(), P("Color", PinType::Color, glm::vec4(1.0f)), PF("Opacity", 1.0f) }, {}, [](Exec& x, const Node& n) {
			if (auto* d = Get<DecalComponent>(x.E(n))) d->Tint = glm::vec4(x.V3(n, "Color"), x.F(n, "Opacity"));
		});
		pure("BP.LooseGroundAt", "Snow Or Sand At", "Physics", 190.0f, { P("Point", PinType::Vec3) }, { P("Any", PinType::Bool), P("Thickness", PinType::Float), P("Surface", PinType::Vec3), P("Of", PinType::Entity) }, [](Exec& x, const Node& n) {
			LooseGroundSystem::Place place;
			auto* loose = x.SceneRef->GetSystem<LooseGroundSystem>();
			x.SetB(n, "Any", loose && loose->Find(x.V3(n, "Point"), place));
			x.SetF(n, "Thickness", place.Thick);
			x.SetV(n, "Surface", place.Surface);
			x.SetE(n, "Of", place.Of);
		}).Description = "The snow, sand, ash or mud under a point. Thickness: metres";
		action("BP.DigLooseGround", "Dig Snow Or Sand", "Physics", 190.0f, { P("Point", PinType::Vec3), PF("Radius", 0.5f), PF("Depth", 0.3f) }, {}, [](Exec& x, const Node& n) {
			if (auto* loose = x.SceneRef->GetSystem<LooseGroundSystem>()) loose->Dig(x.V3(n, "Point"), x.F(n, "Radius"), x.F(n, "Depth"));
		}).Description = "Makes a hole with its rim";
		action("BP.PourLooseGround", "Pour Snow Or Sand", "Physics", 190.0f, { P("Point", PinType::Vec3), PF("Radius", 0.3f), PF("Volume", 0.05f) }, {}, [](Exec& x, const Node& n) {
			if (auto* loose = x.SceneRef->GetSystem<LooseGroundSystem>()) loose->Pour(x.V3(n, "Point"), x.F(n, "Radius"), x.F(n, "Volume"));
		}).Description = "Volume: cubic metres that are added, and slide until they stand; negative, they are taken away";
		pure("BP.TerrainAt", "Terrain At", "Physics", 180.0f, { P("Point", PinType::Vec3) }, { P("Any", PinType::Bool), P("Surface", PinType::Vec3), P("Height", PinType::Float), P("Normal", PinType::Vec3), P("Of", PinType::Entity) }, [](Exec& x, const Node& n) {
			TerrainSystem::Place place;
			x.SetB(n, "Any", TerrainSystem::Find(*x.SceneRef, x.V3(n, "Point"), place));
			x.SetV(n, "Surface", place.Surface);
			x.SetF(n, "Height", place.Surface.y);
			x.SetV(n, "Normal", place.Normal);
			x.SetE(n, "Of", Entity{ place.Of, x.SceneRef });
		}).Description = "The sculpted ground under or over a point";
		action("BP.DigTerrain", "Dig Terrain", "Physics", 180.0f, { P("Point", PinType::Vec3), PF("Radius", 2.0f), PF("Depth", 0.8f) }, {}, [](Exec& x, const Node& n) {
			TerrainSystem::Dig(*x.SceneRef, x.V3(n, "Point"), x.F(n, "Radius"), x.F(n, "Depth"));
		}).Description = "A hole with its rim; a negative depth, a mound. Metres. In multiplayer, on the server";
		action("BP.SmoothTerrain", "Smooth Terrain", "Physics", 180.0f, { P("Point", PinType::Vec3), PF("Radius", 2.0f), PF("Strength", 0.5f) }, {}, [](Exec& x, const Node& n) {
			TerrainSystem::Smooth(*x.SceneRef, x.V3(n, "Point"), x.F(n, "Radius"), x.F(n, "Strength"));
		});
		action("BP.LevelTerrain", "Level Terrain", "Physics", 180.0f, { P("Point", PinType::Vec3), PF("Radius", 3.0f) }, {}, [](Exec& x, const Node& n) {
			TerrainSystem::Level(*x.SceneRef, x.V3(n, "Point"), x.F(n, "Radius"));
		}).Description = "Flat, at the height of the point";
		action("BP.PushSoftBody", "Push Soft Body", "Physics", 190.0f, { Target(), P("Point", PinType::Vec3), P("Impulse", PinType::Vec3), PF("Radius", 0.2f) }, {}, [](Exec& x, const Node& n) {
			if (auto* s = Get<SoftBodyComponent>(x.E(n))) SoftBodySystem::Push(*s, x.V3(n, "Point"), x.V3(n, "Impulse"), x.F(n, "Radius"));
		});
		action("BP.CutCable", "Cut Cable", "Physics", 160.0f, { Target(), PF("At", 0.5f) }, {}, [](Exec& x, const Node& n) {
			if (auto* c = Get<CableComponent>(x.E(n))) c->CutRequested = std::clamp(x.F(n, "At"), 0.0f, 1.0f);
		}).Description = "In two, at a part of its length (0 to 1). What it held falls";
		action("BP.SetCableLength", "Set Cable Length", "Physics", 180.0f, { Target(), PF("Metres", 2.0f) }, {}, [](Exec& x, const Node& n) {
			if (auto* c = Get<CableComponent>(x.E(n))) CableSystem::SetLength(*c, x.F(n, "Metres"));
		}).Description = "Winds it in or lets it out";
		action("BP.SetSoftBody", "Set Soft Body", "Physics", 190.0f, { Target(), PF("Inflation", 1.0f), PF("Stiffness", 20.0f) }, {}, [](Exec& x, const Node& n) {
			if (auto* s = Get<SoftBodyComponent>(x.E(n))) { s->Inflation = x.F(n, "Inflation"); s->Stiffness = x.F(n, "Stiffness"); }
		}).Description = "Inflation: times its volume at rest. Stiffness: kPa";
		action("BP.ReleaseSoftBody", "Release Soft Body", "Physics", 180.0f, { Target() }, {}, [](Exec& x, const Node& n) {
			if (auto* s = Get<SoftBodyComponent>(x.E(n))) s->Attached = SoftBodyComponent::Hold::Nothing;
		});
		action("BP.Teleport", "Teleport", "Physics", 160.0f, { Target(), P("Position", PinType::Vec3), P("Stop", PinType::Bool, glm::vec4(1.0f)) }, {}, [](Exec& x, const Node& n) {
			Entity e = x.E(n);
			if (!e) return;
			e.GetComponent<TransformComponent>().Translation = x.V3(n, "Position");
			if (auto* b = Body(e)) { b->SetPosition(x.V3(n, "Position")); if (x.B(n, "Stop")) { b->SetLinearVelocity(glm::vec3(0.0f)); b->SetAngularVelocity(glm::vec3(0.0f)); } b->Activate(); }
		});
		action("BP.BreakJoint", "Break Joint", "Physics", 150.0f, { Target() }, {}, [](Exec& x, const Node& n) { if (auto* j = Get<JointComponent>(x.E(n))) j->BreakRequested = true; });
		action("BP.SetJointMotor", "Set Joint Motor", "Physics", 170.0f, { Target(), P("On", PinType::Bool, glm::vec4(1.0f)), PF("Speed", 90.0f), PF("Force", 10.0f) }, {}, [](Exec& x, const Node& n) {
			if (auto* j = Get<JointComponent>(x.E(n))) { j->UseMotor = x.B(n, "On"); j->MotorSpeed = x.F(n, "Speed"); j->MotorForce = x.F(n, "Force"); }
		});
		action("BP.SetRagdoll", "Set Ragdoll", "Physics", 150.0f, { Target(), P("Active", PinType::Bool, glm::vec4(1.0f)) }, {}, [](Exec& x, const Node& n) {
			if (auto* r = Get<RagdollComponent>(x.E(n))) r->Active = x.B(n, "Active");
		});
		action("BP.PushRagdoll", "Push Ragdoll", "Physics", 170.0f, { Target(), P("Point", PinType::Vec3), P("Impulse", PinType::Vec3) }, {}, [](Exec& x, const Node& n) {
			if (auto* r = Get<RagdollComponent>(x.E(n))) RagdollSystem::Push(*r, x.V3(n, "Point"), x.V3(n, "Impulse"));
		});
		pure("BP.GetRagdoll", "Get Ragdoll", "Physics", 160.0f, { Target() }, { P("Active", PinType::Bool), P("Hips", PinType::Vec3) }, [](Exec& x, const Node& n) {
			auto* r = Get<RagdollComponent>(x.E(n));
			glm::vec3 hips(0.0f);
			if (r && !RagdollSystem::RootPosition(*r, hips)) hips = WorldPosition(x, x.E(n));
			x.SetB(n, "Active", r && r->Active);
			x.SetV(n, "Hips", hips);
		}).Description = "Hips: where its hips are in the world (the entity when it has no bodies yet)";
		action("BP.SetWind", "Set Cloth Wind", "Physics", 170.0f, { Target(), P("Wind", PinType::Vec3) }, {}, [](Exec& x, const Node& n) { if (auto* c = Get<ClothComponent>(x.E(n))) c->Wind = x.V3(n, "Wind"); });

		// ================ AUDIO ================
		{
			Pin voice = P("Voice", PinType::Entity);   // handle of a sound: only plugs into other Voice sockets
			auto set = [](Exec& x, const Node& n, AudioVoice v) { Value h; h.Entity = v; x.Set(n, "Voice", h); };
			auto handle = [](Exec& x, const Node& n) { return x.In(n, "Voice").Entity; };
			action("BP.PlaySound", "Play Sound", "Audio", 190.0f, { Str("Sound", "Audio/Sound.luaudio"), PF("Volume", 1.0f, 0.0f, 2.0f), PF("Pitch", 1.0f, 0.1f, 3.0f), P("Loop", PinType::Bool) }, { voice },
				[set](Exec& x, const Node& n) { AudioPlayParams p; p.Volume = x.F(n, "Volume"); p.Pitch = x.F(n, "Pitch"); if (x.B(n, "Loop")) p.Loop = true; set(x, n, AudioEngine::Play(x.S(n, "Sound"), p)); }).Description = "Audio asset, file or event name";
			action("BP.PlaySoundAt", "Play Sound At", "Audio", 190.0f, { Str("Sound", "Audio/Sound.luaudio"), P("Position", PinType::Vec3), PF("Volume", 1.0f, 0.0f, 2.0f), PF("Pitch", 1.0f, 0.1f, 3.0f), PF("Max Distance", 40.0f) }, { voice },
				[set](Exec& x, const Node& n) {
					AudioPlayParams p;
					const std::string source = x.S(n, "Sound");
					Ref<AudioAsset> asset = AudioAsset::GetOrLoad(AudioAsset::Resolve(source));
					AudioSpatial s = asset ? AudioEngine::SpatialOf(*asset) : AudioSpatial{};
					s.Enabled = true;
					s.MaxDistance = x.F(n, "Max Distance");
					p.Spatial = s;
					p.Position = x.V3(n, "Position");
					p.Volume = x.F(n, "Volume");
					p.Pitch = x.F(n, "Pitch");
					set(x, n, AudioEngine::Play(source, p));
				});
			action("BP.PostEvent", "Post Audio Event", "Audio", 190.0f, { Target(), Str("Event", "Play_Sound") }, { voice }, [set](Exec& x, const Node& n) { set(x, n, AudioEngine::PostEvent(x.S(n, "Event"), AudioAt(x, x.E(n)))); }).Description = "Wwise event or .luaudio asset, on an entity";
			action("BP.StopSound", "Stop Sound", "Audio", 160.0f, { voice, PF("Fade", 0.1f) }, {}, [handle](Exec& x, const Node& n) { AudioEngine::Stop(handle(x, n), x.F(n, "Fade")); });
			action("BP.PauseSound", "Pause Sound", "Audio", 160.0f, { voice, P("Paused", PinType::Bool, glm::vec4(1.0f)) }, {}, [handle](Exec& x, const Node& n) { AudioEngine::SetPaused(handle(x, n), x.B(n, "Paused")); });
			action("BP.SetSoundVolume", "Set Sound Volume", "Audio", 180.0f, { voice, PF("Volume", 1.0f, 0.0f, 2.0f), PF("Pitch", 1.0f, 0.1f, 3.0f) }, {}, [handle](Exec& x, const Node& n) { AudioEngine::SetVolume(handle(x, n), x.F(n, "Volume")); AudioEngine::SetPitch(handle(x, n), x.F(n, "Pitch")); });
			pure("BP.IsSoundPlaying", "Is Sound Playing", "Audio", 170.0f, { voice }, { P("Playing", PinType::Bool), P("Time", PinType::Float), P("Duration", PinType::Float) },
				[handle](Exec& x, const Node& n) { const AudioVoice v = handle(x, n); x.SetB(n, "Playing", AudioEngine::IsPlaying(v)); x.SetF(n, "Time", AudioEngine::GetTime(v)); x.SetF(n, "Duration", AudioEngine::GetDuration(v)); });
			action("BP.AudioSourcePlay", "Play Audio Source", "Audio", 180.0f, { Target(), Str("Sound") }, {}, [](Exec& x, const Node& n) {
				Entity e = x.E(n);
				if (auto* c = Get<AudioSourceComponent>(e)) { const std::string s = x.S(n, "Sound"); if (!s.empty()) c->Source = s; AudioSystem::Play(e); }
			}).Description = "Sound empty = the one of the component";
			action("BP.AudioSourceStop", "Stop Audio Source", "Audio", 180.0f, { Target(), PF("Fade", 0.1f) }, {}, [](Exec& x, const Node& n) { AudioSystem::Stop(x.E(n), x.F(n, "Fade")); });
			action("BP.AudioSourceSet", "Set Audio Source", "Audio", 180.0f, { Target(), PF("Volume", 1.0f, 0.0f, 2.0f), PF("Pitch", 1.0f, 0.1f, 3.0f) }, {}, [](Exec& x, const Node& n) { if (auto* c = Get<AudioSourceComponent>(x.E(n))) { c->Volume = x.F(n, "Volume"); c->Pitch = x.F(n, "Pitch"); } });
			action("BP.StopAllSounds", "Stop All Sounds", "Audio", 160.0f, {}, {}, [](Exec&, const Node&) { AudioEngine::StopAll(); });
			action("BP.SetGameParameter", "Set Game Parameter", "Audio", 190.0f, { Str("Name", "Health"), PF("Value") }, {}, [](Exec& x, const Node& n) { AudioEngine::SetParameter(x.S(n, "Name"), x.F(n, "Value")); }).Description = "Mixer bindings and Wwise RTPCs";
			auto id = [](Entity e) { return e ? static_cast<uint64_t>(e.GetUUID()) : 0ull; };
			action("BP.SetSwitch", "Set Audio Switch", "Audio", 180.0f, { Target(), Str("Group", "Surface"), Str("Switch", "Grass") }, {}, [id](Exec& x, const Node& n) { AudioEngine::SetSwitch(x.S(n, "Group"), x.S(n, "Switch"), id(x.E(n))); })
				.Description = "Which clips of a .luaudio with that switch group this entity plays (and Wwise switches)";
			action("BP.SetState", "Set Audio State", "Audio", 180.0f, { Str("Group", "Mood"), Str("State", "Calm") }, {}, [](Exec& x, const Node& n) { AudioEngine::SetState(x.S(n, "Group"), x.S(n, "State")); })
				.Description = "Global state: music that follows the group goes to the section of that name (and Wwise states)";
			pure("BP.GetAudioState", "Get Audio State", "Audio", 170.0f, { Str("Group", "Mood") }, { P("State", PinType::String) }, [](Exec& x, const Node& n) { x.SetS(n, "State", AudioEngine::GetState(x.S(n, "Group"))); });
			action("BP.SetSoundParameter", "Set Entity Game Parameter", "Audio", 210.0f, { Target(), Str("Name", "RPM"), PF("Value") }, {}, [id](Exec& x, const Node& n) { AudioEngine::SetParameter(x.S(n, "Name"), x.F(n, "Value"), id(x.E(n))); })
				.Description = "Only for the sounds of this entity: modulations of its .luaudio assets";

			// ---- Music ----
			const std::vector<std::string> syncs = { "Default", "Immediate", "Beat", "Bar", "End" };
			auto sync = [syncs](const Node& n) { const auto at = std::find(syncs.begin(), syncs.end(), Prop(n, "Sync", "Default")); return at == syncs.end() ? -1 : static_cast<int>(at - syncs.begin()) - 1; };
			action("BP.PlayMusic", "Play Music", "Audio", 190.0f, { Str("Music", "Music/Music.lumusic"), PF("Fade In", 1.0f, 0.0f, 30.0f), Str("Section") }, { P("Started", PinType::Bool) },
				[](Exec& x, const Node& n) { x.SetB(n, "Started", AudioMusic::Play(AudioAsset::Resolve(x.S(n, "Music")), x.F(n, "Fade In"), x.S(n, "Section"))); })
				.Description = "Dynamic music (.lumusic). Section empty: the state's, else its start";
			action("BP.StopMusic", "Stop Music", "Audio", 160.0f, { PF("Fade", 1.0f, 0.0f, 30.0f) }, {}, [](Exec& x, const Node& n) { AudioMusic::Stop(x.F(n, "Fade")); });
			action("BP.MusicGoTo", "Music Go To", "Audio", 180.0f, { Str("Section", "Combat") }, { P("Found", PinType::Bool) },
				[sync](Exec& x, const Node& n) { x.SetB(n, "Found", AudioMusic::GoTo(x.S(n, "Section"), sync(n))); })
				.Enums = { { "Sync", syncs } };
			action("BP.PlayStinger", "Play Stinger", "Audio", 170.0f, { Str("Stinger", "Hit") }, {}, [](Exec& x, const Node& n) { AudioMusic::PlayStinger(x.S(n, "Stinger")); })
				.Description = "A stinger of the music asset, on its next beat or bar";
			action("BP.SetMusicVolume", "Set Music Volume", "Audio", 170.0f, { PF("Volume", 1.0f, 0.0f, 2.0f) }, {}, [](Exec& x, const Node& n) { AudioMusic::SetVolume(x.F(n, "Volume")); });
			pure("BP.MusicState", "Music State", "Audio", 170.0f, {}, { P("Playing", PinType::Bool), P("Section", PinType::String), P("Next", PinType::String), P("Bar", PinType::Int), P("Beat", PinType::Int), P("Position", PinType::Float) },
				[](Exec& x, const Node& n) {
					const MusicStatus s = AudioMusic::GetStatus();
					x.SetB(n, "Playing", s.Playing);
					x.SetS(n, "Section", s.Section);
					x.SetS(n, "Next", s.Next);
					x.SetF(n, "Bar", static_cast<float>(s.Bar));
					x.SetF(n, "Beat", static_cast<float>(s.Beat));
					x.SetF(n, "Position", static_cast<float>(s.Position));
				});
			action("BP.SetBusVolume", "Set Bus Volume", "Audio", 170.0f, { Str("Bus", "Music"), PF("Volume (dB)", 0.0f, -60.0f, 6.0f) }, {}, [](Exec& x, const Node& n) { AudioEngine::SetBusVolume(x.S(n, "Bus"), x.F(n, "Volume (dB)")); });
			action("BP.SetBusMute", "Mute Bus", "Audio", 160.0f, { Str("Bus", "Music"), P("Mute", PinType::Bool, glm::vec4(1.0f)) }, {}, [](Exec& x, const Node& n) { AudioEngine::SetBusMute(x.S(n, "Bus"), x.B(n, "Mute")); });
			action("BP.SetSnapshot", "Set Mixer Snapshot", "Audio", 180.0f, { Str("Snapshot"), PF("Seconds", 0.5f) }, {}, [](Exec& x, const Node& n) { AudioEngine::SetSnapshot(x.S(n, "Snapshot"), x.F(n, "Seconds")); });
		}

		// ================ INTERFACE ================
		{
			auto ui = [](Exec& x, const Node& n) { return UISystem::Find(*x.SceneRef, x.S(n, "Element")); };
			action("BP.UISetText", "Set UI Text", "Interface", 180.0f, { Str("Element", "Text"), Str("Text") }, {}, [ui](Exec& x, const Node& n) { if (auto* e = ui(x, n)) e->Text = x.S(n, "Text"); });
			pure("BP.UIGetText", "Get UI Text", "Interface", 170.0f, { Str("Element", "Input") }, { P("Text", PinType::String) }, [ui](Exec& x, const Node& n) { auto* e = ui(x, n); x.SetS(n, "Text", e ? e->Text : std::string()); });
			action("BP.UISetValue", "Set UI Value", "Interface", 170.0f, { Str("Element", "Slider"), PF("Value") }, {}, [ui](Exec& x, const Node& n) { if (auto* e = ui(x, n)) e->Value = x.F(n, "Value"); });
			pure("BP.UIGetValue", "Get UI Value", "Interface", 170.0f, { Str("Element", "Slider") }, { P("Value", PinType::Float), P("Checked", PinType::Bool), P("Hovered", PinType::Bool) },
				[ui](Exec& x, const Node& n) { auto* e = ui(x, n); x.SetF(n, "Value", e ? e->Value : 0.0f); x.SetB(n, "Checked", e && e->Checked); x.SetB(n, "Hovered", e && e->Hovered); });
			action("BP.UISetVisible", "Show / Hide UI", "Interface", 170.0f, { Str("Element", "Menu"), P("Visible", PinType::Bool, glm::vec4(1.0f)) }, {}, [ui](Exec& x, const Node& n) { if (auto* e = ui(x, n)) e->Visible = x.B(n, "Visible"); });
			action("BP.UIToggle", "Toggle UI", "Interface", 160.0f, { Str("Element", "Menu") }, { P("Visible", PinType::Bool) }, [ui](Exec& x, const Node& n) { if (auto* e = ui(x, n)) { e->Visible = !e->Visible; x.SetB(n, "Visible", e->Visible); } });
			action("BP.UISetColor", "Set UI Color", "Interface", 170.0f, { Str("Element", "Panel"), P("Color", PinType::Color, glm::vec4(1.0f)), P("Text Color", PinType::Bool) }, {}, [ui](Exec& x, const Node& n) { if (auto* e = ui(x, n)) (x.B(n, "Text Color") ? e->TextColor : e->Color) = x.C(n, "Color"); });
			action("BP.UISetEnabled", "Set UI Enabled", "Interface", 170.0f, { Str("Element", "Button"), P("Enabled", PinType::Bool, glm::vec4(1.0f)) }, {}, [ui](Exec& x, const Node& n) { if (auto* e = ui(x, n)) e->Interactable = x.B(n, "Enabled"); });
			action("BP.UISetVariable", "Set UI Variable", "Interface", 180.0f, { Str("Name", "score"), PF("Value") }, {}, [](Exec& x, const Node& n) { UIData::Set(x.S(n, "Name"), static_cast<double>(x.F(n, "Value"))); })
				.Description = "Texts show it as {score}, bindings read it";
			action("BP.UISetTextVariable", "Set UI Text Variable", "Interface", 190.0f, { Str("Name", "player.name"), Str("Text") }, {}, [](Exec& x, const Node& n) { UIData::Set(x.S(n, "Name"), x.S(n, "Text")); });
			pure("BP.UIGetVariable", "Get UI Variable", "Interface", 180.0f, { Str("Name", "score") }, { P("Value", PinType::Float), P("Text", PinType::String) },
				[](Exec& x, const Node& n) { x.SetF(n, "Value", static_cast<float>(UIData::Number(x.S(n, "Name")))); x.SetS(n, "Text", UIData::Text(x.S(n, "Name"))); });
			{
				NodeTypeInfo& animate = action("BP.UIAnimate", "Animate UI", "Interface", 190.0f,
					{ Str("Element", "Panel"), PF("To", 1.0f), PF("Seconds", 0.3f), PF("Delay", 0.0f), PF("Loops", 1.0f), P("Ping Pong", PinType::Bool) }, {}, [](Exec& x, const Node& n) {
						UISystem::Animate(*x.SceneRef, x.S(n, "Element"), Prop(n, "Property", "Opacity"), x.F(n, "To"), x.F(n, "Seconds"), UIEaseByName(Prop(n, "Ease", "Out")),
							x.F(n, "Delay"), static_cast<int>(x.F(n, "Loops")), x.B(n, "Ping Pong"));
					});
				animate.Enums = { { "Property", UISystem::AnimatedProperties() }, { "Ease", UIEaseNames() } };
				animate.Description = "Takes a property of an element to a value. Loops 0: forever";
				auto build = animate.Build;
				animate.Build = [build](Node& n) { if (build) build(n); n.Properties["Property"] = "Opacity"; n.Properties["Ease"] = "Out"; };
			}
			action("BP.UIFocus", "Focus UI", "Interface", 160.0f, { Str("Element", "Button") }, {}, [](Exec& x, const Node& n) { UISystem::Focus(*x.SceneRef, x.S(n, "Element")); })
				.Description = "The element the keyboard or the gamepad works on";
			action("BP.UISetImage", "Set UI Image", "Interface", 170.0f, { Str("Element", "Image"), Str("Path") }, {}, [ui](Exec& x, const Node& n) { if (auto* e = ui(x, n)) e->ImagePath = x.S(n, "Path"); });
			action("BP.SetLanguage", "Set Language", "Interface", 160.0f, { Str("Language", "en") }, {}, [](Exec& x, const Node& n) { Localization::SetLanguage(x.S(n, "Language")); });
			pure("BP.LocalizedText", "Localized Text", "Interface", 170.0f, { Str("Key", "menu.play") }, { P("Text", PinType::String) }, [](Exec& x, const Node& n) { x.SetS(n, "Text", UIData::Format(Localization::Get(x.S(n, "Key")))); });
			pure("BP.PointerOverUI", "Pointer Over UI", "Interface", 160.0f, {}, { P("Over", PinType::Bool) }, [](Exec& x, const Node& n) { x.SetB(n, "Over", UISystem::IsPointerOverUI()); });
		}

		// ================ GAME ================
		action("BP.LoadScene", "Load Scene", "Game", 190.0f, { Str("Scene", "Scenes/Level1.lunex") }, {}, [](Exec& x, const Node& n) { ScriptingEngine::RequestSceneLoad(x.S(n, "Scene")); });
		action("BP.PreloadScene", "Preload Scene", "Game", 190.0f, { Str("Scene", "Scenes/Level1.lunex") }, {}, [](Exec& x, const Node& n) { SceneLoader::Get().Request(x.S(n, "Scene")); }).Description = "Gets a scene ready while this one goes on: Load Scene then changes to it with most of the work done";
		pure("BP.GetPreloadProgress", "Get Preload Progress", "Game", 190.0f, {}, { P("Progress", PinType::Float), P("Ready", PinType::Bool) }, [](Exec& x, const Node& n) { const float p = SceneLoader::Get().GetProgress(); x.SetF(n, "Progress", p); x.SetB(n, "Ready", p >= 1.0f); }).Description = "0 to 1; -1: no scene was asked for, or it could not be read";
		action("BP.QuitGame", "Quit Game", "Game", 140.0f, {}, {}, [](Exec&, const Node&) { Scene::RequestQuit(); });
		action("BP.SetTimeScale", "Set Time Scale", "Game", 160.0f, { PF("Scale", 1.0f, 0.0f, 2.0f) }, {}, [](Exec& x, const Node& n) { Scene::SetTimeScale(x.F(n, "Scale")); }).Description = "0 = paused";
		pure("BP.GetTimeScale", "Get Time Scale", "Game", 160.0f, {}, { P("Scale", PinType::Float), P("Paused", PinType::Bool) }, [](Exec& x, const Node& n) { x.SetF(n, "Scale", Scene::GetTimeScale()); x.SetB(n, "Paused", Scene::GetTimeScale() <= 0.0f); });
		pure("BP.DeltaTime", "Delta Time", "Game", 140.0f, {}, { P("Seconds", PinType::Float) }, [](Exec& x, const Node& n) { x.SetF(n, "Seconds", x.DeltaTime); });
		action("BP.SaveGame", "Save Game", "Game", 160.0f, { Str("Slot", "slot1") }, { P("Saved", PinType::Bool) }, [](Exec& x, const Node& n) { x.SetB(n, "Saved", SaveGame::Save(*x.SceneRef, x.S(n, "Slot"))); });
		action("BP.LoadGame", "Load Game", "Game", 160.0f, { Str("Slot", "slot1") }, {}, [](Exec& x, const Node& n) { SaveGame::RequestLoad(x.S(n, "Slot")); });
		action("BP.DeleteSave", "Delete Save", "Game", 160.0f, { Str("Slot", "slot1") }, {}, [](Exec& x, const Node& n) { SaveGame::Delete(x.S(n, "Slot")); });
		pure("BP.SaveExists", "Save Exists", "Game", 160.0f, { Str("Slot", "slot1") }, { P("Exists", PinType::Bool) }, [](Exec& x, const Node& n) { x.SetB(n, "Exists", SaveGame::Exists(x.S(n, "Slot"))); });
		action("BP.SetSaveValue", "Set Saved Number", "Game", 180.0f, { Str("Key", "coins"), PF("Value") }, {}, [](Exec& x, const Node& n) { SaveGame::SetNumber(x.S(n, "Key"), x.F(n, "Value")); });
		pure("BP.GetSaveValue", "Get Saved Number", "Game", 180.0f, { Str("Key", "coins"), PF("Fallback") }, { P("Value", PinType::Float) }, [](Exec& x, const Node& n) { x.SetF(n, "Value", static_cast<float>(SaveGame::GetNumber(x.S(n, "Key"), x.F(n, "Fallback")))); });
		action("BP.SetSaveText", "Set Saved Text", "Game", 180.0f, { Str("Key", "name"), Str("Text") }, {}, [](Exec& x, const Node& n) { SaveGame::SetString(x.S(n, "Key"), x.S(n, "Text")); });
		pure("BP.GetSaveText", "Get Saved Text", "Game", 180.0f, { Str("Key", "name"), Str("Fallback") }, { P("Text", PinType::String) }, [](Exec& x, const Node& n) { x.SetS(n, "Text", SaveGame::GetString(x.S(n, "Key"), x.S(n, "Fallback"))); });
	}

}
