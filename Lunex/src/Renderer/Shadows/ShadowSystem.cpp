#include "stpch.h"
#include "ShadowSystem.h"

#include "Scene/Scene.h"
#include "Scene/Entity.h"
#include "Scene/Components.h"
#include "Scene/DrawnMesh.h"
#include "Scene/Lighting/LightSystem.h"
#include "Scene/Camera/EditorCamera.h"
#include "Resources/Mesh/Model.h"
#include "Scene/Camera/CameraData.h"
#include "Renderer/SkinningBuffer.h"
#include "Renderer/PostProcess/PostProcessRenderer.h"
#include "Assets/Materials/MaterialAsset.h"
#include "Assets/Materials/MaterialGraphCompiler.h"
#include "Resources/Render/MaterialInstance.h"
#include "Log/Log.h"
#include "RHI/RHI.h"

#include <glad/glad.h>
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cmath>

namespace Lunex {

	ShadowSystem& ShadowSystem::Get() {
		static ShadowSystem instance;
		return instance;
	}

	// ========================================================================
	// INITIALIZATION / SHUTDOWN
	// ========================================================================

	void ShadowSystem::Initialize(const ShadowConfig& config) {
		if (m_Initialized) return;

		m_Config = config;

		// ---- Atlas layers: allocated on demand (worst case was 100 layers of 2048^2
		// Depth32F = 1.6 GB of VRAM even with a single sun light) ----
		m_AtlasCapacityLimit = MAX_SHADOW_CASCADES + MAX_SHADOW_LIGHTS * 6;
		m_AtlasMaxLayers = MAX_SHADOW_CASCADES + 6;   // sun + one point light to start
		m_LayerOccupancy.resize(m_AtlasMaxLayers, false);

		// ---- All layers use the same resolution (max of all types) ----
		m_AtlasResolution = std::max({ m_Config.DirectionalResolution,
								  m_Config.SpotResolution,
								  m_Config.PointResolution });
		// Point light faces: tiles of PointResolution (a power of two that divides the layers)
		m_PointTileSize = m_AtlasResolution;
		while (m_PointTileSize / 2 >= std::max(m_Config.PointResolution, 64u)) m_PointTileSize /= 2;
		m_PointTiles.Invalidate();

		// ---- Create depth texture array (atlas) via RHI ----
		m_AtlasDepthTexture = RHI::RHITexture2DArray::Create(
			m_AtlasResolution, m_AtlasResolution, m_AtlasMaxLayers,
			RHI::TextureFormat::Depth32F, 1
		);

		m_ShadowSampler = RHI::RHISampler::CreateShadow();
		// The same atlas read as depths (the physical filter looks for what blocks the light)
		RHI::SamplerState depthRead = RHI::SamplerState::Point();
		depthRead.WrapU = depthRead.WrapV = depthRead.WrapW = RHI::WrapMode::ClampToEdge;
		m_DepthReadSampler = RHI::RHISampler::Create(depthRead);

		// ---- Create depth-only FBO via RHI ----
		RHI::FramebufferDesc fboDesc;
		fboDesc.Width = m_AtlasResolution;
		fboDesc.Height = m_AtlasResolution;
		fboDesc.HasDepth = false; // We attach layers dynamically
		fboDesc.DebugName = "ShadowAtlasFBO";
		m_AtlasFBO = RHI::RHIFramebuffer::Create(fboDesc);

		// ---- Create UBO (binding = 7) ----
		m_ShadowUBO = UniformBuffer::Create(sizeof(ShadowUniformData), 7);
		memset(&m_GPUData, 0, sizeof(m_GPUData));

		// ---- Create depth shader UBO (binding = 6) ----
		m_DepthShaderUBO = UniformBuffer::Create(sizeof(DepthShaderUBOData), 6);
		memset(&m_DepthUBOData, 0, sizeof(m_DepthUBOData));

		// ---- Load shaders ----
		m_DepthShader = Shader::Create("assets/shaders/opengl/shadow/depth.glsl");
		m_DepthPointShader = Shader::Create("assets/shaders/opengl/shadow/depth_point.glsl");
		if (RHI::GetCurrentAPI() == RHI::GraphicsAPI::OpenGL) {
			m_TintShader = Shader::Create("assets/shaders/opengl/shadow/tint.glsl");
			EnsureTintTargets(1, 1);   // "nothing tinted" until a transmissive caster shows up

		}

		m_Initialized = true;
		LNX_LOG_INFO("ShadowSystem initialized: atlas {0}x{0} x{1} layers, Depth32F",
			m_AtlasResolution, m_AtlasMaxLayers);
	}

	void ShadowSystem::EnsureAtlasCapacity(uint32_t layers) {
		layers = std::min(layers, m_AtlasCapacityLimit);
		if (layers <= m_AtlasMaxLayers) return;

		uint32_t newCapacity = std::min(m_AtlasCapacityLimit, layers + 6);   // a little headroom
		m_AtlasDepthTexture = RHI::RHITexture2DArray::Create(
			m_AtlasResolution, m_AtlasResolution, newCapacity, RHI::TextureFormat::Depth32F, 1);
		m_AtlasMaxLayers = newCapacity;
		m_LayerOccupancy.assign(m_AtlasMaxLayers, false);
		for (auto& valid : m_CascadeCacheValid) valid = false;   // contents are gone
		m_PointTiles.Invalidate();
		LNX_LOG_INFO("ShadowSystem: atlas grown to {0} layers", m_AtlasMaxLayers);
	}

	void ShadowSystem::Shutdown() {
		if (!m_Initialized) return;

		m_AtlasFBO.reset();
		m_AtlasDepthTexture.reset();
		m_PointStatic.reset();
		m_ShadowSampler.reset();
		m_DepthReadSampler.reset();

		m_DepthShader.reset();
		m_DepthPointShader.reset();
		m_TintShader.reset();
		DestroyTintTargets();
		m_ShadowUBO.reset();
		m_DepthShaderUBO.reset();
		m_ShadowCasters.clear();
		m_LayerOccupancy.clear();
		m_Initialized = false;

		LNX_LOG_INFO("ShadowSystem shut down");
	}

	// ========================================================================
	// PUBLIC UPDATE ENTRY POINTS
	// ========================================================================

