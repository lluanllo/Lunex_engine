#pragma once

/**
 * @file GraphSketch.h
 * @brief A geometry node graph written down in a few lines of C++: what the starter graphs are made with.
 */

#include "Core/Core.h"
#include "Graph/NodeGraph.h"

#include <initializer_list>
#include <string>
#include <utility>

namespace Lunex::GeometryNodes {

	// What goes on: a node and one of its outputs
	struct Flow { Graph::ID Node; const char* Output; };

	// A graph written down in a few lines: rows of nodes linked one after the other
	class Sketch {
	public:
		using Values = std::initializer_list<std::pair<const char*, glm::vec4>>;
		using Props = std::initializer_list<std::pair<const char*, const char*>>;

		explicit Sketch(Graph::NodeGraph& graph) : m_Graph(graph) {
			for (const Graph::Node& n : graph.GetNodes()) {
				if (n.TypeName == Graph::GroupInputType) m_In = n.NodeID;
				if (n.TypeName == Graph::GroupOutputType) m_Out = n.NodeID;
			}
			// The mesh does not go through unless the effect says so
			if (const Graph::Link* link = graph.GetLinkInto(graph.FindNode(m_Out)->FindInput("Geometry")->PinID)) graph.RemoveLink(link->LinkID);
		}

		Graph::ID Add(const char* type, float x, float y, Values values = {}, Props props = {}) {
			Graph::Node* n = m_Graph.AddNode(type, { x, y });
			LNX_CORE_ASSERT(n, "Unknown node in a starter graph");
			for (const auto& [name, value] : values) {
				Graph::Pin* pin = n->FindInput(name);
				LNX_CORE_ASSERT(pin, "Unknown input in a starter graph");
				pin->DefaultValue = value;
			}
			for (const auto& [key, value] : props) n->Properties[key] = value;
			return n->NodeID;
		}
		void Link(Graph::ID from, const char* output, Graph::ID to, const char* input) {
			const Graph::Pin* a = m_Graph.FindNode(from)->FindOutput(output);
			const Graph::Pin* b = m_Graph.FindNode(to)->FindInput(input);
			LNX_CORE_ASSERT(a && b, "Unknown socket in a starter graph");
			m_Graph.Connect(a->PinID, b->PinID);
		}
		// Each one takes the particles of the one before
		Graph::ID Chain(std::initializer_list<Graph::ID> nodes) {
			Graph::ID last = 0;
			for (Graph::ID n : nodes) { if (last) Link(last, "Particles", n, "Particles"); last = n; }
			return last;
		}
		// Color (and optionally size) along the life: Particle Life -> Color Ramp / Float Curve -> Particles over Life
		Graph::ID OverLife(float x, float y, const char* stops, const char* sizes) {
			const Graph::ID over = Add("Geo.ParticleOverLife", x, y), life = Add("Geo.ParticleLife", x - 520.0f, y + 170.0f);
			const Graph::ID ramp = Add("Geo.ColorRamp", x - 280.0f, y + 170.0f, {}, { { "Stops", stops } });
			Link(life, "Life", ramp, "Factor");
			Link(ramp, "Color", over, "Color");
			if (sizes) {
				const Graph::ID curve = Add("Geo.FloatCurve", x - 280.0f, y + 420.0f, {}, { { "Curve V", sizes } });
				Link(life, "Life", curve, "Value");
				Link(curve, "Value", over, "Size");
			}
			return over;
		}
		Graph::ID Parameter(const char* name, Graph::PinType type, const glm::vec4& value, const glm::vec2& range = glm::vec2(0.0f)) {
			m_Graph.AddInterfaceSocket(true, name, type, value, range);
			m_Graph.SyncInterfaceNodes();
			return m_In;
		}
		void Finish(std::initializer_list<Graph::ID> parts, float x, bool withMesh = false) {
			const Graph::ID join = Add("Geo.JoinGeometry", x, 0.0f);
			if (withMesh) Link(m_In, "Geometry", join, "Geometry");
			for (Graph::ID p : parts) Link(p, "Particles", join, "Geometry");
			Link(join, "Geometry", m_Out, "Geometry");
			m_Graph.FindNode(m_Out)->Position = { x + 220.0f, 0.0f };
		}
		// The end of the graph: everything in `parts` together
		void End(std::initializer_list<Flow> parts, float x) {
			const Graph::ID join = Add("Geo.JoinGeometry", x, 0.0f);
			for (const Flow& p : parts) Link(p.Node, p.Output, join, "Geometry");
			Link(join, "Geometry", m_Out, "Geometry");
			m_Graph.FindNode(m_Out)->Position = { x + 220.0f, 0.0f };
		}
		Graph::ID In() const { return m_In; }
		void PlaceInput(float x, float y) { m_Graph.FindNode(m_In)->Position = { x, y }; }

	private:
		Graph::NodeGraph& m_Graph;
		Graph::ID m_In = 0, m_Out = 0;
	};

}
