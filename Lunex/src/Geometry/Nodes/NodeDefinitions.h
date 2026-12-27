#pragma once

/**
 * @file NodeDefinitions.h
 * @brief Every geometry node is one definition: its sockets (Graph::NodeTypeInfo, what the editor
 * shows) and what it does (Exec, run by the evaluator). The categories live in their own files
 * (MeshPrimitiveNodes.cpp, PointNodes.cpp...) and register here.
 */

#include "Graph/NodeGraph.h"
#include "Graph/PinBuilders.h"

#include <functional>
#include <map>
#include <string>

namespace Lunex::GeometryNodes {

	class ExecContext;
	using ExecFn = std::function<void(ExecContext&)>;

	// Header colors (Blender's geometry node editor)
	inline const glm::vec4 kInputColor(0.514f, 0.192f, 0.290f, 1.0f);
	inline const glm::vec4 kOutputColor(0.388f, 0.075f, 0.153f, 1.0f);
	inline const glm::vec4 kGeometryColor(0.0f, 0.42f, 0.34f, 1.0f);
	inline const glm::vec4 kAttributeColor(0.11f, 0.42f, 0.44f, 1.0f);
	inline const glm::vec4 kTextureColor(0.475f, 0.275f, 0.114f, 1.0f);
	inline const glm::vec4 kUtilityColor(0.141f, 0.384f, 0.514f, 1.0f);
	inline const glm::vec4 kParticleColor(0.55f, 0.24f, 0.10f, 1.0f);
	inline const glm::vec4 kVectorColor(0.235f, 0.235f, 0.514f, 1.0f);

	class NodeDefinitions {
	public:
		Graph::NodeTypeInfo& Add(const char* type, const char* title, const char* category, const glm::vec4& color, float width,
			std::function<void(Graph::Node&)> build, ExecFn exec);

		const ExecFn* Exec(const std::string& type) const;
		const Graph::NodeRegistry& Types() const { return m_Types; }

	private:
		Graph::NodeRegistry m_Types;
		std::map<std::string, ExecFn> m_Exec;
	};

	// Built once with every category
	const NodeDefinitions& Definitions();
	inline const Graph::NodeRegistry& Registry() { return Definitions().Types(); }

	// The categories (each in its own file)
	void RegisterIONodes(NodeDefinitions& defs);
	void RegisterMeshPrimitiveNodes(NodeDefinitions& defs);
	void RegisterCurveNodes(NodeDefinitions& defs);
	void RegisterGeometryOperationNodes(NodeDefinitions& defs);
	void RegisterMeshOperationNodes(NodeDefinitions& defs);
	void RegisterPointInstanceNodes(NodeDefinitions& defs);
	void RegisterParticleNodes(NodeDefinitions& defs);
	void RegisterSurroundingNodes(NodeDefinitions& defs);
	void RegisterAttributeNodes(NodeDefinitions& defs);
	void RegisterFieldInputNodes(NodeDefinitions& defs);
	void RegisterUtilityNodes(NodeDefinitions& defs);
	void RegisterTextureNodes(NodeDefinitions& defs);

}
