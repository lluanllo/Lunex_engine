#pragma once

/**
 * @file NodeTypes.h
 * @brief Definitions of the material node types (sockets, properties, enums, visibility rules), one file
 * per category of the Add menu. MaterialGraph::GetRegistry() puts them together.
 *
 * The GLSL of each type lives in Codegen/Nodes/<Category>Nodes.cpp.
 */

#include "Graph/NodeGraph.h"

#include <functional>
#include <glm/glm.hpp>

namespace Lunex::MaterialGraph::NodeTypes {

	// Registers a type and hands back its info to complete (enums, descriptions, visibility rules)
	class NodeTypeRegistrar {
	public:
		explicit NodeTypeRegistrar(Graph::NodeRegistry& registry) : m_Registry(registry) {}

		Graph::NodeTypeInfo& operator()(const char* type, const char* title, const char* category, const glm::vec4& color, float width,
			std::function<void(Graph::Node&)> build) {
			Graph::NodeTypeInfo info;
			info.TypeName = type; info.Title = title; info.Category = category;
			info.HeaderColor = color; info.Width = width; info.Build = std::move(build);
			m_Registry.Register(info);
			return const_cast<Graph::NodeTypeInfo&>(*m_Registry.Get(type));
		}

		Graph::NodeRegistry& Registry() { return m_Registry; }

	private:
		Graph::NodeRegistry& m_Registry;
	};

	void RegisterOutputNodeTypes(NodeTypeRegistrar& reg);
	void RegisterShaderNodeTypes(NodeTypeRegistrar& reg);
	void RegisterInputNodeTypes(NodeTypeRegistrar& reg);
	void RegisterTextureNodeTypes(NodeTypeRegistrar& reg);
	void RegisterColorNodeTypes(NodeTypeRegistrar& reg);
	void RegisterVectorNodeTypes(NodeTypeRegistrar& reg);
	void RegisterConverterNodeTypes(NodeTypeRegistrar& reg);
	void RegisterNatureNodeTypes(NodeTypeRegistrar& reg);
	void RegisterLegacyNodeTypes(NodeTypeRegistrar& reg);

}
