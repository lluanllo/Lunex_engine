#include "stpch.h"
#include "MaterialPreviewRenderer.h"
#include "Renderer/Renderer3D.h"
#include "Renderer/Deferred/DeferredRenderer.h"
#include "Renderer/Shadows/ShadowSystem.h"
#include "RHI/RHI.h"
#include "Resources/Render/MaterialInstance.h"
#include "Log/Log.h"
#include "Scene/Scene.h"
#include "Scene/Entity.h"
#include "Scene/Components.h"
#include "Renderer/Vulkan/VulkanSceneRenderer.h"
#include "Math/Math.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glad/glad.h>
#include <stb_image.h>
#include <stb_image_write.h>
#include <fstream>

namespace Lunex {

	MaterialPreviewRenderer::MaterialPreviewRenderer() {
		InitializeFramebuffer();
		InitializePreviewScene();
		LNX_LOG_INFO("MaterialPreviewRenderer initialized");
	}

	MaterialPreviewRenderer::~MaterialPreviewRenderer() {
		m_Framebuffer.reset();
		m_PreviewModel.reset();
		m_MainLight.reset();
		m_FillLight.reset();
		m_PreviewScene.reset();
	}

	// ========== CONFIGURACIÓN ==========

	void MaterialPreviewRenderer::SetResolution(uint32_t width, uint32_t height) {
		if (m_Width == width && m_Height == height)
			return;

		m_Width = width;
		m_Height = height;
		InitializeFramebuffer();

		// Actualizar camera aspect ratio
		m_Camera.SetViewportSize(width, height);
	}

	void MaterialPreviewRenderer::SetPreviewModel(Ref<Model> model) {
		if (!model) {
			LNX_LOG_WARN("MaterialPreviewRenderer::SetPreviewModel - Model is null, using default sphere");
			m_PreviewModel = Model::CreateSphere();
			return;
		}
		m_PreviewModel = model;
	}

	// ? NEW: Camera positioning methods
	void MaterialPreviewRenderer::SetCameraPosition(const glm::vec3& position) {
		m_Camera.SetPosition(position);
	}

	glm::vec3 MaterialPreviewRenderer::GetCameraPosition() const {
		return m_Camera.GetPosition();
	}

	glm::vec3 MaterialPreviewRenderer::ComputeCameraForBounds(const glm::vec3& boundsMin, const glm::vec3& boundsMax, float fovDegrees) {
		glm::vec3 center = (boundsMin + boundsMax) * 0.5f;
		glm::vec3 extents = boundsMax - boundsMin;
		float radius = glm::length(extents) * 0.5f;
		
		if (radius < 0.001f) radius = 1.0f;
		
		float fovRad = glm::radians(fovDegrees);
		float distance = (radius / std::sin(fovRad * 0.5f)) * 1.1f;
		
		// Position camera at a 30-degree elevation angle and slightly to the right
		float elevation = glm::radians(20.0f);
		float azimuth = glm::radians(30.0f);
		
		glm::vec3 cameraOffset;
		cameraOffset.x = distance * std::cos(elevation) * std::sin(azimuth);
		cameraOffset.y = center.y + distance * std::sin(elevation);
		cameraOffset.z = distance * std::cos(elevation) * std::cos(azimuth);
		
		return glm::vec3(center.x + cameraOffset.x, cameraOffset.y, center.z + cameraOffset.z);
	}

	void MaterialPreviewRenderer::FrameBounds(const glm::vec3& boundsMin, const glm::vec3& boundsMax) {
		glm::vec3 center = (boundsMin + boundsMax) * 0.5f;
		float radius = glm::length(boundsMax - boundsMin) * 0.5f;
		if (radius < 0.0001f) radius = 1.0f;

		const float fov = 45.0f;
		float distance = (radius / std::sin(glm::radians(fov) * 0.5f)) * 1.05f;

		// The camera stays on +Z looking down -Z; the model is moved/rotated instead
		m_ModelTransform =
			glm::rotate(glm::mat4(1.0f), glm::radians(20.0f), glm::vec3(1.0f, 0.0f, 0.0f)) *
			glm::rotate(glm::mat4(1.0f), glm::radians(-30.0f), glm::vec3(0.0f, 1.0f, 0.0f)) *
			glm::translate(glm::mat4(1.0f), -center);

		float nearClip = std::max(distance - radius * 1.5f, distance * 0.01f);
		m_Camera = EditorCamera(fov, 1.0f, nearClip, distance + radius * 2.0f);
		m_Camera.SetViewportSize(m_Width, m_Height);
		m_Camera.SetPosition(glm::vec3(0.0f, 0.0f, distance));
	}

