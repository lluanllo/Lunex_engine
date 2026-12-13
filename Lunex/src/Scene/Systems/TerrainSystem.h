#pragma once

/**
 * @file TerrainSystem.h
 * @brief Keeps the mesh of every TerrainComponent up to date with its heights (only the chunks
 * that changed are rebuilt) and shows it through the entity's MeshComponent. When a Geometry
 * Nodes component shows its result there instead (MeshComponent::Generated), a new terrain mesh
 * is handed to it as its new input.
 */

#include "Scene/Core/ISceneSystem.h"

#include <string>

namespace Lunex {

	class TerrainSystem : public ISceneSystem {
	public:
		void OnAttach(SceneContext& context) override { m_Context = &context; }
		void OnDetach() override { m_Context = nullptr; }
		void OnUpdate(Timestep ts, SceneMode mode) override;

		const std::string& GetName() const override { return s_Name; }
		SceneSystemPriority GetPriority() const override { return SceneSystemPriority::Terrain; }

	private:
		SceneContext* m_Context = nullptr;
		static inline std::string s_Name = "TerrainSystem";
	};

}
