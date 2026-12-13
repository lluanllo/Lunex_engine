#pragma once

/**
 * @file ExecContext.h
 * @brief What a node's Exec sees: its inputs (evaluated when asked), its properties, where to put
 * its outputs and its errors.
 */

#include "GeometryEvaluator.h"

namespace Lunex::GeometryNodes {

	class GraphEvaluation;

	class ExecContext {
	public:
		ExecContext(GraphEvaluation& evaluation, const Graph::Node& node) : m_Evaluation(evaluation), m_Node(node) {}

		const Graph::Node& Node() const { return m_Node; }
		bool Linked(const char* input) const;

		// Inputs
		SocketValue Value(const char* input);
		Geo::FieldPtr Field(const char* input);
		// The input's field, or `implicit` when nothing is linked (Position, Normal, Index, true...)
		Geo::FieldPtr FieldOr(const char* input, Geo::FieldPtr implicit);
		Geo::GeometrySet Geometry(const char* input);
		std::vector<Geo::GeometrySet> Geometries(const char* input);   // multi-input, in link order
		std::string Text(const char* input);
		// Single values: a field that varies per element is read at its first element
		float Float(const char* input) { return Geo::EvaluateSingle(Field(input)).AsFloat(); }
		int Int(const char* input) { return Geo::EvaluateSingle(Field(input)).AsInt(); }
		bool Bool(const char* input) { return Geo::EvaluateSingle(Field(input)).AsBool(); }
		glm::vec3 Vector(const char* input) { return Geo::EvaluateSingle(Field(input)).AsVector(); }
		glm::vec4 Color(const char* input) { return Geo::EvaluateSingle(Field(input)).AsColor(); }

		// Node properties (drop-downs, toggles, numbers)
		std::string Prop(const char* key, const char* fallback = "") const;
		bool Toggle(const char* key) const { return Prop(key, "0") == "1"; }
		float Number(const char* key, float fallback = 0.0f) const;

		// Outputs
		void Output(const char* name, SocketValue value);
		void Output(const char* name, Geo::FieldPtr field) { SocketValue v; v.Field = std::move(field); Output(name, std::move(v)); }
		void Output(const char* name, Geo::GeometrySet geometry) { SocketValue v; v.Geometry = std::move(geometry); Output(name, std::move(v)); }
		// Only the outputs something reads are worth computing
		bool OutputUsed(const char* name) const;

		void Error(const std::string& text);
		float Time();
		const EvaluationSettings& Settings() const;

	private:
		GraphEvaluation& m_Evaluation;
		const Graph::Node& m_Node;
	};

}
