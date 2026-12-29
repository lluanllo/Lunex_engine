#pragma once

/**
 * @file SceneGpuTypes.h
 * @brief What the scene renderer's shaders read (the layouts match the GLSL under
 * assets/shaders/vulkan/raster) and the fixed sizes and formats of its images.
 */

#include "RHI/Vulkan/VulkanContext.h"

#include <glm/glm.hpp>

#include <cstdint>

namespace Lunex::VulkanScene {

	using namespace RHI::Vk;

	// ---- Sizes ----
	constexpr int kSunCascades = 4;      // at most: an atlas of 2 x 2
	constexpr int kProbeCascades = 3;   // nested light probe grids (Lighting/ProbeVolume)
	constexpr uint32_t kLocalShadowSize = 4096;   // at most (less in a low quality level); split in tiles depending on the number of lights
	constexpr uint32_t kPreviewFirstView = 2;     // 0 = viewport, 1 = camera preview
	constexpr uint32_t kPreviewSlots = 12;        // offscreen previews per frame
	constexpr uint32_t kMaxViews = kPreviewFirstView + kPreviewSlots;
	constexpr uint32_t kMaterialTextures = 16;
	constexpr uint32_t kMaxQuads2D = 20000;

	// ---- Formats ----
	constexpr VkFormat kHDRFormat = VK_FORMAT_R16G16B16A16_SFLOAT;
	constexpr VkFormat kLDRFormat = VK_FORMAT_R8G8B8A8_UNORM;
	constexpr VkFormat kEntityFormat = VK_FORMAT_R32_SINT;
	constexpr VkFormat kDepthFormat = VK_FORMAT_D32_SFLOAT;
	constexpr VkFormat kLobesFormat = VK_FORMAT_R32G32B32A32_SINT;   // G-buffer extra lobes (packed)
	constexpr VkFormat kVelocityFormat = VK_FORMAT_R16G16_SFLOAT;    // G-buffer motion vectors (screen uv)
	constexpr VkFormat kOcclusionFormat = VK_FORMAT_R16_SFLOAT;      // screen-space ambient occlusion (1 = open)

	// ---- Shader data ----
	struct FrameUBO {
		glm::mat4 View, Proj, ViewProj, InvViewProj;
		glm::vec4 CamPos;
		glm::vec4 EnvParams;
		glm::ivec4 Counts;
		glm::mat4 SunCascades[kSunCascades];   // light clip space of each cascade of the sun (raster/lib/shadows.glsl)
		glm::vec4 CascadeFar;                  // view depth where each ends
		glm::vec4 CascadeTexel;                // world size of a texel of each
		glm::vec4 CascadeDepth;                // world depth of each (shadow map 0..1)
		glm::vec4 ShadowParams;                // x cascades (0 = no sun shadow), y atlas texel (uv), z strength, w tan of the sun's angular radius
		glm::vec4 OutlineColor;
		glm::vec4 Viewport;
		glm::vec4 Time;
		glm::mat4 PrevViewProj;   // last frame's camera (motion vectors)
		glm::vec4 Jitter{ 0.0f }; // xy: sub-pixel offset of the meshes, clip space (temporal anti-aliasing); z: mip bias of the materials
		// World volume (raster/lib/fog_grid.glsl): scattering rgb + anisotropy, absorption rgb + enabled,
		// emission rgb + distance, height / falloff
		glm::vec4 VolScatter{ 0.0f }, VolAbsorb{ 0.0f }, VolEmission{ 0.0f }, VolHeight{ 0.0f };
		// Diffuse light of the environment: IrradianceSH coefficients (rgb), raster/lib/shading.glsl EnvIrradiance
		glm::vec4 EnvSH[9]{};
		glm::vec4 ContactShadow{ 0.0f };   // x length (world, 0 = off), y thickness, z strength, w 1 = thin things are thin
		// Lights per cluster of the view (Renderer/Lighting/LightClusters): cols, rows, slices, 1 = in use; near, slices / log(far / near)
		glm::vec4 Clusters{ 0.0f }, ClusterDepth{ 0.0f };
		// Light probes around the camera (Lighting/ProbeVolume, raster/lib/probes.glsl): probes per axis + 1 = in use;
		// first cell of each cascade's grid + its spacing; tiles per atlas row, normal bias, view bias (in spacings)
		glm::vec4 ProbeGrid{ 0.0f };
		glm::vec4 ProbeOrigin[kProbeCascades]{};
		glm::vec4 ProbeParams{ 0.0f };
		// Caustics (Lighting/TracedLight, raster/lib/caustics.glsl): x 1 = the photon map is bound
		glm::vec4 Caustics{ 0.0f };
		// Shadow of the clouds (Volumes/CloudLayer): center xz, 1 / size, base; toward the sun, strength; light, top, 1 = the map of them all around is filled
		glm::vec4 CloudMap{ 0.0f }, CloudSun{ 0.0f }, CloudInfo{ 0.0f };
		// Shadow of the smoke (Volumes/SmokeShadowMap): world to its map; light, 1 = in use, thinnest smoke
		glm::mat4 SmokeMap{ 1.0f };
		glm::vec4 SmokeInfo{ 0.0f };
		// Lightning in the clouds (Sky/Lightning): its light now, 1 = there is one (it may be about to begin); where; the end of its bolt, seed (below 0: no bolt)
		glm::vec4 Flash{ 0.0f }, FlashAt{ 0.0f }, FlashFoot{ 0.0f, 0.0f, 0.0f, -1.0f };
		glm::vec4 CloudPainted{ 0.0f };    // the painted map of the clouds: center xz, 1 / size, 1 = there is one
	};

