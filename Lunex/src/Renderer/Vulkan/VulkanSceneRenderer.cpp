#include "stpch.h"
#include "VulkanSceneRenderer.h"
#include "Resources/Mesh/Mesh.h"
#include "VulkanPathTracer.h"
#include "Assets/Materials/MaterialGraphCompiler.h"

#include "Renderer/Vulkan/SceneRenderer/Resources/SceneResources.h"
#include "Core/FrameProfiler.h"
#include "Renderer/Vulkan/SceneRenderer/Gather/LightGatherer.h"
#include "Renderer/Vulkan/SceneRenderer/Gather/DrawGatherer.h"
#include "Renderer/Vulkan/SceneRenderer/Gather/ParticleGatherer.h"
#include "Renderer/Vulkan/SceneRenderer/Gather/VolumeGatherer.h"
#include "Renderer/Vulkan/SceneRenderer/Gather/GasGatherer.h"
#include "Renderer/Water/WaterSurface.h"
#include "Renderer/Lighting/LightClusters.h"
#include "Renderer/RenderOptions.h"
#include "Renderer/Quality.h"
#include "Renderer/Shadows/ShadowSystem.h"
#include "Renderer/Vulkan/SceneRenderer/Shadows/ShadowLayout.h"
#include "Renderer/Vulkan/SceneRenderer/Frame/FrameUpload.h"
#include "Renderer/Vulkan/SceneRenderer/Frame/Batches2D.h"
#include "Renderer/Vulkan/SceneRenderer/Frame/GpuTimer.h"
#include "Renderer/Vulkan/SceneRenderer/Frame/TemporalJitter.h"
#include "Renderer/Vulkan/SceneRenderer/PathTrace/PathTraceBridge.h"
#include "Renderer/Vulkan/SceneRenderer/Passes/ScenePasses.h"
#include "Renderer/Vulkan/SceneRenderer/Picking/ViewPicking.h"
#include "Renderer/Vulkan/SceneRenderer/Previews/ImageTransfer.h"
#include "Renderer/Vulkan/SceneRenderer/Previews/NodePreviewRenderer.h"

#include "Renderer/Pipeline/RenderPipeline.h"
#include "Renderer/PostProcess/PostProcessRenderer.h"
#include "Renderer/PostProcess/SceneLook.h"
#include "Renderer/Texture.h"
#include "Scene/Camera/CameraData.h"
#include "Scene/Scene.h"

#include <algorithm>
#include <chrono>
#include <fstream>

namespace Lunex {

	using namespace VulkanScene;

	namespace {
		constexpr uint64_t kMeshEvictionPeriod = 256;   // frames between sweeps (power of two)
		constexpr uint64_t kMeshMaxAge = 600;           // frames without a draw before a mesh is freed

		// Path traced views (viewport and camera preview): the raster engine draws until the
		// path tracer's pipeline and the materials of the scene are compiled
		bool WantsPathTracing(const VulkanRenderView& view, const SceneResources& r, VulkanPathTracer& tracer) {
			return view.ViewID < kPreviewFirstView && view.PostProcess && r.Pipelines.PresentPipe &&
				RenderPipelineRegistry::GetActive()->GetType() == RenderEngineType::PathTracer && view.Wireframe != 2 && tracer.Prepare();
		}

		// Raster main view with light of the path tracer (Lighting/TracedLight: probes, caustics; TracedReflections), once it can trace
		bool WantsTracedLight(const VulkanRenderView& view) {
			return view.ViewID == 0 && view.PostProcess && view.Wireframe != 2 && (PostProcessRenderer::GetConfig().ProbeGI || PostProcessRenderer::GetConfig().TracedReflections) && VulkanPathTracer::IsSupported();
		}

		TracedLightSettings TracedLightSettingsOf(const PostProcessConfig& pp) {
			TracedLightSettings s;
			s.UseProbes = pp.ProbeGI;
			s.Probes.Spacing = pp.ProbeSpacing;
			s.Probes.Rays = static_cast<uint32_t>(Quality::Scaled(pp.ProbeRays, Quality::Get().LightProbes));
			s.Probes.Budget = static_cast<uint32_t>(Quality::Scaled(pp.ProbeBudget, Quality::Get().LightProbes));
			s.Probes.Bounces = static_cast<uint32_t>(std::clamp(pp.PathTracer.MaxBounces, 1, 4));
			s.Caustics = pp.ProbeGI && pp.TracedCaustics;
			return s;
		}
	}

