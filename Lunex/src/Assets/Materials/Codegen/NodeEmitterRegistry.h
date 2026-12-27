#pragma once

/**
 * @file NodeEmitterRegistry.h
 * @brief Node type -> the function that writes its GLSL.
 *
 * Every category of nodes registers its emitters in its own file (Codegen/Nodes/<Category>Nodes.cpp).
 * Adding a node = writing its emitter and adding it to the Register function of its category.
 */

#include <initializer_list>
#include <string>
#include <unordered_map>

namespace Lunex::Graph { struct Node; }

namespace Lunex::MaterialGraph::Codegen {

	class GlslGenerator;

	using NodeEmitter = void (*)(GlslGenerator& g, const Graph::Node& n);

	class NodeEmitterRegistry {
	public:
		// Every emitter of the engine (built once)
		static const NodeEmitterRegistry& Get();

		void Add(std::initializer_list<const char*> types, NodeEmitter emitter);
		NodeEmitter Find(const std::string& type) const;

	private:
		std::unordered_map<std::string, NodeEmitter> m_Emitters;
	};

	void RegisterShaderNodes(NodeEmitterRegistry& registry);
	void RegisterInputNodes(NodeEmitterRegistry& registry);
	void RegisterTextureNodes(NodeEmitterRegistry& registry);
	void RegisterColorNodes(NodeEmitterRegistry& registry);
	void RegisterVectorNodes(NodeEmitterRegistry& registry);
	void RegisterConverterNodes(NodeEmitterRegistry& registry);
	void RegisterNatureNodes(NodeEmitterRegistry& registry);
	void RegisterCustomNodes(NodeEmitterRegistry& registry);
	void RegisterWorldNodes(NodeEmitterRegistry& registry);

}
