#pragma once

/**
 * @file ShadowSystem.h
 * @brief Main shadow system orchestrator
 *
 * Manages shadow map allocation, rendering, and GPU data upload.
 * Call Update() once per frame BEFORE Renderer3D::BeginScene().
 */

#include "ShadowTypes.h"
#include "Resources/Mesh/Mesh.h"
#include "CascadedShadowMap.h"
#include "ShadowTileCache.h"
#include "Scene/Camera/CameraData.h"
#include "Core/Core.h"
#include "Renderer/Quality.h"
#include "Renderer/Shader.h"
#include "Renderer/UniformBuffer.h"
#include "RHI/RHI.h"

#include <glm/glm.hpp>
#include <vector>

namespace Lunex {

	// Forward declarations
	class Scene;
	class EditorCamera;
	class Camera;
	class MaterialAsset;
	class MaterialInstance;
	class Shader;
	class VertexArray;
	struct LightEntry;

	class ShadowSystem {
	public:
		static ShadowSystem& Get();

		void Initialize(const ShadowConfig& config = {});
		void Shutdown();

		// ----- Main entry points (call once per frame) -----

		void Update(Scene* scene, const EditorCamera& camera);
		void Update(Scene* scene, const Camera& camera, const glm::mat4& cameraTransform);

		// ----- Bind for scene rendering -----

		/** Bind shadow atlas texture and UBO for the main PBR pass */
		void BindForSceneRendering();

		// ----- Configuration -----

		void SetConfig(const ShadowConfig& config);
		// What the scene asks for (what is saved); it is drawn as Quality::Shadows says
		const ShadowConfig& GetConfig() const { return m_Authored; }

		void SetEnabled(bool enabled) { m_Enabled = enabled; }
		bool IsEnabled() const { return m_Enabled; }

		// ----- Statistics -----

		struct Statistics {
			uint32_t ShadowMapsRendered = 0;
			uint32_t ShadowDrawCalls = 0;
			uint32_t ShadowCulled = 0;
			uint32_t CascadesRendered = 0;
			uint32_t PointFacesRendered = 0;
			uint32_t SpotMapsRendered = 0;
		};
		const Statistics& GetStatistics() const { return m_Stats; }

	private:
		ShadowSystem() = default;
		~ShadowSystem() = default;
		ShadowSystem(const ShadowSystem&) = delete;
		ShadowSystem& operator=(const ShadowSystem&) = delete;

		// ----- Internal pipeline -----

		void UpdateInternal(
			Scene* scene,
			const glm::mat4& cameraView,
			const glm::mat4& cameraProj,
			const glm::vec3& cameraPos,
			float cameraNear,
			float cameraFar
		);

		void CollectShadowCasters(const glm::vec3& cameraPos);
		void AllocateAtlasLayers();
		void ComputeLightMatrices(
			const glm::mat4& cameraView,
			const glm::mat4& cameraProj,
			float cameraNear, float cameraFar
		);
		void RenderShadowMaps(Scene* scene);
		// Point light faces: tiles planned by m_PointTiles (only what changed or moves is drawn)
		void RenderPointTiles();
		void UploadGPUData();

		// The meshes that can cast shadows this frame, gathered once (submeshes, world bounds, pose, tint)
		struct Caster {
			VertexArray* Geometry = nullptr;
			uint32_t IndexCount = 0;
			glm::mat4 Model{ 1.0f };
			glm::vec3 Min{ 0.0f }, Max{ 0.0f };   // world AABB
			glm::vec3 Center{ 0.0f };             // world bounding sphere
			float Radius = 0.0f;
			uint32_t Entity = 0xFFFFFFFFu;
			const std::vector<glm::mat4>* Bones = nullptr;   // animated pose (skinned meshes)
			bool Skinned = false;
			const std::vector<glm::mat4>* Wind = nullptr;    // the record of a plant that sways (MeshComponent::Wind)
			Mesh* Source = nullptr;
			glm::vec3 Tint{ 0.0f };               // color a transmissive caster lets through (zero = opaque)
			uint64_t Identity = 0, Signature = 0; // ShadowTileCache
			// The material of what has holes (null: solid), and what the entity changes in it (null: nothing)
			MaterialAsset* Cut = nullptr;
			const MaterialInstance* CutInstance = nullptr;
		};
		void GatherCasters(Scene* scene);
		std::vector<Caster> m_Casters;
		LodView m_Lod;   // of the map being drawn

