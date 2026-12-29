#include "stpch.h"
#include "ScenePipelines.h"
#include "ShaderModules.h"

#include "Renderer/Style/StyleSource.h"
#include "Renderer/Shaders/ShaderSource.h"
#include "Assets/Materials/MaterialGraphCompiler.h"

#include <chrono>
#include <cstdio>
#include <string>

namespace Lunex::VulkanScene {

	namespace {
		constexpr ShaderStage VS = ShaderStage::Vertex;
		constexpr ShaderStage FS = ShaderStage::Fragment;
	}

	bool ScenePipelines::Create() {
		CreateLayouts();
		VkPhysicalDeviceFeatures features{};
		vkGetPhysicalDeviceFeatures(VulkanContext::Get().GetPhysicalDevice(), &features);
		WideLines = features.wideLines == VK_TRUE;

		m_FullscreenVS = CompileModule(RasterShaderSource("scene/fullscreen.vert"), VS, "fullscreen.vert");
		m_PostVS = CompileModule(RasterShaderSource("post/post.vert"), VS, "post.vert");
		const bool ok = m_FullscreenVS && m_PostVS && CreateMeshAndEditorPipelines() && CreatePostPipelines();
		if (ok) CreateScreenSpacePipelines();
		DestroyModule(m_FullscreenVS);
		DestroyModule(m_PostVS);
		m_FullscreenVS = m_PostVS = VK_NULL_HANDLE;
		if (!ok) return false;
		for (VkPipeline p : { MeshPipe, SkinnedPipe, LightingPipe, SkyPipe, GridPipe, OutlinePipe, ShadowPipe, ShadowSkinnedPipe, MaskPipe, MaskSkinnedPipe,
			BloomDownPipe, BloomUpPipe, CompositePipe })
			if (!p) return false;
		return true;
	}

	void ScenePipelines::CreateLayouts() {
		// Set 0: frame UBO, lights, bones, materials, environment, sun shadow, scene color, local shadows, sun shadow depths,
		// lights per cluster, light probes (irradiance, distance, radiance atlases and the slots' states), caustic photons
		// (cells, photons, parameters), local volumes (their list, the 3D atlas of their media), the instances of the
		// meshes and the draw lists that index them, shadow of the clouds
		const VkShaderStageFlags vf = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
		const VkShaderStageFlags fc = VK_SHADER_STAGE_FRAGMENT_BIT | VK_SHADER_STAGE_COMPUTE_BIT;   // (compute: the fog grid, Volumes/FroxelFog)
		const VkDescriptorSetLayoutBinding b0[31] = {
			{ 0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, vf | fc, nullptr },
			{ 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, fc, nullptr },
			{ 2, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT, nullptr },   // bones
			{ 3, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr },
			{ 4, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, fc, nullptr },
			{ 5, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, fc, nullptr },
			{ 6, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr },
			{ 7, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, vf | fc, nullptr },   // local shadow tiles
			{ 8, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, fc, nullptr },
			{ 9, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr },
			{ 10, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, fc, nullptr },
			{ 11, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, fc, nullptr },   // (compute: the light in the smoke)
			{ 12, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, fc, nullptr },
			{ 13, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, fc, nullptr },
			{ 14, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, fc, nullptr },
			{ 15, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr },
			{ 16, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr },
			{ 17, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr },
			{ 18, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, fc, nullptr },
			{ 19, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, fc, nullptr },
			{ 20, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, vf, nullptr },   // instances
			{ 21, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT, nullptr },   // draw lists
			{ 22, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, fc, nullptr },   // shadow of the clouds
			{ 23, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr },   // lighting of the user: values, 4 textures
			{ 24, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr },
			{ 25, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr },
			{ 26, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr },
			{ 27, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr },
			{ 28, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, fc, nullptr },   // shadow of the smoke
			{ 29, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, fc, nullptr },   // the clouds all around, their ambient light
			{ 30, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, fc, nullptr },
		};
		Set0Layout = CreateSetLayout(b0, 31);
		// Set 1: material textures (classic maps 0-6, graph images 0-11)
		Set1Layout = SamplerSetLayout(kMaterialTextures, false);
		// Set 2: graph parameters (dynamic offset per draw)
		const VkDescriptorSetLayoutBinding g{ 0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr };
		GraphSetLayout = CreateSetLayout(&g, 1);
		Layout = CreatePipelineLayout({ Set0Layout, Set1Layout, GraphSetLayout }, sizeof(PushData), vf);
		const VkShaderStageFlags frag = VK_SHADER_STAGE_FRAGMENT_BIT;
		const VkDescriptorSetLayoutBinding decal[5] = {
			{ 0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, frag, nullptr },
			{ 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, frag, nullptr },
			{ 2, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, frag, nullptr },
			{ 3, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, vf, nullptr },
			{ 4, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, frag, nullptr },
		};
		DecalSetLayout = CreateSetLayout(decal, 5);
		DecalLayout = CreatePipelineLayout({ Set0Layout, Set1Layout, GraphSetLayout, DecalSetLayout }, sizeof(PushData), vf);
		PostSetLayout = SamplerSetLayout(3, false);
		PostLayout = CreatePipelineLayout({ PostSetLayout }, sizeof(PostGradePush), VK_SHADER_STAGE_FRAGMENT_BIT);
		Set2DLayout = SamplerSetLayout(32, true);
		Layout2D = CreatePipelineLayout({ Set2DLayout }, sizeof(glm::mat4), VK_SHADER_STAGE_VERTEX_BIT);
		GBufferSetLayout = SamplerSetLayout(7, false);   // (+ the ambient occlusion)
		LightingLayout = CreatePipelineLayout({ Set0Layout, GBufferSetLayout }, sizeof(PushData), vf);
		SSRSetLayout = SamplerSetLayout(4, false);
		SSRLayout = CreatePipelineLayout({ Set0Layout, SSRSetLayout }, sizeof(PostMatrixPush), VK_SHADER_STAGE_FRAGMENT_BIT);
		MotionSetLayout = SamplerSetLayout(4, false);
		MotionLayout = CreatePipelineLayout({ MotionSetLayout }, sizeof(PostMatrixPush), VK_SHADER_STAGE_FRAGMENT_BIT);
		VkDescriptorSetLayoutBinding style[8];
		for (uint32_t i = 0; i < 8; i++) style[i] = { i, i == 0 ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER : VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr };
		StyleSetLayout = CreateSetLayout(style, 8);
		StyleLayout = CreatePipelineLayout({ StyleSetLayout }, 0, VK_SHADER_STAGE_FRAGMENT_BIT);
	}

