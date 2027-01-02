#include "stpch.h"
#include "SimGraph.h"

#include "Graph/PinBuilders.h"

#include <algorithm>
#include <cmath>
#include <set>

namespace Lunex::Sim {

	using namespace Graph;

	namespace {
		bool IsNumber(PinType t) { return t == PinType::Float || t == PinType::Int || t == PinType::Bool || t == PinType::Vec2 || t == PinType::Vec3 || t == PinType::Color; }
		bool IsVector(PinType t) { return t == PinType::Vec2 || t == PinType::Vec3 || t == PinType::Color; }

		glm::vec4 Converted(const glm::vec4& v, PinType from, PinType to) {
			if (!IsVector(from) && IsVector(to)) return to == PinType::Color ? glm::vec4(glm::vec3(v.x), 1.0f) : glm::vec4(v.x);
			if (from == PinType::Color && !IsVector(to)) return glm::vec4(glm::dot(glm::vec3(v), glm::vec3(0.2126f, 0.7152f, 0.0722f)));
			if (from == PinType::Vec3 && to == PinType::Color) return glm::vec4(glm::vec3(v), 1.0f);
			return v;
		}
		Value Default(const Pin& pin) { Value v; if (IsNumber(pin.Type)) v.Number = pin.DefaultValue; return v; }
	}

	// One graph (the root, or the inside of a group) with what its Group Input gives
	class Evaluation {
	public:
		Evaluation(const NodeGraph& graph, const Settings& settings, Result& result, std::map<std::string, Value> given, int depth)
			: m_Graph(graph), m_Settings(settings), m_Result(result), m_Given(std::move(given)), m_Depth(depth) {}

		float Time() const { return m_Settings.Time; }

		Value Input(const Pin& input) {
			auto [source, pin] = m_Graph.GetSource(input.PinID);
			if (!source || !pin) return Default(input);
			Value v = Output(*source, *pin);
			v.Number = Converted(v.Number, pin->Type, input.Type);
			return v;
		}
		std::vector<Value> Inputs(const Pin& input) {
			std::vector<Value> all;
			for (auto [source, pin] : m_Graph.GetSources(input.PinID)) if (source && pin) all.push_back(Output(*source, *pin));
			return all;
		}
		void Set(const Node& node, const char* output, Value value) { if (const Pin* pin = node.FindOutput(output)) m_Values[pin->PinID] = std::move(value); }
		void Error(const Node& node, const std::string& text) { m_Result.Errors.push_back({ node.NodeID, text }); }

		Value Output(const Node& node, const Pin& pin) {
			if (const auto it = m_Values.find(pin.PinID); it != m_Values.end()) return it->second;
			if (!m_Running.insert(node.NodeID).second) { Error(node, "The graph loops back into this node"); return {}; }
			Run(node);
			m_Running.erase(node.NodeID);
			const auto it = m_Values.find(pin.PinID);
			return it != m_Values.end() ? it->second : Value{};
		}

	private:
		void Run(const Node& node) {
			if (node.TypeName == GroupInputType) {
				for (const Pin& pin : node.Outputs) {
					if (const auto it = m_Given.find(pin.Name); it != m_Given.end()) { m_Values[pin.PinID] = it->second; continue; }
					for (const InterfaceSocket& s : m_Graph.GetInterfaceInputs()) if (s.Name == pin.Name) { Value v; v.Number = s.Default; m_Values[pin.PinID] = v; }
				}
				return;
			}
			if (node.IsGroup()) {
				if (!node.Subgraph) return;
				if (m_Depth > 32) { Error(node, "Groups nested too deep"); return; }
				std::map<std::string, Value> given;
				for (const Pin& pin : node.Inputs) given[pin.Name] = Input(pin);
				Evaluation inner(*node.Subgraph, m_Settings, m_Result, std::move(given), m_Depth + 1);
				const Node* out = node.Subgraph->FindNodeByType(GroupOutputType);
				for (const Pin& pin : node.Outputs)
					if (const Pin* inside = out ? out->FindInput(pin.Name) : nullptr) m_Values[pin.PinID] = inner.Input(*inside);
				return;
			}
			const ExecFn* const exec = ExecOf(node.TypeName);
			if (!exec) { Error(node, "Unknown node " + node.TypeName); return; }
			Exec context(*this, node);
			(*exec)(context);
		}

		const NodeGraph& m_Graph;
		const Settings& m_Settings;
		Result& m_Result;
		std::map<std::string, Value> m_Given;
		std::map<ID, Value> m_Values;
		std::set<ID> m_Running;
		int m_Depth;
	};