	VulkanSceneRenderer& VulkanSceneRenderer::Get() {
		static VulkanSceneRenderer& s = *new VulkanSceneRenderer();
		return s;
	}

	uint32_t VulkanSceneRenderer::GetOutputTextureID(uint32_t viewID) const {
		if (viewID >= kMaxViews) return 0;
		const auto& t = Resources().Views[viewID];
		return t.Output ? t.Output->GetRendererID() : 0;
	}

	namespace {
		// The meshes, knowing whether they get triangle groups: it is decided when each one is uploaded, and a game uploads those of its first scene before any image
		GpuMeshCache& WithClusters() {
			SceneResources& r = Resources();
			r.Meshes.SetClusters(r.Clusters.IsAvailable(), static_cast<size_t>(RenderOptions::Get().ClusterMinTriangles));
			return r.Meshes;
		}
	}

	void VulkanSceneRenderer::PrepareMesh(const Mesh& mesh) {
		if (Resources().Failed || !EnsureResources() || mesh.IsDynamic()) return;
		WithClusters().Get(mesh, Resources().FrameCounter);
	}

	void VulkanSceneRenderer::KeepMesh(const Mesh& mesh) {
		if (Resources().Failed) return;
		if (const GPUMesh* g = Resources().Meshes.Keep(mesh, Resources().FrameCounter)) VulkanPathTracer::Get().KeepMesh(g->Key);
	}

	std::vector<VulkanSceneRenderer::TracedMesh> VulkanSceneRenderer::TracedMeshes(Scene& scene, entt::entity entity) {
		std::vector<TracedMesh> meshes;
		if (Resources().Failed || !VulkanPathTracer::IsSupported() || !EnsureResources()) return meshes;
		if (!PostProcessRenderer::GetConfig().ProbeGI && !PostProcessRenderer::GetConfig().TracedReflections && RenderPipelineRegistry::GetActive()->GetType() != RenderEngineType::PathTracer) return meshes;
		WithClusters();
		VulkanRenderView view;
		SceneFrameData data;
		Statistics stats;
		DrawGatherer(Resources(), view, { false, true }, data, stats).GatherMesh(scene, entity, ViewFrustum::FromViewProjection(glm::mat4(1.0f)));
		for (const PathTraceItem& item : data.Traced)
			// (alpha that depends on the UV: its structure is of the material too, it waits for the first image)
			if (!item.Dynamic && !item.Source->IsSkinned() && !(item.Graph && item.Graph->AlphaByUV)) meshes.push_back({ item.Source, item.Glows });
		return meshes;
	}

	void VulkanSceneRenderer::PrepareTraced(const Mesh& mesh, bool glows) {
		auto& ctx = VulkanContext::Get();
		if (!ctx.IsFrameActive() || Resources().Failed || !EnsureResources() || mesh.IsDynamic()) return;
		const GPUMesh* g = WithClusters().Get(mesh, Resources().FrameCounter);
		if (!g) return;
		PathTraceItem item;
		item.Source = &mesh;
		item.MeshKey = item.Of = g->Key;
		item.Vertices = g->Vertices.Handle;
		item.Indices = g->Indices.Handle;
		item.VertexCount = static_cast<uint32_t>(g->VertexCount);
		item.IndexCount = g->IndexCount;
		item.Glows = glows;
		VulkanPathTracer::Get().PrepareMesh(ctx.GetCommandBuffer(), item);
	}

	void VulkanSceneRenderer::SetCompileBudget(float milliseconds) { Resources().Pipelines.GraphBudgetMs = milliseconds; }