	PipelineDesc ScenePipelines::HDRPass(VkShaderModule vs, VkShaderModule fs, VertexInput input) const {
		PipelineDesc d;
		d.VS = vs; d.FS = fs; d.Input = input;
		d.Colors = { kHDRFormat, kEntityFormat };
		d.WriteEntity = true;
		d.Depth = kDepthFormat;
		d.DepthTest = true; d.DepthWrite = true;
		d.ClipControl = true;
		d.Layout = Layout;
		return d;
	}

	PipelineDesc ScenePipelines::GBufferPass(VkShaderModule vs, VkShaderModule fs, VertexInput input) const {
		PipelineDesc d = HDRPass(vs, fs, input);
		// Emission, entity, normal + roughness, F0 + AO, albedo + metallic, extra lobes, motion vectors
		d.Colors = { kHDRFormat, kEntityFormat, kHDRFormat, kLDRFormat, kLDRFormat, kLobesFormat, kVelocityFormat };
		return d;
	}

	PipelineDesc ScenePipelines::LightingPass(VkShaderModule fs) const {
		PipelineDesc d;
		d.VS = m_FullscreenVS; d.FS = fs;
		d.Colors = { kHDRFormat, kLDRFormat, kHDRFormat };   // image, reflection weight, ambient reflection
		d.Depth = kDepthFormat;   // read only: the sky is drawn where it is still clear
		d.Layout = LightingLayout;
		return d;
	}

	PipelineDesc ScenePipelines::LDRPass(VkShaderModule vs, VkShaderModule fs) const {
		PipelineDesc d;
		d.VS = vs; d.FS = fs;
		d.Colors = { kLDRFormat, kEntityFormat };
		d.Depth = kDepthFormat;
		d.Layout = Layout;
		return d;
	}

