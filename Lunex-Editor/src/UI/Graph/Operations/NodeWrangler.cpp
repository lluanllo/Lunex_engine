#include "stpch.h"
#include "NodeWrangler.h"

#include <algorithm>

namespace Lunex::UI::NodeWrangler {

	using namespace Graph;

	bool MakeLinks(NodeGraph& graph, std::vector<ID> nodes, bool replace, bool keepOrder) {
		// Left to right by position (lazy connect keeps from -> to)
		if (!keepOrder) {
			std::sort(nodes.begin(), nodes.end(), [&](ID a, ID b) {
				const Node* na = graph.FindNode(a); const Node* nb = graph.FindNode(b);
				return (na ? na->Position.x : 0.0f) < (nb ? nb->Position.x : 0.0f);
			});
		}
		bool any = false;
		for (size_t i = 0; i + 1 < nodes.size(); i++) {
			Node* from = graph.FindNode(nodes[i]);
			Node* to = graph.FindNode(nodes[i + 1]);
			if (!from || !to) continue;
			const NodeTypeInfo* toInfo = InfoOf(graph, *to);
			// Exact type first, then any compatible type
			for (int pass = 0; pass < 2 && from; pass++) {
				bool done = false;
				for (const auto& out : from->Outputs) {
					for (const auto& in : to->Inputs) {
						if (!IsPinVisible(toInfo, *to, in)) continue;
						if (!replace && graph.GetLinkInto(in.PinID)) continue;
						if (pass == 0 ? out.Type != in.Type : !graph.CanConnect(out.PinID, in.PinID)) continue;
						if (graph.Connect(out.PinID, in.PinID)) { any = done = true; break; }
					}
					if (done) break;
				}
				if (done) break;
			}
		}
		return any;
	}

	bool Dissolve(NodeGraph& graph, ID nodeID) {
		const Node* node = graph.FindNode(nodeID);
		if (!node) return false;
		const NodeTypeInfo* info = InfoOf(graph, *node);
		if (info && info->Unique) return false;

		// Upstream source: the first linked input (flow first for blueprints)
		ID source = 0;
		for (int pass = 0; pass < 2 && !source; pass++)
			for (const auto& in : node->Inputs) {
				if (pass == 0 && in.Type != PinType::Flow) continue;
				if (const Link* l = graph.GetLinkInto(in.PinID)) { source = l->FromPin; break; }
			}
		// Downstream targets of every output
		std::vector<ID> targets;
		for (const auto& out : node->Outputs)
			for (const auto& l : graph.GetLinks()) if (l.FromPin == out.PinID) targets.push_back(l.ToPin);

		graph.RemoveNode(nodeID);
		if (source) for (ID t : targets) if (graph.CanConnect(source, t)) graph.Connect(source, t);
		return true;
	}

	bool SwapInputs(NodeGraph& graph, ID nodeID) {
		Node* node = graph.FindNode(nodeID);
		if (!node) return false;
		std::vector<std::pair<ID, ID>> linkedInputs;   // input pin, source pin
		for (const auto& in : node->Inputs)
			if (const Link* l = graph.GetLinkInto(in.PinID)) linkedInputs.push_back({ in.PinID, l->FromPin });
		if (linkedInputs.size() < 2) return false;
		const auto a = linkedInputs[0], b = linkedInputs[1];
		if (!graph.CanConnect(b.second, a.first) || !graph.CanConnect(a.second, b.first)) return false;
		graph.Connect(b.second, a.first);
		graph.Connect(a.second, b.first);
		return true;
	}

	bool ToggleHideUnused(NodeGraph& graph, ID nodeID) {
		Node* n = graph.FindNode(nodeID);
		if (!n) return false;
		std::string& h = n->Properties["__hide"];
		h = h == "1" ? "0" : "1";
		return true;
	}

	bool HasNoLinks(const NodeGraph& graph, ID nodeID) {
		const Node* n = graph.FindNode(nodeID);
		if (!n) return false;
		for (const auto& l : graph.GetLinks()) {
			for (const auto& p : n->Inputs) if (l.ToPin == p.PinID) return false;
			for (const auto& p : n->Outputs) if (l.FromPin == p.PinID) return false;
		}
		return true;
	}

	bool InsertOnLink(NodeGraph& graph, ID linkID, ID nodeID) {
		const Link* l = nullptr;
		for (const auto& x : graph.GetLinks()) if (x.LinkID == linkID) { l = &x; break; }
		Node* n = graph.FindNode(nodeID);
		if (!l || !n) return false;
		const ID from = l->FromPin, to = l->ToPin;
		const Pin* fromPin = graph.FindPin(from);
		const Pin* toPin = graph.FindPin(to);
		if (!fromPin || !toPin) return false;
		const NodeTypeInfo* info = InfoOf(graph, *n);
		auto pick = [&](const std::vector<Pin>& pins, bool inputs) -> ID {
			for (int pass = 0; pass < 2; pass++)
				for (const auto& p : pins) {
					if (!IsPinVisible(info, *n, p) || p.Name == NewSocketPin) continue;
					const bool exact = inputs ? p.Type == fromPin->Type : p.Type == toPin->Type;
					if (pass == 0 && !exact) continue;
					if (inputs ? graph.CanConnect(from, p.PinID) : graph.CanConnect(p.PinID, to)) return p.PinID;
				}
			return 0;
		};
		const ID in = pick(n->Inputs, true);
		const ID out = pick(n->Outputs, false);
		if (!in || !out) return false;
		graph.Connect(from, in);
		graph.Connect(out, to);
		return true;
	}

	bool ConnectToNode(NodeGraph& graph, ID pinID, ID nodeID) {
		const Pin* from = graph.FindPin(pinID);
		Node* node = graph.FindNode(nodeID);
		if (!from || !node) return false;
		const auto& candidates = from->Kind == PinKind::Output ? node->Inputs : node->Outputs;
		const Pin* best = nullptr;
		for (const auto& p : candidates) if (p.Type == from->Type) { best = &p; break; }
		if (!best) for (const auto& p : candidates) {
			const bool ok = from->Kind == PinKind::Output ? ArePinTypesCompatible(from->Type, p.Type) : ArePinTypesCompatible(p.Type, from->Type);
			if (ok) { best = &p; break; }
		}
		return best && graph.Connect(pinID, best->PinID);
	}

	ID AddReroute(NodeGraph& graph, ID from, const std::vector<ID>& to, const glm::vec2& position) {
		Node* reroute = graph.AddNode(RerouteType, position);
		if (!reroute) return 0;
		const ID rerouteID = reroute->NodeID;
		const ID in = reroute->Inputs[0].PinID, out = reroute->Outputs[0].PinID;
		graph.Connect(from, in);
		for (ID target : to) graph.Connect(out, target);
		return rerouteID;
	}

}