	void VulkanSceneRenderer::Render(Scene& scene, const VulkanRenderView& view) {
		auto& ctx = VulkanContext::Get();
		if (!ctx.IsFrameActive() || Resources().Failed || view.Width == 0 || view.Height == 0 || view.ViewID >= kMaxViews) return;
		if (!EnsureResources()) return;
		SceneResources& r = Resources();
		const auto t0 = std::chrono::high_resolution_clock::now();
		const bool mainView = view.ViewID == 0;
		PostProcessRenderer::SetView(view.ViewID < kPreviewFirstView ? LookFrom(scene, view.CameraPosition) : PostProcessRenderer::GetConfig());
		Statistics stats;
		r.FrameCounter++;
		WithClusters();
		if (mainView) r.Meshes.UploadLods();
		r.Pipelines.BeginFrame();
		ViewTargets& vt = r.Views[view.ViewID];
		FrameResources& fr = vt.Frames[ctx.GetFrameIndex()];

		// ---- Results of the previous use of this slot ----
		GpuTimer timer(r, fr, view.ViewID);
		stats.GpuMs = timer.ReadPrevious(stats.PassMs);
		const PickResults picks{ &m_PickedEntity, &m_PickedRegion, &m_PickedRegionReady };
		CollectPicks(fr, mainView, picks);
		const bool eye = PostProcessRenderer::ForView().EnableEyeAdaptation && view.PostProcess && view.ViewID < kPreviewFirstView;
		vt.EyeExposure = EyeMeter::Look(vt, fr, &scene, eye);

		VulkanPathTracer& tracer = VulkanPathTracer::Get();
		const bool pathTrace = WantsPathTracing(view, r, tracer);
		const bool tracedWanted = !pathTrace && WantsTracedLight(view);
		const bool tracedLight = tracedWanted && tracer.Prepare();
		stats.ProbesStarting = tracedWanted && !tracedLight && tracer.IsStarting();
		// Nothing to trace with yet but the scene's materials: they are asked for while the raster engine draws
		const bool tracerWaits = !pathTrace && !tracedLight && view.ViewID < kPreviewFirstView && tracer.WantsMaterials();
		// The scene at the view's size, or lower for it to be upscaled
		const RenderResolution res = ChooseRenderResolution(view, pathTrace);
		vt.Resize(view.Width, view.Height, res.Width, res.Height);
		r.Environment.Update(r);
		if (pathTrace || tracedLight) r.Environment.SyncPathTracer(tracer);
		if (!pathTrace && view.ViewID < kPreviewFirstView) tracer.ResetView(view.ViewID);
		vkResetDescriptorPool(ctx.GetDevice(), fr.Pool, 0);

		// ---- Gather ----
		FrameProfiler::Begin("Gather objects");
		SceneFrameData& data = r.Gathered;
		data.Clear();
		const PostProcessConfig& pp = PostProcessRenderer::ForView();
		GatherLights(scene, view, pathTrace || tracedLight, { pp.EmissiveLightIntensity, pp.EmissiveShadows }, r.Gas, r.Particles, data);
		stats.Lights = static_cast<uint32_t>(data.Lights.size());
		const glm::mat4 viewProj = view.Projection * view.View;
		const ViewFrustum frustum = ViewFrustum::FromViewProjection(viewProj);
		data.Style = StyleOf(scene);
		if (view.ViewID >= kPreviewFirstView) data.Style.Effects.clear();
		data.Style.Look({ view.View, viewProj, view.CameraPosition, { view.Width, view.Height }, static_cast<float>(view.Width) / static_cast<float>(res.Width), !pathTrace });
		r.Pipelines.Style = data.Style.Lighting.Code;
		DrawGatherer draws(r, view, { !pathTrace, pathTrace || tracedLight || tracerWaits, res.Height }, data, stats);
		draws.GatherMeshes(scene, frustum);
		draws.GatherMeshParticles(scene, frustum);
		draws.GatherDecals(scene, frustum);
		stats.ShadersWaiting = r.Pipelines.GetGraphsWaiting();
		if (tracerWaits) { tracer.RequestMaterials(data.Traced, &data.TracedDecals); stats.PathCompiling = tracer.GetCompiling(); }
		GatherVolumes(scene, view, data);
		GatherParticles(scene, view, r.Particles, data);
		GatherGas(scene, view, frustum, r.Gas, r.Liquids, data);
		if (view.ViewID < kPreviewFirstView) {
			const WaterEye eye = WaterAroundEye(scene, view.CameraPosition, view.Projection * view.View);
			const WaterSurface* const around = eye.Of;
			data.WaterPlane = eye.Plane;
			for (const WaterSurface* water : WaterSurfacesOf(scene)) {
				if (data.Water.size() == kMaxWaters || (water != around && !frustum.IntersectsAABB(water->Min, water->Max))) continue;
				if (water == around) data.WaterInside = static_cast<int>(data.Water.size());
				data.Water.push_back(water);
			}
		}
		r.Volumes.Prepare(static_cast<uint32_t>(data.Volumes.size()));
		const glm::mat4 prevViewProj = vt.Motion.BeginFrame(viewProj, view.ViewID < kPreviewFirstView);
		vt.Motion.AssignPreviousModels(data.Draws, data.Bones);   // before sorting: matched by order
		draws.Sort();
		FrameProfiler::End();
		stats.TransparentDraws = static_cast<uint32_t>(data.Transparent.size());

		// ---- Shadows ----
		FrameProfiler::Begin("Shadow plan, draw lists, upload");
		const bool shadowsOn = view.Shadows && ShadowSystem::Get().IsEnabled();
		const ShadowConfig shadows = Quality::Shadows(ShadowSystem::Get().GetConfig());
		const bool sunShadow = data.SunIndex >= 0 && shadowsOn && !data.Casters.empty();
		SunShadowFit sun;
		if (sunShadow) {
			sun = FitSunShadow(view, viewProj, glm::normalize(glm::vec3(data.Lights[data.SunIndex].DirType)), shadows);
			// (smoke keeps the light of its cells, those out of view too, and a lit particle takes that of its center)
			const bool lit = std::any_of(data.Emitters.begin(), data.Emitters.end(), [](const ParticleEmitter& e) { return (e.Data.Flags.x & GPUEmitter::kLit) != 0; });
			if (lit || !data.Gas.empty()) std::fill(std::begin(sun.ReachPlanes), std::end(sun.ReachPlanes), 0);
			r.EnsureSunShadow(sun.CascadeSize);
		}
		r.ReleaseIdleShadows();

		Packed2D batches2D;
		if (view.Draw2D || view.DrawOverlays2D) {
			batches2D = Pack2D(m_2DBatches, view.Draw2D, view.DrawOverlays2D);
			stats.Batches2D = static_cast<uint32_t>(m_2DBatches.size());
		}

		// ---- Upload ----
		FrameUBO ubo = MakeFrameUBO(view, viewProj, r, data, sunShadow, sun, prevViewProj, tracedLight && pp.TracedReflections);
		ubo.Viewport = glm::vec4(static_cast<float>(res.Width), static_cast<float>(res.Height), 1.0f / res.Width, 1.0f / res.Height);
		// Temporal anti-aliasing / upscaling: raster views of the editor (path traced ones accumulate on their own)
		const bool temporalAA = view.PostProcess && PostProcessRenderer::ForView().AntiAliasing == 2 && !pathTrace && view.ViewID < kPreviewFirstView;
		const glm::vec2 jitter = temporalAA || res.Method != Upscaler::None ? TemporalJitter(r.FrameCounter, res.Width, res.Height, res.JitterPhases) : glm::vec2(0.0f);
		// (an image that is upscaled reads its textures as sharp as the size it is shown at)
		ubo.Jitter = glm::vec4(jitter, std::log2(static_cast<float>(res.Width) / static_cast<float>(view.Width)), 0.0f);
		LightClusters clusters = BuildLightClusters(LightReaches(data.Lights), view.View, view.Projection);
		ubo.Clusters = clusters.Grid;
		ubo.ClusterDepth = clusters.Depth;
		if (tracedLight) r.Traced.SetWorld(scene.GetWorld());
		if (tracedLight) r.Traced.Place(view.CameraPosition, -glm::vec3(view.View[0][2], view.View[1][2], view.View[2][2]), TracedLightSettingsOf(pp), tracer, ubo);
		r.Smoke.Place(shadowsOn ? &data : nullptr, view.CameraPosition, ubo);
		LocalShadowLayout localShadows;
		LocalShadowWork localWork;
		if (shadowsOn && !data.LocalCandidates.empty() && !data.Casters.empty()) {
			localShadows = LayoutLocalShadows(data.Lights, data.LocalCandidates, frustum, shadows);
			if (!localShadows.Tiles.empty()) {
				r.EnsureLocalShadowAtlas(localShadows.AtlasSize);
				localWork = r.LocalShadowTiles.Plan(localShadows, data.Casters);
			}
		}
		VulkanTexture2D* sceneColor = data.Transparent.empty() && data.Water.empty() && data.Liquids.empty() ? nullptr : vt.GetSceneColor().get();
		// Which objects each pass draws together, decided before anything is uploaded
		DrawLists& lists = r.Lists;
		BuildDrawLists(lists, data, sunShadow ? &sun : nullptr, localShadows, localWork);
		VkCommandBuffer cmd = ctx.GetCommandBuffer();
		PassContext pc{ cmd, r, vt, fr, view, stats };
		ClusterCulling::ReadStatistics(pc);
		ClusterView seen;
		seen.Eye = view.CameraPosition;
		seen.PixelsPerUnit = std::abs(view.Projection[1][1]) * static_cast<float>(res.Height) * 0.5f;
		seen.MaxPixels = 1.0f / std::max(Quality::Get().Detail, 1e-3f);
		seen.Orthographic = view.Projection[3][3] != 0.0f;
		seen.PlaneCount = 6;
		for (int i = 0; i < 6; i++) seen.Planes[i] = glm::vec4(frustum.Planes[i].Normal, frustum.Planes[i].Distance);
		r.Clusters.Plan(pc, lists, seen, sunShadow ? &sun : nullptr, localShadows, localWork);
		UploadFrame(r, fr, ubo, data, localShadows, clusters, batches2D.Vertices, lists, sceneColor);
		FrameProfiler::End();

		// ---- Record ----
		FrameProfiler::Begin("Record passes");
		timer.Begin(cmd);
		// The media of the local volumes, read by the volume pass and the path tracer
		r.Volumes.Bake(cmd, fr.Pool, fr.Volumes.Buf.Handle, data.Volumes);
		Passes::CloudShadows(pc, data);
		Passes::SmokeShadows(pc, data);
		r.Particles.PlaceMeshes(pc, data, lists.FirstCrowd);
		r.Clusters.Cull(pc);
		Passes::SunShadow(pc, data.Casters, lists, sun, sunShadow);
		timer.Mark(cmd, RasterPass::SunShadow);
		Passes::LocalShadows(pc, data.Casters, lists, localShadows, localWork);
		timer.Mark(cmd, RasterPass::LocalShadows);
		// Traced light (probes, caustic photons), read by the lighting below
		// (over a path traced image, those of the water)
		const ReflectionTraceRequest reflections = (tracedLight || (pathTrace && mainView && !data.Water.empty())) && pp.TracedReflections ? r.Reflections.Reserve(res.Width, res.Height, pp.TracedReflectionsFullSize) : ReflectionTraceRequest{};
		const bool lightTraced = tracedLight && r.Traced.Update(cmd, tracer, MakeTraceInput(view, data, stats.Lights, fr, ubo, r.Environment), reflections);
		timer.Mark(cmd, RasterPass::TracedLight);

		// Lighting by rays: fills the HDR image, the entities and the depth
		const bool tracedView = pathTrace && TraceView(cmd, tracer, view, data, stats.Lights, fr, ubo, r.Environment, reflections);
		Passes::TracedImage traced;
		if (tracedView) {
			if (mainView) CopyPathTracerStatistics(tracer.GetStatistics(), stats);
			traced = { tracer.GetColor(view.ViewID), tracer.GetAux(view.ViewID), tracer.GetTracedSize(view.ViewID) };
		}
		vt.PathTraced = tracedView;
		if (tracedView) Passes::PresentTraced(pc, traced);
		else Passes::GBuffer(pc, data, lists, pathTrace);
		r.Clusters.Finish(pc);
		if (!tracedView) Passes::Decals(pc, data);
		timer.Mark(cmd, RasterPass::Scene);
		const bool probesLit = ubo.ProbeGrid.w > 0.0f;
		if (!tracedView) Passes::AmbientOcclusion(pc, probesLit);
		timer.Mark(cmd, RasterPass::Occlusion);
		if (!tracedView) Passes::Lighting(pc);
		timer.Mark(cmd, RasterPass::Lighting);
		Passes::ScreenSpaceGI(pc, viewProj, pathTrace || probesLit);
		Passes::Reflections(pc, pathTrace, lightTraced && reflections.Rays);
		if (mainView && !(lightTraced && reflections.Rays)) r.Reflections.Forget();
		timer.Mark(cmd, RasterPass::ScreenSpace);
		Passes::Water(pc, data, (tracedView || lightTraced) && reflections.Rays);
		Passes::Liquids(pc, data);
		timer.Mark(cmd, RasterPass::Water);
		Passes::Stars(pc);
		Passes::Clouds(pc, data);
		Passes::Volume(pc, prevViewProj, pathTrace, !data.Volumes.empty());
		timer.Mark(cmd, RasterPass::Volume);
		Passes::Gas(pc, data);
		timer.Mark(cmd, RasterPass::Gas);
		Passes::Transparent(pc, data.Transparent, lists, batches2D, viewProj);
		timer.Mark(cmd, RasterPass::Transparent);
		Passes::Particles(pc, data);
		timer.Mark(cmd, RasterPass::Particles);
		Passes::TemporalAA(pc, viewProj, prevViewProj, temporalAA);
		Passes::Upscale(pc, viewProj, prevViewProj, res, jitter);
		timer.Mark(cmd, RasterPass::AntiAliasing);
		Passes::GodRays(pc, data, viewProj);
		Passes::DepthOfField(pc, tracedView && tracer.LensResolved(view.ViewID));
		Passes::MotionBlur(pc, viewProj, prevViewProj, !pathTrace);
		Passes::StyleBeforeToneMapping(pc, data.Style);
		timer.Mark(cmd, RasterPass::Effects);
		const Passes::BloomResult bloom = Passes::Bloom(pc);
		if (eye) r.Eyes.Count(cmd, vt, fr);
		timer.Mark(cmd, RasterPass::Bloom);
		const bool outline = Passes::SelectionMask(pc, data);
		Passes::Composite(pc, bloom, data, lists, outline, batches2D);

		if (mainView && !m_CaptureView.empty()) {
			VulkanScene::ReadbackWhenReady(vt.HDR, 8, [path = m_CaptureView](std::vector<uint8_t>&& pixels, uint32_t w, uint32_t h) {
				std::ofstream out(path, std::ios::binary);
				out.write("PTIM", 4);
				out.write(reinterpret_cast<const char*>(&w), 4);
				out.write(reinterpret_cast<const char*>(&h), 4);
				out.write(reinterpret_cast<const char*>(pixels.data()), static_cast<std::streamsize>(pixels.size()));
			});
			m_CaptureView.clear();
		}
		// Entity under the mouse and inside a box selection (read when this slot comes back)
		if (mainView) RequestPicks(cmd, vt, fr, view, picks);
		vt.Output->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		vt.Entity->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		vt.Depth->Transition(cmd, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);
		timer.Mark(cmd, RasterPass::Composite);
		timer.End();
		FrameProfiler::End();
		if (view.Draw2D) m_2DBatches.clear();

		// Free geometry that is gone, or that nobody drew for a while
		r.Meshes.EvictGone();
		if ((r.FrameCounter & (kMeshEvictionPeriod - 1)) == 0) r.Meshes.EvictUnused(r.FrameCounter, kMeshMaxAge);
		tracer.ForgetMeshes(r.Meshes.TakeFreed());
		stats.CpuMs = std::chrono::duration<float, std::milli>(std::chrono::high_resolution_clock::now() - t0).count();
		if (mainView) { stats.ClusteredMeshes = r.Meshes.CountClustered(); m_Stats = stats; }
	}

