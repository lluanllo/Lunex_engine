#pragma once

/**
 * @file ScenePipelines.h
 * @brief Every pipeline and layout the scene renderer draws with. The fixed ones are created
 * by Create(); 2D batch pipelines and node-graph material pipelines on first use.
 *
 * Descriptor sets of the mesh layout: 0 = frame (UBO, lights, bones, materials, environment,
 * shadows, scene color), 1 = material textures, 2 = graph parameters (dynamic offset).
 */

#include "Renderer/Vulkan/SceneRenderer/Resources/PipelineBuilder.h"

#include <functional>
#include <memory>
#include <unordered_map>
#include <unordered_set>

namespace Lunex {
	namespace MaterialGraph { struct CompiledGraph; }
	class ShaderCode;
}

namespace Lunex::VulkanScene {

	// Blended forward materials also get a back-faces pipeline: far side first, then near side
	// Style: the lighting of the user in it, 0 for the engine's
	struct GraphPipeline { VkPipeline Pipeline = VK_NULL_HANDLE, BackFaces = VK_NULL_HANDLE; bool Failed = false; uint64_t Style = 0; };

	// Shadow casters with holes: into the cascades of the sun, into the tiles of the other lights
	struct CutPipeline { VkPipeline Sun = VK_NULL_HANDLE, Local = VK_NULL_HANDLE; bool Failed = false; };

	// A decal over the G-buffer: takes its share from what is there, then adds the values that are in alphas
	struct DecalPipeline { VkPipeline Cover = VK_NULL_HANDLE, Add = VK_NULL_HANDLE; bool Failed = false; };

	enum class Kind2D { Quad = 0, Circle = 1, Line = 2, Text = 3 };
	constexpr int kKinds2D = 4;

	class ScenePipelines {
	public:
		// False when a required shader or pipeline could not be built
		bool Create();

		// kind x layer (HDR scene / 8-bit overlay) x blend x depth test x depth write
		VkPipeline Get2D(Kind2D kind, bool overlay, bool additive, bool depthTest, bool depthWrite);
		// Node graph material for (code, forward, skinned)
		const GraphPipeline& GetGraph(const MaterialGraph::CompiledGraph& compiled, bool forward, bool skinned);
		// The holes of one in the shadow maps
		// The same material over bricks of voxels, into the G-buffer (null: it is not ready)
		VkPipeline GetGraphVoxels(const MaterialGraph::CompiledGraph& compiled);
		const CutPipeline& GetGraphCut(const MaterialGraph::CompiledGraph& compiled, bool skinned);
		// `compiled`: null, the classic material. `channels`: 1 color, 2 normal, 4 surface
		const DecalPipeline& GetDecal(const MaterialGraph::CompiledGraph* compiled, int channels);
		// The light of what forward materials draw: a shader of the user (Renderer/Style), null: the engine's. Set per view
		std::shared_ptr<const ShaderCode> Style;
		// The deferred lighting with it; LightingPipe when there is none or it does not build
		VkPipeline GetLighting();
		// `engine`, a pipeline of another pass, with the code of the user in it. `part`: which one, `build`: makes it (null: it
		// does not build). `engine` when there is no code
		enum StyledPart : uint32_t { kWaterSurface = 1, kWaterInside, kGas, kSprites, kTrails = kSprites + 3 };   // (three of each: how they are blended)
		VkPipeline GetStyled(uint32_t part, const ShaderCode* code, VkPipeline engine, const std::function<VkPipeline(const ShaderCode&)>& build);
		// An effect of the user over the image, before tone mapping (HDR) or after it. Null when it does not build
		VkPipeline GetEffect(const ShaderCode& code);
		// Milliseconds a frame may spend building those (negative: whatever they need). The ones left for the
		// next frames have no pipeline yet, and are counted
		float GraphBudgetMs = -1.0f;
		void BeginFrame();
		uint32_t GetGraphsWaiting() const { return static_cast<uint32_t>(m_GraphsWaiting.size()); }

