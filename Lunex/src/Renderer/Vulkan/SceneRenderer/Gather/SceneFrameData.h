#pragma once

/**
 * @file SceneFrameData.h
 * @brief What one view draws this frame, gathered from the scene before anything is recorded:
 * lights, materials, bones, the draw lists (opaque, transparent, shadow casters) and, for path
 * traced views, the meshes handed to the path tracer.
 */

#include "Renderer/Vulkan/SceneRenderer/SceneGpuTypes.h"
#include "Renderer/Vulkan/SceneRenderer/Gas/GasTypes.h"
#include "Renderer/Vulkan/SceneRenderer/Volumes/CloudLayer.h"
#include "Renderer/Vulkan/VulkanPathTracer.h"
#include "Assets/Materials/MaterialGraphCompiler.h"
#include "Renderer/Style/StyleFrame.h"

#include <memory>
#include <unordered_map>
#include <vector>

namespace Lunex { struct ParticleProgram; struct WaterSurface; }

namespace Lunex::VulkanScene {

	struct GPUMesh;

	struct DrawItem {
		const GPUMesh* Mesh = nullptr;
		glm::mat4 Model;
		int Material = 0;
		int Entity = -1;
		int BoneOffset = 0;
		uint32_t BoneCount = 0;
		bool Skinned = false;
		uint64_t PoseVersion = 0;               // changes with the pose (0 = not known: it may be another every frame)
		int PrevModel = -1;                     // last frame's model in the bones buffer (-1 = did not move)
		int PrevBones = -1;                     // last frame's skinning matrices in it (-1 = same pose). Without bones: the wind of a plant (-1 = none)
		bool TrackMotion = true;                // false: no motion vectors (mesh particles: no identity across frames)
		VkDescriptorSet Textures = VK_NULL_HANDLE;
		VkPipeline Pipeline = VK_NULL_HANDLE;   // graph material pipeline (null = classic)
		VkPipeline Voxels = VK_NULL_HANDLE;     // the same material for the clusters that are bricks (foliage)
		VkPipeline BackFaces = VK_NULL_HANDLE;  // blended graph material: far side, drawn first
		uint32_t ParamsOffset = 0;              // graph params (dynamic offset)
		VkPipeline CutSun = VK_NULL_HANDLE, CutLocal = VK_NULL_HANDLE;   // caster with holes: its material says where (null = whole)
		uint64_t CutVersion = 0;                // changes with what its material looks at
		float Distance = 0.0f;                  // transparent sorting
		glm::vec3 BoundsCenter{ 0.0f };         // world bounding sphere (local shadow culling)
		float BoundsRadius = 0.0f;
		bool BoundsAtRest = false;              // skinned: they are of its bind pose, it may be elsewhere
		int8_t Lod = -1;                        // level of detail the camera draws (-1 = the full mesh)
		bool Clusters = false;                  // drawn by clusters (Lod: for the editor's overlays)
		bool LooseStrands = false;              // hair that moves: no frame has what another one rebuilt of what is thinner than a pixel
		int Crowd = -1;                         // many of them, that the GPU places: which of SceneFrameData::Crowds (Model, Entity: not theirs)
	};

	// Graph material of an asset for one draw (no pipeline and no Compiled = use the classic path)
	struct GraphBinding {
		VkPipeline Pipeline = VK_NULL_HANDLE, BackFaces = VK_NULL_HANDLE;
		const MaterialGraph::CompiledGraph* Opaque = nullptr;   // raster: what Pipeline was made from, if it goes to the G-buffer
		VkDescriptorSet Textures = VK_NULL_HANDLE;
		uint32_t ParamsOffset = 0;
		bool Forward = false;
		const MaterialGraph::CompiledGraph* Cut = nullptr;   // it has holes, that its shadow has too
		// Path tracer: the compiled graph and its inputs instead of a pipeline
		const MaterialGraph::CompiledGraph* Compiled = nullptr;
		uint32_t ParamsSize = 0;
		VulkanTexture2D* Tex[MaterialGraph::kMaxGraphTextures] = {};
		std::shared_ptr<const EmissionMap> Emission;   // bake of the light it gives, when it is not the same everywhere
	};

	// What a decal is painted with: its surface over the one there is, in two draws (raster/lib/decal.glsl)
	struct DecalItem {
		GPUDecal Data;
		VkDescriptorSet Textures = VK_NULL_HANDLE;
		uint32_t ParamsOffset = 0;
		VkPipeline Cover = VK_NULL_HANDLE, Add = VK_NULL_HANDLE;
	};