		// Render helpers
		// Draws every gathered caster whose world AABB intersects the light frustum.
		// cullNearPlane=false keeps casters that sit between the light and the shadow volume (CSM/spot).
		// tinted = false: opaque casters only (transmissive ones cast tinted shadows instead);
		// tinted = true: transmissive casters only, with their tint in the UBO
		void RenderShadowCasters(const glm::mat4& lightVP, bool cullNearPlane, bool tinted = false, uint32_t ignoredEntity = 0xFFFFFFFFu);
		// One caster with the light matrix already in m_DepthUBOData. solid: the program that is bound, and stays so
		void DrawCaster(const Caster& caster, Shader& solid, bool point);
		// Binds the program that leaves its holes out; false: it has none, or its shader does not work
		bool BindCut(const Caster& caster, bool point);

		// ----- Tinted shadows (glass / transmission), OpenGL only -----
		// Depth + color texture arrays with the same layers as the atlas (half resolution):
		// light reaching a point behind a transmissive surface is multiplied by its color
		void EnsureTintTargets(uint32_t resolution, uint32_t layers);
		void DestroyTintTargets();
		void RenderTintLayer(const glm::mat4& lightVP, int layer);
		uint32_t m_TintDepthTex = 0, m_TintColorTex = 0, m_TintFBO = 0;
		uint32_t m_TintResolution = 0, m_TintLayers = 0;
		bool m_TintCastersPresent = false;
		Ref<Shader> m_TintShader;

	private:
		ShadowConfig m_Authored;         // of the scene
		ShadowConfig m_Config;           // ...as it is drawn
		QualityConfig m_DrawnQuality;
		void UseConfig(const ShadowConfig& config);
		bool m_Enabled = true;
		// Orthographic views: the eye sits far behind the scene, so the shadowed depth range is
		// the slab around the focal point instead of [near, MaxShadowDistance]
		bool m_OrthoView = false;
		float m_ShadowFar = 0.0f;
		bool m_Initialized = false;

		// Shadow atlas (RHI resources)
		Ref<RHI::RHITexture2DArray> m_AtlasDepthTexture;   // Depth texture array
		Ref<RHI::RHIFramebuffer>    m_AtlasFBO;             // Depth-only FBO
		Ref<RHI::RHISampler> m_ShadowSampler;
		Ref<RHI::RHISampler> m_DepthReadSampler;   // the atlas as depths (unit 19: the physical filter's blocker search)
		uint32_t m_AtlasMaxLayers = 0;
		uint32_t m_AtlasCapacityLimit = 0;   // hard upper bound (all cascades + 16 cube maps)
		void EnsureAtlasCapacity(uint32_t layers);

		// Far-cascade caching (FarCascadeUpdateInterval)
		uint64_t m_FrameIndex = 0;
		glm::mat4 m_CachedCascadeVP[MAX_SHADOW_CASCADES];
		float m_CachedCascadeTexel[MAX_SHADOW_CASCADES] = {};
		bool m_CascadeCacheValid[MAX_SHADOW_CASCADES] = {};
		glm::vec3 m_CachedSunDirection{ 0.0f };
		uint32_t m_AtlasResolution = 0;      // Uniform resolution for all layers
		std::vector<bool> m_LayerOccupancy;
		uint32_t m_PointTileSize = 0;        // point light faces: tiles of this size (PointResolution) in the layers
		// Two layers: the still casters of each face are kept in m_PointStatic, copied into the atlas, and
		// what moves is drawn over them (a moving caster does not redraw the whole face)
		ShadowTileCache m_PointTiles;
		Ref<RHI::RHITexture2DArray> m_PointStatic;   // as large as the atlas, made once point lights cast shadows
		void EnsurePointStatic();
		ViewFrustum m_ViewFrustum;           // of the camera: lights and faces out of it are not drawn

		// Shadow casters for current frame
		std::vector<ShadowCasterInfo> m_ShadowCasters;

		// GPU uniform data for depth shaders (binding = 6)
		struct DepthShaderUBOData {
			glm::mat4 LightVP;                    // 64 bytes
			glm::mat4 Model;                       // 64 bytes
			glm::vec4 LightPosAndRange;            // 16 bytes (xyz = pos, w = range)
			int Skinned = 0;                       // 1 = apply bone palette (SSBO binding 4)
			float Entity = 0.0f;                   // opengl/shadow/cutout.glsl: Object Info
			int _pad[2] = { 0, 0 };
			glm::vec4 Tint{ 1.0f };                // opengl/shadow/tint.glsl: color let through by the caster
		};

		// GPU data
		ShadowUniformData m_GPUData;
		Ref<UniformBuffer> m_ShadowUBO;       // binding = 7
		Ref<UniformBuffer> m_DepthShaderUBO;  // binding = 6
		DepthShaderUBOData m_DepthUBOData;

		// Shaders
		Ref<Shader> m_DepthShader;            // Directional + Spot
		Ref<Shader> m_DepthPointShader;       // Point lights (linear depth)

		// Stats
		Statistics m_Stats;
	};

} // namespace Lunex