	// ============================================================================
	// OFFSCREEN PREVIEWS
	// ============================================================================

	bool VulkanSceneRenderer::RenderPreview(Scene& scene, const VulkanRenderView& view, Texture2D& target) {
		auto& ctx = VulkanContext::Get();
		if (!ctx.IsFrameActive() || view.Width == 0 || view.Height == 0) return false;
		// Free preview slots of this frame
		static uint64_t s_Frame = ~0ull;
		static uint32_t s_Used = 0;
		if (s_Frame != ctx.GetFrameNumber()) { s_Frame = ctx.GetFrameNumber(); s_Used = 0; }
		if (s_Used >= kPreviewSlots) return false;

		VulkanRenderView v = view;
		v.ViewID = kPreviewFirstView + s_Used++;
		v.DrawGrid = false;
		v.Draw2D = false;
		v.DrawOverlays2D = false;
		v.PickX = v.PickY = -1;
		v.Selected.clear();
		Render(scene, v);

		SceneResources& r = Resources();
		if (r.Failed) return false;
		ViewTargets& vt = r.Views[v.ViewID];
		VulkanTexture2D* dst = dynamic_cast<VulkanTexture2D*>(target.GetRHITexture());
		if (!vt.Output || !dst || !dst->GetImage()) return false;
		CopyImage(ctx.GetCommandBuffer(), *vt.Output, *dst, std::min(v.Width, target.GetWidth()), std::min(v.Height, target.GetHeight()));
		return true;
	}

