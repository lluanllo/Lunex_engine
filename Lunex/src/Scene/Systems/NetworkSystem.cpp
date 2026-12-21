#include "stpch.h"
#include "NetworkSystem.h"

#include "Network/NetSession.h"
#include "Scene/Scene.h"

namespace Lunex {

	void NetworkReceiveSystem::OnRuntimeStart(SceneMode mode) {
		if (mode != SceneMode::Play || !m_Context || !m_Context->OwningScene) return;
		NetSession::AttachScene(*m_Context->OwningScene);
		m_Running = true;
	}

	void NetworkReceiveSystem::OnRuntimeStop() {
		if (m_Running && m_Context && m_Context->OwningScene) NetSession::DetachScene(*m_Context->OwningScene);
		m_Running = false;
	}

	void NetworkReceiveSystem::OnUpdate(Timestep, SceneMode) {
		if (m_Running && m_Context && m_Context->OwningScene) NetSession::Receive(*m_Context->OwningScene);
	}

	void NetworkSendSystem::OnUpdate(Timestep, SceneMode) {
		if (m_Context && m_Context->OwningScene) NetSession::Send(*m_Context->OwningScene);
	}

}
