#pragma once

/**
 * @file VulkanPathTracer.h
 * @brief Hardware path tracer of the Vulkan backend (Render Engine > Lunex Path Tracer).
 *
 * The scene renderer gathers the frame (lights, meshes, materials) exactly like for the raster
 * engine and hands it over:
 *  - BVH: one bottom level structure per mesh (compacted), refitted every frame for skinned and
 *    cloth meshes; one top level structure per view and frame
 *  - every node graph is a hit group of the ray tracing pipeline: the same generated GLSL as in the
 *    raster engine, with derivatives, textures and ray data emulated. Groups compile in the
 *    background and are linked as pipeline libraries, so editing a material never stalls the editor
 *  - unidirectional paths with next event estimation (punctual lights, emissive triangles, HDRI) and
 *    multiple importance sampling; GGX / coat / sheen / glass / subsurface random walk / volumes
 *  - real time: spatiotemporal variance-guided filter + TAA; still image: progressive accumulation
 *
 * The result (HDR color + emitted fraction, depth, entity) goes back to the view's attachments and
 * the usual post-processing follows.
 *
 * Implementation: Renderer/Vulkan/PathTracer (TracerState.h holds what lives between frames, one
 * collaborator per concern; Stages/TraceStages.h lists the stages of a frame in order).
 */