	VulkanSceneRenderer::FrameImages VulkanSceneRenderer::GetFrameImages(uint32_t viewID) const {
		FrameImages images;
		if (viewID >= kMaxViews) return images;
		const ViewTargets& vt = Resources().Views[viewID];
		if (!vt.Output || !vt.Depth || !vt.Velocity) return images;
		images.Color = vt.Output.get();
		images.Depth = vt.Depth.get();
		images.Motion = vt.Velocity.get();
		images.PathTraced = vt.PathTraced;
		return images;
	}

	Ref<Texture2D> VulkanSceneRenderer::SnapshotOutput(uint32_t viewID) {
		if (!VulkanContext::Get().IsFrameActive() || viewID >= kMaxViews) return nullptr;
		ViewTargets& vt = Resources().Views[viewID];
		if (!vt.Output || vt.OutputWidth == 0 || vt.OutputHeight == 0) return nullptr;
		return CopyToNewTexture(*vt.Output, vt.OutputWidth, vt.OutputHeight);
	}

	void VulkanSceneRenderer::ReadbackWhenReady(const Ref<Texture2D>& texture, std::function<void(std::vector<uint8_t>&&, uint32_t, uint32_t)> done) {
		VulkanScene::ReadbackWhenReady(texture, std::move(done));
	}