	bool ScenePipelines::CreateMeshAndEditorPipelines() {
		const bool wires = VulkanContext::Get().HasFillModeNonSolid();
		m_MeshVS = CompileModule(RasterShaderSource("mesh/mesh.vert"), VS, "mesh.vert");
		m_MeshSkinVS = CompileModule(RasterShaderSource("mesh/mesh.vert"), VS, "mesh_skinned.vert", { "SKINNED" });
		VkShaderModule meshFS = CompileModule(RasterShaderSource("mesh/mesh.frag"), FS, "mesh.frag");
		VkShaderModule skyFS = CompileModule(RasterShaderSource("scene/sky.frag"), FS, "sky.frag");
		VkShaderModule lightingFS = CompileModule(RasterShaderSource("scene/lighting.frag"), FS, "lighting.frag");
		VkShaderModule gridFS = CompileModule(RasterShaderSource("editor/grid.frag"), FS, "grid.frag");
		const std::string depthVS = RasterShaderSource("shadow/depth.vert");
		VkShaderModule shadowVS = CompileModule(depthVS, VS, "shadow.vert");
		VkShaderModule shadowSkinVS = CompileModule(depthVS, VS, "shadow_skinned.vert", { "SKINNED" });
		VkShaderModule outlineFS = CompileModule(RasterShaderSource("editor/outline.frag"), FS, "outline.frag");
		VkShaderModule maskVS = CompileModule(depthVS, VS, "mask.vert", { "MASK" });
		VkShaderModule maskSkinVS = CompileModule(depthVS, VS, "mask_skinned.vert", { "SKINNED", "MASK" });
		VkShaderModule maskFS = CompileModule(RasterShaderSource("editor/mask.frag"), FS, "mask.frag");
		VkShaderModule wireFS = wires ? CompileModule(RasterShaderSource("editor/wire.frag"), FS, "wire.frag") : VK_NULL_HANDLE;
		VkShaderModule localVS = CompileModule(depthVS, VS, "shadow_local.vert", { "LOCAL" });
		VkShaderModule localSkinVS = CompileModule(depthVS, VS, "shadow_local_skinned.vert", { "SKINNED", "LOCAL" });
		VkShaderModule weightVS = CompileModule(RasterShaderSource("editor/weights.vert"), VS, "weights_skinned.vert", { "SKINNED" });
		VkShaderModule weightStaticVS = CompileModule(RasterShaderSource("editor/weights.vert"), VS, "weights.vert");
		VkShaderModule weightFS = CompileModule(RasterShaderSource("editor/weights.frag"), FS, "weights.frag");
		const char* kinds2D[kKinds2D] = { "quad", "circle", "line", "text" };
		for (int i = 0; i < kKinds2D * 2; i++) {
			const std::string file = std::string("2d/") + kinds2D[i / 2] + (i % 2 ? ".frag" : ".vert");
			const std::string name = std::string(kinds2D[i / 2]) + (i % 2 ? "2d.frag" : "2d.vert");
			m_Modules2D[i] = CompileModule(RasterShaderSource(file.c_str()), i % 2 ? FS : VS, name.c_str());
		}

		const VkShaderModule required[] = { m_MeshVS, m_MeshSkinVS, meshFS, skyFS, lightingFS, gridFS, shadowVS, shadowSkinVS, outlineFS, maskVS, maskSkinVS, maskFS };
		for (VkShaderModule m : required) if (!m) return false;
		for (VkShaderModule m : m_Modules2D) if (!m) return false;

		MeshPipe = CreatePipeline(GBufferPass(m_MeshVS, meshFS, VertexInput::Mesh));
		SkinnedPipe = CreatePipeline(GBufferPass(m_MeshSkinVS, meshFS, VertexInput::MeshSkinned));
		LightingPipe = CreatePipeline(LightingPass(lightingFS));
		{
			PipelineDesc d = LightingPass(skyFS);
			d.DepthTest = true;
			d.DepthCompare = VK_COMPARE_OP_LESS_OR_EQUAL;
			d.Layout = Layout;
			SkyPipe = CreatePipeline(d);
		}
		{
			PipelineDesc d = LDRPass(m_FullscreenVS, gridFS);
			d.DepthTest = true;
			d.BlendMode = Blend::Alpha;
			GridPipe = CreatePipeline(d);
		}
		{
			PipelineDesc d = LDRPass(m_FullscreenVS, outlineFS);
			d.BlendMode = Blend::Alpha;
			OutlinePipe = CreatePipeline(d);
		}
		for (int s = 0; s < 2; s++) {
			PipelineDesc d;
			d.VS = s ? shadowSkinVS : shadowVS;
			d.Input = s ? VertexInput::PositionSkinned : VertexInput::Position;
			d.Depth = kDepthFormat;
			d.DepthTest = true; d.DepthWrite = true;
			d.DepthBias = true;
			d.ClipControl = true;
			d.Layout = Layout;
			(s ? ShadowSkinnedPipe : ShadowPipe) = CreatePipeline(d);

			PipelineDesc m;
			m.VS = s ? maskSkinVS : maskVS;
			m.FS = maskFS;
			m.Input = d.Input;
			m.Colors = { kLDRFormat };
			m.ClipControl = true;
			m.Layout = Layout;
			(s ? MaskSkinnedPipe : MaskPipe) = CreatePipeline(m);

			// Wireframe view: over the image (depth tested, pulled forward) or see-through
			for (int xray = 0; wireFS && xray < 2; xray++) {
				PipelineDesc w = LDRPass(m.VS, wireFS);
				w.Input = d.Input;
				w.Wireframe = true;
				w.BlendMode = Blend::Alpha;
				w.DepthTest = xray == 0;
				w.DepthCompare = VK_COMPARE_OP_LESS_OR_EQUAL;
				w.DepthBias = xray == 0;
				w.DepthBiasSign = -1.0f;
				w.ClipControl = true;
				WirePipes[s][xray] = CreatePipeline(w);
			}
			// What was drawn, in colors, over the image
			const auto over = [&](const char* vert, const char* frag, bool wires_, const std::vector<const char*>& defines) {
				const VkShaderModule vs = vert ? CompileModule(RasterShaderSource(vert), VS, vert, defines) : m.VS;
				const VkShaderModule fs = CompileModule(RasterShaderSource(frag), FS, frag, defines);
				VkPipeline p = VK_NULL_HANDLE;
				if (vs && fs) {
					PipelineDesc w = LDRPass(vs, fs);
					w.Input = d.Input;
					w.Wireframe = wires_;
					w.BlendMode = Blend::Alpha;
					w.DepthTest = true;
					w.DepthCompare = VK_COMPARE_OP_LESS_OR_EQUAL;
					w.DepthBias = true;
					w.DepthBiasSign = -1.0f;
					w.ClipControl = true;
					p = CreatePipeline(w);
				}
				if (vert && vs) DestroyModule(vs);
				if (fs) DestroyModule(fs);
				return p;
			};
			LevelPipes[s] = over(nullptr, "editor/groups.frag", false, {});
			if (s == 0 && VulkanContext::Get().HasIndirectClusters()) {
				if (wires) ClusterWirePipe = over("editor/clusters.vert", "editor/wire.frag", true, {});
				ClusterGroupPipe = over("editor/clusters.vert", "editor/groups.frag", false, { "GROUPS", "ADDRESSES" });
			}

			PipelineDesc local = d;
			local.VS = s ? localSkinVS : localVS;
			(s ? ShadowLocalSkinnedPipe : ShadowLocalPipe) = CreatePipeline(local);
		}
		if (VulkanContext::Get().HasIndirectClusters()) CreateVoxelPipelines();
		// Casters with holes: without them (they do not build) their shadow is whole
		const std::string cutVS = RasterShaderSource("mesh/mesh.vert");
		m_CutVS[0][0] = CompileModule(cutVS, VS, "cut_sun.vert", { "SUN" });
		m_CutVS[0][1] = CompileModule(cutVS, VS, "cut_local.vert", { "LOCAL" });
		m_CutVS[1][0] = CompileModule(cutVS, VS, "cut_sun_skinned.vert", { "SKINNED", "SUN" });
		m_CutVS[1][1] = CompileModule(cutVS, VS, "cut_local_skinned.vert", { "SKINNED", "LOCAL" });
		if (VkShaderModule cutFS = CompileModule(RasterShaderSource("mesh/mesh.frag"), FS, "cut.frag", { "CUT" })) {
			for (int s = 0; s < 2; s++) ShadowCut[s] = MakeCut(cutFS, s == 1);
			DestroyModule(cutFS);
		}
		// Weight paint view: over the image, depth tested against the scene and pulled forward
		if (weightVS && weightFS) {
			PipelineDesc w = LDRPass(weightVS, weightFS);
			w.Input = VertexInput::MeshSkinned;
			w.DepthTest = true;
			w.DepthWrite = true;
			w.DepthCompare = VK_COMPARE_OP_LESS_OR_EQUAL;
			w.DepthBias = true;
			w.DepthBiasSign = -1.0f;
			w.ClipControl = true;
			w.WriteEntity = true;
			WeightPipe = CreatePipeline(w);
			if (weightStaticVS) {
				w.VS = weightStaticVS;
				w.Input = VertexInput::MeshWeights;
				WeightStaticPipe = CreatePipeline(w);
			}
		}
		for (VkShaderModule m : { meshFS, skyFS, lightingFS, gridFS, shadowVS, shadowSkinVS, outlineFS, maskVS, maskSkinVS, maskFS, wireFS, localVS, localSkinVS, weightVS, weightStaticVS, weightFS })
			DestroyModule(m);
		return true;
	}

