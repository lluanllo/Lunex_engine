#include "stpch.h"
#include "VulkanPathTracer.h"

#include "Renderer/Vulkan/PathTracer/Stages/TraceStages.h"
#include "Renderer/Vulkan/PathTracer/Core/TraceShaders.h"
#include "Renderer/PostProcess/PostProcessRenderer.h"
#include "Core/FrameProfiler.h"
#include "Log/Log.h"

// The path tracer lives in Renderer/Vulkan/PathTracer: its state (TracerState, one collaborator per
// concern) and the stages of a frame (Stages/TraceStages.h, in frame order). This facade starts it
// and orders the frame.

namespace Lunex {

	using namespace PathTrace;

	struct VulkanPathTracer::Impl : TracerState {
		// With more than these missing the raster engine draws: a scene of plain white surfaces is no use. One or two
		// (a material being edited) are drawn plain meanwhile
		static constexpr uint32_t kMostMissing = 2;
		uint64_t ReflectionFrame = 0;   // Tick of the last trace that can be followed by reflections, and its set
		VkDescriptorSet ReflectionSet = VK_NULL_HANDLE;

		bool HasPipeline() const { return !Failed && !Materials.HasFailed() && Materials.CanDraw(); }
		bool HasMaterials() const { return MissingMaterials <= kMostMissing; }
	};

	VulkanPathTracer& VulkanPathTracer::Get() { static VulkanPathTracer& p = *new VulkanPathTracer(); return p; }

	bool VulkanPathTracer::IsSupported() { return VulkanContext::IsActive() && VulkanContext::Get().HasRayTracing(); }

	// ============================================================================
	// SETUP
	// ============================================================================

	bool VulkanPathTracer::Prepare() {
		if (!IsSupported()) return false;
		if (!m) {
			m = new Impl();
			if (!m->Init()) { m->Failed = true; LNX_LOG_ERROR("The path tracer could not start"); }
			else VulkanContext::Get().AddShutdownCallback([this] { Shutdown(); });
		}
		if (m->Failed || m->Materials.HasFailed()) return false;
		const PathTracerConfig& c = PostProcessRenderer::GetConfig().PathTracer;
		m->Materials.Want(!c.InvocationReorder || !VulkanContext::Get().HasInvocationReorder() ? 0 : 1, c.CountRays);
		// New pipeline: new shader binding tables, the arms are measured again and every view starts again
		if (m->Materials.Adopt()) {
			for (ReorderGovernor& g : m->Governors) g.Restart(0);
			m->InvalidateViews();
		}
		return m->HasPipeline() && m->HasMaterials();
	}

	bool VulkanPathTracer::IsStarting() const {
		return m && !m->Failed && !m->Materials.HasFailed() && !(m->HasPipeline() && m->HasMaterials());
	}

	bool VulkanPathTracer::WantsMaterials() const { return m && m->HasPipeline() && !m->HasMaterials(); }

	void VulkanPathTracer::RequestMaterials(const std::vector<PathTraceItem>& items, const std::vector<PathTraceDecal>* decals) {
		if (!m || m->Failed) return;
		std::unordered_set<uint64_t> missing;
		const auto request = [&](const PathTraceItem& item, bool decal) {
			if (!item.Graph) return;
			const uint64_t key = m->Materials.MaterialKey(*item.Graph, decal);
			if (m->Materials.GroupOf(key) >= 0 || !missing.insert(key).second) return;
			m->Materials.Request(*item.Graph, key, decal);
			if (m->Materials.HasGivenUp(key)) missing.erase(key);
		};
		for (const PathTraceItem& item : items) request(item, false);
		if (decals) for (const PathTraceDecal& decal : *decals) request(decal.Look, true);
		m->MissingMaterials = static_cast<uint32_t>(missing.size());
	}

	uint32_t VulkanPathTracer::GetCompiling() const { return m && !m->Failed ? m->Materials.GetPending() : 0; }

	void VulkanPathTracer::PrepareMesh(VkCommandBuffer cmd, const PathTraceItem& item) {
		if (m && m->HasPipeline()) Stages::PrepareStructure(cmd, *m, PostProcessRenderer::GetConfig().PathTracer, item, m_Stats);
	}

	void VulkanPathTracer::KeepMesh(uint64_t meshKey) {
		if (m && !m->Failed) Stages::KeepStructure(*m, meshKey);
	}

	void VulkanPathTracer::ForgetMeshes(const std::vector<uint64_t>& meshKeys) {
		if (m && !m->Failed && !meshKeys.empty()) m->Structures.Forget(meshKeys);
	}

	void VulkanPathTracer::FinishCaptures(bool wait) {
		if (m) m->Captures.Finish(wait);
	}

	void VulkanPathTracer::Shutdown() {
		FinishCaptures(true);
		if (m) m->Materials.Stop();
		PathTrace::DestroyPipelineCache();
	}

	void VulkanPathTracer::SetEnvironment(PathTrace::EnvironmentTables&& tables) {
		if (!m || m->Failed) return;
		m->InvalidateViews();
		m->Environment.Set(std::move(tables));
		m->InvalidateViews();
	}

