#pragma once

/**
 * @file TraceGpuTypes.h
 * @brief What the path tracer's shaders read (scalar layouts, see lib/common.glsl in
 * assets/shaders/vulkan/pathtracer), the images of a view and the fixed sizes and budgets.
 */

#include <glm/glm.hpp>

#include <cstdint>

#include <vulkan/vulkan.h>

namespace Lunex::PathTrace {

	// ---- GPU layouts ----
	struct GPUInstance {
		glm::mat4 Model, ModelInv, PrevModel;
		VkDeviceAddress Vertices, Indices, PrevVertices, Params, Cdf;
		int Material, Entity, Light, Group;
		uint32_t Tex[12];
		float Identity, Pad;
	};
	static_assert(sizeof(GPUInstance) == 304 && sizeof(GPUInstance) % 16 == 0);

	struct GPUEmissive { int Instance; uint32_t Triangles; float Cdf, Prob, Radiance; glm::vec3 Color; float Uniform; uint32_t Trail; };
	struct GPULightNode { glm::vec4 Sphere; float Power; int Child; };

	struct GPUFrame {
		glm::mat4 View, Proj, ViewProj, InvViewProj, PrevViewProj;
		glm::vec4 CamPos, CamRight, CamUp, CamForward, PrevCamPos;
		glm::vec4 Env, EnvDist;
		glm::ivec4 Counts, Quality;
		glm::vec4 Params, Size, Jitter, Background;
		glm::ivec4 Accum;
		glm::vec4 PixelCone;
		glm::vec4 Ray0, RayDX, RayDY, PrevRay0, PrevRayDX, PrevRayDY;
		glm::vec4 Filter, Cache, Out, Caustic, Caustic2, Adapt, Adapt2, Adapt3;
		glm::vec4 VolScatter, VolAbsorb, VolEmission, VolHeight;   // air of the scene (lib/common.glsl)
		glm::vec4 CloudMap, CloudSun, CloudInfo;
		glm::mat4 SmokeMap;
		glm::vec4 SmokeInfo;
	};
	struct GPUCausticPair { glm::vec4 Sphere; glm::ivec4 Ids; glm::vec4 Pick; };
	struct LightRecord { glm::vec4 PosRange, DirType, Color, Cone, Axis; };   // of the lights buffer
	constexpr int kFlagTintedShadows = 1, kFlagNoEmissiveLight = 2;
	constexpr int kFlagGuideNoNormal = 1 << 23, kFlagGuideNoAlbedo = 1 << 24;   // denoiser guides (lib/common.glsl)

	// Push constants of the compute passes (filter, composition, probes)
	struct ComputePush { glm::ivec4 A; glm::vec4 B; };

	// ---- Images of a view (storage images, binding 8; sampled, binding 9) ----
	enum Image { Diff, Spec, Emit, DAlb, SAlb, Guide0, Guide1, Motion, DHist0, DHist1, SHist0, SHist1, Mom0, Mom1, DFil0, DFil1, SFil0, SFil1, Accum, Taa0, Taa1, Out, Aux, Stat0, Stat1, FastD0, FastD1, FastS0, FastS1, ChangeD, ChangeS, Comp, Sun, SunH0, SunH1, SunF, FilterGuide0, FilterGuide1, Change, Book0, Book1, ImageCount };
	constexpr uint32_t kImageSlots = 44;
	// What DLSS ray reconstruction reads, in images of the Lunex filter: one or the other denoises a frame (IMG_RR_*, lib/common.glsl)
	constexpr Image RrColor = Comp, RrDiffuseAlbedo = DFil0, RrSpecularAlbedo = SFil0, RrNormals = DFil1, RrDepth = FilterGuide0;

	// ---- Sizes ----
	constexpr uint32_t kGasImages = 24;                     // of 8 gas domains (lib/gas.glsl)
	constexpr uint32_t kMaxTextures = 4096;
	constexpr uint32_t kMaxViews = 2;
	constexpr uint32_t kPayloadSize = 128;
	constexpr uint32_t kBaseGroups = 20;                    // raygens and misses of the base library (see RayTracingLibraries)

	// ---- Timestamps ----
	constexpr uint32_t kStageTimes = 13;                    // split paths: their start, then nine per batch
	constexpr uint32_t kStages = 9, kFilterTimes = kStageTimes + 1 + 16 * kStages, kTimes = kFilterTimes + 10;   // start, then the end of every pass (9...: traversal probes)
	constexpr uint32_t kCounters = 192;                     // (128...: how many things the split passes made)

	// ---- Budgets ----
	constexpr uint32_t kCacheEntries = 1u << 20;
	// Measured (36 dancing characters, RTX 4070 Laptop): a build costs so much, and a frame on an updated structure
	// this much at most when the bones are as far apart as the mesh is big
	constexpr float kBuildMsPerTriangle = 1.0e-5f, kDebtPerFrame = 8.0e-4f;
	constexpr uint32_t kPhotonCells = 1u << 18;
	constexpr double kPathBudget = 224.0 * 1048576.0;       // bytes, of what the paths that go on take
	constexpr uint32_t kOneThreads = 65536;                 // of the general path, when each is a sample

}
