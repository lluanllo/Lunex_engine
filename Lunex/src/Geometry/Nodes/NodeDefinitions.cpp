#include "stpch.h"
#include "NodeDefinitions.h"

namespace Lunex::GeometryNodes {

	Graph::NodeTypeInfo& NodeDefinitions::Add(const char* type, const char* title, const char* category, const glm::vec4& color, float width,
		std::function<void(Graph::Node&)> build, ExecFn exec) {
		Graph::NodeTypeInfo info;
		info.TypeName = type;
		info.Title = title;
		info.Category = category;
		info.HeaderColor = color;
		info.Width = width;
		info.Build = std::move(build);
		m_Types.Register(info);
		m_Exec[type] = std::move(exec);
		return const_cast<Graph::NodeTypeInfo&>(*m_Types.Get(type));
	}

	const ExecFn* NodeDefinitions::Exec(const std::string& type) const {
		auto it = m_Exec.find(type);
		return it == m_Exec.end() ? nullptr : &it->second;
	}

	namespace {
		NodeDefinitions Build() {
			NodeDefinitions defs;
			RegisterIONodes(defs);
			RegisterMeshPrimitiveNodes(defs);
			RegisterCurveNodes(defs);
			RegisterGeometryOperationNodes(defs);
			RegisterMeshOperationNodes(defs);
			RegisterPointInstanceNodes(defs);
			RegisterParticleNodes(defs);
			RegisterSurroundingNodes(defs);
			RegisterAttributeNodes(defs);
			RegisterFieldInputNodes(defs);
			RegisterUtilityNodes(defs);
			RegisterTextureNodes(defs);
			return defs;
		}
	}

	const NodeDefinitions& Definitions() {
		static const NodeDefinitions defs = Build();
		return defs;
	}

}
