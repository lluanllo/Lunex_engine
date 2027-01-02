#pragma once

/**
 * @file GasSystem.h
 * @brief Moves the time of the gas domains and of the sources that feed them. The voxels are the renderer's
 * (Renderer/Vulkan/SceneRenderer/Gas).
 */

#include "Scene/Core/ISceneSystem.h"
#include "Scene/Entity.h"

#include <string>
#include <unordered_map>

namespace Lunex {

	struct GasDomainComponent;
	namespace Sim { class SimAsset; }

	class GasSystem : public ISceneSystem {
	public:
		void OnAttach(SceneContext& context) override { m_Context = &context; }
		void OnDetach() override { m_Context = nullptr; }
		void OnRuntimeStart(SceneMode mode) override;
		void OnUpdate(Timestep ts, SceneMode mode) override;
		// ---- A fire as a whole: the sources and the particles of an entity and of what hangs from it ----
		static bool HasFire(Scene& scene, Entity entity);      // a domain or a source
		// They feed from now on, from the beginning of their time: lights a fire, sets off an explosion
		static void Start(Scene& scene, Entity entity);
		static void Stop(Scene& scene, Entity entity);         // what burns goes on until it is spent
		static void Clear(Scene& scene, Entity entity);        // its domain is empty
		static bool IsFeeding(Scene& scene, Entity entity);
		// The domain of an entity: its own, the one it hangs from or the first that hangs from it
		static Entity DomainOf(Scene& scene, Entity entity);

		bool IsActiveInMode(SceneMode mode) const override { return mode != SceneMode::Paused; }

		const std::string& GetName() const override { return s_Name; }
		SceneSystemPriority GetPriority() const override { return SceneSystemPriority::Animation; }

	private:
		// What the graph of a domain gives at its time, and what it pushes since `before`
		void Evaluate(Entity entity, GasDomainComponent& domain, double before, bool runtime);

		struct CachedAsset { Ref<Sim::SimAsset> Asset; float Age = 1e9f; };
		std::unordered_map<std::string, CachedAsset> m_Assets;
		SceneContext* m_Context = nullptr;
		static inline std::string s_Name = "GasSystem";
	};

}
