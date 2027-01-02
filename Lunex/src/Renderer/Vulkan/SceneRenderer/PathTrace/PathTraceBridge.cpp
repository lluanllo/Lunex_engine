#include "stpch.h"
#include "PathTraceBridge.h"

#include "Renderer/Vulkan/SceneRenderer/Resources/GpuMeshCache.h"
#include "Renderer/Vulkan/SceneRenderer/Resources/ViewTargets.h"
#include "Renderer/Vulkan/SceneRenderer/Resources/EnvironmentTexture.h"
#include "Renderer/Vulkan/SceneRenderer/Resources/SceneResources.h"
#include "Renderer/PostProcess/PostProcessRenderer.h"
#include "Renderer/VolumeMedium.h"
#include "Resources/Mesh/Model.h"
#include "Renderer/Vulkan/GpuVertex.h"

#include <algorithm>
#include <cstring>
#include <iterator>

namespace Lunex::VulkanScene {

	namespace {
		// Albedo maps with an alpha channel make the classic material cut out / translucent
		bool HasAlpha(RHI::TextureFormat format) {
			return format == RHI::TextureFormat::RGBA8 || format == RHI::TextureFormat::SRGBA8 || format == RHI::TextureFormat::BC3 ||
				format == RHI::TextureFormat::BC3_SRGB || format == RHI::TextureFormat::BC7 || format == RHI::TextureFormat::BC7_SRGB;
		}
	}

	void SetTraceMaterial(PathTraceItem& t, const GraphBinding& gb, int material, const std::vector<VulkanTexture2D*>* classicTextures) {
		if (gb.Compiled) {
			t.Graph = gb.Compiled;
			t.ParamsOffset = gb.ParamsOffset;
			t.ParamsSize = gb.ParamsSize;
			for (int i = 0; i < MaterialGraph::kMaxGraphTextures && i < 12; i++) t.Textures[i] = gb.Tex[i];
			return;
		}
		t.Material = material;
		if (classicTextures)
			for (size_t i = 0; i < classicTextures->size() && i < 12; i++) t.Textures[i] = (*classicTextures)[i];
	}

	PathTraceItem MakeTraceItem(const Mesh& mesh, const GPUMesh& g, const DrawItem& d, uint32_t subKey, uint32_t boneCount,
		const GraphBinding& gb, int material, const SceneFrameData& data, const std::vector<VulkanTexture2D*>* classicTextures, const RayVoxels::Made* voxels) {
		PathTraceItem t;
		t.Source = &mesh;
		t.MeshKey = t.Of = g.Key;
		t.Vertices = g.Vertices.Handle;
		t.Indices = g.Indices.Handle;
		t.VertexCount = static_cast<uint32_t>(g.VertexCount);
		t.IndexCount = g.IndexCount;
		if (g.IndexVersion != 0) {
			// Rewritten on the CPU: last frame's vertices for motion
			t.Dynamic = true;
			t.Version = mesh.GetVertexVersion();
			const uint32_t other = (VulkanContext::Get().GetFrameIndex() + 1) % kFramesInFlight;
			if (g.Dynamic[other].Handle && g.Dynamic[other].Size >= g.VertexCount * sizeof(GpuVertex) && g.DynamicVersion[other] != 0) t.PrevVertices = g.Dynamic[other].Handle;
		}
		t.Model = d.Model;
		t.Entity = d.Entity;
		t.SubKey = subKey;
		t.Skinned = d.Skinned;
		t.Bones = d.Skinned ? g.Bones.Handle : VK_NULL_HANDLE;
		t.BoneOffset = static_cast<uint32_t>(d.BoneOffset);
		t.BoneCount = boneCount;
		t.Wind = d.PrevBones;
		SetTraceMaterial(t, gb, material, classicTextures);
		bool glows = false;
		if (gb.Compiled) glows = gb.Compiled->Emissive;
		else {
			const GPUMaterial& gm = data.Materials[material];
			t.ClassicAlpha = gm.Albedo.a < 0.999f;
			if (t.Textures[0]) t.ClassicAlpha |= HasAlpha(t.Textures[0]->GetFormat());
			glows = gm.Emission.r + gm.Emission.g + gm.Emission.b > 0.0f;
		}
		t.Glows = glows;
		if (glows) if (auto it = data.UniformEmissionOf.find(d.Entity); it != data.UniformEmissionOf.end()) { t.EmissionColor = it->second; t.UniformEmission = true; }
		if (glows) if (auto it = data.RadianceOf.find(d.Entity); it != data.RadianceOf.end()) t.Radiance = it->second;
		if (glows && !t.UniformEmission) t.Emission = gb.Emission;
		// (not what is known by the numbers of its triangles: lights, cut-outs with their opacity in the structure)
		const bool wholeOnly = glows || (gb.Compiled && gb.Compiled->AlphaByUV);
		if (!wholeOnly && !t.Dynamic && g.Lods.Count > 0 && g.LodIndices.Handle) {
			t.Lods = g.Lods.Level;
			t.LodCount = g.Lods.Count;
			t.LodIndices = g.LodIndices.Handle;
			t.Lod = d.Lod;
		}
		if (voxels && !glows) {
			t.Voxels = true;
			t.MeshKey = voxels->Key;
			t.Vertices = voxels->Vertices.Handle;
			t.Indices = voxels->Indices.Handle;
			t.VertexCount = t.IndexCount = voxels->Count;
			t.LodCount = 0;
			t.Lod = -1;
		}
		return t;
	}