	// Optional: without them foliage is drawn at the levels of its mesh
	void ScenePipelines::CreateVoxelPipelines() {
		const std::string vert = RasterShaderSource("voxel/voxel.vert");
		m_VoxelVS = CompileModule(vert, VS, "voxel.vert", { "ADDRESSES" });
		const VkShaderModule fs = CompileModule(RasterShaderSource("mesh/mesh.frag"), FS, "mesh_voxel.frag", { "VOXEL" }), depth = CompileModule(RasterShaderSource("voxel/voxel_depth.frag"), FS, "voxel_depth.frag", { "ADDRESSES" }),
			groups = CompileModule(RasterShaderSource("voxel/voxel_groups.frag"), FS, "voxel_groups.frag", { "ADDRESSES" }), sun = CompileModule(vert, VS, "voxel_sun.vert", { "SUN", "ADDRESSES" }), local = CompileModule(vert, VS, "voxel_local.vert", { "LOCAL", "ADDRESSES" });
		if (m_VoxelVS && fs) VoxelPipe = CreatePipeline(GBufferPass(m_VoxelVS, fs, VertexInput::None));
		for (const bool isLocal : { false, true }) {
			PipelineDesc d;
			d.VS = isLocal ? local : sun; d.FS = depth;
			d.Depth = kDepthFormat;
			d.DepthTest = true; d.DepthWrite = true;
			d.ClipControl = true;
			d.Layout = Layout;
			if (d.VS && d.FS) (isLocal ? ShadowVoxelLocalPipe : ShadowVoxelPipe) = CreatePipeline(d);
		}
		if (m_VoxelVS && groups) {
			PipelineDesc d = LDRPass(m_VoxelVS, groups);
			d.BlendMode = Blend::Alpha;
			d.DepthTest = true;
			d.DepthCompare = VK_COMPARE_OP_LESS_OR_EQUAL;
			d.ClipControl = true;
			VoxelGroupPipe = CreatePipeline(d);
		}
		for (VkShaderModule m : { fs, depth, groups, sun, local }) DestroyModule(m);
	}

	bool ScenePipelines::CreatePostPipelines() {
		VkShaderModule bloomDownFS = CompileModule(RasterShaderSource("post/bloom_down.frag"), FS, "bloom_down.frag");
		VkShaderModule bloomUpFS = CompileModule(RasterShaderSource("post/bloom_up.frag"), FS, "bloom_up.frag");
		const std::string compositeSource = RasterShaderSource("post/composite.frag");
		VkShaderModule compositeFS = CompileModule(compositeSource, FS, "composite.frag");
		VkShaderModule toneMapFS = CompileModule(compositeSource, FS, "tonemap.frag", { "TONEMAP_ONLY" });
		const bool ok = bloomDownFS && bloomUpFS && compositeFS;
		if (ok) {
			PipelineDesc d;
			d.VS = m_PostVS; d.FS = bloomDownFS;
			d.Colors = { kHDRFormat };
			d.Layout = PostLayout;
			BloomDownPipe = CreatePipeline(d);
			d.FS = bloomUpFS;
			d.BlendMode = Blend::Additive;   // the upsample adds onto the destination as is
			BloomUpPipe = CreatePipeline(d);
			PipelineDesc c;
			c.VS = m_PostVS; c.FS = compositeFS;
			c.Colors = { kLDRFormat, kEntityFormat };
			c.Depth = kDepthFormat;
			c.Layout = PostLayout;
			CompositePipe = CreatePipeline(c);
			if (toneMapFS) {   // tone mapping alone, into the image FXAA reads
				PipelineDesc t;
				t.VS = m_PostVS; t.FS = toneMapFS;
				t.Colors = { kLDRFormat };
				t.Layout = PostLayout;
				ToneMapPipe = CreatePipeline(t);
			}
		}
		for (VkShaderModule m : { bloomDownFS, bloomUpFS, compositeFS, toneMapFS }) DestroyModule(m);
		return ok;
	}

