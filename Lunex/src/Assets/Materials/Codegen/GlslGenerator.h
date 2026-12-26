#pragma once

/**
 * @file GlslGenerator.h
 * @brief Writes the GLSL of a material graph: walks the nodes from the output, each node through the
 * emitter of its type (NodeEmitterRegistry), groups inlined, data driven expression nodes from their table.
 *
 * The node emitters use the helpers below: In() for the value of an input socket (code of the node that
 * feeds it, or a parameter), Decl() / Line() to write code, AddParam() / AddTexture() for uniforms.
 */

#include "Assets/Materials/Codegen/GlslTypes.h"
#include "Assets/Materials/MaterialGraphCompiler.h"
#include "Graph/NodeGraph.h"

#include <string>
#include <unordered_map>
#include <unordered_set>

namespace Lunex::MaterialGraph { struct ExprNode; }

namespace Lunex::MaterialGraph::Codegen {

	class GlslGenerator {
	public:
		using Bindings = std::unordered_map<std::string, std::pair<std::string, T>>;

		GlslGenerator(const Graph::NodeGraph& graph, CompiledGraph& out);
		// Group subgraph: appends to the parent's body; Group Input sockets read `inputs`
		GlslGenerator(const Graph::NodeGraph& graph, CompiledGraph& out, std::string& body, const Bindings* inputs);

		// ---- The whole graph ----
		// Expression of the LnxBSDF the material output receives (writes the code it needs into Body())
		std::string Surface();
		// Node previews: vec4 of the node's first output (closures show base color + emission)
		std::string PreviewExpr(const Graph::Node& n);
		const std::string& Body() const { return m_Body; }

		// What the surface needs from the renderer (set while generating)
		bool Transmission = false;   // transmission / glass / transparent closures
		bool PartialAlpha = false;   // alpha below 1 (or driven by a link)
		bool CutAlpha = false;       // alpha that is all or nothing: it needs no blending
		bool ShaderToRGB = false;    // needs real lighting inside the material shader

		// ---- For the node emitters ----
		const Graph::NodeGraph& GetGraph() const { return m_Graph; }
		CompiledGraph& Output() { return m_Out; }

		// Expression for an input socket, converted to `want` (implicitExpr: value when unlinked and without inline value)
		std::string In(const Graph::Node& n, const char* name, T want, const char* implicitExpr = nullptr, T implicitType = T::Vec3);
		// Variable of an output socket
		std::string Var(const Graph::Node& n, const std::string& outName);
		// Declares an output socket: `type var = expr;`
		void Decl(const Graph::Node& n, const std::string& outName, T type, const std::string& expr);
		// Records a variable declared manually (multi-line nodes)
		void RegisterOut(const Graph::Node& n, const char* outName, T type);
		void Line(const std::string& code);

		static std::string Prop(const Graph::Node& n, const char* key, const char* fallback = "");
		// Index of the option chosen in an enum property of the node
		int Op(const Graph::Node& n, const char* key);
		bool Toggle(const Graph::Node& n, const char* key);
		// A socket that matters at runtime: linked, or its value past `threshold`
		bool PinActive(const Graph::Node& n, const char* name, float threshold, bool greater);
		bool Visible(const Graph::Node& n, const char* pinName);
		// Curve lookup (RGB / Vector / Float Curves): points live in the params UBO as (x, y, tangent)
		std::string Curve(const Graph::Node& n, const std::string& key, const std::string& x);

		int AddParam(const ParamRef& ref);
		static std::string ParamExpr(int slot, T t);
		// The Name property of a Value / RGB node: instances and scripts set the parameter by it
		void RegisterName(const Graph::Node& n, int slot);
		// `color`: sampled as an sRGB texture (the GPU gives linear light, filtered right)
		int AddTexture(const std::string& path, bool color = false);

		// Code of a node and of everything it depends on (once)
		void Emit(const Graph::Node& root);
		void EmitExpression(const Graph::Node& n, const ExprNode& expr);

	private:
		void EmitNode(const Graph::Node& n);
		// Inlines a node group: its inputs become variables, the subgraph is generated in place
		void EmitGroup(const Graph::Node& n);
		std::string LegacyOutput(const Graph::Node& n);

		const Graph::NodeGraph& m_Graph;
		CompiledGraph& m_Out;
		std::string m_OwnBody;
		std::string& m_Body;
		const Bindings* m_GroupInputs = nullptr;
		int m_CurveCounter = 0;
		std::unordered_map<Graph::ID, std::string> m_OutVars;
		std::unordered_map<Graph::ID, T> m_OutTypes;
		std::unordered_set<Graph::ID> m_Done, m_Visiting;
	};

}