	void MaterialPreviewRenderer::SetView(const glm::mat4& modelTransform, float distance, float nearClip, float farClip) {
		m_ModelTransform = modelTransform;
		m_Camera = EditorCamera(kFieldOfView, 1.0f, nearClip, farClip);
		m_Camera.SetViewportSize(static_cast<float>(m_Width), static_cast<float>(m_Height));
		m_Camera.SetPosition(glm::vec3(0.0f, 0.0f, distance));
	}

	void MaterialPreviewRenderer::ResetFraming() {
		m_ModelTransform = glm::mat4(1.0f);
		m_Camera = EditorCamera(45.0f, 1.0f, 0.1f, 1000.0f);
		m_Camera.SetViewportSize(m_Width, m_Height);
		m_Camera.SetPosition(glm::vec3(0.0f, 0.0f, 2.5f));
	}

	void MaterialPreviewRenderer::ComputeModelBounds(const Ref<Model>& model, glm::vec3& outMin, glm::vec3& outMax) {
		outMin = glm::vec3(std::numeric_limits<float>::max());
		outMax = glm::vec3(std::numeric_limits<float>::lowest());
		
		if (!model) return;
		
		for (const auto& mesh : model->GetMeshes()) {
			for (const auto& vertex : mesh->GetVertices()) {
				outMin = glm::min(outMin, vertex.Position);
				outMax = glm::max(outMax, vertex.Position);
			}
		}
		
		// Fallback if no vertices found
		if (outMin.x > outMax.x) {
			outMin = glm::vec3(-0.5f);
			outMax = glm::vec3(0.5f);
		}
	}

	// ========== RENDERING ==========

	void MaterialPreviewRenderer::RenderPreview(Ref<MaterialAsset> material) {
		if (!material) {
			LNX_LOG_ERROR("MaterialPreviewRenderer::RenderPreview - Material is null");
			return;
		}

		RenderInternal(material);
	}

	void MaterialPreviewRenderer::RenderPreview(Ref<MaterialInstance> materialInstance) {
		if (!materialInstance) {
			LNX_LOG_ERROR("MaterialPreviewRenderer::RenderPreview - MaterialInstance is null");
			return;
		}

		// Renderizar usando el asset base (con overrides aplicados)
		RenderInternal(materialInstance->GetBaseAsset());
	}

	uint32_t MaterialPreviewRenderer::GetPreviewTextureID() const {
		if (RHI::GetCurrentAPI() == RHI::GraphicsAPI::Vulkan) return m_VulkanPreview ? m_VulkanPreview->GetRendererID() : 0;
		if (m_Framebuffer) {
			return m_Framebuffer->GetColorAttachmentRendererID();
		}
		return 0;
	}

	// ========== THUMBNAIL GENERATION ==========

	Ref<Texture2D> MaterialPreviewRenderer::RenderToTexture(Ref<MaterialAsset> material) {
		if (!material) {
			LNX_LOG_ERROR("MaterialPreviewRenderer::RenderToTexture - Material is null");
			return nullptr;
		}

		if (RHI::GetCurrentAPI() == RHI::GraphicsAPI::Vulkan) {
			Ref<Texture2D> texture = Texture2D::Create(m_Width, m_Height);
			return (texture && RenderVulkan(material, *texture)) ? texture : nullptr;
		}

		// Render the material
		RenderInternal(material);

		// Copy framebuffer to standalone texture
		return CopyFramebufferToTexture();
	}

