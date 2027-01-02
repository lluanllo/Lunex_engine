#include "stpch.h"
#include "DomainSolids.h"

#include "Core/JobSystem/JobSystem.h"

#include <glm/gtc/quaternion.hpp>

#include <algorithm>

namespace Lunex::VulkanScene {

	namespace {
		constexpr float kJump = 60.0f;           // m/s: what goes faster was put somewhere else
	}

	void DomainSolids::Update(GasDomain& domain) {
		if (m_Job && m_Job->Done.load(std::memory_order_acquire)) {
			if (m_Bits.Handle) DestroyBuffer(m_Bits);
			m_Bits = UploadStatic(m_Job->Bits.data(), m_Job->Bits.size() * sizeof(uint32_t), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
			m_Key = m_Job->Key;
			m_Job.reset();
		}
		if (domain.MeshKey == 0) { m_Key = 0; return; }
		if (!m_Job && m_Key != domain.MeshKey) {
			m_Job = std::make_shared<Job>();
			m_Job->Meshes = std::move(domain.Meshes);
			m_Job->KeepAlive = std::move(domain.KeepAlive);
			m_Job->Cells = domain.Grid.Cells;
			m_Job->Key = domain.MeshKey;
			const auto work = [job = m_Job] { job->Bits = VoxelizeSolids(job->Meshes, job->Cells); job->Done.store(true, std::memory_order_release); };
			if (JobSystem::IsInitialized()) JobSystem::Get().Schedule(work);
			else work();
		}
		Mark(domain);
	}

	void DomainSolids::Mark(GasDomain& domain) const { domain.Data.Counts.w = m_Key != 0 && m_Bits.Handle ? 1 : 0; }

	void DomainSolids::Release() {
		if (m_Bits.Handle) DestroyBuffer(m_Bits);
		m_Bits = {};
		m_Key = 0;
	}

	void DomainSolids::Move(GasDomain& domain, float seconds, bool keepStill) {
		const glm::mat3 toGrid = glm::transpose(glm::mat3(domain.Data.ToWorld) / domain.Grid.CellSize);
		std::unordered_map<int, glm::mat4> placed;
		const auto speed = [&](const GasDomain::Mover& m, glm::vec3& linear, glm::vec3& spin) {
			linear = spin = glm::vec3(0.0f);
			placed[m.Entity] = m.Place;
			const auto it = m_Placed.find(m.Entity);
			if (it == m_Placed.end() || it->second == m.Place) return;
			linear = glm::vec3(m.Place[3] - it->second[3]) / seconds;
			if (glm::length(linear) > kJump) { linear = glm::vec3(0.0f); return; }
			glm::quat turn = glm::quat_cast(glm::mat3(m.Place) * glm::transpose(glm::mat3(it->second)));
			if (turn.w < 0.0f) turn = -turn;
			const float angle = glm::angle(turn);
			if (angle > 1e-4f) spin = toGrid * (glm::axis(turn) * std::min(angle / seconds, 60.0f));
			linear = toGrid * linear;
		};
		glm::vec3 linear, spin;
		for (size_t i = 0; i < domain.Sources.size(); i++) {
			if (domain.Emitters[i]) continue;   // (each particle has its own)
			speed(domain.Sources[i], linear, spin);
			domain.Data.Sources[i].Velocity += glm::vec4(linear * domain.Inherit[i], 0.0f);
		}
		int kept = 0;
		for (size_t i = 0; i < domain.Solids.size(); i++) {
			speed(domain.Solids[i], linear, spin);
			GPUGasSolid& solid = domain.Data.Solids[i];
			if (!keepStill && static_cast<int>(solid.Shape.w) == GPUGasSolid::Motion && linear == glm::vec3(0.0f) && spin == glm::vec3(0.0f)) continue;
			solid.Velocity = glm::vec4(linear, 0.0f);
			solid.Spin = glm::vec4(spin, 0.0f);
			domain.Solids[kept] = domain.Solids[i];
			domain.Data.Solids[kept++] = solid;
		}
		domain.Data.Counts.y = kept;
		domain.Solids.resize(kept);
		m_Placed = std::move(placed);
	}

}
