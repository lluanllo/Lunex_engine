#pragma once

/**
 * @file DeferredRenderer.h
 * @brief Deferred Rendering Pipeline
 * 
 * Two-pass rendering:
 *   1. Geometry Pass:  Render all meshes into G-Buffer (MRT)
 *   2. Lighting Pass:  Full-screen quad reads G-Buffer, computes PBR lighting
 * 
 * The lighting pass produces the final HDR image into the scene framebuffer,
 * where tone mapping and gamma correction are applied.
 * 
 * This renderer respects the RHI abstraction - no raw graphics API calls.
 */

#include "Core/Core.h"
#include "Renderer/Deferred/GBuffer.h"
#include "Renderer/Shader.h"
#include "Renderer/VertexArray.h"
#include "Renderer/FrameBuffer.h"
#include "Renderer/EnvironmentMap.h"
#include "Scene/Camera/EditorCamera.h"

namespace Lunex {

	// Forward declarations
	struct MeshComponent;
	struct MaterialComponent;
	struct TextureComponent;
	class Scene;

	/**
	 * @class DeferredRenderer
	 * @brief Orchestrates deferred rendering: Geometry Pass + Lighting Pass
	 */
	class DeferredRenderer {
	public:
		static void Init();
		static void Shutdown();

		/**
		 * @brief Check if deferred rendering is enabled
		 */
		static bool IsEnabled();
		static void SetEnabled(bool enabled);

		// ========== SCENE MANAGEMENT ==========

		static void BeginScene(const EditorCamera& camera);
		static void BeginScene(const Camera& camera, const glm::mat4& transform);
		static void EndScene();

		// ========== GEOMETRY PASS ==========

		/**
		 * @brief Begin the geometry pass (binds G-Buffer)
		 */
		static void BeginGeometryPass();

		/**
		 * @brief End the geometry pass (unbinds G-Buffer)
		 */
		static void EndGeometryPass();

		/**
		 * @brief Submit a mesh with material for rendering into G-Buffer
		 */
		static void SubmitMesh(const glm::mat4& transform, MeshComponent& meshComponent,
							   MaterialComponent& materialComponent, int entityID = -1,
							   const std::vector<glm::mat4>* bones = nullptr);

		/**
		 * @brief Submit a mesh without material (default material)
		 */
		static void SubmitMesh(const glm::mat4& transform, MeshComponent& meshComponent,
							   int entityID = -1, const std::vector<glm::mat4>* bones = nullptr);

		// ========== LIGHTING PASS ==========

		/**
		 * @brief Execute the lighting pass (reads G-Buffer, writes to target framebuffer)
		 * @param targetFramebuffer The framebuffer to write the final lit image to (scene FB)
		 */
		static void ExecuteLightingPass(const Ref<Framebuffer>& targetFramebuffer, Scene* scene = nullptr);   // (the scene: for the shaders of the user)

		/**
		 * @brief Forward pass after the lighting pass + sky: graph materials with transmission /
		 * blended alpha (sorted back to front, screen-space refraction from a mipmapped copy of
		 * the opaque scene) and Shader to RGB materials. Also writes their entity IDs for picking.
		 */
		static void RenderForwardPass();

		/**
		 * @brief Lakes, rivers and jets of a scene over the opaque image and the sky, before the forward pass: they
		 * write depth and their entity IDs
		 */
		static void RenderWater(Scene& scene);

		/**
		 * @brief Execute post-processing (bloom, vignette, chromatic aberration, tone mapping)
		 * Must be called AFTER all overlays (skybox, grid, sprites, etc.) have been rendered
		 * into the target framebuffer, so bloom can sample the complete scene.
		 * @param targetFramebuffer The framebuffer containing the complete HDR scene
		 */
		static void ExecutePostProcessing(const Ref<Framebuffer>& targetFramebuffer);

		/**
		 * @brief Check if post-processing is active (any effect enabled)
		 */
		static bool IsPostProcessingActive();

		// ========== ENVIRONMENT ==========

		static void BindEnvironment(const Ref<EnvironmentMap>& environment);
		static void UnbindEnvironment();

		// ========== G-BUFFER ACCESS ==========

		/**
		 * @brief Get the G-Buffer (for debug visualization, picking, etc.)
		 */
		static GBuffer& GetGBuffer();

		/**
		 * @brief Resize the G-Buffer when viewport changes
		 */
		static void OnViewportResize(uint32_t width, uint32_t height);

		/**
		 * @brief Read entity ID from G-Buffer at pixel position
		 */
		static int ReadEntityID(int x, int y);
		static std::vector<int> ReadEntityIDs(int x, int y, int width, int height);

		// ========== STATISTICS ==========

		struct Statistics {
			uint32_t GeometryDrawCalls = 0;
			uint32_t LightingDrawCalls = 0;
			uint32_t MeshCount = 0;
			uint32_t TriangleCount = 0;
			uint32_t CulledMeshes = 0;
		};

		static void SetFrustumCullingEnabled(bool enabled);
		static bool IsFrustumCullingEnabled();

		static void ResetStats();
		static Statistics GetStats();
	};

} // namespace Lunex
