#pragma once

/**
 * @file GeometryNodesSystem.h
 * @brief Runs the geometry node graph of every GeometryNodesComponent and shows its result through
 * the entity's MeshComponent (model + one material per Set Material slot). It evaluates again only
 * when something the result depends on changes: the graph, the entity's values, its own mesh, the
 * entities read by Object Info, or the time when the graph uses it (play mode).
 */

#include "Scene/Core/ISceneSystem.h"
#include "Core/Core.h"

#include <entt.hpp>

#include <string>
#include <unordered_map>

namespace Lunex {

	struct GeometryNodesComponent;
	struct MeshComponent;
	namespace GeometryNodes { class GeometryNodesAsset; }

	class GeometryNodesSystem : public ISceneSystem {
	public:
		void OnAttach(SceneContext& context) override;
		void OnDetach() override;
		void OnRuntimeStart(SceneMode mode) override;
		void OnUpdate(Timestep ts, SceneMode mode) override;

		const std::string& GetName() const override { return s_Name; }
		SceneSystemPriority GetPriority() const override { return SceneSystemPriority::Geometry; }

	private:
		void Update(entt::entity e, GeometryNodesComponent& component, MeshComponent& mesh, SceneMode mode);
		void Evaluate(entt::entity e, GeometryNodesComponent& component, MeshComponent& mesh, const GeometryNodes::GeometryNodesAsset& asset);
		uint64_t KeyOf(entt::entity e, const GeometryNodesComponent& component, const GeometryNodes::GeometryNodesAsset& asset);
		entt::entity FindByName(const std::string& name) const;
		Ref<GeometryNodes::GeometryNodesAsset> AssetOf(const std::string& path);
		// The component went away: the mesh shows its own model again
		void OnRemoved(entt::registry& registry, entt::entity e);

		struct CachedAsset {
			Ref<GeometryNodes::GeometryNodesAsset> Asset;
			float Age = 0.0f;   // seconds since the file was checked
		};
		std::unordered_map<std::string, CachedAsset> m_Assets;
		SceneContext* m_Context = nullptr;
		static inline std::string s_Name = "GeometryNodesSystem";
	};

}
