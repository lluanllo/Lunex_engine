#include "stpch.h"
#include "GasSystem.h"

#include "Scene/Components.h"
#include "Scene/Core/SceneContext.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"

#include <algorithm>

namespace Lunex {

	void GasSystem::OnRuntimeStart(SceneMode) {
		if (!m_Context || !m_Context->Registry) return;
		for (auto [e, domain] : m_Context->Registry->view<GasDomainComponent>().each()) domain.Restart();
		for (auto [e, source] : m_Context->Registry->view<GasSourceComponent>().each()) source.Age = 0.0;
	}

	void GasSystem::OnUpdate(Timestep ts, SceneMode mode) {
		if (!m_Context || !m_Context->Registry) return;
		// (a long frame is a slower moment, not a hole in time: a blast lasts a few steps)
		const float dt = std::min(static_cast<float>(ts), 1.0f / 25.0f);
		const bool runtime = mode == SceneMode::Play || mode == SceneMode::Simulate;
		static uint64_t s_NextId = 0;
		bool any = false;
		for (auto [e, domain] : m_Context->Registry->view<GasDomainComponent>().each()) {
			if (domain.State.Id == 0) domain.State.Id = ++s_NextId;
			if (!runtime && !domain.PreviewInEditor) continue;
			domain.State.Time += static_cast<double>(dt * std::clamp(domain.TimeScale, 0.0f, 4.0f));
			any = true;
		}
		if (!any) return;
		Scene* scene = m_Context->OwningScene;
		for (auto [e, source] : m_Context->Registry->view<GasSourceComponent>().each()) {
			if (!source.Enabled) continue;
			// (at the pace of the domain it hangs from: slowed down, a blast has to last the same steps)
			Entity parent = scene ? scene->GetParent(Entity{ e, scene }) : Entity{};
			const float pace = parent && parent.HasComponent<GasDomainComponent>() ? std::clamp(parent.GetComponent<GasDomainComponent>().TimeScale, 0.0f, 4.0f) : 1.0f;
			source.Age += static_cast<double>(dt * pace);
		}
	}

}