	void ShadowSystem::Update(Scene* scene, const EditorCamera& camera) {
		if (!m_Initialized || !m_Enabled || !scene) return;

		LightSystem::Get().SyncFromScene(scene);

		glm::mat4 view = camera.GetViewMatrix();
		glm::mat4 proj = camera.GetProjection();
		glm::vec3 pos = camera.GetPosition();
		float nearClip = camera.GetNearClip();
		float farClip = camera.GetFarClip();

		m_OrthoView = camera.IsOrthographic();
		if (m_OrthoView) {
			// Slab around the focal point, as deep as the visible area is wide
			const float focalDepth = glm::length(camera.GetFocalPoint() - pos);
			const float halfH = 1.0f / std::max(std::abs(proj[1][1]), 1e-6f), halfW = 1.0f / std::max(std::abs(proj[0][0]), 1e-6f);
			const float range = std::clamp(std::max(halfW, halfH) * 1.5f, 2.0f, m_Config.MaxShadowDistance);
			nearClip = std::max(focalDepth - range, 0.05f);
			farClip = focalDepth + range;
		}

		UpdateInternal(scene, view, proj, pos, nearClip, farClip);
	}

	void ShadowSystem::Update(Scene* scene, const Camera& camera, const glm::mat4& cameraTransform) {
		if (!m_Initialized || !m_Enabled || !scene) return;

		LightSystem::Get().SyncFromScene(scene);

		glm::mat4 view = glm::inverse(cameraTransform);
		glm::mat4 proj = camera.GetProjection();
		glm::vec3 pos = glm::vec3(cameraTransform[3]);

		float nearClip = 0.1f;
		float farClip = 1000.0f;

		m_OrthoView = std::abs(proj[3][3] - 1.0f) < 1e-4f;
		if (std::abs(proj[2][3] + 1.0f) < 0.001f) {
			float a = proj[2][2];
			float b = proj[3][2];
			nearClip = b / (a - 1.0f);
			farClip = b / (a + 1.0f);
		}
		else if (m_OrthoView && std::abs(proj[2][2]) > 1e-8f) {
			// glm::ortho: P[2][2] = -2/(f-n), P[3][2] = -(f+n)/(f-n)
			nearClip = std::max((proj[3][2] + 1.0f) / proj[2][2], 0.01f);
			farClip = std::max((proj[3][2] - 1.0f) / proj[2][2], nearClip + 1.0f);
			farClip = std::min(farClip, nearClip + m_Config.MaxShadowDistance);
		}

		UpdateInternal(scene, view, proj, pos, nearClip, farClip);
	}

	// ========================================================================
	// BIND FOR SCENE RENDERING
	// ========================================================================

	void ShadowSystem::BindForSceneRendering() {
		if (!m_Initialized) return;
		if (!m_Enabled) {
			// Make sure shaders see "no shadow casters" instead of stale data from another pass
			ShadowUniformData empty;
			memset(&empty, 0, sizeof(empty));
			m_ShadowUBO->SetData(&empty, sizeof(ShadowUniformData));
			return;
		}

		m_AtlasDepthTexture->Bind(11);
		m_ShadowSampler->Bind(11);
		m_AtlasDepthTexture->Bind(19);
		m_DepthReadSampler->Bind(19);
		if (m_TintDepthTex) {
			glBindTextureUnit(17, m_TintDepthTex);
			glBindTextureUnit(18, m_TintColorTex);
		}

		auto* cmdList = RHI::GetImmediateCommandList();

		// Bind shadow atlas to texture slot 11 (comparison sampler)
		cmdList->SetTexture(m_AtlasDepthTexture.get(), 11);

		// Upload UBO
		m_ShadowUBO->SetData(&m_GPUData, sizeof(ShadowUniformData));
	}

	// ========================================================================
	// CONFIGURATION
	// ========================================================================

	void ShadowSystem::SetConfig(const ShadowConfig& config) {
		m_Authored = config;
		m_DrawnQuality = Quality::Get();
		UseConfig(Quality::Shadows(config));
	}

	void ShadowSystem::UseConfig(const ShadowConfig& config) {
		bool needsResize = (config.DirectionalResolution != m_Config.DirectionalResolution ||
			config.SpotResolution != m_Config.SpotResolution ||
			config.PointResolution != m_Config.PointResolution);
		if (config.CSMCascadeCount != m_Config.CSMCascadeCount || config.MaxShadowDistance != m_Config.MaxShadowDistance ||
			config.CSMSplitLambda != m_Config.CSMSplitLambda) {
			for (auto& valid : m_CascadeCacheValid) valid = false;
		}
		m_Config = config;

		if (needsResize && m_Initialized) {
			Shutdown();
			Initialize(config);
		}
	}

	// ========================================================================
	// INTERNAL UPDATE PIPELINE
	// ========================================================================

	void ShadowSystem::UpdateInternal(
		Scene* scene,
		const glm::mat4& cameraView,
		const glm::mat4& cameraProj,
		const glm::vec3& cameraPos,
		float cameraNear,
		float cameraFar)
	{
		LNX_PROFILE_FUNCTION();

		if (m_DrawnQuality != Quality::Get()) {
			m_DrawnQuality = Quality::Get();
			UseConfig(Quality::Shadows(m_Authored));
			// (the maps that are kept may hold other levels of detail)
			for (auto& valid : m_CascadeCacheValid) valid = false;
			m_PointTiles.Invalidate();
		}
		m_Stats = {};
		m_ViewFrustum = ViewFrustum::FromViewProjection(cameraProj * cameraView);

		// 1. Collect lights that cast shadows
		CollectShadowCasters(cameraPos);

		if (m_ShadowCasters.empty()) {
			// No shadow casters - zero out GPU data
			memset(&m_GPUData, 0, sizeof(m_GPUData));
			m_ShadowUBO->SetData(&m_GPUData, sizeof(ShadowUniformData));
			return;
		}

		// 2. Allocate atlas layers
		AllocateAtlasLayers();

		// 3. Compute light-space matrices
		ComputeLightMatrices(cameraView, cameraProj, cameraNear, cameraFar);

		// 4. Render depth into shadow atlas
		RenderShadowMaps(scene);
		m_FrameIndex++;

		// 5. Upload GPU data
		UploadGPUData();
	}

	// ========================================================================
	// STEP 1: COLLECT SHADOW CASTERS
	// ========================================================================