#include "Renderer/Lod/MeshLods.h"
#include "Core/Core.h"
#include "RHI/Vulkan/VulkanTexture.h"
#include "Renderer/Pipeline/PathTracerConfig.h"
#include "Renderer/VolumeMedium.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace Lunex {

	struct EmissionMap;

	class Mesh;
	namespace MaterialGraph { struct CompiledGraph; }
	namespace PathTrace { struct EnvironmentTables; }

	// One mesh of the scene
	// SubKey of mesh particles: from here on. Their entity repeats, unlike the submeshes of a mesh
	constexpr uint32_t kParticleSubKey = 0x10000u;

	struct PathTraceItem {
		const Mesh* Source = nullptr;
		uint64_t MeshKey = 0;                 // unique per GPU mesh
		uint64_t Of = 0;                      // that of the whole mesh, when this is a level of its voxels (else the same)
		bool Voxels = false;                  // loose triangles for the voxels of foliage: no holes in them, and still
		VkBuffer Vertices = VK_NULL_HANDLE, Indices = VK_NULL_HANDLE, Bones = VK_NULL_HANDLE;
		VkBuffer PrevVertices = VK_NULL_HANDLE;   // meshes rewritten on the CPU: last frame
		uint32_t VertexCount = 0, IndexCount = 0;
		// Levels of detail of the mesh over the same vertices (LodIndices), and the one this view may trace (-1: whole).
		// They are of the GPU mesh, that lives for the whole frame
		const MeshLods::Level* Lods = nullptr;
		int LodCount = 0, Lod = -1;
		VkBuffer LodIndices = VK_NULL_HANDLE;
		bool Dynamic = false;
		uint64_t Version = 0;                 // of the vertices (dynamic meshes)
		glm::mat4 Model{ 1.0f };
		int Entity = -1;
		uint32_t SubKey = 0;                  // submesh: entity + submesh identify the instance over frames
		bool Skinned = false;
		uint32_t BoneOffset = 0, BoneCount = 0;
		int Wind = -1;                        // a plant: its record of the wind (shared/nature_wind.glsl), in the matrices of the bones
		// Material: a node graph, or a classic one (index in the materials buffer)
		const MaterialGraph::CompiledGraph* Graph = nullptr;
		uint32_t ParamsOffset = 0, ParamsSize = 0;
		int Material = 0;
		bool ClassicAlpha = false;
		RHI::Vk::VulkanTexture2D* Textures[12] = {};
		bool Glows = false;                   // the material may emit
		bool Moves = false;                   // some decals do not go on it (only known when there are such)
		glm::vec3 EmissionColor{ 0.0f };      // when it is the same everywhere
		bool UniformEmission = false;
		std::shared_ptr<const EmissionMap> Emission;   // otherwise, the bake of what it emits (null: not known, triangles by area)
		float Radiance = 0.0f;                // average emitted light (0 = not sampled as a light)
	};

	// A decal: a box over the surfaces, and of an item only its material (Graph, Params*, Material, Textures)
	struct PathTraceDecal {
		PathTraceItem Look;
		glm::mat4 World{ 1.0f };
		glm::vec4 Tint{ 1.0f }, Fade{ 0.0f };   // (as GPUDecal of the raster)
		int Entity = -1, Receiver = -1;
		bool OnlyStill = false;
	};

	struct PathTraceInput {
		uint32_t View = 0, Width = 1, Height = 1;
		glm::mat4 ViewMatrix{ 1.0f }, Projection{ 1.0f };
		glm::vec3 CameraPosition{ 0.0f };
		bool DrawSky = true;
		glm::vec4 Background{ 0.0f };
		VolumeMedium Medium;                  // the air between the surfaces (not enabled: clear)
		// Local volumes (shared/local_volumes.glsl): their list (host buffer), the majorants the raster's bake
		// wrote and the atlas of their media (always valid: a single voxel while there are none)
		uint32_t VolumeCount = 0;
		VkBuffer Volumes = VK_NULL_HANDLE, VolumeMajorants = VK_NULL_HANDLE;
		size_t VolumesSize = 0;
		VkImageView VolumeAtlas = VK_NULL_HANDLE;
		VkSampler VolumeSampler = VK_NULL_HANDLE;
		// Clouds of the sky: the constants of FrameUBO (all 0 = none), their shadow and what is seen of them all around
		glm::vec4 CloudMap{ 0.0f }, CloudSun{ 0.0f }, CloudInfo{ 0.0f };
		VkImageView CloudShadow = VK_NULL_HANDLE, CloudDome = VK_NULL_HANDLE;
		// Smoke: its shadow (constants of FrameUBO and its map), and the gas domains the paths cross: their data as the
		// shaders read it (lib/gas.glsl), three images of each one (GENERAL layout), and what tells that they moved
		glm::mat4 SmokeMap{ 1.0f };
		glm::vec4 SmokeInfo{ 0.0f };
		VkImageView SmokeShadow = VK_NULL_HANDLE;
		uint32_t GasCount = 0;
		std::vector<uint8_t> GasData;
		std::vector<VkImageView> GasImages;
		uint64_t GasState = 0;
		float Seconds = 0.0f;
		// Lens (radius 0 = pinhole)
		float LensRadius = 0.0f, FocusDistance = 10.0f;
		int Blades = 0;

		const std::vector<PathTraceItem>* Items = nullptr;
		const std::vector<PathTraceDecal>* Decals = nullptr;   // in the order they are painted
		// Buffers of the frame (shared with the raster engine)
		VkBuffer Lights = VK_NULL_HANDLE, Materials = VK_NULL_HANDLE, GraphParams = VK_NULL_HANDLE, Bones = VK_NULL_HANDLE;
		const uint8_t* GraphParamsData = nullptr;
		size_t GraphParamsSize = 0;
		const void* LightsData = nullptr;
		size_t LightsSize = 0;
		const void* MaterialsData = nullptr;
		size_t MaterialsSize = 0;
		const void* BonesData = nullptr;
		size_t BonesSize = 0;
		uint32_t PunctualCount = 0, LightCount = 0;

		RHI::Vk::VulkanTexture2D* Environment = nullptr;   // null = gradient sky
		float EnvIntensity = 1.0f, EnvRotation = 0.0f, EnvMips = 1.0f;
		bool EmissiveLighting = true;
		float EmissiveIntensity = 1.0f;
	};

	// Light probes of the raster engine: rays from every point, each followed as a full path
	struct ProbeTraceRequest {
		// ProbePointB of rt/probe.rgen: turn of the directions (mat4), ivec4(points, rays per point, frame, bounces), then a vec4 per point
		VkBuffer Points = VK_NULL_HANDLE;
		// A vec4 per ray (rgb light, w distance of the first surface: negative = back face, 1e5 = sky), point after point
		VkBuffer Rays = VK_NULL_HANDLE;
		uint32_t PointCount = 0, RaysPerPoint = 0;
	};

	// Reflections of the raster engine (shared/reflection_rays.glsl), a record for each of their pixels
	struct ReflectionTraceRequest {
		VkBuffer Rays = VK_NULL_HANDLE;   // ReflectRay
		VkBuffer Hits = VK_NULL_HANDLE;   // ReflectHit
	};

	// Light of the raster engine traced in one go (one scene build): light probes, caustic photons
	struct RasterLightRequest {
		ProbeTraceRequest Probes;
		// Photons for the objects the probes' paths found able to focus light (CausticMap)
		bool Caustics = false;
		// Traced later in the frame (TraceRasterReflections): the scene is made ready for them
		ReflectionTraceRequest Reflections;
	};

	// Caustic photons of the last TraceRasterLight, for raster/lib/caustics.glsl (the lookup of pathtracer/lib/caustics.glsl)
	struct CausticMap {
		VkBuffer Heads = VK_NULL_HANDLE;     // per hashed cell: first photon + 1, count; then the total, then a bit per block of 8^3 cells
		VkBuffer Photons = VK_NULL_HANDLE;   // 32 bytes each: position, power (half rgb), direction to the light, normal, next + 1
		VkBuffer Params = VK_NULL_HANDLE;    // vec4: radius, cells per unit, photons (radius 0: no photons this frame)
		bool IsValid() const { return Heads && Photons && Params; }
	};

	class VulkanPathTracer {
	public:
		static VulkanPathTracer& Get();
		// Vulkan backend running on a GPU with hardware ray tracing
		static bool IsSupported();

		// Starts compiling on first use. False until the pipeline can draw and has the materials of the scene
		bool Prepare();
		// Started and still compiling (Prepare will succeed later)
		bool IsStarting() const;
		// It could draw, but not this scene yet: whoever draws meanwhile gives it the scene (RequestMaterials)
		bool WantsMaterials() const;
		void RequestMaterials(const std::vector<PathTraceItem>& items, const std::vector<PathTraceDecal>* decals = nullptr);
		uint32_t GetCompiling() const;   // materials
		// What the rays need of a mesh of a scene that is not shown yet (what does not move; nothing until it can trace)
		void PrepareMesh(VkCommandBuffer cmd, const PathTraceItem& item);
		// A mesh that waits to be shown is not forgotten
		void KeepMesh(uint64_t meshKey);
		// Those of these meshes are freed now (after the frames that use them)
		void ForgetMeshes(const std::vector<uint64_t>& meshKeys);
		// Luminance of the environment (w x h, equirectangular) for importance sampling
		void SetEnvironment(PathTrace::EnvironmentTables&& tables);

		// Traces the view. Afterwards: GetColor (HDR, alpha = emitted fraction) and GetAux (depth, entity bits)
		// (reflections: buffers for a TraceRasterReflections over its image, of what the raster draws there)
		bool Render(VkCommandBuffer cmd, const PathTraceInput& input, const ReflectionTraceRequest& reflections = {});
		// The light of a raster view with the scene of `input`: probes (rays ready for compute shaders after
		// it) and caustics (photon map ready for fragment shaders); false while it cannot (materials compiling)
		bool TraceRasterLight(VkCommandBuffer cmd, const PathTraceInput& input, const RasterLightRequest& request);
		// Follows the rays of the request's Reflections (width x height of them, written after TraceRasterLight), in the same frame; what
		// they find is ready for the caller's barrier. False when that trace did not happen
		bool TraceRasterReflections(VkCommandBuffer cmd, uint32_t width, uint32_t height);
		// The scene as the rays of this frame found it (after Render or TraceRasterLight), for other compute shaders:
		// shared/traced_scene.glsl. Null handles: nothing was traced
		struct TracedScene { VkAccelerationStructureKHR Top = VK_NULL_HANDLE; VkBuffer Instances = VK_NULL_HANDLE; };
		TracedScene GetTracedScene() const;
		// Where the next TraceRasterLight leaves its photons (descriptor sets are written before it; the
		// buffers stay until the photon count changes). Invalid until the tracer started
		CausticMap ReserveRasterCaustics();
		RHI::Vk::VulkanTexture2D* GetColor(uint32_t view);
		RHI::Vk::VulkanTexture2D* GetAux(uint32_t view);
		// Part of GetAux in use (the traced size)
		glm::vec2 GetTracedSize(uint32_t view) const;
		// The last image already has the lens blur
		bool LensResolved(uint32_t view) const;
		// Forgets every history: the next frames are the same on every run
		void ResetAll();
		// The next traced image (view 0, HDR before post-processing) goes to a file: "PTIM", width, height, RGBA half floats
		void CaptureNext(const std::string& path) { m_Capture = path; }
		void FinishCaptures(bool wait);   // frees what was written (wait: after it is)
		// The view was not path traced this frame
		void ResetView(uint32_t view);

		struct Statistics {
			uint32_t Samples = 0;            // accumulated
			uint32_t Instances = 0, Triangles = 0, Emissive = 0;
			uint32_t Materials = 0, Compiling = 0;
			uint32_t Blas = 0;
			uint64_t BlasBytes = 0;
			bool Reordering = false;
			int Arm = 0;                     // of the measured frame: 1 = with invocation reordering
			uint32_t Switches = 0, TlasSkipped = 0, RefinedTriangles = 0, Rebuilds = 0, Micromaps = 0;
			float StageMs[9] = {};           // split paths: visible surfaces, ways through glass, general path, samples of both, colored shadows, bounces, waves, what is left to shade, sum
			uint32_t Batches = 0;
			uint32_t Ticks[96] = {};    // LUNEX_PT_CLOCK: visible, first, next, rest, shade, bounce; see TADD
			float MoreSamples = 0.0f;   // per pixel, of the adaptive sampling
			float FilterMs[12] = {};         // detection, its sums, temporal, direct light, wavelet passes (6), composition, resolve
			uint64_t PathBytes = 0;          // records and queue of the split paths
			float ProbeMs[3] = {};           // traversal alone: camera, diffuse bounce, shadow rays (with TraversalProbe)
			// GPU time of every pass (ms)
			float BlasMs = 0.0f, TlasMs = 0.0f, TraceMs = 0.0f, CacheMs = 0.0f, CausticsMs = 0.0f, TemporalMs = 0.0f, AtrousMs = 0.0f, ResolveMs = 0.0f;
			// With CountRays
			uint64_t RadianceRays = 0, ShadowRays = 0, SubsurfaceRays = 0, Callables = 0, Paths = 0, Bounces = 0, SavedRays = 0;
		};
		const Statistics& GetStatistics() const { return m_Stats; }

		void Shutdown();

	private:
		VulkanPathTracer() = default;
		void KeepScene(const TracedScene& scene);
		struct Impl;
		Impl* m = nullptr;
		Statistics m_Stats;
		std::string m_Capture;
		TracedScene m_Scene;
		uint64_t m_SceneFrame = ~0ull;
	};

}
