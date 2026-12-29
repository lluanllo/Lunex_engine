#pragma once

/**
 * @file PostProcessRenderer.h
 * @brief Post-Processing Pipeline for Deferred Rendering
 * 
 * In order, on a copy of the scene image: screen-space GI, light shafts (GodRaysPass), screen-space
 * reflections, motion blur (MotionBlurPass), bloom + lens flare; then the composite (tone mapping,
 * gamma, vignette, chromatic aberration) writes the scene framebuffer.
 *
 * The configuration (PostProcessConfig) is shared with the Vulkan renderer.
 */

#include "Core/Core.h"
#include "Renderer/Pipeline/PathTracerConfig.h"
#include "Renderer/Shader.h"
#include "Renderer/VertexArray.h"
#include "Renderer/FrameBuffer.h"
#include "Renderer/Motion/MeshMotionTracker.h"

#include <glm/glm.hpp>

namespace Lunex {

	/**
	 * @struct PostProcessConfig
	 * @brief Configuration for all post-processing effects
	 */
	struct PostProcessConfig {
		// ========== BLOOM ==========
		bool EnableBloom = false;
		float BloomThreshold = 1.0f;
		float BloomIntensity = 0.5f;
		float BloomRadius = 1.0f;       // Controls blur kernel spread
		int   BloomMipLevels = 5;        // Number of downsample passes (3-8)

		// ========== VIGNETTE ==========
		bool  EnableVignette = false;
		float VignetteIntensity = 0.3f;
		float VignetteRoundness = 1.0f;
		float VignetteSmoothness = 0.4f;

		// ========== CHROMATIC ABERRATION ==========
		bool  EnableChromaticAberration = false;
		float ChromaticAberrationIntensity = 3.0f;

		// ========== TONE MAPPING ==========
		// 0=ACES, 1=Reinhard, 2=Uncharted2, 3=None
		int   ToneMapOperator = 0;
		float Exposure = 1.0f;
		float Gamma = 2.2f;

		// ========== COLOR GRADING ==========
		// Of the linear image, before the tone mapping (ColorGrade.h)
		float WhiteTemperature = 6500.0f;   // kelvin of the light taken as white: under 6500 the image turns blue, over it orange
		float WhiteTint = 0.0f;             // -1 green, 1 magenta
		float Contrast = 1.0f;
		float Saturation = 1.0f;
		glm::vec3 ShadowColor{ 1.0f }, MidColor{ 1.0f }, HighlightColor{ 1.0f };   // tints of the dark, middle and bright tones
		float ShadowLevel = 1.0f, MidLevel = 1.0f, HighlightLevel = 1.0f;           // how bright each one is

		// Eye adaptation: Exposure follows how bright the image is, a while after it changes (EyeAdaptation.h)
		bool  EnableEyeAdaptation = false;
		float EyeAmount = 0.6f;         // how much of the difference is made up for (1: day and night end up equally bright)
		float EyeDarkStops = 3.0f;      // the most it opens in the dark (each stop doubles the light)
		float EyeBrightStops = 3.0f;    // the most it closes in the light
		float EyeSpeedToLight = 2.5f;   // 1 / seconds
		float EyeSpeedToDark = 0.8f;

		// Screen-space reflections
		bool  EnableSSR = false;
		float SSRIntensity = 1.0f;
		float SSRMaxDistance = 30.0f;   // world units
		float SSRThickness = 0.15f;// world units
		int   SSRMaxSteps = 64;
		float SSRMaxRoughness = 0.6f;

		// Emissive materials light the scene (area light per emissive mesh)
		bool  EmissiveLighting = true;
		float EmissiveLightIntensity = 1.0f;
		int   EmissiveShadows = 8;      // of those lights, how many cast shadows (per view: the ones that light it most)

		// Ambient occlusion (screen space): contact shadows of the ambient light and of emissive surfaces
		bool  EnableAO = true;
		float AORadius = 0.5f;          // world units
		float AOIntensity = 1.0f;

		// Contact shadows: a short ray towards the sun through the depth buffer adds the small shadows
		// its shadow map is too coarse for
		bool  EnableContactShadows = true;
		float ContactShadowLength = 0.3f;      // world units
		float ContactShadowStrength = 1.0f;
		bool  ContactShadowThin = true;        // leaves and grass are as thin as they look, instead of Thickness
		float ContactShadowThickness = 0.2f;   // world units: what is thinner lets the light through behind it