	struct GPULight { glm::vec4 PosRange, DirType, Color, Cone, Axis{ 0.0f }; };   // Cone.z: first local shadow tile (-1 none)
	struct GPULocalShadow { glm::mat4 VP; glm::vec4 Rect; };

	// Local volumes (shared/local_volumes.glsl): the buffer holds a header, the majorants (the bake writes its own
	// copy), kMaxVolumes volumes, then two vec4 per particle of the particle volumes
	constexpr int kMaxVolumes = 8;
	constexpr uint32_t kVolumeBrick = 64;   // voxels per side of each volume's brick of the atlas
	constexpr uint32_t kMaxVolumeParticles = 8192;
	struct GPUVolume {
		glm::mat4 WorldToLocal{ 1.0f };   // into the brick's [-1, 1] cube
		glm::mat4 LocalToWorld{ 1.0f };
		glm::vec4 BoundsMin{ 0.0f };      // world box; w shape: 0 box, 1 sphere, 2 particles
		glm::vec4 BoundsMax{ 0.0f };      // w edge softness
		glm::vec4 Scatter{ 0.0f };        // rgb color of the scattered light, w density
		glm::vec4 Emission{ 0.0f };       // rgb light per unit of density, w 1 = in the particles' color
		glm::vec4 Noise{ 0.0f };          // xyz drift, w features per unit (0 = none)
		glm::vec4 Params{ 0.0f };         // x noise strength, y anisotropy, z seed
		glm::ivec4 Particles{ 0 };        // x first, y count
	};
	struct GPUVolumeHeader { glm::ivec4 Count{ 0 }; uint32_t Majorant[kMaxVolumes] = {}; };
	static_assert(sizeof(GPUVolumeHeader) == 48 && sizeof(GPUVolume) == 240, "std430 layout of shared/local_volumes.glsl");

	// An emitter of GPU particles (raster/particles/common.glsl, where each value is explained)
	struct GPUEmitter {
		enum Flag { kGround = 1, kScene = 2, kLit = 4, kAdditive = 8, kTexture = 16, kProgram = 32, kTrail = 64, kMesh = 128, kFields = 256 };
		glm::mat4 World{ 1.0f }, PrevWorld{ 1.0f }, Inverse{ 1.0f };
		glm::vec4 StartColor{ 1.0f }, MidColor{ 1.0f }, EndColor{ 1.0f };
		glm::vec4 Life{ 0.0f }, Size{ 0.0f }, Look{ 0.0f }, Spin{ 0.0f }, Shape{ 0.0f }, Box{ 0.0f }, Forces{ 0.0f }, Turbulence{ 0.0f }, Sheet{ 0.0f }, Time{ 0.0f };
		glm::ivec4 Ring{ 0 }, Flags{ 0 }, Trail{ 0 };
		glm::mat4 ToGas{ 1.0f };
		glm::vec4 Gas{ 0.0f }, GasPull{ 0.0f };
	};
	static_assert(sizeof(GPUEmitter) == 544, "std430 layout of raster/particles/common.glsl");
	constexpr size_t kMaxEmitters = 64;   // of GPU particles, in a view
	constexpr uint32_t kMaxWaters = 16;   // lakes, rivers and jets, in a view

	struct GPUMaterial {
		glm::vec4 Albedo;
		glm::vec4 Emission;    // rgb emission, w roughness multiplier
		glm::vec4 Params;      // metallic, roughness, normal strength, specular
		glm::ivec4 Maps;       // albedo, normal, metallic, roughness
		glm::ivec4 Maps2;      // ao, emission, layered, layered flags | channels
		glm::vec4 UV;          // tiling xy, offset zw
		glm::vec4 Subsurface;  // rgb scatter color, w = metallic multiplier
		glm::vec4 Extra;       // x = subsurface amount
	};

	// A decal (raster/lib/decal.glsl, where each value is explained)
	struct GPUDecal { glm::mat4 World, Inverse; glm::vec4 Tint, Fade; glm::ivec4 Ids; };
	static_assert(sizeof(GPUDecal) == 176, "std430 layout of raster/lib/decal.glsl");

	// One object of a frame's draws (raster/lib/common.glsl). Ids: entity, bone offset, then PrevModel and
	// PrevBones as in PushData. The mesh passes find theirs through the draw list: gl_InstanceIndex -> index here
	struct GPUInstance { glm::mat4 Model; glm::ivec4 Ids; };
	static_assert(sizeof(GPUInstance) == 80, "std430 layout of raster/lib/common.glsl");

	// PrevModel: last frame's model matrix in the bones buffer (-1 = did not move)
	// PrevBones: last frame's skinning matrices in the bones buffer (-1 = same as this frame)
	struct PushData { glm::mat4 Model; int Material = 0; int Entity = -1; int BoneOffset = 0; int Skinned = 0; int PrevModel = -1; int PrevBones = -1; int Pad[2] = {}; };
	struct PostPush { glm::vec4 A, B, C; glm::ivec4 Flags; };
	// The tone mapping: with the colour grading after it (ColorGrade)
	struct PostGradePush { PostPush P; glm::vec4 White, Shadows, Mids, Highlights; };
	// Screen-space GI: last frame's view-projection. Motion blur: this frame's clip space to last frame's
	struct PostMatrixPush { PostPush P; glm::mat4 Matrix; };

}
