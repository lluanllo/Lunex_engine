#pragma once

#include "Scene/Core/ISceneSystem.h"
#include "Scene/Core/SceneContext.h"
#include "Core/Core.h"

#include <glm/glm.hpp>
#include <functional>

namespace Lunex {
	class Model;
	class MaterialInstance;

	class Scene;

	/**
	 * @class ParticleSystem
	 * @brief Simulates ParticleSystemComponents (see Components.h).
	 *
	 * Simple simulation runs on the CPU (also in Edit mode when PreviewInEditor is on).
	 * Physics simulation and prefab particles spawn real entities, so they only run in
	 * Play/Simulate. Rendering is done by SceneRenderSystem through the static helpers.
	 */
	class ParticleSystem : public ISceneSystem {
	public:
		void OnAttach(SceneContext& context) override { m_Context = &context; }
		void OnDetach() override { m_Context = nullptr; }
		PreloadStep OnPreload() override;
		void OnRuntimeStart(SceneMode mode) override;
		void OnRuntimeStop() override;
		void OnUpdate(Timestep ts, SceneMode mode) override;

		bool IsActiveInMode(SceneMode mode) const override { return mode != SceneMode::Paused; }
		const std::string& GetName() const override { return s_Name; }
		SceneSystemPriority GetPriority() const override { return SceneSystemPriority::Animation; }

		// Every emitter of the scene: the components, and those that geometry nodes make
		static void ForEachEmitter(Scene& scene, const std::function<void(entt::entity, struct ParticleSystemComponent&)>& fn);

		// Color at a share of the life, times the intensity (without the tint of its birth)
		static glm::vec4 ColorAt(const struct ParticleSystemComponent& ps, float t);

		// ---- Rendering helpers (called by SceneRenderSystem) ----
		// Mesh particles of the Simple simulation, inside the geometry pass
		static void SubmitMeshParticles(Scene* scene, entt::registry& registry, bool deferred);
		// Every particle of Mesh-mode systems: world transform, mesh, material (may be null), emitter entity
		static void ForEachMeshParticle(Scene* scene,
			const std::function<void(const glm::mat4&, const Ref<Model>&, const Ref<MaterialInstance>&, int)>& fn);
		// Sprite particles, after lighting (inside Renderer2D::BeginScene/EndScene)
		static void DrawBillboards(Scene* scene, entt::registry& registry, const glm::vec3& cameraPosition);

	private:
		static void Update(Scene* scene, entt::entity handle, struct ParticleSystemComponent& ps, float dt, bool runtime);
		static inline std::string s_Name = "ParticleSystem";
	};

} // namespace Lunex