	void ShadowSystem::CollectShadowCasters(const glm::vec3& cameraPos) {
		m_ShadowCasters.clear();
		std::fill(m_LayerOccupancy.begin(), m_LayerOccupancy.end(), false);

		const auto& lights = LightSystem::Get().GetAllLights();

		for (int i = 0; i < static_cast<int>(lights.size()); ++i) {
			const auto& light = lights[i];
			if (!light.IsActive || !light.Properties.CastShadows) continue;

			ShadowCasterInfo info;
			info.LightIndex = i;
			info.Owner = light.EntityHandle;
			info.Position = light.WorldPosition;
			info.Direction = light.WorldDirection;
			info.Range = light.Properties.Range;
			info.InnerCone = light.Properties.InnerConeAngle;
			info.OuterCone = light.Properties.OuterConeAngle;
			info.Bias = light.Properties.ShadowBias;
			info.NormalBias = light.Properties.ShadowNormalBias;

			switch (light.Properties.Type) {
			case LightType::Directional:
				info.Type = ShadowType::Directional_CSM;
				info.Priority = 10000.0f; // Directional lights always have highest priority
				info.Bias = m_Config.DirectionalBias;
				info.NormalBias = m_Config.DefaultNormalBias;
				break;
			case LightType::Spot:
				info.Type = ShadowType::Spot;
				info.Priority = 100.0f / (glm::distance(cameraPos, light.WorldPosition) + 1.0f);
				info.Bias = m_Config.SpotBias;
				info.NormalBias = m_Config.DefaultNormalBias;
				break;
			case LightType::Point:
				info.Type = ShadowType::Point_Cubemap;
				info.Priority = 50.0f / (glm::distance(cameraPos, light.WorldPosition) + 1.0f);
				info.Bias = m_Config.PointBias;
				info.NormalBias = m_Config.DefaultNormalBias;
				break;
			case LightType::Area:   // emissive mesh: cube map from its center
				info.Type = ShadowType::Point_Cubemap;
				info.Priority = 25.0f / (glm::distance(cameraPos, light.WorldPosition) + 1.0f);
				info.Bias = m_Config.PointBias;
				info.NormalBias = m_Config.DefaultNormalBias;
				break;
			default:
				continue;
			}
			// A light whose reach is out of view lights nothing that is seen (range 0: it reaches everywhere)
			if (info.Type != ShadowType::Directional_CSM && info.Range > 0.0f && !m_ViewFrustum.IntersectsSphere(info.Position, info.Range))
				continue;

			m_ShadowCasters.push_back(info);
		}

		std::sort(m_ShadowCasters.begin(), m_ShadowCasters.end(),
			[](const ShadowCasterInfo& a, const ShadowCasterInfo& b) {
				return a.Priority > b.Priority;
			});

		if (m_ShadowCasters.size() > MAX_SHADOW_LIGHTS) {
			m_ShadowCasters.resize(MAX_SHADOW_LIGHTS);
		}
	}

	// ========================================================================
	// STEP 2: ALLOCATE ATLAS LAYERS
	// ========================================================================

	void ShadowSystem::AllocateAtlasLayers() {
		// Sun cascades and spot lights take whole layers; point light faces are tiles packed in the layers after them
		const uint32_t perRow = std::max(1u, m_AtlasResolution / m_PointTileSize);
		const uint32_t tilesPerLayer = perRow * perRow;
		uint32_t wholeLayers = 0, pointFaces = 0;
		for (const auto& caster : m_ShadowCasters) {
			switch (caster.Type) {
				case ShadowType::Directional_CSM: wholeLayers += m_Config.CSMCascadeCount; break;
				case ShadowType::Spot: wholeLayers += 1; break;
				case ShadowType::Point_Cubemap: pointFaces += 6; break;
				default: break;
			}
		}
		// Grow the atlas first if this frame needs more layers than allocated
		EnsureAtlasCapacity(wholeLayers + (pointFaces + tilesPerLayer - 1) / tilesPerLayer);

		int nextLayer = 0;

		for (auto& caster : m_ShadowCasters) {
			if (caster.Type == ShadowType::Point_Cubemap) continue;
			switch (caster.Type) {
			case ShadowType::Directional_CSM:
				caster.LayerCount = m_Config.CSMCascadeCount;
				caster.NumMatrices = m_Config.CSMCascadeCount;
				break;
			case ShadowType::Spot:
				caster.LayerCount = 1;
				caster.NumMatrices = 1;
				break;
			default:
				caster.LayerCount = 0;
				break;
			}

			if (nextLayer + caster.LayerCount > static_cast<int>(m_AtlasMaxLayers)) {
				caster.AtlasFirstLayer = -1;
				continue;
			}

			caster.AtlasFirstLayer = nextLayer;
			for (int j = 0; j < caster.LayerCount; ++j) {
				m_LayerOccupancy[nextLayer + j] = true;
			}
			nextLayer += caster.LayerCount;
		}

		const float scale = static_cast<float>(m_PointTileSize) / static_cast<float>(m_AtlasResolution);
		uint32_t tile = 0;
		for (auto& caster : m_ShadowCasters) {
			if (caster.Type != ShadowType::Point_Cubemap) continue;
			caster.LayerCount = 0;
			caster.NumMatrices = 6;
			if (nextLayer + (tile + 5) / tilesPerLayer >= m_AtlasMaxLayers) {
				caster.AtlasFirstLayer = -1;
				continue;
			}
			for (int f = 0; f < 6; ++f, ++tile) {
				const uint32_t layer = nextLayer + tile / tilesPerLayer, cell = tile % tilesPerLayer;
				caster.FaceRect[f] = glm::vec4((cell % perRow) * scale, (cell / perRow) * scale, scale, static_cast<float>(layer));
				m_LayerOccupancy[layer] = true;
			}
			caster.AtlasFirstLayer = static_cast<int>(caster.FaceRect[0].w);
		}
	}

	// ========================================================================
	// STEP 3: COMPUTE LIGHT MATRICES
	// ========================================================================

