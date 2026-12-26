#pragma once

/**
 * @file MaterialExpressionNodes.h
 * @brief Data-driven material nodes: one GLSL expression per output.
 *
 * The node set that Unreal / Unity offer and Blender does not (Lerp, If, Panner, Flipbook,
 * Sphere Mask, Parallax, Dither, shapes...). Adding a node = adding an entry to the table in
 * MaterialExpressionNodes.cpp; the registry and the compiler read everything from there.
 */

#include "Graph/NodeGraph.h"

#include <glm/glm.hpp>

#include <string>
#include <vector>

namespace Lunex::MaterialGraph {

	// Socket types: f float, v vec3, c color, p polymorphic (follows the node's "Data Type")
	struct ExprInput {
		std::string Name;
		char Type = 'f';
		glm::vec4 Default{ 0.0f };
		glm::vec2 Range{ 0.0f };
		std::string Implicit;     // GLSL used when the socket is not linked (no inline value)
	};

	struct ExprOutput {
		std::string Name;
		char Type = 'f';
		std::string Expr;         // ${Input} = value of a socket, ${T} = GLSL type of the polymorphic sockets
	};

	struct ExprNode {
		std::string Type, Title, Category, Description;
		std::vector<ExprInput> Inputs;
		std::vector<ExprOutput> Outputs;
		std::string Prelude;      // statements before the outputs; ${id} = unique prefix for locals
		float Width = 160.0f;
		bool IsPoly() const;
	};

	// Nodes with their own code generation (textures, user code)
	inline constexpr const char* ParallaxNode  = "Mat.ParallaxOcclusion";
	inline constexpr const char* CustomCodeNode = "Mat.CustomCode";
	// A surface shader of the user (.lushader): its values are the inputs. Properties: "Path" and "Image <texture>"
	inline constexpr const char* ShaderFileNode = "Mat.ShaderFile";

	const std::vector<ExprNode>& GetExpressionNodes();
	const ExprNode* FindExpressionNode(const std::string& type);
	// Pin name of a polymorphic socket for a data type ("Float", "Vector", "Color")
	std::string PolyPinName(const std::string& name, const std::string& dataType);

	void RegisterExpressionNodes(Graph::NodeRegistry& registry);

	// GLSL functions the expressions use (part of the graph library)
	const char* GetExpressionLibrary();

}