	// Optional: the renderer runs without them (the effects are skipped)
	void ScenePipelines::CreateScreenSpacePipelines() {
		VkShaderModule ssrFS = CompileModule(RasterShaderSource("post/ssr.frag"), FS, "ssr.frag");
		VkShaderModule applyFS = CompileModule(RasterShaderSource("post/add_filtered.frag"), FS, "add_filtered.frag");
		if (applyFS) {
			PipelineDesc a;
			a.VS = m_PostVS; a.FS = applyFS;
			a.Colors = { kHDRFormat };
			a.BlendMode = Blend::Additive;
			a.Layout = PostLayout;
			AddFilteredPipe = CreatePipeline(a);
		}
		VkShaderModule resolveFS = CompileModule(RasterShaderSource("post/ssr_resolve.frag"), FS, "ssr_resolve.frag");
		if (resolveFS) {
			PipelineDesc r;
			r.VS = m_PostVS; r.FS = resolveFS;
			r.Colors = { kHDRFormat };
			r.BlendMode = Blend::Additive;
			r.Layout = PostLayout;
			SSRResolvePipe = CreatePipeline(r);
		}
		if (ssrFS) {
			PipelineDesc d;
			d.VS = m_FullscreenVS; d.FS = ssrFS;
			d.Colors = { kHDRFormat };
			d.Layout = SSRLayout;
			SSRPipe = CreatePipeline(d);
		}
		VkShaderModule occlusionFS = CompileModule(RasterShaderSource("scene/ambient_occlusion.frag"), FS, "ambient_occlusion.frag");
		if (occlusionFS) {
			PipelineDesc d;
			d.VS = m_FullscreenVS; d.FS = occlusionFS;
			d.Colors = { kOcclusionFormat };
			d.Layout = SSRLayout;
			OcclusionPipe = CreatePipeline(d);
		}
		VkShaderModule giFS = CompileModule(RasterShaderSource("post/ssgi.frag"), FS, "ssgi.frag");
		if (giFS) {
			PipelineDesc d;
			d.VS = m_FullscreenVS; d.FS = giFS;
			d.Colors = { kHDRFormat };
			d.Layout = SSRLayout;
			SSGIPipe = CreatePipeline(d);
			d.BlendMode = Blend::Premultiplied;   // alpha 0: plain addition
			SSGIApplyPipe = CreatePipeline(d);
		}
		VkShaderModule volumeFS = CompileModule(RasterShaderSource("scene/volume.frag"), FS, "volume.frag");
		if (volumeFS) {
			PipelineDesc d;
			d.VS = m_FullscreenVS; d.FS = volumeFS;
			d.Colors = { kHDRFormat };
			d.Layout = SSRLayout;
			VolumePipe = CreatePipeline(d);
			d.BlendMode = Blend::Premultiplied;   // alpha: what the fog hides of the scene behind
			VolumeApplyPipe = CreatePipeline(d);
		}
		VkShaderModule flareFS = CompileModule(RasterShaderSource("post/lens_flare.frag"), FS, "lens_flare.frag");
		if (flareFS) {
			PipelineDesc d;
			d.VS = m_PostVS; d.FS = flareFS;
			d.Colors = { kHDRFormat };
			d.Layout = PostLayout;
			FlarePipe = CreatePipeline(d);
		}
		VkShaderModule dofFS = CompileModule(RasterShaderSource("post/dof.frag"), FS, "dof.frag");
		if (dofFS) {
			PipelineDesc d;
			d.VS = m_PostVS; d.FS = dofFS;
			d.Colors = { kHDRFormat };
			d.Layout = PostLayout;
			DofPipe = CreatePipeline(d);
		}
		VkShaderModule motionFS = CompileModule(RasterShaderSource("post/motion_blur.frag"), FS, "motion_blur.frag");
		if (motionFS) {
			PipelineDesc d;
			d.VS = m_PostVS; d.FS = motionFS;
			d.Colors = { kHDRFormat };
			d.Layout = MotionLayout;
			MotionBlurPipe = CreatePipeline(d);
		}
		VkShaderModule taaFS = CompileModule(RasterShaderSource("post/taa.frag"), FS, "taa.frag");
		if (taaFS) {
			PipelineDesc d;
			d.VS = m_PostVS; d.FS = taaFS;
			d.Colors = { kHDRFormat, kHDRFormat };   // this frame, history of the next one
			d.Layout = MotionLayout;
			TemporalPipe = CreatePipeline(d);
		}
		VkShaderModule upscaleFS = CompileModule(RasterShaderSource("post/upscale_temporal.frag"), FS, "upscale_temporal.frag");
		if (upscaleFS) {
			PipelineDesc d;
			d.VS = m_PostVS; d.FS = upscaleFS;
			d.Colors = { kHDRFormat, kHDRFormat };   // this frame, history of the next one
			d.Layout = MotionLayout;
			UpscaleTemporalPipe = CreatePipeline(d);
		}
		VkShaderModule motionVectorsFS = CompileModule(RasterShaderSource("post/upscale_motion.frag"), FS, "upscale_motion.frag");
		if (motionVectorsFS) {
			PipelineDesc d;
			d.VS = m_PostVS; d.FS = motionVectorsFS;
			d.Colors = { kVelocityFormat };
			d.Layout = MotionLayout;
			UpscaleMotionPipe = CreatePipeline(d);
		}
		VkShaderModule attributesFS = CompileModule(RasterShaderSource("post/upscale_attributes.frag"), FS, "upscale_attributes.frag");
		if (attributesFS) {
			PipelineDesc d;
			d.VS = m_PostVS; d.FS = attributesFS;
			d.Colors = { kEntityFormat, kVelocityFormat };
			d.WriteEntity = true;
			d.Depth = kDepthFormat;
			d.DepthTest = true; d.DepthWrite = true;
			d.DepthCompare = VK_COMPARE_OP_ALWAYS;
			d.Layout = MotionLayout;
			UpscaleAttributesPipe = CreatePipeline(d);
		}
		VkShaderModule fxaaFS = CompileModule(RasterShaderSource("post/fxaa.frag"), FS, "fxaa.frag");
		if (fxaaFS) {
			PipelineDesc d;
			d.VS = m_PostVS; d.FS = fxaaFS;
			d.Colors = { kLDRFormat, kEntityFormat };   // as the composite: the overlays follow in the same pass
			d.Depth = kDepthFormat;
			d.Layout = PostLayout;
			FxaaPipe = CreatePipeline(d);
		}
		VkShaderModule raysFS = CompileModule(RasterShaderSource("post/god_rays.frag"), FS, "god_rays.frag");
		if (raysFS) {
			PipelineDesc d;
			d.VS = m_PostVS; d.FS = raysFS;
			d.Colors = { kHDRFormat };
			d.Layout = PostLayout;
			GodRaysPipe = CreatePipeline(d);
		}
		if (VulkanContext::Get().HasRayTracing()) {
			VkShaderModule vs = CompileModule(ShaderSource::Load("vulkan/pathtracer/output/present.vert"), VS, "pt_present.vert");
			VkShaderModule fs = CompileModule(ShaderSource::Load("vulkan/pathtracer/output/present.frag"), FS, "pt_present.frag");
			if (vs && fs) {
				PipelineDesc d;
				d.VS = vs; d.FS = fs;
				d.Colors = { kHDRFormat, kEntityFormat };
				d.WriteEntity = true;
				d.Depth = kDepthFormat;
				d.DepthTest = true; d.DepthWrite = true;
				d.DepthCompare = VK_COMPARE_OP_ALWAYS;
				d.Layout = PostLayout;
				PresentPipe = CreatePipeline(d);
			}
			DestroyModule(vs);
			DestroyModule(fs);
		}
		for (VkShaderModule m : { ssrFS, resolveFS, applyFS, giFS, flareFS, dofFS, motionFS, raysFS, taaFS, fxaaFS, motionVectorsFS, attributesFS }) DestroyModule(m);
	}

