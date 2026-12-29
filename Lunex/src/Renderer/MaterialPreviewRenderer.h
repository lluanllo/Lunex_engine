#pragma once

#include "Core/Core.h"
#include "Renderer/FrameBuffer.h"
#include "Assets/Materials/MaterialAsset.h"
#include "Resources/Render/MaterialInstance.h"
#include "Scene/Camera/EditorCamera.h"
#include "Resources/Mesh/Model.h"
#include "Scene/Lighting/Light.h"
#include "Renderer/Texture.h"
#include <glm/glm.hpp>
#include <filesystem>
#include <memory>
#include <optional>
#include <vector>

// Forward declarations
namespace Lunex {
	class Scene;
}

namespace Lunex {

	// MaterialPreviewRenderer - Sistema de renderizado de preview de materiales
	// Renderiza una esfera con el material en un framebuffer dedicado
	// Usado para:
	//   - Preview thumbnails en ContentBrowser
	//   - Preview en MaterialComponent del PropertiesPanel
	//   - Vista en tiempo real en MaterialEditorPanel
	class MaterialPreviewRenderer {
	public:
		MaterialPreviewRenderer();
		~MaterialPreviewRenderer();

		// ========== CONFIGURACIÓN ==========

		// Configurar resolución del preview (default: 512x512)
		void SetResolution(uint32_t width, uint32_t height);
		uint32_t GetWidth() const { return m_Width; }
		uint32_t GetHeight() const { return m_Height; }

		// Configurar el modelo de preview (sphere, cube, plane, etc.)
		void SetPreviewModel(Ref<Model> model);
		Ref<Model> GetPreviewModel() const { return m_PreviewModel; }

		// ? NEW: Camera positioning for mesh/prefab thumbnails
		void SetCameraPosition(const glm::vec3& position);
		glm::vec3 GetCameraPosition() const;

		// Compute optimal camera position to frame a model's bounding box
		static glm::vec3 ComputeCameraForBounds(const glm::vec3& boundsMin, const glm::vec3& boundsMax, float fovDegrees = 45.0f);

		// Compute bounding box from a Model
		static void ComputeModelBounds(const Ref<Model>& model, glm::vec3& outMin, glm::vec3& outMax);

		// Frame arbitrary geometry (any scale/units): centers the model, gives it a 3/4 view
		// angle and fits camera distance + near/far planes to its bounding sphere.
		void FrameBounds(const glm::vec3& boundsMin, const glm::vec3& boundsMax);
		// The caller's own framing: the camera is on +Z at `distance`, looking at the origin
		void SetView(const glm::mat4& modelTransform, float distance, float nearClip, float farClip);
		static constexpr float kFieldOfView = 45.0f;
		// Outdoors (Vulkan): the sky, the sun and the shadows of the scene that is being edited, seen by a camera that goes around
		struct Stage {
			glm::mat4 View{ 1.0f };
			float Near = 0.1f, Far = 1000.0f;
			Ref<MaterialAsset> Ground;             // null: there is none
			float GroundHeight = 0.0f, GroundSize = 50.0f;
			std::shared_ptr<const std::vector<glm::mat4>> Wind;   // as MeshComponent::Wind
		};
		void SetStage(std::optional<Stage> stage) { m_Stage = std::move(stage); }
		// A material for each one the model's submeshes index; empty: the one RenderPreview is given
		void SetSubmeshMaterials(std::vector<Ref<MaterialAsset>> materials) { m_SubmeshMaterials = std::move(materials); }
		// The bones of a skinned model (AnimationSampler::SamplePose); empty: as its vertices are
		void SetPose(std::vector<glm::mat4> bones) { m_Bones = std::move(bones); }
		// The edges of its triangles over it (Vulkan)
		void SetWireframe(bool wires) { m_Wireframe = wires; }
		// Back to the default material-sphere framing
		void ResetFraming();

		// Configurar iluminación del preview
		void SetLightIntensity(float intensity) { m_LightIntensity = intensity; }
		void SetLightColor(const glm::vec3& color) { m_LightColor = color; }
		void SetBackgroundColor(const glm::vec4& color) { m_BackgroundColor = color; }
		glm::vec4 GetBackgroundColor() const { return m_BackgroundColor; }

		// Rotación automática del preview
		void SetAutoRotate(bool enabled) { m_AutoRotate = enabled; }
		bool GetAutoRotate() const { return m_AutoRotate; }
		void SetRotationSpeed(float speed) { m_RotationSpeed = speed; }
		float GetRotationSpeed() const { return m_RotationSpeed; }

		// ========== RENDERING ==========

