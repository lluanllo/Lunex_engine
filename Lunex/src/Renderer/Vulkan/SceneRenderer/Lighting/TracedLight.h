#pragma once

/**
 * @file TracedLight.h
 * @brief Light of the raster editor view that the path tracer traces: the light probes
 * (ProbeVolume: bounced light, the sky through openings) and the caustics (the tracer's photon
 * map, read by raster/lib/caustics.glsl). Both come from one trace a frame, so the tracer builds
 * the scene once. The probes' paths also tell the tracer which objects focus light (glass,
 * polished metal): the photons go to those.
 */

#include "Renderer/Vulkan/SceneRenderer/Lighting/ProbeVolume.h"
#include "Renderer/Vulkan/VulkanPathTracer.h"

namespace Lunex::VulkanScene {

	struct TracedLightSettings {
		bool UseProbes = true;       // (else only the reflections are traced)
		ProbeSettings Probes;
		bool Caustics = true;
	};

	class TracedLight {
	public:
		// Another world (Scene::GetWorld): the light of the last one is forgotten. Before Place
		void SetWorld(uint64_t world) {
			if (m_World != world) m_Probes.Forget();
			m_World = world;
		}
		// Before the upload: the probes' grid and batch, the photon map's buffers (set 0); the frame constants
		void Place(const glm::vec3& camera, const glm::vec3& forward, const TracedLightSettings& settings, VulkanPathTracer& tracer, FrameUBO& ubo);
		// Outside rendering, before the lighting: probes and photons traced. False when the tracer
		// cannot trace yet (the probes keep their light, the caustics are left out). `reflections`: Lighting/TracedReflections, traced later
		bool Update(VkCommandBuffer cmd, VulkanPathTracer& tracer, const PathTraceInput& in, const ReflectionTraceRequest& reflections);

		const ProbeVolume& GetProbes() const { return m_Probes; }
		// Invalid when the caustics are off (the frame constants leave them off then)
		const CausticMap& GetCaustics() const { return m_Caustics; }

	private:
		ProbeVolume m_Probes;
		bool m_UseProbes = true;
		uint64_t m_World = 0;
		CausticMap m_Caustics;
	};

}