	// A point / spot light (or emissive box) that wants shadow tiles
	struct LocalShadowCandidate { int Light; float Distance; float OuterCone; int Entity; };

	// The models of the particles of an emitter: a range of instances that GpuParticles::PlaceMeshes writes
	struct MeshCrowd {
		uint64_t Emitter = 0;              // ParticleEmitter::Id
		uint32_t First = 0, Count = 0;     // after the instances of the objects; the same after their last frame's matrices
	};

	// An emitter whose particles live on the GPU (Gather/ParticleGatherer, Particles/GpuParticles)
	struct ParticleEmitter {
		GPUEmitter Data;                   // (Time, Ring and the previous transform are the renderer's)
		uint64_t Id = 0;
		uint32_t Epoch = 0, Capacity = 0, Born = 0;
		float Seconds = 0.0f, Distance = 0.0f;
		VulkanTexture2D* Sprite = nullptr;
		std::shared_ptr<const ParticleProgram> Program;   // of one made with nodes
		uint64_t Gas = 0;                  // the domain that carries them (0: none)
		bool CastsShadow = false;
		bool Mesh = false;                 // each particle is a model (MeshCrowd), not a sprite
		float Reach = 0.0f;                // how far from it they can be, more or less
		uint32_t Lights = 0;               // how many of them give light
	};

	struct SceneFrameData {
		// ---- Lights ----
		std::vector<GPULight> Lights;            // punctual lights first, then emissive meshes
		uint32_t PunctualCount = 0;
		int SunIndex = -1;                       // the shadowed directional light
		std::vector<LocalShadowCandidate> LocalCandidates;
		glm::vec4 Flash{ 0.0f }, FlashAt{ 0.0f }, FlashFoot{ 0.0f, 0.0f, 0.0f, -1.0f };   // lightning (FrameUBO)
		// Emissive entities (path tracer): average emitted light, and its color when uniform
		std::unordered_map<int, float> RadianceOf;
		std::unordered_map<int, glm::vec3> UniformEmissionOf;

		// ---- Draws ----
		std::vector<GPUMaterial> Materials;      // [0] = default material
		std::vector<glm::mat4> Bones;            // skinning matrices, then last frame's model matrices (MotionHistory)
		std::vector<uint8_t> GraphParams;        // every graph material's params, aligned
		std::vector<DrawItem> Draws, Transparent, Casters;
		std::vector<PathTraceItem> Traced;
		std::vector<PathTraceDecal> TracedDecals;
		std::vector<DecalItem> Decals;           // in the order they are painted
		std::vector<uint32_t> DecalMovers;       // a bit for each entity of Draws that moves around (when there are decals)
		std::vector<MeshCrowd> Crowds;
		uint32_t CrowdInstances = 0;             // of all of them
		uint32_t FirstCrowdMatrix = 0;           // in the bones buffer (set by UploadFrame)

		// ---- Local volumes (Gather/VolumeGatherer) ----
		std::vector<GPUVolume> Volumes;          // smoke, clouds, particle media (at most kMaxVolumes)
		std::vector<glm::vec4> VolumeParticles;  // two per puff of the particle volumes: position + radius, color + density
		std::vector<ParticleEmitter> Emitters;   // the farthest first
		ForceFields Fields;                       // those that move particles or gas
		std::vector<GasDomain> Gas;              // fire and smoke (Gather/GasGatherer), the farthest first
		std::vector<GasDomain> Liquids;          // free liquids: the same boxes (the farthest first)
		std::vector<const WaterSurface*> Water;  // those in the view (at most kMaxWaters); the scene owns them
		int WaterInside = -1;                    // which of them the eye is in, or at the surface of
		glm::vec4 WaterPlane{ 0.0f };            // its surface there (WaterLook::Eye)
		std::unordered_map<uint64_t, int> GasLightOf;   // the light that the fire of each gives
		CloudSettings Clouds;                    // the clouds of the sky (after GatherLights: they need the sun)
		std::vector<uint8_t> VolumeBytes;        // the buffer of shared/local_volumes.glsl (packed at upload)

		StyleFrame Style;                        // the shaders of the user

		// Empty again, with the memory of the lists that grow with the scene (asking for it every frame is slow)
		void Clear() {
			SceneFrameData empty;
			const auto keep = [](auto& memory, auto& list) { memory = std::move(list); memory.clear(); };
			keep(empty.Bones, Bones);
			keep(empty.GraphParams, GraphParams);
			keep(empty.Draws, Draws);
			keep(empty.Transparent, Transparent);
			keep(empty.Casters, Casters);
			keep(empty.Traced, Traced);
			*this = std::move(empty);
		}
	};

}