	Ref<Texture2D> MaterialPreviewRenderer::CopyFramebufferToTexture() {
		if (!m_Framebuffer) {
			return nullptr;
		}

		// Create a new texture with the same dimensions
		Ref<Texture2D> texture = Texture2D::Create(m_Width, m_Height);
		if (!texture) {
			return nullptr;
		}

		// Allocate buffer for pixel data
		uint32_t dataSize = m_Width * m_Height * 4; // RGBA
		std::vector<uint8_t> pixels(dataSize);

		// Bind framebuffer and read pixels
		m_Framebuffer->Bind();
		glReadPixels(0, 0, m_Width, m_Height, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
		m_Framebuffer->Unbind();


		// Upload to texture
		texture->SetData(pixels.data(), dataSize);

		return texture;
	}

	Ref<Texture2D> MaterialPreviewRenderer::GenerateThumbnail(Ref<MaterialAsset> material, uint32_t size) {
		// Guardar configuración actual
		uint32_t oldWidth = m_Width;
		uint32_t oldHeight = m_Height;
		bool oldAutoRotate = m_AutoRotate;

		// Configurar para thumbnail
		SetResolution(size, size);
		SetAutoRotate(false);

		// Renderizar y copiar a textura independiente
		Ref<Texture2D> thumbnail = RenderToTexture(material);

		// Restaurar configuración
		SetResolution(oldWidth, oldHeight);
		SetAutoRotate(oldAutoRotate);

		return thumbnail;
	}

	// ========== UPDATE ==========

	void MaterialPreviewRenderer::Update(float deltaTime) {
		if (m_AutoRotate) {
			m_CurrentRotation += m_RotationSpeed * deltaTime;
			if (m_CurrentRotation >= 360.0f) {
				m_CurrentRotation -= 360.0f;
			}
		}
	}

	// ========== HELPERS PRIVADOS ==========

	void MaterialPreviewRenderer::InitializeFramebuffer() {
		FramebufferSpecification spec;
		spec.Width = m_Width;
		spec.Height = m_Height;
		spec.Attachments = { FramebufferTextureFormat::RGBA8, FramebufferTextureFormat::RED_INTEGER, FramebufferTextureFormat::Depth };
		spec.Samples = 1;

		m_Framebuffer = Framebuffer::Create(spec);
	}

	void MaterialPreviewRenderer::InitializePreviewScene() {
		// Crear esfera por defecto
		m_PreviewModel = Model::CreateSphere();

		// ? Camera settings for material preview (frontal, centered view)
		m_Camera = EditorCamera(45.0f, 1.0f, 0.1f, 1000.0f);
		m_Camera.SetViewportSize(m_Width, m_Height);
		
		// ? Frontal centered position for materials (sphere radius=0.5f)
		// Camera directly in front at z=2.5f looking at origin
		m_Camera.SetPosition(glm::vec3(0.0f, 0.0f, 2.5f));

		// Crear escena temporal para el preview
		m_PreviewScene = CreateRef<Scene>();

		// ? Luz principal para materials (centrada, intensa)
		Entity lightEntity = m_PreviewScene->CreateEntity("Preview Light");
		auto& lightComp = lightEntity.AddComponent<LightComponent>(LightType::Directional);
		auto& lightTransform = lightEntity.GetComponent<TransformComponent>();
		
		lightTransform.Translation = glm::vec3(2.0f, 3.0f, 2.0f);
		lightTransform.Rotation = glm::vec3(glm::radians(-45.0f), glm::radians(45.0f), 0.0f);
		
		lightComp.SetColor(m_LightColor);
		lightComp.SetIntensity(m_LightIntensity);

		// Luz de relleno
		Entity fillLightEntity = m_PreviewScene->CreateEntity("Fill Light");
		auto& fillLightComp = fillLightEntity.AddComponent<LightComponent>(LightType::Directional);
		auto& fillLightTransform = fillLightEntity.GetComponent<TransformComponent>();
		
		fillLightTransform.Translation = glm::vec3(-2.0f, 1.0f, -2.0f);
		fillLightTransform.Rotation = glm::vec3(glm::radians(-30.0f), glm::radians(-45.0f), 0.0f);
		fillLightComp.SetColor(glm::vec3(0.4f, 0.4f, 0.5f));
		fillLightComp.SetIntensity(kFillLight);

		m_MainLight = lightComp.LightInstance;
		m_FillLight = fillLightComp.LightInstance;
	}

	namespace {
		// Level in the middle, and it rolls towards the horizon. Its colors say "a plain stone" to the materials of Nature
		Ref<Model> MakeGround(float size) {
			constexpr int kSide = 72;
			std::vector<Vertex> vertices;
			std::vector<uint32_t> indices;
			const auto height = [&](float x, float z) {
				const float away = glm::smoothstep(0.1f, 0.5f, std::sqrt(x * x + z * z));
				return away * 0.03f * size * (0.5f * std::sin(x * 9.0f + 1.3f) * std::cos(z * 7.0f) + 0.3f * std::sin(x * 17.0f + z * 13.0f) - 0.15f);
			};
			for (int j = 0; j <= kSide; j++) for (int i = 0; i <= kSide; i++) {
				const float x = static_cast<float>(i) / kSide - 0.5f, z = static_cast<float>(j) / kSide - 0.5f, e = 1.0f / kSide;
				Vertex v{};
				v.Position = { x * size, height(x, z), z * size };
				v.Normal = glm::normalize(glm::vec3(height(x - e, z) - height(x + e, z), 2.0f * e * size, height(x, z - e) - height(x, z + e)));
				v.Tangent = glm::normalize(glm::vec3(1, 0, 0) - v.Normal * v.Normal.x);
				v.Bitangent = glm::cross(v.Normal, v.Tangent);
				v.TexCoords = { v.Position.x, v.Position.z };
				v.Color = { 0.5f, 0.0f, 0.0f, 1.0f };
				vertices.push_back(v);
			}
			for (uint32_t j = 0; j < kSide; j++) for (uint32_t i = 0; i < kSide; i++) {
				const uint32_t a = j * (kSide + 1) + i, b = a + kSide + 1;
				indices.insert(indices.end(), { a, b, a + 1, a + 1, b, b + 1 });
			}
			return Model::CreateFromMeshes({ CreateRef<Mesh>(std::move(vertices), std::move(indices)) }, { 0u });
		}
	}

	bool MaterialPreviewRenderer::RenderVulkan(const Ref<MaterialAsset>& material, Texture2D& target) {
		if (!m_PreviewScene || !m_PreviewModel || !material) return false;

		// Mesh entity of the preview scene (lights are already there)
		Entity entity{ static_cast<entt::entity>(m_PreviewEntity), m_PreviewScene.get() };
		if (m_PreviewEntity == 0xFFFFFFFFu || !entity) {
			entity = m_PreviewScene->CreateEntity("Preview Mesh");
			entity.AddComponent<MeshComponent>();
			entity.AddComponent<MaterialComponent>();
			m_PreviewEntity = static_cast<uint32_t>(static_cast<entt::entity>(entity));
		}
		auto& mesh = entity.GetComponent<MeshComponent>();
		mesh.MeshModel = m_PreviewModel;
		mesh.Color = glm::vec4(1.0f);
		mesh.ImportedMaterials = m_SubmeshMaterials;
		auto& matComp = entity.GetComponent<MaterialComponent>();
		if (!m_SubmeshMaterials.empty()) matComp.Instance = nullptr;   // (an assigned material goes over them)
		else if (!matComp.Instance || matComp.Instance->GetBaseAsset() != material) {
			matComp.Instance = MaterialInstance::Create(material);
			matComp.MaterialAssetID = material->GetID();
		}

		if (!m_Bones.empty() || entity.HasComponent<AnimatorComponent>()) {
			if (!entity.HasComponent<AnimatorComponent>()) entity.AddComponent<AnimatorComponent>();
			entity.GetComponent<AnimatorComponent>().BoneMatrices = m_Bones;
		}

		// Same transform as the GL path: auto-rotation around Y, then the framing transform
		glm::mat4 transform = glm::mat4(1.0f);
		if (m_AutoRotate) transform = glm::rotate(transform, glm::radians(m_CurrentRotation), glm::vec3(0.0f, 1.0f, 0.0f));
		transform = transform * m_ModelTransform;
		auto& tc = entity.GetComponent<TransformComponent>();
		Math::DecomposeTransform(transform, tc.Translation, tc.Rotation, tc.Scale);

		mesh.Wind = m_Stage ? m_Stage->Wind : nullptr;
		if (m_Stage || m_GroundEntity != 0xFFFFFFFFu) {
			Entity ground{ static_cast<entt::entity>(m_GroundEntity), m_PreviewScene.get() };
			if (m_GroundEntity == 0xFFFFFFFFu) {
				ground = m_PreviewScene->CreateEntity("Preview Ground");
				ground.AddComponent<MeshComponent>();
				ground.AddComponent<MaterialComponent>();
				m_GroundEntity = static_cast<uint32_t>(static_cast<entt::entity>(ground));
			}
			const bool shown = m_Stage && m_Stage->Ground;
			auto& place = ground.GetComponent<TransformComponent>();
			place.Translation = { 0.0f, shown ? m_Stage->GroundHeight : 0.0f, 0.0f };
			auto& look = ground.GetComponent<MaterialComponent>();
			if (shown && (!look.Instance || look.Instance->GetBaseAsset() != m_Stage->Ground)) {
				look.Instance = MaterialInstance::Create(m_Stage->Ground);
				look.MaterialAssetID = m_Stage->Ground->GetID();
			}
			if (auto& plane = ground.GetComponent<MeshComponent>(); !shown) plane.MeshModel = nullptr;
			else {
				// (in meters: its material is as large as in the scene. It is made again when what stands on it is another size)
				if (!m_StageGround || m_StageGroundSize < m_Stage->GroundSize * 0.8f || m_StageGroundSize > m_Stage->GroundSize * 1.6f) {
					m_StageGroundSize = m_Stage->GroundSize;
					m_StageGround = MakeGround(m_StageGroundSize);
				}
				plane.MeshModel = m_StageGround;
			}
		}

		m_Camera.SetViewportSize(static_cast<float>(m_Width), static_cast<float>(m_Height));
		VulkanRenderView view;
		view.Width = m_Width;
		view.Height = m_Height;
		view.View = m_Camera.GetViewMatrix();
		view.Projection = m_Camera.GetProjection();
		view.CameraPosition = m_Camera.GetPosition();
		view.DrawSky = false;
		view.Shadows = false;
		view.PostProcess = false;
		view.Wireframe = m_Wireframe ? 1 : 0;
		// Outdoors one sun, as strong as the one of a new scene (where the sky has its own hour, it goes there); in the studio two lamps
		if (m_MainLight) {
			m_MainLight->SetIntensity(m_Stage ? 3.0f : m_LightIntensity);
			m_MainLight->SetCastShadows(m_Stage.has_value());
		}
		if (m_FillLight) {
			m_FillLight->SetIntensity(m_Stage ? 0.0f : kFillLight);
			m_FillLight->SetCastShadows(false);   // (it would be taken for the sun)
		}
		if (m_Stage) {
			view.View = m_Stage->View;
			view.Projection = glm::perspective(glm::radians(kFieldOfView), static_cast<float>(m_Width) / m_Height, m_Stage->Near, m_Stage->Far);
			view.CameraPosition = glm::vec3(glm::inverse(m_Stage->View)[3]);
			view.DrawSky = view.Shadows = true;
		}
		// Background is tone mapped + gamma corrected like the rest: approximate the display color
		view.Background = glm::vec4(glm::pow(glm::vec3(m_BackgroundColor), glm::vec3(2.2f)), 1.0f);
		return VulkanSceneRenderer::Get().RenderPreview(*m_PreviewScene, view, target);
	}

	void MaterialPreviewRenderer::RenderInternal(Ref<MaterialAsset> material) {
		if (RHI::GetCurrentAPI() == RHI::GraphicsAPI::Vulkan) {
			if (!m_VulkanPreview || m_VulkanPreview->GetWidth() != m_Width || m_VulkanPreview->GetHeight() != m_Height)
				m_VulkanPreview = Texture2D::Create(m_Width, m_Height);
			if (m_VulkanPreview) RenderVulkan(material, *m_VulkanPreview);
			return;
		}
		if (!m_PreviewScene || !m_PreviewModel) {
			LNX_LOG_ERROR("MaterialPreviewRenderer::RenderInternal - Preview scene or model not initialized");
			return;
		}

		if (!material) {
			LNX_LOG_ERROR("MaterialPreviewRenderer::RenderInternal - Material is null");
			return;
		}

		if (!m_Framebuffer) {
			LNX_LOG_ERROR("MaterialPreviewRenderer::RenderInternal - Framebuffer not initialized");
			return;
		}

		auto* cmdList = RHI::GetImmediateCommandList();
		if (!cmdList) {
			LNX_LOG_ERROR("MaterialPreviewRenderer::RenderInternal - No immediate command list available");
			return;
		}

		// ============================================================
		// SAVE CURRENT STATE before modifying anything
		// This prevents the preview from corrupting the main scene rendering
		// ============================================================
		
		// Save current viewport
		int previousViewport[4];
		cmdList->GetViewport(previousViewport);
		
		// Save current framebuffer binding
		uint64_t previousFramebuffer = cmdList->GetBoundFramebuffer();

		// ============================================================
		// TEMPORARILY DISABLE SHADOW SYSTEM AND DEFERRED RENDERER
		// The preview must always use forward rendering to avoid
		// corrupting the deferred pipeline's UBO state.
		// ============================================================
		auto& shadowSystem = ShadowSystem::Get();
		bool previousShadowEnabled = shadowSystem.IsEnabled();
		shadowSystem.SetEnabled(false);

		bool previousDeferredEnabled = DeferredRenderer::IsEnabled();
		DeferredRenderer::SetEnabled(false);

		// ============================================================
		// RENDER PREVIEW TO ISOLATED FRAMEBUFFER
		// ============================================================

		// Bind our isolated framebuffer
		m_Framebuffer->Bind();

		// Set viewport to match our framebuffer size
		cmdList->SetViewport(0.0f, 0.0f, static_cast<float>(m_Width), static_cast<float>(m_Height));

		// Clear with background color
		cmdList->SetClearColor(m_BackgroundColor);
		cmdList->Clear();

		// Clear entity ID attachment to -1 (attachment index 1)
		m_Framebuffer->ClearAttachment(1, -1);

		// Begin scene with our isolated preview camera
		Renderer3D::BeginScene(m_Camera);
		Renderer3D::DrawWholeMeshes();

		// Disable IBL to prevent main scene's environment map from contaminating the preview
		Renderer3D::UnbindEnvironment();

		// Update lights from preview scene (isolated)
		Renderer3D::UpdateLights(m_PreviewScene.get());

		// Calculate transform with rotation
		glm::mat4 transform = glm::mat4(1.0f);
		if (m_AutoRotate) {
			transform = glm::rotate(transform, glm::radians(m_CurrentRotation), glm::vec3(0.0f, 1.0f, 0.0f));
		}
		transform = transform * m_ModelTransform;

		// Create temporary MaterialInstance for rendering
		Ref<MaterialInstance> tempInstance = MaterialInstance::Create(material);

		if (!tempInstance) {
			LNX_LOG_ERROR("MaterialPreviewRenderer::RenderInternal - Failed to create MaterialInstance");
			Renderer3D::EndScene();
			
			// Restore state even on error
			m_Framebuffer->Unbind();
			DeferredRenderer::SetEnabled(previousDeferredEnabled);
			shadowSystem.SetEnabled(previousShadowEnabled);
			cmdList->BindFramebufferByHandle(previousFramebuffer);
			cmdList->SetViewport(static_cast<float>(previousViewport[0]), static_cast<float>(previousViewport[1]),
								 static_cast<float>(previousViewport[2]), static_cast<float>(previousViewport[3]));
			return;
		}

		// Create temporary components for rendering
		MeshComponent meshComp;
		meshComp.MeshModel = m_PreviewModel;
		meshComp.Type = ModelType::Sphere;
		meshComp.Color = glm::vec4(1.0f); // White tint
		meshComp.ImportedMaterials = m_SubmeshMaterials;

		MaterialComponent matComp;
		if (m_SubmeshMaterials.empty()) {
			matComp.Instance = tempInstance;
			matComp.MaterialAssetID = material->GetID();
		}

		// Render the mesh with material
		if (meshComp.MeshModel) {
			Renderer3D::DrawMesh(transform, meshComp, matComp, -1, m_Bones.empty() ? nullptr : &m_Bones);
		} else {
			LNX_LOG_WARN("MaterialPreviewRenderer::RenderInternal - Preview model is null");
		}

		Renderer3D::EndScene();

		// Unbind our framebuffer
		m_Framebuffer->Unbind();

		// ============================================================
		// RESTORE PREVIOUS STATE
		// ============================================================
		
		// Restore deferred renderer state BEFORE restoring framebuffer
		DeferredRenderer::SetEnabled(previousDeferredEnabled);

		// Restore previous framebuffer
		cmdList->BindFramebufferByHandle(previousFramebuffer);
		
		// Restore previous viewport
		cmdList->SetViewport(static_cast<float>(previousViewport[0]), static_cast<float>(previousViewport[1]),
							 static_cast<float>(previousViewport[2]), static_cast<float>(previousViewport[3]));

		// ============================================================
		// RESTORE SHADOW SETTINGS
		// ============================================================
		
		shadowSystem.SetEnabled(previousShadowEnabled);
	}

	// ========== THUMBNAIL DISK CACHING ==========

	Ref<Texture2D> MaterialPreviewRenderer::GetOrGenerateCachedThumbnail(const std::filesystem::path& materialPath, Ref<MaterialAsset> material) {
		if (!material) {
			return nullptr;
		}

		// Get thumbnail cache path
		std::filesystem::path thumbnailPath = GetThumbnailPath(materialPath);

		// Check if thumbnail exists and is valid (not older than material file)
		if (std::filesystem::exists(thumbnailPath) && IsThumbnailValid(thumbnailPath, materialPath)) {
			// Load from disk
			Ref<Texture2D> thumbnail = LoadThumbnailFromDisk(thumbnailPath);
			if (thumbnail) {
				LNX_LOG_TRACE("Loaded thumbnail from cache: {0}", thumbnailPath.filename().string());
				return thumbnail;
			}
		}

		// Generate new thumbnail
		Ref<Texture2D> thumbnail = RenderToTexture(material);
		if (thumbnail) {
			// Save to disk cache
			if (SaveThumbnailToDisk(thumbnailPath, thumbnail)) {
				LNX_LOG_TRACE("Generated and cached thumbnail: {0}", thumbnailPath.filename().string());
			}
		}

		return thumbnail;
	}

	Ref<Texture2D> MaterialPreviewRenderer::LoadCachedThumbnail(const std::filesystem::path& file, std::filesystem::file_time_type changed) {
		const std::filesystem::path thumbnail = GetThumbnailPath(file);
		if (!IsThumbnailValid(thumbnail, file) || std::filesystem::last_write_time(thumbnail) < changed) return nullptr;
		return LoadThumbnailFromDisk(thumbnail);
	}

	void MaterialPreviewRenderer::InvalidateCachedThumbnail(const std::filesystem::path& materialPath) {
		std::filesystem::path thumbnailPath = GetThumbnailPath(materialPath);
		if (std::filesystem::exists(thumbnailPath)) {
			try {
				std::filesystem::remove(thumbnailPath);
				LNX_LOG_TRACE("Invalidated thumbnail cache: {0}", thumbnailPath.filename().string());
			}
			catch (const std::exception& e) {
				LNX_LOG_ERROR("Failed to remove cached thumbnail: {0}", e.what());
			}
		}
	}

	void MaterialPreviewRenderer::ClearThumbnailCache() {
		std::filesystem::path cacheDir = GetThumbnailCachePath();
		if (std::filesystem::exists(cacheDir)) {
			try {
				std::filesystem::remove_all(cacheDir);
				std::filesystem::create_directories(cacheDir);
				LNX_LOG_INFO("Cleared thumbnail cache directory");
			}
			catch (const std::exception& e) {
				LNX_LOG_ERROR("Failed to clear thumbnail cache: {0}", e.what());
			}
		}
	}

	// ========== DISK CACHE HELPERS ==========

	std::filesystem::path MaterialPreviewRenderer::GetThumbnailCachePath() const {
		// Cache thumbnails in "Cache/Thumbnails" folder relative to assets
		// (v2: the preview sphere was inside out before)
		std::filesystem::path cacheDir = "Cache/Thumbnails/v2";
		
		// Create directory if it doesn't exist
		if (!std::filesystem::exists(cacheDir)) {
			std::filesystem::create_directories(cacheDir);
		}
		
		return cacheDir;
	}

	std::filesystem::path MaterialPreviewRenderer::GetThumbnailPath(const std::filesystem::path& materialPath) const {
		// Its name and its whole path: every project may have a Materials/Floor.lumat
		std::error_code error;
		const std::string whole = std::filesystem::absolute(materialPath, error).lexically_normal().generic_string();
		uint64_t hash = 14695981039346656037ull;
		for (const char c : whole) hash = (hash ^ static_cast<unsigned char>(std::tolower(static_cast<unsigned char>(c)))) * 1099511628211ull;
		char suffix[24];
		std::snprintf(suffix, sizeof(suffix), "_%016llx.png", static_cast<unsigned long long>(hash));
		return GetThumbnailCachePath() / (materialPath.stem().string() + suffix);
	}

	bool MaterialPreviewRenderer::IsThumbnailValid(const std::filesystem::path& thumbnailPath, const std::filesystem::path& materialPath) const {
		if (!std::filesystem::exists(thumbnailPath) || !std::filesystem::exists(materialPath)) {
			return false;
		}

		// Check if thumbnail is newer than material file
		auto thumbnailTime = std::filesystem::last_write_time(thumbnailPath);
		auto materialTime = std::filesystem::last_write_time(materialPath);

		return thumbnailTime >= materialTime;
	}

	bool MaterialPreviewRenderer::SaveThumbnailToDisk(const std::filesystem::path& thumbnailPath, Ref<Texture2D> thumbnail) {
		if (!thumbnail) {
			return false;
		}

		// Vulkan: the image is written by this frame's command buffer: save it once the GPU is done
		if (RHI::GetCurrentAPI() == RHI::GraphicsAPI::Vulkan) {
			const std::string file = thumbnailPath.string();
			VulkanSceneRenderer::ReadbackWhenReady(thumbnail, [file](std::vector<uint8_t>&& pixels, uint32_t w, uint32_t h) {
				const uint32_t row = w * 4;
				std::vector<uint8_t> flipped(pixels.size());
				for (uint32_t y = 0; y < h; y++) memcpy(flipped.data() + y * row, pixels.data() + (h - 1 - y) * row, row);
				if (!stbi_write_png(file.c_str(), w, h, 4, flipped.data(), w * 4)) LNX_LOG_ERROR("Failed to save thumbnail to disk: {0}", file);
			});
			return true;
		}

		// Get pixel data from texture
		uint32_t dataSize = thumbnail->GetWidth() * thumbnail->GetHeight() * 4; // RGBA
		std::vector<uint8_t> pixels(dataSize);
		
		// Read pixels from GPU
		glBindTexture(GL_TEXTURE_2D, thumbnail->GetRendererID());
		glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
		glBindTexture(GL_TEXTURE_2D, 0);

		// Flip image vertically (OpenGL texture is upside down)
		uint32_t width = thumbnail->GetWidth();
		uint32_t height = thumbnail->GetHeight();
		uint32_t rowSize = width * 4;
		std::vector<uint8_t> flipped(dataSize);
		
		for (uint32_t y = 0; y < height; y++) {
			memcpy(flipped.data() + y * rowSize, 
			       pixels.data() + (height - 1 - y) * rowSize, 
			       rowSize);
		}

		// Save to PNG using stb_image_write
		int result = stbi_write_png(thumbnailPath.string().c_str(), 
		                             width, height, 4, 
		                             flipped.data(), width * 4);

		if (result == 0) {
			LNX_LOG_ERROR("Failed to save thumbnail to disk: {0}", thumbnailPath.string());
			return false;
		}

		return true;
	}

	Ref<Texture2D> MaterialPreviewRenderer::LoadThumbnailFromDisk(const std::filesystem::path& thumbnailPath) {
		if (!std::filesystem::exists(thumbnailPath)) {
			return nullptr;
		}

		// Load image using stb_image
		int width, height, channels;
		stbi_set_flip_vertically_on_load(1); // Flip vertically to match OpenGL
		unsigned char* data = stbi_load(thumbnailPath.string().c_str(), &width, &height, &channels, 4); // Force RGBA

		if (!data) {
			LNX_LOG_ERROR("Failed to load thumbnail from disk: {0}", thumbnailPath.string());
			return nullptr;
		}

		// Create texture
		Ref<Texture2D> texture = Texture2D::Create(width, height);
		if (texture) {
			texture->SetData(data, width * height * 4);
		}

		// Free image data
		stbi_image_free(data);

		return texture;
	}

}
