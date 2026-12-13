#include "stpch.h"
#include "GeometryEvaluator.h"
#include "ExecContext.h"
#include "Geometry/Nodes/NodeDefinitions.h"

#include <set>
#include <sstream>

namespace Lunex::GeometryNodes {

	using namespace Graph;

	// What every graph of one evaluation shares (nested groups included)
	struct SharedState {
		const EvaluationSettings& Settings;
		EvaluationResult& Result;
		int Depth = 0;
	};

	// One graph (the root, or the subgraph of a group node) with the values of its Group Input
	class GraphEvaluation {
	public:
		GraphEvaluation(const NodeGraph& graph, std::map<std::string, SocketValue> groupInputs, SharedState& shared)
			: m_Graph(graph), m_GroupInputs(std::move(groupInputs)), m_Shared(shared) {}

		const NodeGraph& Graph() const { return m_Graph; }
		SharedState& Shared() { return m_Shared; }

		SocketValue Input(const Node& node, const Pin& input) {
			auto [source, pin] = m_Graph.GetSource(input.PinID);
			if (!source || !pin) return DefaultValue(input);
			return Output(*source, *pin);
		}

		std::vector<SocketValue> Inputs(const Pin& input) {
			std::vector<SocketValue> values;
			for (auto [source, pin] : m_Graph.GetSources(input.PinID))
				if (source && pin) values.push_back(Output(*source, *pin));
			return values;
		}

		void SetOutput(const Node& node, const char* name, SocketValue value) {
			if (const Pin* pin = node.FindOutput(name)) m_Values[pin->PinID] = std::move(value);
		}

		bool OutputUsed(const Node& node, const char* name) const {
			const Pin* pin = node.FindOutput(name);
			return pin && !m_Graph.GetTargets(pin->PinID).empty();
		}

		void Error(const Node& node, const std::string& text) { m_Shared.Result.Errors.push_back({ node.NodeID, text }); }

		// The Group Output's inputs: what this graph gives
		std::map<std::string, SocketValue> Results() {
			std::map<std::string, SocketValue> out;
			const Node* output = m_Graph.FindNodeByType(GroupOutputType);
			if (!output) return out;
			for (const Pin& pin : output->Inputs)
				if (pin.Name != NewSocketPin) out[pin.Name] = Input(*output, pin);
			return out;
		}

	private:
		// The value of an output pin, computing its node the first time. Types convert where the value
		// is used (fields per element, EvaluateAs); geometry and text pass as they are
		SocketValue Output(const Node& node, const Pin& pin) {
			if (auto it = m_Values.find(pin.PinID); it != m_Values.end()) return it->second;
			if (m_Running.count(node.NodeID)) {
				Error(node, "The graph loops back into this node");
				return {};
			}
			m_Running.insert(node.NodeID);
			Run(node);
			m_Running.erase(node.NodeID);
			auto it = m_Values.find(pin.PinID);
			return it != m_Values.end() ? it->second : SocketValue{};
		}

		void Run(const Node& node) {
			if (node.TypeName == GroupInputType) {
				for (const Pin& pin : node.Outputs) {
					auto it = m_GroupInputs.find(pin.Name);
					if (it != m_GroupInputs.end()) { m_Values[pin.PinID] = it->second; continue; }
					// Not given: the interface default
					SocketValue v;
					for (const InterfaceSocket& s : m_Graph.GetInterfaceInputs()) {
						if (s.Name != pin.Name) continue;
						Pin p; p.Type = s.Type; p.DefaultValue = s.Default;
						v = DefaultValue(p);
					}
					m_Values[pin.PinID] = v;
				}
				return;
			}
			if (node.IsGroup()) { RunGroup(node); return; }

			const ExecFn* exec = Definitions().Exec(node.TypeName);
			if (!exec) { Error(node, "Unknown node type " + node.TypeName); return; }
			ExecContext context(*this, node);
			try { (*exec)(context); }
			catch (const std::exception& e) { Error(node, e.what()); }
		}

		void RunGroup(const Node& node) {
			if (!node.Subgraph) return;
			if (m_Shared.Depth > 32) { Error(node, "Groups nested too deep"); return; }
			std::map<std::string, SocketValue> inputs;
			for (const Pin& pin : node.Inputs) inputs[pin.Name] = Input(node, pin);
			m_Shared.Depth++;
			GraphEvaluation inner(*node.Subgraph, std::move(inputs), m_Shared);
			std::map<std::string, SocketValue> results = inner.Results();
			m_Shared.Depth--;
			for (const Pin& pin : node.Outputs) {
				auto it = results.find(pin.Name);
				m_Values[pin.PinID] = it != results.end() ? it->second : DefaultValue(pin);
			}
		}

		const NodeGraph& m_Graph;
		std::map<std::string, SocketValue> m_GroupInputs;
		SharedState& m_Shared;
		std::map<ID, SocketValue> m_Values;
		std::set<ID> m_Running;
	};

