#pragma once

/**
 * @file ScenePasses.h
 * @brief The passes of one view, in the order VulkanSceneRenderer::Render records them. Each
 * lives in its own file; they share PassContext and leave their images in the layout the next
 * pass expects (documented per pass).
 */

#include "Renderer/Vulkan/SceneRenderer/Passes/PassContext.h"
#include "Renderer/Vulkan/SceneRenderer/Shadows/ShadowLayout.h"
#include "Renderer/Vulkan/SceneRenderer/Shadows/LocalShadowCache.h"
#include "Renderer/Vulkan/SceneRenderer/Frame/Batches2D.h"
#include "Renderer/Vulkan/SceneRenderer/Frame/RenderResolution.h"

namespace Lunex::VulkanScene::Passes {

	// 1. Sun shadow map, depth only (when `enabled`); left readable either way
	void SunShadow(PassContext& pc, const std::vector<DrawItem>& casters, const DrawLists& lists, const SunShadowFit& sun, bool enabled);
	// 1b. Point / spot shadow tiles: casters inside each light's range
	// Point / spot tiles as `work` plans them (LocalShadowCache): the others keep their depths
	void LocalShadows(PassContext& pc, const std::vector<DrawItem>& casters, const DrawLists& lists, const LocalShadowLayout& layout, const LocalShadowWork& work);

	// The path tracer's result for this view (replaces the opaque meshes and the sky)
	struct TracedImage {
		VulkanTexture2D* Color = nullptr;   // HDR, alpha = emitted fraction
		VulkanTexture2D* Aux = nullptr;     // depth, entity bits
		glm::vec2 Size{ 0.0f };
	};
	// 2. Raster views, deferred: the opaque meshes into the G-buffer (+ entity IDs, depth; none
	// drawn when `pathTrace`), then the lighting pass shades it into the HDR image and draws the sky
	void GBuffer(PassContext& pc, const SceneFrameData& data, const DrawLists& lists, bool pathTrace);
	// 2+. The decals over what the meshes left in the G-buffer
	void Decals(PassContext& pc, const SceneFrameData& data);
	// 2'a. Ambient occlusion of the G-buffer (Occlusion[0]; all open when it is off), read by the lighting pass;
	// weaker under `tracedLight` (the light probes)
	void AmbientOcclusion(PassContext& pc, bool tracedLight);
	void Lighting(PassContext& pc);
	// 2'. Traced views: the path tracer's color, entities and depth instead
	void PresentTraced(PassContext& pc, const TracedImage& traced);
	// 2a. Screen-space GI: one diffuse bounce of what the view shows (raster views whose light is not traced:
	// `tracedLight` = path traced, or lit by the light probes)
	void ScreenSpaceGI(PassContext& pc, const glm::mat4& viewProj, bool tracedLight);
	// 2b. Reflections of the opaque scene in the HDR image: what the screen shows and, when the scene was traced for it (`traced`),
	// rays for the rest (Lighting/TracedReflections)
	void Reflections(PassContext& pc, bool pathTrace, bool traced);
	// 2b'. Lakes, rivers and jets over the opaque scene, and the view from inside of them (Water/WaterRenderer)
	// traced: its reflections too, with the rays of Reflections
	void Water(PassContext& pc, const SceneFrameData& data, bool traced);
	// Free liquids (Liquid/LiquidSimulation): their step, and themselves over what is there
	void Liquids(PassContext& pc, SceneFrameData& data);
	// 2c. The clouds of the sky (Volumes/CloudLayer), rasterized or path traced: their shadow before the lighting, then
	// themselves where nothing is in front of them
	void CloudShadows(PassContext& pc, const SceneFrameData& data);
	void Clouds(PassContext& pc, const SceneFrameData& data);
	// The shadow of the smoke, before the lighting (Volumes/SmokeShadowMap): of the gas and the particles as the last frame left them
	void SmokeShadows(PassContext& pc, const SceneFrameData& data);
	// The sun, the moon and the stars of the World's Day Night Sky over the sky that was drawn (before the clouds)
	void Stars(PassContext& pc);
	// 2d. World volume (fog of the World Output's Volume input, Volumes/FroxelFog) and local volumes laid over the
	// opaque HDR image
	void Volume(PassContext& pc, const glm::mat4& prevViewProj, bool pathTrace, bool localVolumes);
	// 2e. Fire, smoke and explosions (Gas/GasSimulation): their step, and themselves over the opaque image
	void Gas(PassContext& pc, SceneFrameData& data);
	// 3. Transparent HDR pass: sorted glass / blended graph materials over the refraction copy, 2D scene batches
	// Glass, then the scene's 2D batches through `viewProjection`
	void Transparent(PassContext& pc, const std::vector<DrawItem>& transparent, const DrawLists& lists, const Packed2D& batches, const glm::mat4& viewProjection);
	// 3a. The emitters that live on the GPU (Particles/GpuParticles): their step, and their sprites over everything before
	void Particles(PassContext& pc, const SceneFrameData& data);
	// 3'. Temporal anti-aliasing (`active`: raster view with TAA chosen; else the history is dropped)
	void TemporalAA(PassContext& pc, const glm::mat4& viewProj, const glm::mat4& prevViewProj, bool active);
	// 3''. Upscaling (when `res` asks for it: DLSS or the engine's own): the scene's jittered HDR image to the view's resolution,
	// with the depth, entities and velocity rebuilt at that size; from here on the targets are
	// the view's size (ViewTargets::SwapToOutput). `clipJitter`: the meshes' offset this frame
	void Upscale(PassContext& pc, const glm::mat4& viewProj, const glm::mat4& prevViewProj, const RenderResolution& res, const glm::vec2& clipJitter);
	// 3a. Light shafts of the sun through the sky (half resolution), added onto the HDR image
	void GodRays(PassContext& pc, const SceneFrameData& data, const glm::mat4& viewProj);
	// 3b. Depth of field (skipped when the path tracer already resolved the lens); the HDR image is readable after it
	void DepthOfField(PassContext& pc, bool lensResolved);
	// 3c. Motion blur along the motion vectors (`meshMotion`: the G-buffer has them; else only the
	// camera's, reprojected from the depth); the HDR image is readable after it
	void MotionBlur(PassContext& pc, const glm::mat4& viewProj, const glm::mat4& prevViewProj, bool meshMotion);

	// 3d. The effects of the user (Renderer/Style) that work on the HDR image, readable before and after
	void StyleBeforeToneMapping(PassContext& pc, const StyleFrame& style);
	// The others, inside of Composite: over the tone mapped image, which is in ToneMapped; the last one into the output
	// (`toOutput`), or it is left in ToneMapped
	void StyleAfterToneMapping(PassContext& pc, const StyleFrame& style, bool toOutput);

	struct BloomResult {
		bool Chain = false;     // the bloom chain was built (Bloom[0] holds it)
		bool Visible = false;   // bloom shown in the composite
		bool Flare = false;     // lens flare built (Flare)
	};
	// 4. Bloom (13-tap downsample chain + tent upsample) and the lens flare it feeds
	BloomResult Bloom(PassContext& pc);

	// Selected meshes into the mask image (no depth test); false when none is visible
	bool SelectionMask(PassContext& pc, const SceneFrameData& data);
	// 5. Composite to 8 bit (exposure, tone mapping, gamma, vignette, chromatic aberration; FXAA
	// when chosen), then wireframe, grid, 2D overlays and the selection outline
	void Composite(PassContext& pc, const BloomResult& bloom, const SceneFrameData& data, const DrawLists& lists, bool outline, const Packed2D& batches);

}