		// ---- Layouts ----
		VkDescriptorSetLayout Set0Layout = VK_NULL_HANDLE, Set1Layout = VK_NULL_HANDLE, GraphSetLayout = VK_NULL_HANDLE;
		VkDescriptorSetLayout PostSetLayout = VK_NULL_HANDLE, Set2DLayout = VK_NULL_HANDLE, SSRSetLayout = VK_NULL_HANDLE;
		VkDescriptorSetLayout GBufferSetLayout = VK_NULL_HANDLE;   // the G-buffer images read by the lighting pass
		VkPipelineLayout Layout = VK_NULL_HANDLE, PostLayout = VK_NULL_HANDLE, Layout2D = VK_NULL_HANDLE, SSRLayout = VK_NULL_HANDLE;
		VkPipelineLayout LightingLayout = VK_NULL_HANDLE;           // set 0 = frame (as Layout), set 1 = G-buffer
		VkDescriptorSetLayout DecalSetLayout = VK_NULL_HANDLE;      // depth, entities, normals before them, decals, what moves around
		VkPipelineLayout DecalLayout = VK_NULL_HANDLE;              // as Layout, and that set
		VkDescriptorSetLayout MotionSetLayout = VK_NULL_HANDLE;     // color, velocity, depth, one more (post/motion_vectors.glsl)
		VkPipelineLayout MotionLayout = VK_NULL_HANDLE;             // motion set + PostMatrixPush
		VkDescriptorSetLayout StyleSetLayout = VK_NULL_HANDLE;      // effects of the user: values, color, depth, normals, 4 textures
		VkPipelineLayout StyleLayout = VK_NULL_HANDLE;

		// ---- Meshes (G-buffer) and deferred lighting ----
		VkPipeline MeshPipe = VK_NULL_HANDLE, SkinnedPipe = VK_NULL_HANDLE;
		VkPipeline VoxelPipe = VK_NULL_HANDLE, ShadowVoxelPipe = VK_NULL_HANDLE, ShadowVoxelLocalPipe = VK_NULL_HANDLE, VoxelGroupPipe = VK_NULL_HANDLE;   // foliage from far
		VkPipeline LightingPipe = VK_NULL_HANDLE, SkyPipe = VK_NULL_HANDLE;   // lighting pass: HDR + reflection weight + ambient reflection
		VkPipeline ShadowPipe = VK_NULL_HANDLE, ShadowSkinnedPipe = VK_NULL_HANDLE;
		VkPipeline ShadowLocalPipe = VK_NULL_HANDLE, ShadowLocalSkinnedPipe = VK_NULL_HANDLE;
		CutPipeline ShadowCut[2];   // classic materials with holes [skinned]
		// ---- Editor ----
		VkPipeline GridPipe = VK_NULL_HANDLE, OutlinePipe = VK_NULL_HANDLE;
		VkPipeline MaskPipe = VK_NULL_HANDLE, MaskSkinnedPipe = VK_NULL_HANDLE;
		VkPipeline WirePipes[2][2] = {};   // [skinned][see-through]
		VkPipeline ClusterWirePipe = VK_NULL_HANDLE, ClusterGroupPipe = VK_NULL_HANDLE, LevelPipes[2] = {};   // meshes by clusters: their wires, a color each; [skinned] a color for the level
		VkPipeline WeightPipe = VK_NULL_HANDLE, WeightStaticPipe = VK_NULL_HANDLE;   // weight paint view: skinned meshes, the others
		// ---- Post ----
		VkPipeline BloomDownPipe = VK_NULL_HANDLE, BloomUpPipe = VK_NULL_HANDLE, CompositePipe = VK_NULL_HANDLE;
		VkPipeline ToneMapPipe = VK_NULL_HANDLE, FxaaPipe = VK_NULL_HANDLE, TemporalPipe = VK_NULL_HANDLE;   // anti-aliasing
		VkPipeline UpscaleMotionPipe = VK_NULL_HANDLE, UpscaleAttributesPipe = VK_NULL_HANDLE;              // upscaler inputs / outputs
		VkPipeline UpscaleTemporalPipe = VK_NULL_HANDLE;                                                   // the engine's own upscaler
		VkPipeline SSRPipe = VK_NULL_HANDLE, SSRResolvePipe = VK_NULL_HANDLE;   // march, then in place of the ambient reflection
		VkPipeline AddFilteredPipe = VK_NULL_HANDLE;   // 3x3 filtered add of a lower-resolution effect (light shafts) onto the HDR image
		VkPipeline SSGIPipe = VK_NULL_HANDLE, SSGIApplyPipe = VK_NULL_HANDLE, FlarePipe = VK_NULL_HANDLE;
		VkPipeline DofPipe = VK_NULL_HANDLE, MotionBlurPipe = VK_NULL_HANDLE, GodRaysPipe = VK_NULL_HANDLE;
		VkPipeline PresentPipe = VK_NULL_HANDLE;   // path traced image to the attachments
		VkPipeline OcclusionPipe = VK_NULL_HANDLE; // ambient occlusion of the G-buffer (estimate and blur)
		VkPipeline VolumePipe = VK_NULL_HANDLE, VolumeApplyPipe = VK_NULL_HANDLE;   // local volumes: march / blur; with the fog, laid over the HDR image