	// ============================================================================
	// EXEC CONTEXT
	// ============================================================================

	bool ExecContext::Linked(const char* input) const {
		const Pin* pin = m_Node.FindInput(input);
		return pin && m_Evaluation.Graph().GetLinkInto(pin->PinID);
	}

	SocketValue ExecContext::Value(const char* input) {
		const Pin* pin = m_Node.FindInput(input);
		if (!pin) return {};
		return m_Evaluation.Input(m_Node, *pin);
	}

	Geo::FieldPtr ExecContext::Field(const char* input) {
		SocketValue v = Value(input);
		if (v.Field) return v.Field;
		const Pin* pin = m_Node.FindInput(input);
		return pin ? DefaultValue(*pin).Field : Geo::Constant(0.0f);
	}

	Geo::FieldPtr ExecContext::FieldOr(const char* input, Geo::FieldPtr implicit) {
		return Linked(input) ? Field(input) : std::move(implicit);
	}

	Geo::GeometrySet ExecContext::Geometry(const char* input) { return Value(input).Geometry; }

	std::vector<Geo::GeometrySet> ExecContext::Geometries(const char* input) {
		std::vector<Geo::GeometrySet> out;
		const Pin* pin = m_Node.FindInput(input);
		if (!pin) return out;
		for (SocketValue& v : m_Evaluation.Inputs(*pin)) out.push_back(std::move(v.Geometry));
		return out;
	}

	std::string ExecContext::Text(const char* input) { return Value(input).Text; }

	std::string ExecContext::Prop(const char* key, const char* fallback) const {
		auto it = m_Node.Properties.find(key);
		return it != m_Node.Properties.end() && !it->second.empty() ? it->second : fallback;
	}

	float ExecContext::Number(const char* key, float fallback) const {
		const std::string text = Prop(key);
		if (text.empty()) return fallback;
		try { return std::stof(text); }
		catch (...) { return fallback; }
	}

	void ExecContext::Output(const char* name, SocketValue value) { m_Evaluation.SetOutput(m_Node, name, std::move(value)); }
	bool ExecContext::OutputUsed(const char* name) const { return m_Evaluation.OutputUsed(m_Node, name); }
	void ExecContext::Error(const std::string& text) { m_Evaluation.Error(m_Node, text); }

	float ExecContext::Time() {
		m_Evaluation.Shared().Result.UsesTime = true;
		return m_Evaluation.Shared().Settings.Time;
	}

	const EvaluationSettings& ExecContext::Settings() const { return m_Evaluation.Shared().Settings; }

	// ============================================================================
	// ENTRY POINTS
	// ============================================================================

	SocketValue DefaultValue(const Pin& pin) {
		SocketValue v;
		const glm::vec4& d = pin.DefaultValue;
		switch (pin.Type) {
			case PinType::Float: v.Field = Geo::Constant(Geo::Scalar::Float(d.x)); break;
			case PinType::Int: v.Field = Geo::Constant(Geo::Scalar::Int(static_cast<int>(std::round(d.x)))); break;
			case PinType::Bool: v.Field = Geo::Constant(Geo::Scalar::Bool(d.x != 0.0f)); break;
			case PinType::Vec2:
			case PinType::Vec3: v.Field = Geo::Constant(Geo::Scalar::Vector(glm::vec3(d))); break;
			case PinType::Color: v.Field = Geo::Constant(Geo::Scalar::Color(d)); break;
			case PinType::String:
			case PinType::Material: v.Text = pin.StringValue; break;
			default: break;
		}
		return v;
	}

	EvaluationResult Evaluate(const NodeGraph& graph, const EvaluationSettings& settings) {
		EvaluationResult result;
		SharedState shared{ settings, result };
		GraphEvaluation root(graph, settings.Inputs, shared);
		std::map<std::string, SocketValue> outputs = root.Results();
		// The first Geometry socket of the Group Output is the result
		for (const InterfaceSocket& socket : graph.GetInterfaceOutputs()) {
			if (socket.Type != PinType::Geometry) continue;
			if (auto it = outputs.find(socket.Name); it != outputs.end()) result.Geometry = std::move(it->second.Geometry);
			break;
		}
		return result;
	}

	void InitializeGraph(NodeGraph& graph) {
		graph.AddInterfaceSocket(true, "Geometry", PinType::Geometry);
		graph.AddInterfaceSocket(false, "Geometry", PinType::Geometry);
		Node* in = graph.AddNode(GroupInputType, { -300.0f, 0.0f });
		const ID inID = in ? in->NodeID : 0;
		Node* out = graph.AddNode(GroupOutputType, { 300.0f, 0.0f });
		const ID outID = out ? out->NodeID : 0;
		graph.SyncInterfaceNodes();
		if (inID && outID)
			graph.Connect(graph.FindNode(inID)->FindOutput("Geometry")->PinID, graph.FindNode(outID)->FindInput("Geometry")->PinID);
	}

}