	// ============================================================================
	// MATERIAL NODE PREVIEWS
	// ============================================================================

	uint32_t VulkanSceneRenderer::RenderNodePreviews(const void* owner, const std::string& code, uint64_t codeHash, const std::vector<glm::vec4>& params,
		const std::vector<Ref<Texture2D>>& textures, uint32_t count, uint32_t cols, uint32_t tile) {
		if (!VulkanContext::Get().IsFrameActive() || count == 0 || cols == 0 || tile == 0) return 0;
		if (!EnsureResources()) return 0;
		return NodePreviewRenderer::Get().Render(Resources(), owner, code, codeHash, params, textures, count, cols, tile);
	}

	void VulkanSceneRenderer::ReleaseNodePreviews(const void* owner) { NodePreviewRenderer::Get().Release(owner); }

	bool VulkanSceneRenderer::ReadNodePreviews(const void* owner, std::function<void(std::vector<uint8_t>&&, uint32_t, uint32_t)> done) {
		VulkanTexture2D* atlas = NodePreviewRenderer::Get().GetAtlas(owner);
		if (!atlas || !VulkanContext::Get().IsFrameActive()) return false;
		Ref<Texture2D> copy = CopyToNewTexture(*atlas, atlas->GetWidth(), atlas->GetHeight());
		if (!copy) return false;
		VulkanScene::ReadbackWhenReady(copy, std::move(done));
		return true;
	}

	// ============================================================================
	// RENDERER2D CAPTURE, EXPERIMENTS
	// ============================================================================

	void VulkanSceneRenderer::Submit2D(Vulkan2DBatch&& batch) {
		if (batch.QuadCount || batch.CircleCount || batch.LineVertexCount || batch.TextCount) m_2DBatches.push_back(std::move(batch));
	}

	void VulkanSceneRenderer::Clear2D() { m_2DBatches.clear(); }

	void VulkanSceneRenderer::ResetPathTracer() { VulkanPathTracer::Get().ResetAll(); }
	static_assert(VulkanSceneRenderer::Statistics::kPassGroups == kRasterPassCount, "Statistics::PassMs has one entry per RasterPass");
	const char* VulkanSceneRenderer::PassName(uint32_t group) { return group < kRasterPassCount ? RasterPassName(static_cast<RasterPass>(group)) : ""; }

	void VulkanSceneRenderer::CapturePathTracer(const std::string& path) { VulkanPathTracer::Get().CaptureNext(path); }

}