	// ============================================================================
	// VIEWS
	// ============================================================================

	VulkanTexture2D* VulkanPathTracer::GetColor(uint32_t view) { return m && view < kMaxViews ? m->Views[view].Images[Out].get() : nullptr; }
	VulkanTexture2D* VulkanPathTracer::GetAux(uint32_t view) { return m && view < kMaxViews ? m->Views[view].Images[Aux].get() : nullptr; }
	glm::vec2 VulkanPathTracer::GetTracedSize(uint32_t view) const { return m && view < kMaxViews ? glm::vec2(m->Views[view].TracedW, m->Views[view].TracedH) : glm::vec2(1.0f); }
	bool VulkanPathTracer::LensResolved(uint32_t view) const { return m && view < kMaxViews && m->Views[view].LensResolved; }

	void VulkanPathTracer::ResetAll() {
		if (!m) return;
		for (TraceView& v : m->Views) {
			v.ResetHistory();
			v.StillFrames = 0;
			v.FrameIndex = 0;
		}
		m->Cache.Reset();
	}

	void VulkanPathTracer::ResetView(uint32_t view) {
		if (m && view < kMaxViews) m->Views[view].ResetHistory();
	}

	// ============================================================================
	// FRAME
	// ============================================================================

	void VulkanPathTracer::KeepScene(const TracedScene& scene) {
		m_Scene = scene;
		m_SceneFrame = VulkanContext::Get().GetFrameNumber();
	}

	VulkanPathTracer::TracedScene VulkanPathTracer::GetTracedScene() const {
		return m_SceneFrame == VulkanContext::Get().GetFrameNumber() ? m_Scene : TracedScene{};
	}

	bool VulkanPathTracer::Render(VkCommandBuffer cmd, const PathTraceInput& in, const ReflectionTraceRequest& reflections) {
		if (!m || m->Failed || !m->Materials.CanDraw() || in.View >= kMaxViews || !in.Items) return false;
		{ ProfileScope scope("Materials"); RequestMaterials(*in.Items, in.Decals); }
		TracerState& r = *m;
		TraceView& v = r.Views[in.View];
		FrameContext fc{ cmd, r, v, v.Slots[VulkanContext::Get().GetFrameIndex()], in, PostProcessRenderer::GetConfig().PathTracer, m_Stats };
		fc.Sets[0] = fc.Slot.Set;
		fc.Sets[1] = r.Textures.GetSet();
		fc.ReflectRays = reflections.Rays;
		fc.ReflectHits = reflections.Hits;
		r.Tick++;
		FinishCaptures(false);
		r.Structures.BeginFrame(r.Tick);

		Stages::ReadPreviousFrame(fc);
		Stages::BeginTimestamps(fc);
		FramePlan plan = Stages::StartPlan(fc);

		// ---- The scene as the rays see it ----
		FrameProfiler::Begin("Skinned meshes");
		const std::vector<SkinnedMesh*> skins = Stages::SkinMeshes(fc);
		FrameProfiler::End();
		FrameProfiler::Begin("Instances");
		SceneInstances scene = Stages::GatherInstances(fc, skins, plan);
		FrameProfiler::End();
		FrameProfiler::Begin("Lights, top level");
		Stages::BuildLights(fc, scene);
		Stages::BuildStructures(fc, scene);
		FrameProfiler::End();

		// ---- What this frame does ----
		FrameProfiler::Begin("Plan, upload");
		Stages::PlanFrame(fc, scene, plan);
		GPUFrame frame = Stages::MakeFrameData(fc, scene, plan);
		CausticPlan caustics = Stages::PlanCaustics(fc, scene, plan, frame);
		Stages::UploadFrame(fc, scene, frame, caustics);
		KeepScene(scene.TlasCount > 0 ? TracedScene{ fc.Slot.Top.Handle, fc.Slot.GpuInstances.Handle } : TracedScene{});
		PrepareMicromapBake(scene.Bake, !plan.Done);
		Stages::WriteDescriptors(fc, scene.Bake);
		FrameProfiler::End();

		// ---- Trace, filter ----
		ProfileScope traceScope("Trace, filter");
		Stages::TracePaths(fc, scene, plan, frame, caustics);
		Stages::CopyFeedback(fc, plan);
		const float blend = Stages::FilterImage(fc, plan, frame);
		Stages::TraversalProbes(fc, plan);
		if (!m_Capture.empty() && fc.IsMainView()) {
			r.Captures.Capture(cmd, *v.Images[Out], in.Width, in.Height, m_Capture);
			m_Capture.clear();
		}
		Stages::FinishFrame(fc, scene, plan, frame, blend);
		if (reflections.Rays && reflections.Hits) { m->ReflectionFrame = r.Tick; m->ReflectionSet = fc.Slot.Set; }
		return true;
	}

