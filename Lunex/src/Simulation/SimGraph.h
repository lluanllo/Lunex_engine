#pragma once

/**
 * @file SimGraph.h
 * @brief The nodes of a simulation (.lusim) and what they give at an instant. Nothing is compiled: the graph is evaluated
 * every frame on the CPU and the solver gets the numbers, so a change is seen in the next frame.
 * Chain: shapes -> emitters -> the gas or the liquid <- forces, obstacles; then its look, and the output.
 */

#include "Graph/NodeGraph.h"
#include "SimTypes.h"

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace Lunex::Sim {

	// What goes through a socket: a number, or what was built so far
	struct Value {
		glm::vec4 Number{ 0.0f };
		std::shared_ptr<const Shape> Form;
		std::shared_ptr<const Emitter> Feed;
		std::shared_ptr<const Force> Pull;
		std::shared_ptr<const Frame> Whole;
	};

	struct Settings {
		float Time = 0.0f;                               // seconds since it started
		std::map<std::string, glm::vec4> Values;         // parameters of the graph (missing: their default)
	};
	struct Result {
		std::shared_ptr<const Frame> What;               // null: nothing reaches the output
		std::vector<std::pair<Graph::ID, std::string>> Errors;
	};
	// With how fast its shapes go, from where they were a moment before
	Result Evaluate(const Graph::NodeGraph& graph, const Settings& settings);
	// Only the shape an output of a node gives (the editor draws it). Null: it is no shape
	std::shared_ptr<const Shape> ShapeOf(const Graph::NodeGraph& graph, Graph::ID node, const Settings& settings);

	// Output -> a gas with a fire: what a new file starts with
	void InitializeGraph(Graph::NodeGraph& graph);
	const Graph::NodeRegistry& Registry();

	// Feeding at `time`, and starting between two instants
	bool IsOn(float time, float start, float duration, float every);
	bool StartsBetween(float before, float now, float start, float every);

	// ---- For the nodes (SimNodes.cpp) ----
	class Evaluation;
	class Exec {
	public:
		Exec(Evaluation& evaluation, const Graph::Node& node) : m_In(evaluation), m_Node(node) {}
		float Time() const;
		float F(const char* input);
		int I(const char* input) { return static_cast<int>(std::lround(F(input))); }
		bool B(const char* input) { return F(input) > 0.5f; }
		glm::vec3 V(const char* input);
		glm::vec4 C(const char* input);
		Value In(const char* input);
		std::vector<Value> All(const char* input);
		std::string Prop(const char* key, const char* fallback = "") const;
		bool On(const char* toggle) const { return Prop(toggle) == "1"; }
		uint32_t Seed() const { return static_cast<uint32_t>(m_Node.NodeID); }
		void Out(const char* output, Value value);
		void Out(const char* output, const glm::vec4& number) { Value v; v.Number = number; Out(output, v); }
		void Out(const char* output, float number) { Out(output, glm::vec4(number)); }
		void Error(const std::string& text);
	private:
		Evaluation& m_In;
		const Graph::Node& m_Node;
	};
	using ExecFn = std::function<void(Exec&)>;
	const ExecFn* ExecOf(const std::string& type);

}