		bool WideLines = false;

	private:
		void CreateLayouts();
		bool CreateMeshAndEditorPipelines();
		bool CreatePostPipelines();
		void CreateScreenSpacePipelines();

		// Attachments of the forward pass (HDR + entity), the G-buffer pass (lib/gbuffer.glsl),
		// the lighting pass (HDR + reflection weight + ambient reflection, depth read only) and the 8-bit composite / overlay pass
		PipelineDesc HDRPass(VkShaderModule vs, VkShaderModule fs, VertexInput input) const;
		PipelineDesc GBufferPass(VkShaderModule vs, VkShaderModule fs, VertexInput input) const;
		PipelineDesc LightingPass(VkShaderModule fs) const;
		void CreateVoxelPipelines();
		CutPipeline MakeCut(VkShaderModule fs, bool skinned) const;
		PipelineDesc LDRPass(VkShaderModule vs, VkShaderModule fs) const;

		VkShaderModule m_MeshVS = VK_NULL_HANDLE, m_MeshSkinVS = VK_NULL_HANDLE;   // kept for graph materials
		VkShaderModule m_VoxelVS = VK_NULL_HANDLE;
		VkShaderModule m_CutVS[2][2] = {};              // [skinned][local], too
		VkShaderModule m_FullscreenVS = VK_NULL_HANDLE, m_PostVS = VK_NULL_HANDLE;
		VkShaderModule m_Modules2D[kKinds2D * 2] = {};   // per Kind2D: vs, fs
		VkPipeline m_Pipes2D[kKinds2D * 16] = {};       // per kind: overlay, additive, depth test, depth write
		std::unordered_map<uint64_t, GraphPipeline> m_GraphPipes;
		std::unordered_map<uint64_t, CutPipeline> m_CutPipes;
		std::unordered_map<uint64_t, DecalPipeline> m_DecalPipes;
		std::unordered_set<uint64_t> m_GraphsWaiting;
		// Lighting and effects of the user, by their code. Each version written while editing is another one:
		// those out of use for a while go away once there are many
		struct StyledPipeline { VkPipeline Pipeline = VK_NULL_HANDLE; uint64_t Used = 0; bool Own = true; };   // Own: not the engine's
		void DropStyled();
		std::unordered_map<uint64_t, StyledPipeline> m_Styled;
		uint64_t m_Frame = 0;
		float m_GraphMs = 0.0f;
	};

}
