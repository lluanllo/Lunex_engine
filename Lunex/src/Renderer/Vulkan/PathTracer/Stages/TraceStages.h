#pragma once

/**
 * @file TraceStages.h
 * @brief The stages of one traced frame, in the order VulkanPathTracer::Render runs them.
 *
 *   ReadPreviousFrame   timings, counters and what the paths of a past frame of this slot found
 *   BeginTimestamps
 *   StartPlan           traced size (fewer rays while something moves), caustics
 *   SkinMeshes          poses written, then their structures refitted or rebuilt
 *   GatherInstances     materials, bottom level structures, emissive meshes, casters, TLAS instances
 *   BuildLights         lists of the punctual lights, power of the emissive meshes, light tree
 *   BuildStructures     compaction queries, top level structure, compaction
 *   PlanFrame           still or moving, accumulation, which passes run and how big their buffers are
 *   MakeFrameData       the frame constants (GPUFrame)
 *   PlanCaustics        who throws light at whom, photon radius
 *   UploadFrame         CPU data to video memory
 *   (PrepareMicromapBake)
 *   WriteDescriptors    set 0 of the slot, images to general layout
 *   TracePaths          photons, radiance cache, paths (split or in one pass), reservoirs, direct light, air, micromap
 *   CopyFeedback        counters and lists read by a later frame
 *   FilterImage         denoiser (the Lunex filter, or DLSS ray reconstruction), composition, resolve to the output size
 *   TraversalProbes     traversal alone (with TraversalProbe)
 *   FinishFrame         histories, purge, statistics
 */

#include "Renderer/Vulkan/PathTracer/Frame/TraceFrame.h"

namespace Lunex::PathTrace::Stages {

	void ReadPreviousFrame(FrameContext& fc);
	void BeginTimestamps(FrameContext& fc);
	FramePlan StartPlan(FrameContext& fc);
	// Skinned mesh of every item (null: not skinned)
	std::vector<SkinnedMesh*> SkinMeshes(FrameContext& fc);
	SceneInstances GatherInstances(FrameContext& fc, const std::vector<SkinnedMesh*>& skins, const FramePlan& plan);
	// Outside of a traced frame, for a scene that is about to be shown: the structure of a mesh that does not move
	void PrepareStructure(VkCommandBuffer cmd, TracerState& state, const PathTracerConfig& cfg, const PathTraceItem& item, VulkanPathTracer::Statistics& stats);
	// The structures of a mesh are not purged yet
	void KeepStructure(TracerState& state, uint64_t meshKey);
	void BuildLights(FrameContext& fc, SceneInstances& scene);
	void BuildStructures(FrameContext& fc, SceneInstances& scene);
	void PlanFrame(FrameContext& fc, const SceneInstances& scene, FramePlan& plan);
	// Of everything in the scene and settings that changes the light (not the camera)
	uint64_t LightingState(const FrameContext& fc, const SceneInstances& scene);
	GPUFrame MakeFrameData(FrameContext& fc, const SceneInstances& scene, const FramePlan& plan);
	CausticPlan PlanCaustics(FrameContext& fc, const SceneInstances& scene, const FramePlan& plan, GPUFrame& frame);
	// Photons of a frame (the photon buffer is reserved for this many)
	uint32_t CausticPhotonBudget(const PathTracerConfig& cfg);
	void UploadFrame(FrameContext& fc, const SceneInstances& scene, const GPUFrame& frame, CausticPlan& caustics);
	void WriteDescriptors(FrameContext& fc, const MicromapBake& bake);
	void TracePaths(FrameContext& fc, SceneInstances& scene, const FramePlan& plan, const GPUFrame& frame, const CausticPlan& caustics);
	// Light of the raster engine: the photons (their map left for the fragment shaders; kept when it was traced for
	// the same photonKey), then the probes' rays (left for compute)
	void TraceRasterLight(FrameContext& fc, const SceneInstances& scene, const FramePlan& plan, const GPUFrame& frame, const CausticPlan& caustics,
		uint64_t photonKey, uint32_t raysPerPoint, uint32_t points);
	// The split paths (wavefront), every round of samples
	void TraceSplitPaths(FrameContext& fc, const PipelineVariant& variant, const FramePlan& plan, const GPUFrame& frame);
	void CopyFeedback(FrameContext& fc, const FramePlan& plan);
	// Returns how much of the accumulated image was shown
	float FilterImage(FrameContext& fc, const FramePlan& plan, const GPUFrame& frame);
	void TraversalProbes(FrameContext& fc, const FramePlan& plan);
	void FinishFrame(FrameContext& fc, const SceneInstances& scene, const FramePlan& plan, const GPUFrame& frame, float blend);

	// Global barrier between compute / ray tracing passes that write and those that read
	void ShaderBarrier(VkCommandBuffer cmd, VkPipelineStageFlags2 from, VkPipelineStageFlags2 to);

}