		// Screen-space global illumination (one bounce of the visible scene)
		bool  EnableSSGI = false;
		float SSGIIntensity = 1.0f;
		float SSGIRadius = 4.0f;        // world units
		int   SSGIRays = 2;             // per pixel and frame

		// Traced light probes (raster views of the editor, ray tracing GPUs): light bounced between every surface, and
		// sky light only where the sky is seen, from probes around the camera that the path tracer lights. Replaces SSGI
		bool  ProbeGI = true;
		float ProbeSpacing = 1.0f;      // world units between probes
		int   ProbeRays = 128;          // per probe and update
		int   ProbeBudget = 512;        // probes updated per frame
		// With the probes: light focused by glass and polished metal (the path tracer's caustic photons and their settings)
		bool  TracedCaustics = true;

		// Reflections by rays (raster view 0, ray tracing GPUs): what the screen does not show too. SSR, when on, keeps what it finds
		bool  TracedReflections = true;
		float TracedReflectionRoughness = 0.6f;    // rougher surfaces reflect the light probes
		float TracedReflectionIntensity = 1.0f;
		bool  TracedReflectionsFullSize = false;   // a ray per pixel, not one for every four

		// Bloom source: 0 = everything bright, 1 = only lights (emission, bright sky, particles)
		int   BloomSource = 1;

		// Lens flares of the bloom sources
		bool  EnableLensFlare = false;
		float LensFlareIntensity = 0.5f;
		int   LensFlareGhosts = 5;
		float LensFlareHalo = 0.45f;       // halo radius (fraction of the screen)
		float LensFlareDistortion = 2.0f;  // color fringes
		float LensFlareStreaks = 0.5f;     // anamorphic streak strength

		// Motion blur: the camera and moving meshes smeared while the shutter is open
		bool  EnableMotionBlur = false;
		float MotionBlurShutter = 0.5f;    // fraction of the frame (0.5 = 180 degree shutter)
		int   MotionBlurSamples = 12;

		// Light shafts of the sun through the sky between the objects
		bool  EnableGodRays = false;
		float GodRaysIntensity = 0.5f;
		float GodRaysLength = 0.8f;        // fraction of the way to the sun the rays reach
		float GodRaysDecay = 0.97f;        // fading per sample
		int   GodRaysSamples = 48;

		// Anti-aliasing of the raster image: 0 none, 1 FXAA (edges of the final image), 2 TAA (temporal),
		// 3 DLSS (NVIDIA RTX, Vulkan: temporal, and renders at a lower resolution when DlssQuality asks; the Lunex
		// upscaler takes its place where it cannot run), 4 Lunex upscaler (the same on any Vulkan card)
		int   AntiAliasing = 1;
		float TemporalBlend = 0.1f;        // weight of each new frame in TAA (lower: smoother, more ghosting)
		int   DlssQuality = 1;             // of the upscaler (3, 4): 0 full resolution (DLAA), 1 Quality, 2 Balanced, 3 Performance, 4 Ultra Performance
		int   DlssModel = 0;               // 0 transformer (DLSS 4, sharper), 1 CNN (DLSS 3, about half the cost)
		// DLSS Frame Generation in compiled games (NVIDIA RTX 40 or newer, Vulkan): a frame made by AI
		// between every two rendered ones. 0 off (Streamline is not loaded), 1 on, 2 off but the game
		// can turn it on (settings.SetInt("PostProcessPreferences.FrameGeneration", 1))
		int   FrameGeneration = 0;

		PathTracerConfig PathTracer;
	};