	VkPipeline ScenePipelines::Get2D(Kind2D kind, bool overlay, bool additive, bool depthTest, bool depthWrite) {
		const int k = static_cast<int>(kind);
		const int index = (((k * 2 + (overlay ? 1 : 0)) * 2 + (additive ? 1 : 0)) * 2 + (depthTest ? 1 : 0)) * 2 + (depthWrite ? 1 : 0);
		if (m_Pipes2D[index]) return m_Pipes2D[index];
		PipelineDesc d;
		d.VS = m_Modules2D[k * 2];
		d.FS = m_Modules2D[k * 2 + 1];
		constexpr VertexInput inputs[kKinds2D] = { VertexInput::Quad, VertexInput::Circle, VertexInput::Line, VertexInput::Text };
		d.Input = inputs[k];
		d.Topology = kind == Kind2D::Line ? VK_PRIMITIVE_TOPOLOGY_LINE_LIST : VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
		d.Colors = { overlay ? kLDRFormat : kHDRFormat, kEntityFormat };
		d.WriteEntity = true;
		d.Depth = kDepthFormat;
		d.DepthTest = depthTest;
		d.DepthWrite = depthWrite;
		d.DepthCompare = VK_COMPARE_OP_LESS_OR_EQUAL;
		d.BlendMode = additive ? Blend::AdditiveAlpha : Blend::Alpha;
		d.ClipControl = true;
		d.DynamicLineWidth = kind == Kind2D::Line && WideLines;
		d.Layout = Layout2D;
		m_Pipes2D[index] = CreatePipeline(d);
		return m_Pipes2D[index];
	}

	void ScenePipelines::BeginFrame() {
		m_GraphMs = 0.0f;
		m_GraphsWaiting.clear();
		if (++m_Frame % 64 == 0) DropStyled();
	}

	void ScenePipelines::DropStyled() {
		constexpr size_t kKept = 24;
		constexpr uint64_t kUnused = 600;   // views drawn
		if (m_Styled.size() <= kKept) return;
		const auto drop = [](VkPipeline pipeline) {
			if (pipeline) VulkanContext::Get().DeferDelete([pipeline] { vkDestroyPipeline(VulkanContext::Get().GetDevice(), pipeline, nullptr); });
		};
		std::erase_if(m_Styled, [&](const auto& entry) {
			if (m_Frame - entry.second.Used < kUnused) return false;
			if (entry.second.Own && entry.second.Pipeline != LightingPipe) drop(entry.second.Pipeline);
			return true;
		});
		std::erase_if(m_GraphPipes, [&](const auto& entry) {
			if (!entry.second.Style || m_Styled.count(entry.second.Style)) return false;
			drop(entry.second.Pipeline);
			drop(entry.second.BackFaces);
			return true;
		});
	}

	VkPipeline ScenePipelines::GetLighting() {
		if (!Style) return LightingPipe;
		const auto [it, first] = m_Styled.try_emplace(Style->Hash, StyledPipeline{ LightingPipe });
		it->second.Used = m_Frame;
		if (!first) return it->second.Pipeline;
		std::string source = RasterShaderSource("scene/lighting.frag");
		StyleSource::Insert(source, *Style, StyleSource::Api::Vulkan);
		VkShaderModule fs = CompileModule(source, FS, "lighting.frag", {}, true);
		VkShaderModule vs = CompileModule(RasterShaderSource("scene/fullscreen.vert"), VS, "fullscreen.vert");
		if (fs && vs) {
			PipelineDesc d = LightingPass(fs);
			d.VS = vs;
			if (const VkPipeline pipeline = CreatePipeline(d)) it->second.Pipeline = pipeline;
		}
		DestroyModule(fs);
		DestroyModule(vs);
		return it->second.Pipeline;
	}