		// Renderizar material en el framebuffer
		void RenderPreview(Ref<MaterialAsset> material);
		void RenderPreview(Ref<MaterialInstance> materialInstance);

		// Obtener la textura renderizada (from framebuffer - changes every render)
		uint32_t GetPreviewTextureID() const;
		Ref<Texture2D> GetPreviewTexture() const { return m_PreviewTexture; }

		// ========== THUMBNAIL GENERATION ==========

		// Render and copy to a new standalone texture (for caching)
		Ref<Texture2D> RenderToTexture(Ref<MaterialAsset> material);

		// Generar thumbnail estático (no se actualiza automáticamente)
		Ref<Texture2D> GenerateThumbnail(Ref<MaterialAsset> material, uint32_t size = 256);

		// ? NEW: Disk caching for thumbnails
		// Load thumbnail from cache or generate if missing/outdated
		Ref<Texture2D> GetOrGenerateCachedThumbnail(const std::filesystem::path& materialPath, Ref<MaterialAsset> material);
		
		// Clear disk cache for a specific material
		void InvalidateCachedThumbnail(const std::filesystem::path& materialPath);

		// The same cache for the picture of any other file: null when there is none, or it is older than
		// the file or than `changed` (what the file is made from)
		Ref<Texture2D> LoadCachedThumbnail(const std::filesystem::path& file, std::filesystem::file_time_type changed = std::filesystem::file_time_type::min());
		void CacheThumbnail(const std::filesystem::path& file, const Ref<Texture2D>& thumbnail) { SaveThumbnailToDisk(GetThumbnailPath(file), thumbnail); }
		
		// Clear all disk cache
		void ClearThumbnailCache();

		// ========== UPDATE ==========

		// Actualizar rotación automática (llamar en update loop si autorotate está activo)
		void Update(float deltaTime);

	private:
		// Framebuffer para renderizado offscreen
		Ref<Framebuffer> m_Framebuffer;
		Ref<Texture2D> m_PreviewTexture;

		uint32_t m_Width = 512;
		uint32_t m_Height = 512;

		// Modelo de preview (por defecto esfera)
		Ref<Model> m_PreviewModel;
		std::vector<Ref<MaterialAsset>> m_SubmeshMaterials;
		std::vector<glm::mat4> m_Bones;
		bool m_Wireframe = false;
		std::optional<Stage> m_Stage;
		uint32_t m_GroundEntity = 0xFFFFFFFFu;

		// Escena temporal para preview (contiene luces)
		Ref<Scene> m_PreviewScene;

		// Cámara para el preview
		EditorCamera m_Camera;

		// Iluminación
		static constexpr float kFillLight = 0.5f;
		Ref<Light> m_MainLight, m_FillLight;
		Ref<Model> m_StageGround;
		float m_StageGroundSize = 0.0f;
		glm::vec3 m_LightColor = glm::vec3(1.0f);
		float m_LightIntensity = 1.0f;

		// Fondo
		glm::vec4 m_BackgroundColor = glm::vec4(0.1f, 0.1f, 0.1f, 1.0f);

		// Rotación
		bool m_AutoRotate = true;
		glm::mat4 m_ModelTransform = glm::mat4(1.0f);   // applied before auto-rotation (see FrameBounds)
		float m_RotationSpeed = 20.0f; // grados por segundo
		float m_CurrentRotation = 0.0f;

		// ========== HELPERS PRIVADOS ==========

		void InitializeFramebuffer();
		void InitializePreviewScene();
		void RenderInternal(Ref<MaterialAsset> material);

		// Vulkan: the native renderer draws the preview scene offscreen into `target`
		bool RenderVulkan(const Ref<MaterialAsset>& material, Texture2D& target);
		Ref<Texture2D> m_VulkanPreview;              // what GetPreviewTextureID shows under Vulkan
		uint32_t m_PreviewEntity = 0xFFFFFFFFu;      // mesh entity of the preview scene (Vulkan)
		
		// Copy framebuffer content to a standalone texture
		Ref<Texture2D> CopyFramebufferToTexture();

		// ? NEW: Disk cache helpers
		std::filesystem::path GetThumbnailCachePath() const;
		std::filesystem::path GetThumbnailPath(const std::filesystem::path& materialPath) const;
		bool IsThumbnailValid(const std::filesystem::path& thumbnailPath, const std::filesystem::path& materialPath) const;
		bool SaveThumbnailToDisk(const std::filesystem::path& thumbnailPath, Ref<Texture2D> thumbnail);
		Ref<Texture2D> LoadThumbnailFromDisk(const std::filesystem::path& thumbnailPath);
	};

}