	CausticMap VulkanPathTracer::ReserveRasterCaustics() {
		if (!m || m->Failed) return {};
		CausticPhotons& c = m->Caustics;
		c.Reserve(Stages::CausticPhotonBudget(PostProcessRenderer::GetConfig().PathTracer));
		return { c.GetHeads().Handle, c.GetPhotons().Handle, c.GetParams().Handle };
	}

	bool VulkanPathTracer::TraceRasterLight(VkCommandBuffer cmd, const PathTraceInput& in, const RasterLightRequest& request) {
		const ProbeTraceRequest& probes = request.Probes;
		const bool probing = probes.Points && probes.Rays && probes.PointCount > 0;
		const bool reflecting = request.Reflections.Rays && request.Reflections.Hits;
		if (m) m->ReflectionFrame = 0;
		if (!m || m->Failed || !m->Materials.CanDraw() || !in.Items || (!probing && !request.Caustics && !reflecting)) return false;
		RequestMaterials(*in.Items, in.Decals);
		TracerState& r = *m;
		TraceView& v = r.ProbeView;
		// Its own view: a pixel, no lens, nothing of the main view's statistics
		const float pixel = 2.0f / (std::abs(in.Projection[1][1]) * static_cast<float>(std::max(in.Height, 1u)));
		PathTraceInput probe = in;
		probe.View = kMaxViews;
		probe.Width = probe.Height = 1;
		probe.LensRadius = 0.0f;
		Statistics stats;
		FrameContext fc{ cmd, r, v, v.Slots[VulkanContext::Get().GetFrameIndex()], probe, PostProcessRenderer::GetConfig().PathTracer, stats };
		fc.Sets[0] = fc.Slot.Set;
		fc.Sets[1] = r.Textures.GetSet();
		fc.ProbePoints = probes.Points;
		fc.ProbeRays = probes.Rays;
		fc.ReflectRays = request.Reflections.Rays;
		fc.ReflectHits = request.Reflections.Hits;
		r.Tick++;
		r.Structures.BeginFrame(r.Tick);
		Stages::ReadPreviousFrame(fc);   // the casters the probes' paths found

		FramePlan plan = Stages::StartPlan(fc);
		plan.Caustics = request.Caustics && fc.IsPerspective();
		SceneInstances scene = Stages::GatherInstances(fc, Stages::SkinMeshes(fc), plan);
		Stages::BuildLights(fc, scene);
		Stages::BuildStructures(fc, scene);
		GPUFrame frame = Stages::MakeFrameData(fc, scene, plan);
		frame.PixelCone = glm::vec4(0.0f, pixel, 0.0f, 0.0f);   // the raster's pixels: the photon radius
		CausticPlan caustics = Stages::PlanCaustics(fc, scene, plan, frame);
		// The raster sees one frame of photons (the tracer accumulates them): wider gathers, about 9 times the photons each
		constexpr float kRasterCausticSpread = 3.0f;
		frame.Caustic.x *= kRasterCausticSpread;
		frame.Caustic.y /= kRasterCausticSpread;
		// The same photons every frame (their sequence follows the frame): still caustics, that change only with the scene
		frame.Accum.x = 0;
		frame.Counts.w = 0;
		Stages::UploadFrame(fc, scene, frame, caustics);
		KeepScene(scene.TlasCount > 0 ? TracedScene{ fc.Slot.Top.Handle, fc.Slot.GpuInstances.Handle } : TracedScene{});
		Stages::WriteDescriptors(fc, scene.Bake);
		// The photon map holds while the light, the casters and the radius (a twentieth either way) stay
		uint64_t photonKey = Hash(Stages::LightingState(fc, scene), caustics.Photons);
		for (const GPUCausticPair& pair : caustics.Pairs) photonKey = Hash(Hash(photonKey, pair.Sphere), pair.Ids);
		photonKey = Hash(photonKey, static_cast<int>(std::floor(std::log(std::max(frame.Caustic.x, 1e-6f)) * 20.0f)));
		Stages::TraceRasterLight(fc, scene, plan, frame, caustics, photonKey, probing ? probes.RaysPerPoint : 0, probing ? probes.PointCount : 0);
		if (reflecting) { m->ReflectionFrame = r.Tick; m->ReflectionSet = fc.Slot.Set; }
		r.Purge();
		return true;
	}

	bool VulkanPathTracer::TraceRasterReflections(VkCommandBuffer cmd, uint32_t width, uint32_t height) {
		if (!m || m->Failed || m->ReflectionFrame == 0 || m->ReflectionFrame != m->Tick) return false;
		TracerState& r = *m;
		// The sets and the pipeline of the trace that built the scene
		const VkDescriptorSet sets[2] = { m->ReflectionSet, r.Textures.GetSet() };
		const PipelineVariant& a = r.Materials.GetVariant(r.Materials.GetVariant(1).Pipeline ? 1 : 0);
		vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_RAY_TRACING_KHR, a.Pipeline);
		vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_RAY_TRACING_KHR, r.Pipelines.Layout, 0, 2, sets, 0, nullptr);
		a.Trace(cmd, a.RaygenReflection, width, height, 1);
		return true;
	}

}