	// Every field but PathTracer by name (project files): numbers, and then colours
	#define LNX_POST_PROCESS_FIELDS(X) \
		X(EnableBloom) X(BloomThreshold) X(BloomIntensity) X(BloomRadius) X(BloomMipLevels) X(EnableVignette) X(VignetteIntensity) \
		X(VignetteRoundness) X(VignetteSmoothness) X(EnableChromaticAberration) X(ChromaticAberrationIntensity) X(ToneMapOperator) \
		X(Exposure) X(Gamma) X(EnableEyeAdaptation) X(EyeAmount) X(EyeDarkStops) X(EyeBrightStops) X(EyeSpeedToLight) X(EyeSpeedToDark) X(EnableSSR) X(SSRIntensity) X(SSRMaxDistance) X(SSRThickness) X(SSRMaxSteps) X(SSRMaxRoughness) \
		X(EmissiveLighting) X(EmissiveLightIntensity) X(EmissiveShadows) X(EnableAO) X(AORadius) X(AOIntensity) X(EnableContactShadows) X(ContactShadowLength) X(ContactShadowThickness) X(ContactShadowStrength) X(ContactShadowThin) X(EnableSSGI) X(SSGIIntensity) X(SSGIRadius) X(SSGIRays) X(ProbeGI) X(ProbeSpacing) X(ProbeRays) X(ProbeBudget) X(TracedCaustics) X(TracedReflections) X(TracedReflectionRoughness) X(TracedReflectionIntensity) X(TracedReflectionsFullSize) X(BloomSource) \
		X(EnableLensFlare) X(LensFlareIntensity) X(LensFlareGhosts) X(LensFlareHalo) X(LensFlareDistortion) X(LensFlareStreaks) \
		X(EnableMotionBlur) X(MotionBlurShutter) X(MotionBlurSamples) X(EnableGodRays) X(GodRaysIntensity) X(GodRaysLength) \
		X(GodRaysDecay) X(GodRaysSamples) X(AntiAliasing) X(TemporalBlend) X(DlssQuality) X(DlssModel) X(FrameGeneration) \
		X(WhiteTemperature) X(WhiteTint) X(Contrast) X(Saturation) X(ShadowLevel) X(MidLevel) X(HighlightLevel)
	#define LNX_POST_PROCESS_COLORS(X) X(ShadowColor) X(MidColor) X(HighlightColor)

	// A field by name (benchmark scripts); false when there is none
	inline bool SetPostProcessField(PostProcessConfig& c, const std::string& name, float value) {
		#define LNX_X(f) if (name == #f) { c.f = static_cast<decltype(c.f)>(value); return true; }
		LNX_POST_PROCESS_FIELDS(LNX_X)
		#undef LNX_X
		return false;
	}

	/**
	 * @struct PostProcessFrameInputs
	 * @brief Per-frame G-Buffer / camera data needed by screen-space effects
	 */
	struct PostProcessFrameInputs {
		uint32_t NormalRoughnessTex = 0;
		uint32_t AlbedoMetallicTex = 0;
		uint32_t PositionSpecularTex = 0;
		uint32_t DepthTex = 0;
		uint32_t EntityTex = 0;          // entity IDs (R32I)
		glm::mat4 View = glm::mat4(1.0f);
		glm::mat4 Projection = glm::mat4(1.0f);

		// Motion blur: how the camera and the meshes moved since the view's last frame
		ViewMotion Motion;

		// Light shafts: the sun (a directional light) of the scene
		struct SunLight {
			bool Present = false;
			glm::vec3 Direction{ 0.0f, -1.0f, 0.0f };   // where its light goes
			glm::vec3 Radiance{ 0.0f };                 // color x intensity
		} Sun;
	};

	/**
	 * @class PostProcessRenderer
	 * @brief Manages post-processing effects after the deferred lighting pass
	 */
	class PostProcessRenderer {
	public:
		static void Init();
		static void Shutdown();

		/**
		 * @brief Execute all enabled post-processing effects
		 * @param sceneColorTexID OpenGL texture handle of the scene HDR color output
		 * @param targetFramebuffer The framebuffer to write the final result to
		 * @param width Viewport width
		 * @param height Viewport height
		 */
		static void Execute(uint32_t sceneColorTexID, const Ref<Framebuffer>& targetFramebuffer,
							uint32_t width, uint32_t height);

		/**
		 * @brief Resize internal resources
		 */
		static void OnViewportResize(uint32_t width, uint32_t height);

		/**
		 * @brief Provide G-Buffer + camera inputs for this frame (call before Execute)
		 */
		static void SetFrameInputs(const PostProcessFrameInputs& inputs);

		/**
		 * @brief Access configuration
		 */
		static PostProcessConfig& GetConfig();

		/**
		 * @brief The settings of the view that is being drawn: those of the project with the Post Process Zones the
		 * camera is in over them (SceneLook.h). Renderers read this; panels, files and scripts, GetConfig
		 */
		static const PostProcessConfig& ForView();
		static void SetView(const PostProcessConfig& look);

		/**
		 * @brief Check if system is ready
		 */
		static bool IsInitialized();

	private:
		PostProcessRenderer() = delete;

		static void ExecuteBloom(uint32_t sceneColorTexID, uint32_t width, uint32_t height);
		static void CreateBloomResources(uint32_t width, uint32_t height);
		static void CreateFrameResources(uint32_t width, uint32_t height, uint32_t sceneFormat);
		static void ExecuteSSR(uint32_t width, uint32_t height);
		static void ExecuteSSGI(uint32_t width, uint32_t height);
		static void ExecuteLensFlare(uint32_t width, uint32_t height);
};

} // namespace Lunex