	VkPipeline ScenePipelines::GetStyled(uint32_t part, const ShaderCode* code, VkPipeline engine, const std::function<VkPipeline(const ShaderCode&)>& build) {
		if (!code) return engine;
		const auto [it, first] = m_Styled.try_emplace(code->Hash ^ (static_cast<uint64_t>(part) * 0x9E3779B97F4A7C15ull), StyledPipeline{ engine, 0, false });
		it->second.Used = m_Frame;
		if (first) if (const VkPipeline pipeline = build(*code)) it->second = { pipeline, m_Frame, true };
		return it->second.Pipeline;
	}

	VkPipeline ScenePipelines::GetEffect(const ShaderCode& code) {
		const auto [it, first] = m_Styled.try_emplace(code.Hash);
		it->second.Used = m_Frame;
		if (!first) return it->second.Pipeline;
		std::string source = RasterShaderSource("style/post.frag");
		StyleSource::Insert(source, code, StyleSource::Api::Vulkan);
		PipelineDesc d;
		d.VS = CompileModule(RasterShaderSource("post/post.vert"), VS, "post.vert");
		d.FS = CompileModule(source, FS, "post.frag", {}, true);
		d.Colors = { code.Hdr ? kHDRFormat : kLDRFormat };
		d.Layout = StyleLayout;
		if (d.VS && d.FS) it->second.Pipeline = CreatePipeline(d);
		DestroyModule(d.VS);
		DestroyModule(d.FS);
		return it->second.Pipeline;
	}

