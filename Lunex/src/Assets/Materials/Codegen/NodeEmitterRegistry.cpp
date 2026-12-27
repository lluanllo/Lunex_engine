#include "stpch.h"
#include "NodeEmitterRegistry.h"

namespace Lunex::MaterialGraph::Codegen {

	const NodeEmitterRegistry& NodeEmitterRegistry::Get() {
		static const NodeEmitterRegistry registry = [] {
			NodeEmitterRegistry r;
			RegisterShaderNodes(r);
			RegisterInputNodes(r);
			RegisterTextureNodes(r);
			RegisterColorNodes(r);
			RegisterVectorNodes(r);
			RegisterConverterNodes(r);
			RegisterNatureNodes(r);
			RegisterCustomNodes(r);
			RegisterWorldNodes(r);
			return r;
		}();
		return registry;
	}

	void NodeEmitterRegistry::Add(std::initializer_list<const char*> types, NodeEmitter emitter) {
		for (const char* type : types) m_Emitters[type] = emitter;
	}

	NodeEmitter NodeEmitterRegistry::Find(const std::string& type) const {
		auto it = m_Emitters.find(type);
		return it != m_Emitters.end() ? it->second : nullptr;
	}

}
