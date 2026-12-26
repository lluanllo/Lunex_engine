#pragma once

/**
 * @file SceneRenderSystem.h
 * @brief Scene rendering system
 * 
 * Handles rendering of scene entities (2D, 3D, billboards, gizmos).
 */

#include "Scene/Core/ISceneSystem.h"
#include "Scene/Core/SceneContext.h"
#include "Scene/Camera/EditorCamera.h"
#include "Core/Core.h"
#include "Renderer/Texture.h"
#include "Interface/UIPreload.h"

#include <algorithm>
#include <vector>

namespace Lunex {

	// Forward declarations
	class Mesh;
	class Camera;

	/**
	 * @struct SceneRenderSettings
	 * @brief Configuration for scene rendering
	 */
	struct SceneRenderSettings {
		bool RenderGrid = true;
		bool RenderSkybox = true;
		bool RenderBillboards = true;
		bool RenderGizmos = true;
		// Reach of point and spot lights, sounds and reverb zones: of these entities, or of all of them
		bool ReachOfAll = true;
		std::vector<entt::entity> ReachOf;
		bool RenderFrustums = true;
		float BillboardLineWidth = 0.15f;
	};

	/**
	 * @class SceneRenderSystem
	 * @brief Scene system for rendering
	 */
	class SceneRenderSystem : public ISceneSystem {
	public:
		SceneRenderSystem() = default;
		~SceneRenderSystem() override = default;

		// ========== ISceneSystem Interface ==========
		
		void OnAttach(SceneContext& context) override;
		void OnDetach() override;
		
		// The images of the interface are read, the meshes go to the GPU and get what rays need of them, one a step
		PreloadStep OnPreload() override;
		// A scene that waits, ready: its meshes stay there
		static void KeepPreloaded(Scene& scene);
		void OnUpdate(Timestep ts, SceneMode mode) override;
		
		void OnSceneEvent(const SceneSystemEvent& event) override;
		
		const std::string& GetName() const override { return s_Name; }
		SceneSystemPriority GetPriority() const override { return SceneSystemPriority::Render; }
		
		// Rendering runs in all modes
		bool IsActiveInMode(SceneMode mode) const override { return true; }
		
		// ========== Render API ==========
		
		/**
		 * @brief Render scene with editor camera
		 */
		void RenderScene(EditorCamera& camera);
		
		/**
		 * @brief Render scene with runtime camera
		 */
		void RenderSceneRuntime(Camera& camera, const glm::mat4& cameraTransform);
		
		/**
		 * @brief Render overlays after deferred lighting pass (skybox, grid, sprites)
		 * These are rendered BEFORE post-processing so bloom can sample them.
		 * Call this AFTER DeferredRenderer::ExecuteLightingPass() when deferred is enabled.
		 */
		void RenderPostLighting(EditorCamera& camera);
		
		/**
		 * @brief Render overlays after deferred lighting pass (runtime camera version)
		 * These are rendered BEFORE post-processing so bloom can sample them.
		 */
		void RenderPostLightingRuntime(Camera& camera, const glm::mat4& cameraTransform);

		/**
		 * @brief Render editor overlays (billboards, gizmos, frustums) AFTER post-processing.
		 * These should not be affected by bloom/tone mapping.
		 */
		void RenderPostLightingOverlays(EditorCamera& camera);
		
		/**
		 * @brief Render editor overlays (billboards, gizmos, frustums) AFTER post-processing (runtime camera version)
		 */
		void RenderPostLightingOverlaysRuntime(Camera& camera, const glm::mat4& cameraTransform);
		
		/**
		 * @brief Get render settings
		 */
		SceneRenderSettings& GetSettings() { return m_Settings; }
		const SceneRenderSettings& GetSettings() const { return m_Settings; }
		
	private:
		// ========== Render Passes ==========
		
		void RenderSkybox(const Camera& camera, const glm::mat4& cameraTransform);
		void RenderGrid(EditorCamera& camera);
		
		// Sprites, circles and text (between Renderer2D::BeginScene / EndScene)
		void Render2DComponents();
		void RenderSprites();
		void RenderCircles();
		void RenderTexts();
		
		void RenderMeshes(const Camera& camera, const glm::mat4& cameraTransform);
		
		void RenderBillboards(const Camera& camera, const glm::vec3& cameraPosition);
		void RenderCameraFrustums(const Camera& camera);
		void RenderLightGizmos(const Camera& camera);
		void RenderAudioGizmos();
		
		// Helpers
		glm::mat4 GetWorldTransform(entt::entity entity);
		bool ShowsReach(entt::entity entity) const {
			return m_Settings.ReachOfAll || std::find(m_Settings.ReachOf.begin(), m_Settings.ReachOf.end(), entity) != m_Settings.ReachOf.end();
		}
		
	private:
		static inline std::string s_Name = "SceneRenderSystem";
		UIPreload m_Interface;
		std::vector<Ref<Mesh>> m_ToPreload;
		std::vector<entt::entity> m_TracedToPreload;
		bool m_Preloading = false, m_TracedListed = false;
		
		SceneContext* m_Context = nullptr;
		SceneRenderSettings m_Settings;
		Ref<Texture2D> m_LightIcon, m_CameraIcon;   // loaded when an editor draws them
	};

} // namespace Lunex