	float Exec::Time() const { return m_In.Time(); }
	Value Exec::In(const char* input) { const Pin* pin = m_Node.FindInput(input); return pin ? m_In.Input(*pin) : Value{}; }
	float Exec::F(const char* input) { const float v = In(input).Number.x; return std::isfinite(v) ? v : 0.0f; }
	glm::vec3 Exec::V(const char* input) { const glm::vec3 v(In(input).Number); return std::isfinite(v.x + v.y + v.z) ? v : glm::vec3(0.0f); }
	glm::vec4 Exec::C(const char* input) { const glm::vec4 v = In(input).Number; return std::isfinite(v.x + v.y + v.z + v.w) ? v : glm::vec4(1.0f); }
	std::vector<Value> Exec::All(const char* input) { const Pin* pin = m_Node.FindInput(input); return pin ? m_In.Inputs(*pin) : std::vector<Value>(); }
	std::string Exec::Prop(const char* key, const char* fallback) const { return PinBuilders::Prop(m_Node, key, fallback); }
	void Exec::Out(const char* output, Value value) { m_In.Set(m_Node, output, std::move(value)); }
	void Exec::Error(const std::string& text) { m_In.Error(m_Node, text); }

	namespace {
		std::map<std::string, Value> Given(const Settings& settings) {
			std::map<std::string, Value> given;
			for (const auto& [name, number] : settings.Values) { Value v; v.Number = number; given[name] = v; }
			return given;
		}
		std::shared_ptr<const Frame> At(const NodeGraph& graph, const Settings& settings, Result& result) {
			const Node* const out = graph.FindNodeByType("Sim.Output");
			if (!out) return nullptr;
			Evaluation evaluation(graph, settings, result, Given(settings), 0);
			Exec context(evaluation, *out);
			const auto whole = context.In("Simulation").Whole;
			if (!whole) return nullptr;
			auto frame = std::make_shared<Frame>(*whole);
			frame->Duration = std::max(context.F("Duration"), 0.0f);
			frame->Loop = context.On("Loop");
			return frame;
		}
	}

	Result Evaluate(const NodeGraph& graph, const Settings& settings) {
		Result result;
		const auto now = At(graph, settings, result);
		if (!now) { if (result.Errors.empty()) if (const Node* out = graph.FindNodeByType("Sim.Output")) result.Errors.push_back({ out->NodeID, "Nothing reaches the output" }); return result; }
		// How fast each solid goes: the same graph, a moment before
		constexpr float kMoment = 1.0f / 90.0f;
		auto frame = std::make_shared<Frame>(*now);
		if (settings.Time >= kMoment) {
			Settings earlier = settings;
			earlier.Time -= kMoment;
			Result ignored;
			const auto before = At(graph, earlier, ignored);
			if (before && before->Emitters.size() == frame->Emitters.size())
				for (size_t e = 0; e < frame->Emitters.size(); e++) {
					const auto &a = before->Emitters[e].Where, &b = frame->Emitters[e].Where;
					if (!a || !b || a->Ops.size() != b->Ops.size()) continue;
					std::shared_ptr<Shape> moving;
					for (size_t i = 0; i < b->Ops.size(); i++) {
						if (static_cast<int>(b->Ops[i].Size.w) > ShapeOp::Torus || a->Ops[i].ToShape == b->Ops[i].ToShape) continue;
						const glm::vec3 was(glm::inverse(a->Ops[i].ToShape)[3]), is(glm::inverse(b->Ops[i].ToShape)[3]);
						const glm::vec3 speed = (is - was) / kMoment;
						if (glm::length(speed) < 1e-3f || glm::length(speed) > 300.0f) continue;
						if (!moving) moving = std::make_shared<Shape>(*b);
						moving->Ops[i].Extra = glm::vec4(speed, 1.0f / 40.0f);   // (the longest step of the solver)
						moving->Min = glm::min(moving->Min, b->Min - speed / 40.0f);
						moving->Max = glm::max(moving->Max, b->Max - speed / 40.0f);
					}
					if (moving) frame->Emitters[e].Where = moving;
				}
		}
		result.What = frame;
		return result;
	}

	std::shared_ptr<const Shape> ShapeOf(const NodeGraph& graph, ID id, const Settings& settings) {
		const Node* const node = graph.FindNode(id);
		if (!node) return nullptr;
		Result ignored;
		Evaluation evaluation(graph, settings, ignored, Given(settings), 0);
		for (const Pin& pin : node->Outputs) if (pin.Type == PinType::Form) return evaluation.Output(*node, pin).Form;
		for (const Pin& pin : node->Inputs) if (pin.Type == PinType::Form) return evaluation.Input(pin).Form;
		return nullptr;
	}

	bool IsOn(float time, float start, float duration, float every) {
		float t = time - start;
		if (t < 0.0f) return false;
		if (duration <= 0.0f) return true;
		if (every > 0.0f) t = std::fmod(t, std::max(every, duration));
		return t < duration;
	}

	bool StartsBetween(float before, float now, float start, float every) {
		if (now < start) return false;
		if (before < start || before <= 0.0f) return true;
		return every > 0.0f && std::floor((now - start) / every) > std::floor((before - start) / every);
	}

}
