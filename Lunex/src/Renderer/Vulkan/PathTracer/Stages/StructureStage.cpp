#include "stpch.h"
#include "TraceStages.h"

namespace Lunex::PathTrace::Stages {

	void BuildLights(FrameContext& fc, SceneInstances& scene) {
		NormalizeLightPower(scene.Emissive);
		scene.EmissiveCount = static_cast<uint32_t>(scene.Emissive.Lights.size());
		scene.InstanceCount = static_cast<uint32_t>(scene.Instances.size());
		scene.TlasCount = static_cast<uint32_t>(scene.Tlas.size());
		if (scene.Emissive.Lights.empty()) scene.Emissive.Lights.push_back({ 0, 1, 1.0f, 0.0f, 0.0f, glm::vec3(0.0f), 0.0f, 0u });
		scene.UseTree = fc.Cfg.LightTree && scene.EmissiveCount > 1 && scene.EmissiveCount <= 4096;
		if (scene.UseTree) scene.Tree = BuildLightTree(scene.Emissive, scene.EmissiveCount);
		if (scene.Instances.empty()) scene.Instances.emplace_back();
	}

	void BuildStructures(FrameContext& fc, SceneInstances& scene) {
		TracerState& r = fc.State;
		r.Structures.QueryCompactedSizes(fc.Cmd, scene.Fresh);
		if (fc.Slot.TimesPending) fc.Stamp(1);   // (the raster renderer only asks for the structures: nothing is timed)
		const bool kept = fc.Slot.Top.Build(fc.Cmd, scene.Tlas, r.Structures.GetGeneration(), fc.Cfg.SkipStillTlas);
		fc.Stats.TlasSkipped = kept ? 1 : 0;
		// Compacted copies are used from the next frame on
		r.Structures.Compact(fc.Cmd);
		MemoryBarrier(fc.Cmd, VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR,
			VK_PIPELINE_STAGE_2_RAY_TRACING_SHADER_BIT_KHR | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR);
	}

}