	void ShadowSystem::ComputeLightMatrices(
		const glm::mat4& cameraView,
		const glm::mat4& cameraProj,
		float cameraNear, float cameraFar)
	{
		for (auto& caster : m_ShadowCasters) {
			if (caster.AtlasFirstLayer < 0) continue;

			switch (caster.Type) {
			case ShadowType::Directional_CSM: {
				m_ShadowFar = m_OrthoView ? cameraFar : std::min(cameraFar, m_Config.MaxShadowDistance);
				auto cascades = CascadedShadowMap::CalculateCascades(
					cameraView, cameraProj,
					caster.Direction,
					cameraNear,
					m_ShadowFar,
					m_Config.CSMCascadeCount,
					m_Config.CSMSplitLambda,
					m_Config.DirectionalResolution
				);
				for (uint32_t c = 0; c < cascades.size() && c < MAX_SHADOW_CASCADES; ++c) {
					caster.ViewProjections[c] = cascades[c].ViewProjection;
					caster.CascadeSplitDepths[c] = cascades[c].SplitDepth;
					caster.CascadeTexelSizes[c] = cascades[c].TexelWorldSize;
					caster.CascadeDepthRanges[c] = cascades[c].DepthRange;
				}
				break;
			}

			case ShadowType::Spot: {
				float outerAngle = glm::radians(caster.OuterCone);
				float fov = outerAngle * 2.0f;
				fov = glm::clamp(fov, glm::radians(1.0f), glm::radians(179.0f));

				glm::mat4 proj = glm::perspective(fov, 1.0f, 0.1f, caster.Range);
				glm::mat4 view = glm::lookAt(
					caster.Position,
					caster.Position + caster.Direction,
					glm::abs(glm::dot(caster.Direction, glm::vec3(0, 1, 0))) > 0.999f
					? glm::vec3(0, 0, 1) : glm::vec3(0, 1, 0)
				);
				caster.ViewProjections[0] = proj * view;
				break;
			}

			case ShadowType::Point_Cubemap: {
				float nearPlane = 0.05f;
				// Slightly wider than 90 degrees: no seams between the faces
				glm::mat4 proj = glm::perspective(2.0f * std::atan(1.0f + 16.0f / static_cast<float>(std::max(m_PointTileSize, 64u))), 1.0f, nearPlane, caster.Range);

				struct FaceDir { glm::vec3 target; glm::vec3 up; };
				FaceDir faces[6] = {
					{{ 1, 0, 0}, {0,-1, 0}},
					{{-1, 0, 0}, {0,-1, 0}},
					{{ 0, 1, 0}, {0, 0, 1}},
					{{ 0,-1, 0}, {0, 0,-1}},
					{{ 0, 0, 1}, {0,-1, 0}},
					{{ 0, 0,-1}, {0,-1, 0}},
				};

				for (int f = 0; f < 6; ++f) {
					glm::mat4 view = glm::lookAt(
						caster.Position,
						caster.Position + faces[f].target,
						faces[f].up
					);
					caster.ViewProjections[f] = proj * view;
					caster.FaceVisible[f] = ShadowTileReachesView(m_ViewFrustum, caster.ViewProjections[f], caster.Position);
				}
				break;
			}

			default:
				break;
			}
		}
	}

	// ========================================================================
	// STEP 4: RENDER SHADOW MAPS
	// ========================================================================

	void ShadowSystem::RenderShadowMaps(Scene* scene) {
		LNX_PROFILE_FUNCTION();

		auto* cmd = RHI::GetImmediateCommandList();

		// Save current state
		int prevViewport[4];
		cmd->GetViewport(prevViewport);
		uint64_t prevFBO = cmd->GetBoundFramebuffer();

		// Save cull state (RHI)
		RHI::CullMode prevCullMode = RHI::CullMode::None;
		{
			const GLboolean prevCullEnabledGL = glIsEnabled(GL_CULL_FACE);
			if (!prevCullEnabledGL) {
				prevCullMode = RHI::CullMode::None;
			}
			else {
				GLint prevCullFaceModeGL = GL_BACK;
				glGetIntegerv(GL_CULL_FACE_MODE, &prevCullFaceModeGL);
				prevCullMode = (prevCullFaceModeGL == GL_FRONT) ? RHI::CullMode::Front : RHI::CullMode::Back;
			}
		}

		// Disable culling for shadow pass (matches reference)
		cmd->SetCullMode(RHI::CullMode::None);

		uint64_t fboHandle = m_AtlasFBO->GetNativeHandle();
		uint64_t texHandle = m_AtlasDepthTexture->GetNativeHandle();

		// Bind our FBO
		cmd->BindFramebufferByHandle(fboHandle);

		// No color attachment - depth only
		cmd->SetNoColorOutput();

		// Enable depth writing, disable color
		cmd->SetColorMask(false, false, false, false);
		cmd->SetDepthTestEnabled(true);
		cmd->SetDepthMask(true);
		cmd->SetDepthFunc(RHI::CompareFunc::Less);

		uint32_t res = m_AtlasResolution;

		// Transmissive casters present? They leave the opaque maps and get tint layers
		m_TintCastersPresent = false;
		if (m_TintShader) {
			auto meshes = scene->GetAllEntitiesWith<TransformComponent, MeshComponent, MaterialComponent>();
			for (auto entityID : meshes) {
				auto& mc = meshes.get<MaterialComponent>(entityID);
				Ref<MaterialAsset> asset = mc.Instance ? mc.Instance->GetBaseAsset() : nullptr;
				MaterialGraph::GraphRuntime* runtime = (asset && asset->UsesNodeGraph()) ? asset->GetGraphRuntime() : nullptr;
				if (runtime && runtime->GetCompiled().IsValid() && runtime->GetCompiled().CastsTintedShadow()) { m_TintCastersPresent = true; break; }
			}
			if (m_TintCastersPresent) EnsureTintTargets(std::max(256u, m_AtlasResolution / 2), m_AtlasMaxLayers);
			else if (m_TintLayers > 1) EnsureTintTargets(1, 1);   // drop the big targets: nothing tinted
		}
		struct TintLayer { glm::mat4 VP; int Layer; LodView Lod; };
		std::vector<TintLayer> tintLayers;
		GatherCasters(scene);

		for (auto& caster : m_ShadowCasters) {
			if (caster.AtlasFirstLayer < 0) continue;

			if (caster.Type == ShadowType::Point_Cubemap) continue;   // RenderPointTiles
			{
				// Directional / Spot: standard depth shader
				m_DepthShader->Bind();

				// Disable face culling to capture all geometry
			 cmd->SetCullMode(RHI::CullMode::None);

				// Far cascades of the sun are refreshed every N frames (see FarCascadeUpdateInterval)
				const bool isSun = (caster.Type == ShadowType::Directional_CSM);
				if (isSun && glm::length(caster.Direction - m_CachedSunDirection) > 1e-4f) {
					for (auto& valid : m_CascadeCacheValid) valid = false;   // sun moved: refresh all
					m_CachedSunDirection = caster.Direction;
				}

				for (int m = 0; m < caster.NumMatrices; ++m) {
					int layer = caster.AtlasFirstLayer + m;

					if (isSun && m < static_cast<int>(MAX_SHADOW_CASCADES)) {
						const uint32_t interval = std::max(1u, m_Config.FarCascadeUpdateInterval);
						const bool farCascade = m >= 2;
						const bool due = ((m_FrameIndex + static_cast<uint64_t>(m)) % interval) == 0;
						if (farCascade && !due && m_CascadeCacheValid[m]) {
							// Keep last frame's map AND the matrix it was rendered with
							caster.ViewProjections[m] = m_CachedCascadeVP[m];
							caster.CascadeTexelSizes[m] = m_CachedCascadeTexel[m];
							continue;
						}
						m_CachedCascadeVP[m] = caster.ViewProjections[m];
						m_CachedCascadeTexel[m] = caster.CascadeTexelSizes[m];
						m_CascadeCacheValid[m] = true;
					}

					cmd->AttachDepthTextureLayer(fboHandle, texHandle, layer);
					cmd->SetViewport(0.0f, 0.0f, static_cast<float>(res), static_cast<float>(res));
					cmd->ClearDepthOnly();

					// Polygon offset bias
					cmd->SetPolygonOffset(true, caster.Bias * 2.0f, caster.Bias * 2.0f);

					m_DepthUBOData.LightVP = caster.ViewProjections[m];
					// (the sun's texels are those of DirectionalResolution, over a layer that may be larger)
					m_Lod = isSun ? LodView::ForShadow(glm::vec3(0.0f), res / (caster.CascadeTexelSizes[m] * m_Config.DirectionalResolution), true)
						: LodView::ForShadow(caster.Position, 0.5f * res / std::tan(glm::radians(glm::clamp(caster.OuterCone, 0.5f, 89.5f))), false);
					RenderShadowCasters(caster.ViewProjections[m], false, false, caster.Type == ShadowType::Spot ? caster.Owner : 0xFFFFFFFFu);

					cmd->SetPolygonOffset(false);
					if (m_TintCastersPresent) tintLayers.push_back({ caster.ViewProjections[m], layer, m_Lod });

					if (caster.Type == ShadowType::Directional_CSM) {
						m_Stats.CascadesRendered++;
					}
					else {
						m_Stats.SpotMapsRendered++;
					}
				}
				m_Stats.ShadowMapsRendered++;
			}
		}

		RenderPointTiles();

		// Tinted shadows of transmissive casters (raw GL: OpenGL renderer only)
		for (const auto& t : tintLayers) { m_Lod = t.Lod; RenderTintLayer(t.VP, t.Layer); }
		if (!tintLayers.empty()) {
			cmd->BindFramebufferByHandle(fboHandle);
			glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);   // what the command list expects
		}