	PathTraceInput MakeTraceInput(const VulkanRenderView& view, const SceneFrameData& data, uint32_t lightCount, const FrameResources& frame,
		const FrameUBO& ubo, const EnvironmentTexture& environment) {
		const PostProcessConfig& settings = PostProcessRenderer::ForView();
		PathTraceInput in;
		in.View = view.ViewID;
		in.Width = view.Width;
		in.Height = view.Height;
		in.ViewMatrix = view.View;
		in.Projection = view.Projection;
		in.CameraPosition = view.CameraPosition;
		in.DrawSky = view.DrawSky;
		in.Background = view.Background;
		if (view.PostProcess) in.Medium = WorldVolume::Get();   // previews: clear air, as in the raster
		const LocalVolumes& volumes = Resources().Volumes;
		in.VolumeCount = static_cast<uint32_t>(data.Volumes.size());
		in.Volumes = frame.Volumes.Buf.Handle;
		in.VolumesSize = data.VolumeBytes.size();
		in.VolumeMajorants = volumes.GetMajorants();
		in.VolumeAtlas = volumes.GetAtlasView();
		in.VolumeSampler = volumes.GetSampler();
		const CloudLayer& clouds = Resources().Clouds;
		in.CloudMap = ubo.CloudMap; in.CloudSun = ubo.CloudSun; in.CloudInfo = ubo.CloudInfo;
		in.CloudShadow = clouds.GetShadowView();
		in.CloudDome = clouds.GetDomeView();
		in.SmokeMap = ubo.SmokeMap; in.SmokeInfo = ubo.SmokeInfo;
		in.SmokeShadow = Resources().Smoke.GetView();
		if (view.ViewID < kPreviewFirstView) {
			TracedGas gas = Resources().Gas.GetTraced(data.Gas);
			in.GasCount = static_cast<uint32_t>(gas.Domains.size());
			in.GasData.resize(gas.Domains.size() * sizeof(GPUTracedGas));
			if (in.GasCount > 0) std::memcpy(in.GasData.data(), gas.Domains.data(), in.GasData.size());
			in.GasImages = std::move(gas.Images);
			in.GasState = gas.State;
		}
		in.LensRadius = view.LensRadius;
		in.FocusDistance = view.LensFocus;
		in.Blades = view.LensBlades;
		in.Items = &data.Traced;
		in.Decals = &data.TracedDecals;
		in.Lights = frame.Lights.Buf.Handle;
		in.Materials = frame.Materials.Buf.Handle;
		in.GraphParams = frame.GraphParams.Buf.Handle;
		in.Bones = frame.Bones.Buf.Handle;
		in.GraphParamsData = data.GraphParams.data();
		in.GraphParamsSize = data.GraphParams.size();
		in.LightsData = data.Lights.data();
		in.LightsSize = data.Lights.size() * sizeof(GPULight);
		in.MaterialsData = data.Materials.data();
		in.MaterialsSize = data.Materials.size() * sizeof(GPUMaterial);
		in.BonesData = data.Bones.data();
		in.BonesSize = data.Bones.size() * sizeof(glm::mat4);
		in.PunctualCount = data.PunctualCount;
		in.LightCount = lightCount;
		in.Environment = environment.GetTexture();
		in.EnvIntensity = ubo.EnvParams.x;
		in.EnvRotation = ubo.EnvParams.y;
		in.EnvMips = environment.GetMipCount();
		in.EmissiveLighting = settings.EmissiveLighting;
		in.EmissiveIntensity = settings.EmissiveLightIntensity;
		return in;
	}

	bool TraceView(VkCommandBuffer cmd, VulkanPathTracer& tracer, const VulkanRenderView& view, const SceneFrameData& data,
		uint32_t lightCount, const FrameResources& frame, const FrameUBO& ubo, const EnvironmentTexture& environment, const ReflectionTraceRequest& reflections) {
		return tracer.Render(cmd, MakeTraceInput(view, data, lightCount, frame, ubo, environment), reflections);
	}

	void CopyPathTracerStatistics(const VulkanPathTracer::Statistics& ts, VulkanSceneRenderer::Statistics& stats) {
		stats.Meshes = ts.Instances;
		stats.Triangles = ts.Triangles;
		stats.PathSamples = ts.Samples;
		stats.PathCompiling = ts.Compiling;
		stats.PathTraced = true;
		stats.Path = { ts.BlasMs, ts.TlasMs, ts.TraceMs, ts.CacheMs, ts.CausticsMs, ts.TemporalMs, ts.AtrousMs, ts.ResolveMs, ts.RadianceRays, ts.ShadowRays,
			ts.SubsurfaceRays, ts.Callables, ts.Paths, ts.Bounces, ts.SavedRays, { ts.ProbeMs[0], ts.ProbeMs[1], ts.ProbeMs[2] }, ts.Arm, ts.Switches, ts.Rebuilds };
		for (int i = 0; i < 9; i++) stats.Path.Stage[i] = ts.StageMs[i];
		for (int i = 0; i < 12; i++) stats.Path.Filter[i] = ts.FilterMs[i];
		stats.Path.Batches = ts.Batches;
		stats.Path.MoreSamples = ts.MoreSamples;
		std::copy(std::begin(ts.Ticks), std::end(ts.Ticks), std::begin(stats.Path.Ticks));
		stats.Path.PathMB = static_cast<float>(ts.PathBytes) / 1048576.0f;
		stats.Path.StructureMB = static_cast<float>(ts.BlasBytes) / 1048576.0f;
		stats.Path.Triangles = ts.Triangles;
		uint64_t used = 0, budget = 0;
		VulkanContext::Get().GetVideoMemory(used, budget);
		stats.Path.VideoMB = static_cast<float>(used) / 1048576.0f;
		stats.Path.BudgetMB = static_cast<float>(budget) / 1048576.0f;
	}

}
