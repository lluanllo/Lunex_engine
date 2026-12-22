#pragma once

/**
 * @file BlueprintExec.h
 * @brief Internals of the blueprint interpreter, shared by the files that implement nodes
 */

#include "Blueprint.h"

#include "Scene/Scene.h"
#include "Scene/Entity.h"
#include "Scene/Components.h"
#include "Physics/Components/RigidBodyComponent.h"
#include "Core/Input.h"
#include "Log/Log.h"

#include <chrono>
#include <cmath>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace Lunex::Blueprint::Detail {

	using namespace Graph;

	struct Exec;
	// `entered`: name of the flow input the execution came in through
	using RunFn = std::function<void(Exec&, const Node&, const std::string& entered)>;

	std::unordered_map<std::string, RunFn>& Impls();

	inline double Now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

	inline bool IsPure(const Node& n) {
		for (const auto& p : n.Inputs) if (p.Type == PinType::Flow) return false;
		for (const auto& p : n.Outputs) if (p.Type == PinType::Flow) return false;
		return true;
	}

	// One event being run. Pin IDs are unique in the whole tree of groups, so values are stored per pin
	// in the instance (they also survive Delay / Tween).
	struct Exec {
		Scene* SceneRef = nullptr;
		Entity Self;
		Instance& Inst;
		float DeltaTime = 0.0f;
		int Budget = 20000;                       // runaway loop guard
		int Depth = 0;                            // recursion guard (flow links that go in circles)
		bool Break = false;                       // Break Loop
		std::unordered_map<ID, Value>& Out;       // output pin -> value

		Exec(Scene* scene, Entity self, Instance& inst, float dt) : SceneRef(scene), Self(self), Inst(inst), DeltaTime(dt), Out(inst.Outputs) {}

		const NodeGraph& GraphOf(const Node& n) const { return *Inst.OwnerOf(n.NodeID).Graph; }

		Value In(const Node& n, const char* name) {
			const Pin* pin = n.FindInput(name);
			return pin ? In(n, *pin) : Value{};
		}
		Value In(const Node& n, const Pin& pin) {
			const NodeGraph& g = GraphOf(n);
			if (g.GetLinkInto(pin.PinID)) {
				// Reroutes are walked through
				const auto [src, srcPin] = g.GetSource(pin.PinID);
				if (!src || !srcPin) return {};
				Depth++;
				Value result;
				if (Depth > 500) Overflow();
				else if (src->TypeName == GroupInputType) {
					// Into the group from outside: the socket of the group node
					const Node* group = Inst.OwnerOf(src->NodeID).Group;
					if (group) if (const Pin* outer = group->FindInput(srcPin->Name)) result = In(*group, *outer);
				}
				else if (src->IsGroup()) {
					const Node* out = src->Subgraph ? src->Subgraph->FindNodeByType(GroupOutputType) : nullptr;
					if (out) if (const Pin* inner = out->FindInput(srcPin->Name)) result = In(*out, *inner);
					Out[srcPin->PinID] = result;
				}
				else {
					if (IsPure(*src)) {
						auto it = Impls().find(src->TypeName);
						if (it != Impls().end() && --Budget > 0) it->second(*this, *src, "");
					}
					auto v = Out.find(srcPin->PinID);
					if (v != Out.end()) result = v->second;
				}
				Depth--;
				return result;
			}
			Value v;
			v.V = pin.DefaultValue;
			v.S = pin.StringValue;
			return v;
		}
		bool Linked(const Node& n, const char* name) { const Pin* p = n.FindInput(name); return p && GraphOf(n).GetLinkInto(p->PinID); }
		float F(const Node& n, const char* name) { return In(n, name).V.x; }
		int I(const Node& n, const char* name) { return static_cast<int>(std::round(In(n, name).V.x)); }
		bool B(const Node& n, const char* name) { return In(n, name).V.x != 0.0f; }
		glm::vec3 V3(const Node& n, const char* name) { return glm::vec3(In(n, name).V); }
		glm::vec4 C(const Node& n, const char* name) { return In(n, name).V; }
		std::string S(const Node& n, const char* name) {
			const Pin* pin = n.FindInput(name);
			Value v = In(n, name);
			if (!v.S.empty() || (pin && pin->Type == PinType::String)) return v.S;
			char buf[64]; snprintf(buf, sizeof(buf), "%g", v.V.x);
			return buf;
		}
		Entity E(const Node& n, const char* name = "Target") {
			const Value v = In(n, name);
			if (v.Entity == 0) return Linked(n, name) ? Entity{} : Self;
			return SceneRef->GetEntityByUUID(UUID(v.Entity));
		}

		void Set(const Node& n, const char* outName, const Value& v) {
			if (const Pin* p = n.FindOutput(outName)) Out[p->PinID] = v;
		}
		void SetF(const Node& n, const char* outName, float f) { Value v; v.V = glm::vec4(f); Set(n, outName, v); }
		void SetV(const Node& n, const char* outName, const glm::vec3& f) { Value v; v.V = glm::vec4(f, 0.0f); Set(n, outName, v); }
		void SetC(const Node& n, const char* outName, const glm::vec4& f) { Value v; v.V = f; Set(n, outName, v); }
		void SetB(const Node& n, const char* outName, bool b) { SetF(n, outName, b ? 1.0f : 0.0f); }
		void SetS(const Node& n, const char* outName, const std::string& s) { Value v; v.S = s; Set(n, outName, v); }
		void SetE(const Node& n, const char* outName, Entity e) { Value v; if (e) v.Entity = static_cast<uint64_t>(e.GetUUID()); Set(n, outName, v); }

		// Follow an execution output
		void Then(const Node& n, const char* execOut = "Then") { if (const Pin* out = n.FindOutput(execOut)) Follow(n, *out); }
		void Follow(const Node& n, const Pin& out) {
			Inst.FlowTimes[out.PinID] = Now();
			for (const auto& [target, entered] : GraphOf(n).GetTargets(out.PinID))
				if (target && entered) Enter(*target, *entered);
		}
		void Enter(const Node& n, const Pin& entered) {
			if (n.IsGroup()) {
				Inst.RunTimes[n.NodeID] = Now();
				const Node* in = n.Subgraph ? n.Subgraph->FindNodeByType(GroupInputType) : nullptr;
				if (in) if (const Pin* p = in->FindOutput(entered.Name)) Follow(*in, *p);
			}
			else if (n.TypeName == GroupOutputType) {
				const Node* group = Inst.OwnerOf(n.NodeID).Group;
				if (group) if (const Pin* p = group->FindOutput(entered.Name)) Follow(*group, *p);
			}
			else Run(n, entered.Name);
		}

		void Run(const Node& n, const std::string& entered) {
			if (--Budget <= 0) return;
			if (++Depth > 500) Overflow();
			else {
				Inst.RunTimes[n.NodeID] = Now();
				auto it = Impls().find(n.TypeName);
				if (it != Impls().end()) it->second(*this, n, entered);
			}
			Depth--;
		}
		void Overflow() {
			if (Budget <= 0) return;
			Budget = 0;
			LNX_LOG_ERROR("[Blueprint] {0}: the execution goes in circles (use a loop, Delay or On Update)", Inst.GetAsset()->Name);
		}
	};

	inline std::string Prop(const Node& n, const char* key, const char* fallback = "") {
		auto it = n.Properties.find(key);
		return it != n.Properties.end() ? it->second : fallback;
	}

	// ---- Pin builders ----
	inline Pin P(const char* name, PinType t, const glm::vec4& def = glm::vec4(0.0f)) { Pin p; p.Name = name; p.Type = t; p.DefaultValue = def; return p; }
	inline Pin PF(const char* name, float def = 0.0f, float mn = 0.0f, float mx = 0.0f) { Pin p = P(name, PinType::Float, glm::vec4(def)); p.Range = { mn, mx }; return p; }
	inline Pin FlowIn(const char* name = "In") { Pin p = P(name, PinType::Flow); p.Label = name == std::string("In") ? " " : name; return p; }
	inline Pin FlowOut(const char* name = "Then") { Pin p = P(name, PinType::Flow); p.Label = name == std::string("Then") ? " " : name; return p; }
	inline Pin Target() { Pin p = P("Target", PinType::Entity); p.Label = "Target (self)"; return p; }
	inline Pin Str(const char* name, const char* def = "") { Pin p = P(name, PinType::String); p.StringValue = def; return p; }

	MaterialInstance* UniqueMaterial(Entity e);
	RigidBodyComponent* Body(Entity e);
	Entity FindByName(Scene& scene, const std::string& name);
	bool KeyDown(int code);
	int KeyCodeOf(const Node& n);

	template<typename T> T* Get(Entity e) { return e && e.HasComponent<T>() ? &e.GetComponent<T>() : nullptr; }

	// Adds a node type and its implementation
	NodeTypeInfo& Define(NodeRegistry& r, const char* type, const char* title, const char* category, float width, std::function<void(Node&)> build, RunFn run);
	using Pins = std::vector<Pin>;
	using ActFn = std::function<void(Exec&, const Node&)>;
	// Flow in + inputs -> does something -> flow out + outputs
	NodeTypeInfo& DefineAction(NodeRegistry& r, const char* type, const char* title, const char* category, float width, Pins inputs, Pins outputs, ActFn run);
	// No flow pins: the outputs are worked out when something reads them
	NodeTypeInfo& DefinePure(NodeRegistry& r, const char* type, const char* title, const char* category, float width, Pins inputs, Pins outputs, ActFn run);

	void RegisterEngineNodes(NodeRegistry& r);     // BlueprintEngineNodes.cpp
	void RegisterGameplayNodes(NodeRegistry& r);   // BlueprintGameplayNodes.cpp: physics queries, gameplay tags, interaction, debug drawing
	void RegisterSequenceNodes(NodeRegistry& r);   // BlueprintSequenceNodes.cpp: cinematics, visibility
	void RegisterNavigationNodes(NodeRegistry& r); // BlueprintNavigationNodes.cpp: navigation, perception
	void RegisterNetworkNodes(NodeRegistry& r);    // BlueprintNetworkNodes.cpp: multiplayer
	void RegisterAINodes(NodeRegistry& r);         // BlueprintAINodes.cpp: behavior trees and their blackboard
	void RegisterMathNodes(NodeRegistry& r);       // BlueprintMathNodes.cpp
	void RegisterRenderingNodes(NodeRegistry& r);  // BlueprintRenderingNodes.cpp: lights, cameras, text, sprites, materials, animation
	void RegisterWorldNodes(NodeRegistry& r);      // BlueprintWorldNodes.cpp: fog, sky, project settings

	std::vector<uint64_t>& PendingDestroy();

}