		// Restore ALL state that was modified
		cmd->SetColorMask(true, true, true, true);

		// Restore cull state exactly as it was (via RHI)
		cmd->SetCullMode(prevCullMode);

		cmd->SetPolygonOffset(false);
		cmd->SetDepthFunc(RHI::CompareFunc::Less);
		cmd->SetDepthMask(true);
		cmd->SetDepthTestEnabled(true);

		// Restore previously bound FBO (NOT 0 — the editor scene FBO was bound)
		cmd->BindFramebufferByHandle(prevFBO);
		cmd->SetViewport(static_cast<float>(prevViewport[0]), static_cast<float>(prevViewport[1]),
			static_cast<float>(prevViewport[2]), static_cast<float>(prevViewport[3]));

		// Restore draw buffers on the restored FBO (shadow pass set GL_NONE on the atlas FBO,
		// but rebinding the scene FBO needs its draw buffers to be valid)
		if (prevFBO != 0) {
			cmd->SetDrawBuffers({ 0, 1 });
		}
	}

	// ========================================================================
	// RENDER SHADOW CASTERS (frustum-culled, shared by all light types)
	// ========================================================================

	// Color a transmissive material lets through (zero = opaque caster)
	static glm::vec3 ShadowTintOf(Entity entity) {
		if (!entity.HasComponent<MaterialComponent>()) return glm::vec3(0.0f);
		auto& mc = entity.GetComponent<MaterialComponent>();
		Ref<MaterialAsset> asset = mc.Instance ? mc.Instance->GetBaseAsset() : nullptr;
		if (!asset || !asset->UsesNodeGraph()) return glm::vec3(0.0f);
		MaterialGraph::GraphRuntime* runtime = asset->GetGraphRuntime();
		if (!runtime || !runtime->GetCompiled().IsValid() || !runtime->GetCompiled().CastsTintedShadow()) return glm::vec3(0.0f);
		return runtime->GetCompiled().ShadowTint;
	}

	namespace {
		// What fades (blended, without transmission) casts none, as under Vulkan
		bool CastsNothing(const Ref<MaterialAsset>& asset) {
			const MaterialGraph::GraphRuntime* runtime = asset && asset->UsesNodeGraph() ? asset->GetGraphRuntime() : nullptr;
			return runtime && runtime->IsBlended() && !runtime->GetCompiled().Transmissive;
		}

		bool HasHoles(const Ref<MaterialAsset>& asset) {
			const MaterialGraph::GraphRuntime* runtime = asset && asset->UsesNodeGraph() ? asset->GetGraphRuntime() : nullptr;
			return runtime && runtime->HasHoles();
		}

		// Its holes are the same as long as this is (0: they move, a new shadow each frame)
		uint64_t CutSignature(const MaterialAsset& asset, const MaterialInstance* instance, uint64_t h) {
			using H = ShadowTileCache;
			const auto& compiled = asset.GetGraphRuntime()->GetCompiled();
			if (compiled.UsesTime) return 0;
			h = H::Mix(H::Mix(H::Mix(h, reinterpret_cast<uint64_t>(&asset)), compiled.CodeHash), asset.GetNodeGraph()->GetVersion());
			if (instance) for (const auto& [name, value] : instance->GetGraphParameters()) h = H::MixBytes(H::Mix(h, std::hash<std::string>{}(name)), &value, sizeof(value));
			return h | 1;
		}
	}

	void ShadowSystem::GatherCasters(Scene* scene) {
		using H = ShadowTileCache;
		m_Casters.clear();
		auto view = scene->GetAllEntitiesWith<TransformComponent, MeshComponent>();
		for (auto entityID : view) {
			Entity entity{ entityID, scene };
			auto& mesh = entity.GetComponent<MeshComponent>();
			if (!mesh.MeshModel || scene->IsHidden(entityID)) continue;
			const DrawnMesh drawn = DrawnMeshOf(*scene, entity);
			const glm::mat4& world = drawn.World;
			// Transmissive (glass) casters: tinted layers on OpenGL, no opaque shadow anywhere
			const glm::vec3 tint = m_TintShader ? ShadowTintOf(entity) : glm::vec3(0.0f);
			// Animated meshes cast shadows with their current pose
			const std::vector<glm::mat4>* bones = drawn.Shown->IsSkinned() ? drawn.Palette : nullptr;
			const MaterialComponent* material = m_TintShader && entity.HasComponent<MaterialComponent>() ? &entity.GetComponent<MaterialComponent>() : nullptr;
			const Ref<MaterialAsset> own = material && material->Instance ? material->Instance->GetBaseAsset() : nullptr;
			const bool each = m_TintShader && mesh.DrawsSubmeshMaterials(material && !material->IsDefaultMaterial());
			uint32_t index = 0;
			for (const auto& submesh : drawn.Shown->GetMeshes()) {
				const Ref<MaterialAsset> imported = each ? mesh.GetSubmeshMaterial(index) : nullptr;
				const Ref<MaterialAsset>& look = imported ? imported : own;
				index++;
				VertexArray* va = submesh->GetVertexArray().get();
				if (!va || CastsNothing(look)) continue;
				Caster c;
				if (HasHoles(look)) {
					c.Cut = look.get();
					c.CutInstance = imported ? nullptr : material->Instance.get();
				}
				c.Geometry = va;
				c.IndexCount = static_cast<uint32_t>(submesh->GetIndices().size());
				c.Model = world;
				Mesh::TransformAABB(world, submesh->GetAABBMin(), submesh->GetAABBMax(), c.Min, c.Max);
				c.Skinned = submesh->IsSkinned();
				c.Source = submesh.get();
				if (mesh.Wind && drawn.Shown->Sways() && !drawn.Shown->IsSkinned()) c.Wind = mesh.Wind.get();
				if (drawn.Pieces) { c.Min = drawn.Pieces->Min; c.Max = drawn.Pieces->Max; }
				else if (c.Skinned || c.Wind) {
					// The bounds are of the rest pose: a moving pose (or the wind) reaches a little further
					const glm::vec3 grow = (c.Max - c.Min) * 0.25f + glm::vec3(0.25f);
					c.Min -= grow;
					c.Max += grow;
				}
				c.Center = (c.Min + c.Max) * 0.5f;
				c.Radius = glm::length(c.Max - c.Min) * 0.5f;
				c.Entity = static_cast<uint32_t>(entityID);
				c.Bones = bones;
				c.Tint = tint;
				c.Identity = H::Mix(H::Mix(H::kSeed, c.Entity), reinterpret_cast<uint64_t>(submesh.get()));
				if (!c.Wind && (!(c.Skinned && bones) || drawn.Pieces)) {   // (what sways never keeps still)
					uint64_t h = H::Mix(H::Mix(H::kSeed, reinterpret_cast<uint64_t>(va)), c.IndexCount);
					h = H::Mix(H::Mix(h, submesh->GetVertexVersion()), submesh->GetIndexVersion());
					if (drawn.Pieces) h = H::Mix(h, drawn.Pieces->Version);
					c.Signature = H::MixBytes(h, &world, sizeof(glm::mat4)) | 1;
					if (c.Cut) c.Signature = CutSignature(*c.Cut, c.CutInstance, c.Signature);
				}
				m_Casters.push_back(c);
			}
		}
	}

	bool ShadowSystem::BindCut(const Caster& c, bool point) {
		using Mode = MaterialGraph::GraphRuntime::Mode;
		return c.Cut->GetGraphRuntime()->Bind(point ? Mode::PointShadow : Mode::Shadow, *c.Cut->GetNodeGraph(),
			c.CutInstance ? &c.CutInstance->GetGraphParameters() : nullptr) != nullptr;
	}

	void ShadowSystem::DrawCaster(const Caster& c, Shader& solid, bool point) {
		const bool cut = c.Cut && BindCut(c, point);
		m_DepthUBOData.Entity = static_cast<float>(c.Entity);
		m_DepthUBOData.Model = c.Model;
		m_DepthUBOData.Tint = glm::vec4(c.Tint, 1.0f);
		m_DepthUBOData.Skinned = c.Wind ? (SkinningBuffer::Upload(c.Wind) ? 2 : 0) : SkinningBuffer::Upload(c.Bones);
		m_DepthShaderUBO->SetData(&m_DepthUBOData, sizeof(DepthShaderUBOData));
		c.Source->DrawGeometry(c.Source->LevelFor(c.Model, m_Lod));
		m_Stats.ShadowDrawCalls++;
		if (cut) solid.Bind();
	}

	void ShadowSystem::RenderShadowCasters(const glm::mat4& lightVP, bool cullNearPlane, bool tinted, uint32_t ignoredEntity) {
		ViewFrustum frustum = ViewFrustum::FromViewProjection(lightVP);
		for (const Caster& c : m_Casters) {
			if (c.Entity == ignoredEntity) continue;
			const bool transmissive = c.Tint.x + c.Tint.y + c.Tint.z > 0.003f;
			if (transmissive != tinted) continue;
			bool visible = true;
			for (int p = 0; p < 6 && visible; ++p) {
				if (!cullNearPlane && p == ViewFrustum::Near) continue;
				const auto& plane = frustum.Planes[p];
				glm::vec3 positive(
					plane.Normal.x >= 0.0f ? c.Max.x : c.Min.x,
					plane.Normal.y >= 0.0f ? c.Max.y : c.Min.y,
					plane.Normal.z >= 0.0f ? c.Max.z : c.Min.z);
				if (plane.DistanceToPoint(positive) < 0.0f) visible = false;
			}
			if (!visible) { m_Stats.ShadowCulled++; continue; }
			DrawCaster(c, tinted ? *m_TintShader : *m_DepthShader, false);
		}
	}

	void ShadowSystem::RenderPointTiles() {
		using H = ShadowTileCache;
		// The faces of the point lights, as tiles
		struct Face { const ShadowCasterInfo* Light; int Index; };
		std::vector<ShadowTileKey> tiles;
		std::vector<Face> faces;
		for (const auto& caster : m_ShadowCasters) {
			if (caster.Type != ShadowType::Point_Cubemap || caster.AtlasFirstLayer < 0) continue;
			for (int f = 0; f < 6; ++f) {
				uint64_t place = H::MixBytes(H::Mix(H::kSeed, m_PointTileSize), &caster.FaceRect[f], sizeof(glm::vec4));
				place = H::MixBytes(place, &caster.Bias, sizeof(float));
				tiles.push_back({ caster.ViewProjections[f], caster.Position, caster.Range, static_cast<int>(caster.Owner), caster.FaceVisible[f], place });
				faces.push_back({ &caster, f });
			}
			m_Stats.ShadowMapsRendered++;
		}
		if (tiles.empty()) return;
		EnsurePointStatic();
		// Opaque casters only (transmissive ones tint the light instead)
		std::vector<ShadowCasterKey> keys;
		std::vector<uint32_t> opaque;
		keys.reserve(m_Casters.size());
		opaque.reserve(m_Casters.size());
		for (uint32_t i = 0; i < m_Casters.size(); ++i) {
			const Caster& c = m_Casters[i];
			if (c.Tint.x + c.Tint.y + c.Tint.z > 0.003f) continue;
			keys.push_back({ c.Center, c.Radius, static_cast<int>(c.Entity), c.Identity, c.Signature });
			opaque.push_back(i);
		}
		const ShadowTilePlan plan = m_PointTiles.Plan(tiles, keys);
		if (plan.Static.empty() && plan.Moving.empty()) return;

		auto* cmd = RHI::GetImmediateCommandList();
		const uint64_t fboHandle = m_AtlasFBO->GetNativeHandle();
		const uint64_t texHandle = m_AtlasDepthTexture->GetNativeHandle();
		const uint64_t staticHandle = m_PointStatic->GetNativeHandle();
		const GLboolean scissorWas = glIsEnabled(GL_SCISSOR_TEST);
		glEnable(GL_SCISSOR_TEST);
		m_DepthPointShader->Bind();
		cmd->SetCullMode(RHI::CullMode::None);
		const float res = static_cast<float>(m_AtlasResolution);
		const GLsizei size = static_cast<GLsizei>(m_PointTileSize);
		// Texels of a tile: x, y, layer
		auto placeOf = [&](uint32_t index) {
			const Face& face = faces[index];
			const glm::vec4& rect = face.Light->FaceRect[face.Index];
			return glm::ivec3(static_cast<int>(std::round(rect.x * res)), static_cast<int>(std::round(rect.y * res)), static_cast<int>(rect.w));
		};
		// clear: the static atlas (its still casters, drawn again), else the moving ones over the atlas
		auto drawTile = [&](const ShadowTilePlan::Tile& tile, bool clear) {
			const Face& face = faces[tile.Index];
			const glm::ivec3 p = placeOf(tile.Index);
			cmd->AttachDepthTextureLayer(fboHandle, clear ? staticHandle : texHandle, static_cast<uint32_t>(p.z));
			cmd->SetViewport(static_cast<float>(p.x), static_cast<float>(p.y), static_cast<float>(size), static_cast<float>(size));
			glScissor(p.x, p.y, size, size);
			if (clear) { cmd->ClearDepthOnly(); m_Stats.PointFacesRendered++; }
			cmd->SetPolygonOffset(true, face.Light->Bias * 4.0f, face.Light->Bias * 4.0f);
			m_DepthUBOData.LightVP = face.Light->ViewProjections[face.Index];
			m_DepthUBOData.LightPosAndRange = glm::vec4(face.Light->Position, face.Light->Range);
			m_Lod = LodView::ForShadow(face.Light->Position, 0.5f * size / (1.0f + 16.0f / static_cast<float>(std::max(m_PointTileSize, 64u))), false);
			for (uint32_t k : tile.Casters) DrawCaster(m_Casters[opaque[k]], *m_DepthPointShader, true);
		};
		// Still casters into the static tiles that changed, those tiles into the atlas, then what moves over them
		for (const ShadowTilePlan::Tile& tile : plan.Static) drawTile(tile, true);
		for (const uint32_t index : plan.Copies) {
			const glm::ivec3 p = placeOf(index);
			glCopyImageSubData(static_cast<GLuint>(staticHandle), GL_TEXTURE_2D_ARRAY, 0, p.x, p.y, p.z,
				static_cast<GLuint>(texHandle), GL_TEXTURE_2D_ARRAY, 0, p.x, p.y, p.z, size, size, 1);
		}
		for (const ShadowTilePlan::Tile& tile : plan.Moving) drawTile(tile, false);
		cmd->SetPolygonOffset(false);
		if (!scissorWas) glDisable(GL_SCISSOR_TEST);
	}

	void ShadowSystem::EnsurePointStatic() {
		if (m_PointStatic && m_PointStatic->GetArrayLayers() == m_AtlasMaxLayers) return;
		m_PointStatic = RHI::RHITexture2DArray::Create(m_AtlasResolution, m_AtlasResolution, m_AtlasMaxLayers, RHI::TextureFormat::Depth32F, 1);
		m_PointTiles.Invalidate();
	}

	// ========================================================================
	// TINTED SHADOWS (OpenGL)
	// ========================================================================

	void ShadowSystem::EnsureTintTargets(uint32_t resolution, uint32_t layers) {
		if (m_TintDepthTex && m_TintResolution == resolution && m_TintLayers == layers) return;
		DestroyTintTargets();
		m_TintResolution = resolution;
		m_TintLayers = layers;
		glCreateTextures(GL_TEXTURE_2D_ARRAY, 1, &m_TintDepthTex);
		glTextureStorage3D(m_TintDepthTex, 1, GL_DEPTH_COMPONENT32F, resolution, resolution, layers);
		glCreateTextures(GL_TEXTURE_2D_ARRAY, 1, &m_TintColorTex);
		glTextureStorage3D(m_TintColorTex, 1, GL_RGBA8, resolution, resolution, layers);
		for (GLuint tex : { m_TintDepthTex, m_TintColorTex }) {
			glTextureParameteri(tex, GL_TEXTURE_MIN_FILTER, tex == m_TintDepthTex ? GL_NEAREST : GL_LINEAR);
			glTextureParameteri(tex, GL_TEXTURE_MAG_FILTER, tex == m_TintDepthTex ? GL_NEAREST : GL_LINEAR);
			glTextureParameteri(tex, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
			glTextureParameteri(tex, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		}
		glTextureParameteri(m_TintDepthTex, GL_TEXTURE_COMPARE_MODE, GL_NONE);
		// Untouched layers: far depth (nothing in front), white light
		const float one = 1.0f;
		const float white[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
		glClearTexImage(m_TintDepthTex, 0, GL_DEPTH_COMPONENT, GL_FLOAT, &one);
		glClearTexImage(m_TintColorTex, 0, GL_RGBA, GL_FLOAT, white);
		if (!m_TintFBO) glCreateFramebuffers(1, &m_TintFBO);
	}

	void ShadowSystem::DestroyTintTargets() {
		if (m_TintDepthTex) glDeleteTextures(1, &m_TintDepthTex);
		if (m_TintColorTex) glDeleteTextures(1, &m_TintColorTex);
		if (m_TintFBO) glDeleteFramebuffers(1, &m_TintFBO);
		m_TintDepthTex = m_TintColorTex = m_TintFBO = 0;
		m_TintResolution = m_TintLayers = 0;
	}

	void ShadowSystem::RenderTintLayer(const glm::mat4& lightVP, int layer) {
		if (!m_TintFBO || !m_TintShader || layer < 0 || static_cast<uint32_t>(layer) >= m_TintLayers) return;
		glNamedFramebufferTextureLayer(m_TintFBO, GL_DEPTH_ATTACHMENT, m_TintDepthTex, 0, layer);
		glNamedFramebufferTextureLayer(m_TintFBO, GL_COLOR_ATTACHMENT0, m_TintColorTex, 0, layer);
		glNamedFramebufferDrawBuffer(m_TintFBO, GL_COLOR_ATTACHMENT0);
		glBindFramebuffer(GL_FRAMEBUFFER, m_TintFBO);
		glViewport(0, 0, static_cast<GLsizei>(m_TintResolution), static_cast<GLsizei>(m_TintResolution));
		glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
		glDepthMask(GL_TRUE);
		const float one = 1.0f;
		const float white[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
		glClearNamedFramebufferfv(m_TintFBO, GL_COLOR, 0, white);
		glClearNamedFramebufferfv(m_TintFBO, GL_DEPTH, 0, &one);
		m_TintShader->Bind();
		m_DepthUBOData.LightVP = lightVP;
		RenderShadowCasters(lightVP, false, true);
	}

	// ========================================================================
	// STEP 5: UPLOAD GPU DATA
	// ========================================================================

	void ShadowSystem::UploadGPUData() {
		memset(&m_GPUData, 0, sizeof(m_GPUData));

		m_GPUData.NumShadowLights = static_cast<int>(m_ShadowCasters.size());
		m_GPUData.CSMCascadeCount = m_Config.CSMCascadeCount;
		m_GPUData.MaxShadowDistance = m_OrthoView && m_ShadowFar > 0.0f ? m_ShadowFar : m_Config.MaxShadowDistance;
		m_GPUData.DistanceSofteningStart = m_Config.DistanceSofteningStart;
		m_GPUData.DistanceSofteningMax = m_Config.DistanceSofteningMax;
		m_GPUData.SkyTintStrength = m_Config.EnableSkyColorTint ? m_Config.SkyTintStrength : 0.0f;
		m_GPUData.FilterMode = m_Config.FilterMode;
		// Physical: the tangent of the sun's angular radius instead of a fixed penumbra
		m_GPUData.Softness = m_Config.FilterMode == 2 ? std::tan(glm::radians(PostProcessRenderer::GetConfig().PathTracer.SunAngle) * 0.5f) : m_Config.Softness;

		// Fill cascade data from first directional light
		for (const auto& caster : m_ShadowCasters) {
			if (caster.Type == ShadowType::Directional_CSM && caster.AtlasFirstLayer >= 0) {
				for (uint32_t c = 0; c < m_Config.CSMCascadeCount && c < MAX_SHADOW_CASCADES; ++c) {
					m_GPUData.Cascades[c].ViewProjection = caster.ViewProjections[c];
					m_GPUData.Cascades[c].SplitDepth = caster.CascadeSplitDepths[c];
					m_GPUData.Cascades[c].TexelWorldSize = caster.CascadeTexelSizes[c];
					m_GPUData.Cascades[c].DepthRange = caster.CascadeDepthRanges[c];
				}
				break; // Only first directional gets CSM cascade data
			}
		}

		// Fill per-light shadow data
		int shadowIdx = 0;
		for (const auto& caster : m_ShadowCasters) {
			if (shadowIdx >= MAX_SHADOW_LIGHTS) break;
			if (caster.AtlasFirstLayer < 0) continue;

			auto& sd = m_GPUData.Shadows[shadowIdx];

			for (int m = 0; m < caster.NumMatrices && m < 6; ++m) {
				sd.ViewProjection[m] = caster.ViewProjections[m];
				if (caster.Type == ShadowType::Point_Cubemap) sd.FaceRect[m] = caster.FaceRect[m];
			}

			sd.ShadowParams = glm::vec4(
				caster.Bias,
				caster.NormalBias,
				static_cast<float>(caster.AtlasFirstLayer),
				static_cast<float>(caster.Type)
			);

			// z = index of the owning light in the lights SSBO (LightSystem order).
			// Shaders look shadows up by light index instead of relying on list order.
			sd.ShadowParams2 = glm::vec4(
				caster.Range,
				m_Config.PCFRadius,
				static_cast<float>(caster.LightIndex),
				static_cast<float>(m_AtlasResolution)
			);

			shadowIdx++;
		}

		// Only casters that actually got atlas space are valid entries
		m_GPUData.NumShadowLights = shadowIdx;

		// Upload
		m_ShadowUBO->SetData(&m_GPUData, sizeof(ShadowUniformData));
	}
} // namespace Lunex