	const GraphPipeline& ScenePipelines::GetGraph(const MaterialGraph::CompiledGraph& compiled, bool forward, bool skinned) {
		// (opaque ones are lit later: only those that light themselves have the light of the user in them)
		const ShaderCode* const style = forward ? Style.get() : nullptr;
		const uint64_t key = (compiled.CodeHash * 4 + (forward ? 2 : 0) + (skinned ? 1 : 0)) ^ (style ? style->Hash * 8 : 0);
		GraphPipeline& gp = m_GraphPipes[key];
		gp.Style = style ? style->Hash : 0;
		if (gp.Pipeline || gp.Failed) return gp;
		if (GraphBudgetMs >= 0.0f && m_GraphMs > GraphBudgetMs) { m_GraphsWaiting.insert(key); return gp; }
		const auto began = std::chrono::steady_clock::now();
		std::string source = RasterShaderSource("material/graph_begin.glsl") + compiled.ScreenCode() + RasterShaderSource("material/graph_end.glsl");
		if (style) StyleSource::Insert(source, *style, StyleSource::Api::Vulkan);
		char name[64];
		snprintf(name, sizeof(name), "graph_%016llx_%s.frag", static_cast<unsigned long long>(compiled.CodeHash), forward ? "fwd" : "opq");
		std::vector<const char*> defines;
		if (forward) defines.push_back("FORWARD");
		VkShaderModule fs = CompileModule(source, FS, name, defines, true);
		if (!fs) { gp.Failed = true; return gp; }
		VkShaderModule vs = skinned ? m_MeshSkinVS : m_MeshVS;
		const VertexInput input = skinned ? VertexInput::MeshSkinned : VertexInput::Mesh;
		PipelineDesc d = forward ? HDRPass(vs, fs, input) : GBufferPass(vs, fs, input);
		if (forward && compiled.Blended) {
			// No depth writes while blending: without the split, the back faces of a glass object
			// drawn after its front faces covered them (dark faces, Fresnel = 1 from inside)
			d.DepthWrite = false;
			d.BlendMode = Blend::Premultiplied;
			d.Cull = VK_CULL_MODE_FRONT_BIT;
			gp.BackFaces = CreatePipeline(d);
			d.Cull = VK_CULL_MODE_BACK_BIT;
		}
		else if (forward) {
			d.DepthWrite = false;
			d.BlendMode = Blend::Premultiplied;
		}
		gp.Pipeline = CreatePipeline(d);
		gp.Failed = gp.Pipeline == VK_NULL_HANDLE;
		DestroyModule(fs);
		m_GraphMs += std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - began).count();
		return gp;
	}

	VkPipeline ScenePipelines::GetGraphVoxels(const MaterialGraph::CompiledGraph& compiled) {
		if (!m_VoxelVS || !ShadowVoxelPipe || !ShadowVoxelLocalPipe) return VK_NULL_HANDLE;
		const uint64_t key = compiled.CodeHash * 4 ^ 0x566F78656C735Full;
		GraphPipeline& gp = m_GraphPipes[key];
		if (gp.Pipeline || gp.Failed) return gp.Pipeline;
		if (GraphBudgetMs >= 0.0f && m_GraphMs > GraphBudgetMs) { m_GraphsWaiting.insert(key); return VK_NULL_HANDLE; }
		const auto began = std::chrono::steady_clock::now();
		char name[64];
		snprintf(name, sizeof(name), "graph_%016llx_vox.frag", static_cast<unsigned long long>(compiled.CodeHash));
		if (const VkShaderModule fs = CompileModule(RasterShaderSource("material/graph_begin.glsl") + compiled.ScreenCode() + RasterShaderSource("material/graph_end.glsl"), FS, name, { "VOXEL" }, true)) {
			gp.Pipeline = CreatePipeline(GBufferPass(m_VoxelVS, fs, VertexInput::None));
			DestroyModule(fs);
		}
		gp.Failed = !gp.Pipeline;
		m_GraphMs += std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - began).count();
		return gp.Pipeline;
	}

	const DecalPipeline& ScenePipelines::GetDecal(const MaterialGraph::CompiledGraph* compiled, int channels) {
		const uint64_t key = (compiled ? compiled->CodeHash : 0) * 8 + static_cast<uint64_t>(channels & 7);
		DecalPipeline& decal = m_DecalPipes[key];
		if (decal.Cover || decal.Failed) return decal;
		if (compiled && GraphBudgetMs >= 0.0f && m_GraphMs > GraphBudgetMs) { m_GraphsWaiting.insert(key ^ 0x5DECA1ull); return decal; }
		const auto began = std::chrono::steady_clock::now();
		char name[64] = "decal.frag";
		std::string source = compiled ? RasterShaderSource("material/graph_begin.glsl") + compiled->ScreenCode() + RasterShaderSource("material/graph_end.glsl") : RasterShaderSource("mesh/mesh.frag");
		if (compiled) snprintf(name, sizeof(name), "graph_%016llx_decal.frag", static_cast<unsigned long long>(compiled->CodeHash));
		PipelineDesc d;
		d.VS = CompileModule(RasterShaderSource("decal/decal.vert"), VS, "decal.vert");
		d.FS = CompileModule(source, FS, name, { "DECAL" }, compiled != nullptr);
		if (d.VS && d.FS) {
			d.Colors = { kHDRFormat, kHDRFormat, kLDRFormat, kLDRFormat };   // emission, normal + roughness, F0 + AO, albedo + metallic
			d.Depth = kDepthFormat;
			d.DepthTest = true;
			d.DepthCompare = VK_COMPARE_OP_GREATER_OR_EQUAL;   // (the far faces of the box: behind the surface, or it is not in it)
			d.Cull = VK_CULL_MODE_BACK_BIT;
			d.ClipControl = true;
			d.Layout = DecalLayout;
			constexpr VkColorComponentFlags rgb = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT, alpha = VK_COLOR_COMPONENT_A_BIT;
			const bool color = channels & 1, normal = channels & 2, surface = channels & 4;
			const VkColorComponentFlags colors[4] = { color ? rgb : 0u, normal ? rgb : 0u, color ? rgb : 0u, color ? rgb : 0u };
			const VkColorComponentFlags alphas[4] = { 0u, surface ? alpha : 0u, surface ? alpha : 0u, color ? alpha : 0u };
			for (int i = 0; i < 4; i++)   // (the emission comes multiplied)
				d.Blends.push_back({ VK_TRUE, i == 0 ? VK_BLEND_FACTOR_ONE : VK_BLEND_FACTOR_SRC_ALPHA, VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA, VK_BLEND_OP_ADD,
					VK_BLEND_FACTOR_ZERO, VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA, VK_BLEND_OP_ADD, colors[i] | alphas[i] });
			decal.Cover = CreatePipeline(d);
			for (int i = 0; i < 4; i++)
				d.Blends[i] = { VK_TRUE, VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ONE, VK_BLEND_OP_ADD, VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ONE, VK_BLEND_OP_ADD, alphas[i] };
			if (color || surface) decal.Add = CreatePipeline(d);
		}
		decal.Failed = !decal.Cover;
		DestroyModule(d.VS);
		DestroyModule(d.FS);
		m_GraphMs += std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - began).count();
		return decal;
	}

	CutPipeline ScenePipelines::MakeCut(VkShaderModule fs, bool skinned) const {
		CutPipeline out;
		PipelineDesc d;
		d.FS = fs;
		d.Input = skinned ? VertexInput::MeshSkinned : VertexInput::Mesh;
		d.Depth = kDepthFormat;
		d.DepthTest = true; d.DepthWrite = true;
		d.DepthBias = true;
		d.ClipControl = true;
		d.Layout = Layout;
		for (int local = 0; local < 2; local++) {
			d.VS = m_CutVS[skinned ? 1 : 0][local];
			if (d.VS) (local ? out.Local : out.Sun) = CreatePipeline(d);
		}
		out.Failed = !out.Sun || !out.Local;
		return out;
	}

	const CutPipeline& ScenePipelines::GetGraphCut(const MaterialGraph::CompiledGraph& compiled, bool skinned) {
		const uint64_t key = compiled.CodeHash * 2 + (skinned ? 1 : 0);
		CutPipeline& cut = m_CutPipes[key];
		if (cut.Sun || cut.Failed) return cut;
		if (GraphBudgetMs >= 0.0f && m_GraphMs > GraphBudgetMs) { m_GraphsWaiting.insert(~key); return cut; }
		const auto began = std::chrono::steady_clock::now();
		const std::string source = RasterShaderSource("material/graph_begin.glsl") + compiled.Code + RasterShaderSource("material/graph_end.glsl");
		char name[64];
		snprintf(name, sizeof(name), "graph_%016llx_cut.frag", static_cast<unsigned long long>(compiled.CodeHash));
		if (VkShaderModule fs = CompileModule(source, FS, name, { "CUT" }, true)) {
			cut = MakeCut(fs, skinned);
			DestroyModule(fs);
		}
		else cut.Failed = true;
		m_GraphMs += std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - began).count();
		return cut;
	}

}
