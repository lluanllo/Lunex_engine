#include "stpch.h"
#include "DeferredRenderer.h"
#include "Renderer/Water/WaterSurface.h"
#include "Scene/Camera/CameraData.h"

#include "RHI/RHI.h"
#include "RHI/OpenGL/OpenGLRHIFramebuffer.h"
#include "Renderer/UniformBuffer.h"
#include "Renderer/StorageBuffer.h"
#include "Renderer/VertexArray.h"
#include "Renderer/Buffer.h"
#include "Renderer/SkyboxRenderer.h"
#include "Renderer/Renderer3D.h"
#include "Renderer/SkinningBuffer.h"
#include "Renderer/Shadows/ShadowSystem.h"
#include "Renderer/PostProcess/StylePass.h"
#include "Renderer/PostProcess/PostProcessRenderer.h"
#include "Assets/Materials/MaterialRegistry.h"
#include "Assets/Materials/MaterialGraphCompiler.h"
#include "Resources/Render/MaterialInstance.h"
#include "Resources/Mesh/Model.h"
#include "Scene/Components.h"
#include "Scene/Lighting/LightTypes.h"
#include "Scene/Camera/CameraData.h"
#include "Scene/Lighting/LightSystem.h"
#include "Log/Log.h"

#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <cmath>
#include <limits>

namespace Lunex {

	// ============================================================================
	// INTERNAL DATA
	// ============================================================================

	struct DeferredRendererData {
		// ========== STATE ==========
		bool Enabled = true;
		bool Initialized = false;

		// ========== G-BUFFER ==========
		GBuffer GBuffer;

		// ========== SHADERS ==========
		Ref<Shader> GeometryShader;    // Geometry pass: writes G-Buffer MRT
		Ref<Shader> LightingShader;    // Lighting pass: full-screen quad, reads G-Buffer

		// ========== FULL-SCREEN QUAD ==========
		Ref<VertexArray> QuadVAO;
		Ref<VertexBuffer> QuadVBO;

		// ========== UNIFORM BUFFERS ==========
		// Camera UBO (binding 0) - shared with forward renderer
		struct CameraData {
			glm::mat4 ViewProjection;
			glm::mat4 View;
			glm::mat4 Projection;
			glm::vec3 ViewPos;
			float _padding;
		};

		// Matches std140 layout of 'Transform' UBO (binding 1) in opengl/forward/mesh.glsl / opengl/deferred/geometry.glsl
		struct TransformData {
			glm::mat4 Transform;
			glm::mat4 NormalMatrix;
			int EntityID;
			int Skinned;
			int DebugBone = -1;
			int _pad = 0;
		};

		// Post-process control UBO (binding 6) - matches shader layout
		struct PostProcessControlData {
			int SkipToneMapGamma;
			float ContactLength;      // contact shadows of the sun: ray length (world, 0 = off)
			float ContactThickness;
			float ContactStrength;
		};

		// Material UBO uses same layout as forward renderer (binding 2)
		struct MaterialUniformData {
			glm::vec4 Color;
			float Metallic;
			float Roughness;
			float Specular;
			float EmissionIntensity;
			glm::vec3 EmissionColor;
			float NormalIntensity;
			glm::vec3 ViewPos;

			int UseAlbedoMap;
			int UseNormalMap;
			int UseMetallicMap;
			int UseRoughnessMap;
			int UseSpecularMap;
			int UseEmissionMap;
			int UseAOMap;
			float _padding2;

			float MetallicMultiplier;
			float RoughnessMultiplier;
			float SpecularMultiplier;
			float AOMultiplier;

			int DetailNormalCount;
			int UseLayeredTexture;
			int LayeredMetallicChannel;
			int LayeredRoughnessChannel;

			int LayeredAOChannel;
			int LayeredUseMetallic;
			int LayeredUseRoughness;
			int LayeredUseAO;

			float _detailPad0;

			glm::vec4 DetailNormalIntensities;
			glm::vec4 DetailNormalTilingX;
			glm::vec4 DetailNormalTilingY;

			glm::vec4 SubsurfaceColorAmount;   // rgb color, a amount
			glm::vec4 UVTilingOffset = { 1.0f, 1.0f, 0.0f, 0.0f };
		};

		CameraData CameraBuffer;
		TransformData TransformBuffer;
		MaterialUniformData MaterialBuffer;
		PostProcessControlData PostProcessControlBuffer;

		Ref<UniformBuffer> CameraUniformBuffer;
		Ref<UniformBuffer> TransformUniformBuffer;
		Ref<UniformBuffer> MaterialUniformBuffer;
		Ref<UniformBuffer> PostProcessControlUniformBuffer;

		// ========== CAMERA STATE ==========
		glm::vec3 CameraPosition = { 0.0f, 0.0f, 0.0f };
		glm::mat4 ViewMatrix = glm::mat4(1.0f);
		glm::mat4 ProjectionMatrix = glm::mat4(1.0f);
		ViewFrustum CameraFrustum;
		bool FrustumCullingEnabled = true;

		// Meshes of the view as drawn, for the motion blur of the next frame
		MeshMotionTracker Motion;
		LodView Lod;   // of the camera

		// ========== STATISTICS ==========
		DeferredRenderer::Statistics Stats;

		// ========== FORWARD / TRANSPARENT PASS ==========
		struct ForwardItem {
			glm::mat4 Transform{ 1.0f };
			MeshComponent* Mesh = nullptr;
			Ref<MaterialAsset> Asset;
			Ref<MaterialInstance> Instance;   // null for imported per-submesh materials
			int Submesh = -1;                 // -1 = whole model
			int EntityID = -1;
			std::vector<glm::mat4> Bones;
			bool HasBones = false;
			bool Blended = false;
			float Distance = 0.0f;
		};
		std::vector<ForwardItem> ForwardQueue;
		Ref<Framebuffer> LastTarget;
		uint32_t SceneCopyTex = 0, SceneCopyFBO = 0, SceneCopyW = 0, SceneCopyH = 0;
		Ref<Shader> WaterShader;             // on demand
		bool WaterFailed = false;
		uint32_t WaterBuffer = 0, WaterVAO = 0;
	};

	static DeferredRendererData s_Data;

	// ============================================================================
	// INIT / SHUTDOWN
	// ============================================================================

	void DeferredRenderer::Init() {
		LNX_PROFILE_FUNCTION();

		// Load shaders
		s_Data.GeometryShader = Shader::Create("assets/shaders/opengl/deferred/geometry.glsl");
		s_Data.LightingShader = Shader::Create("assets/shaders/opengl/deferred/lighting.glsl");

		if (!s_Data.GeometryShader || !s_Data.GeometryShader->IsValid()) {
			LNX_LOG_ERROR("DeferredRenderer: Failed to compile deferred/geometry.glsl!");
		}
		if (!s_Data.LightingShader || !s_Data.LightingShader->IsValid()) {
			LNX_LOG_ERROR("DeferredRenderer: Failed to compile deferred/lighting.glsl!");
		}

		// Create UBOs (same bindings as forward renderer for compatibility)
		s_Data.CameraUniformBuffer = UniformBuffer::Create(sizeof(DeferredRendererData::CameraData), 0);
		s_Data.TransformUniformBuffer = UniformBuffer::Create(sizeof(DeferredRendererData::TransformData), 1);
		s_Data.MaterialUniformBuffer = UniformBuffer::Create(sizeof(DeferredRendererData::MaterialUniformData), 2);
		s_Data.PostProcessControlUniformBuffer = UniformBuffer::Create(sizeof(DeferredRendererData::PostProcessControlData), 6);

		// Create full-screen quad for lighting pass (6 vertices, 2 triangles)
		float quadVertices[] = {
			// positions        // texcoords
			-1.0f,  1.0f, 0.0f,  0.0f, 1.0f,   // TL
			-1.0f, -1.0f, 0.0f,  0.0f, 0.0f,   // BL
			 1.0f, -1.0f, 0.0f,  1.0f, 0.0f,   // BR

			-1.0f,  1.0f, 0.0f,  0.0f, 1.0f,   // TL
			 1.0f, -1.0f, 0.0f,  1.0f, 0.0f,   // BR
			 1.0f,  1.0f, 0.0f,  1.0f, 1.0f,   // TR
		};

		s_Data.QuadVAO = VertexArray::Create();
		s_Data.QuadVBO = VertexBuffer::Create(quadVertices, sizeof(quadVertices));
		s_Data.QuadVBO->SetLayout({
			{ ShaderDataType::Float3, "a_Position" },
			{ ShaderDataType::Float2, "a_TexCoords" }
		});
		s_Data.QuadVAO->AddVertexBuffer(s_Data.QuadVBO);

		// Initialize Post-Processing
		PostProcessRenderer::Init();

		s_Data.Initialized = true;
		LNX_LOG_INFO("DeferredRenderer initialized");
	}

	void DeferredRenderer::Shutdown() {
		LNX_PROFILE_FUNCTION();
		PostProcessRenderer::Shutdown();
		s_Data.ForwardQueue.clear();   // (holds materials)
		s_Data.Initialized = false;
		LNX_LOG_INFO("DeferredRenderer shutdown");
	}

	bool DeferredRenderer::IsEnabled() {
		return s_Data.Enabled && s_Data.Initialized;
	}

	void DeferredRenderer::SetEnabled(bool enabled) {
		s_Data.Enabled = enabled;
	}

	// ============================================================================
	// SCENE MANAGEMENT
	// ============================================================================

	void DeferredRenderer::BeginScene(const EditorCamera& camera) {
		LNX_PROFILE_FUNCTION();

		s_Data.CameraPosition = camera.GetPosition();
		s_Data.ViewMatrix = camera.GetViewMatrix();
		s_Data.ProjectionMatrix = camera.GetProjection();

		s_Data.CameraBuffer.ViewProjection = camera.GetViewProjection();
		s_Data.CameraBuffer.View = s_Data.ViewMatrix;
		s_Data.CameraBuffer.Projection = s_Data.ProjectionMatrix;
		s_Data.CameraBuffer.ViewPos = s_Data.CameraPosition;
		s_Data.CameraUniformBuffer->SetData(&s_Data.CameraBuffer, sizeof(DeferredRendererData::CameraData));
		s_Data.CameraFrustum = ViewFrustum::FromViewProjection(s_Data.CameraBuffer.ViewProjection);
		s_Data.Motion.BeginView();
		Mesh::NewFrame();
		s_Data.Lod = LodView::ForCamera(s_Data.ProjectionMatrix, s_Data.CameraPosition, static_cast<float>(s_Data.GBuffer.GetHeight()));

		// Bind shadow atlas for reading
		ShadowSystem::Get().BindForSceneRendering();
	}

	void DeferredRenderer::BeginScene(const Camera& camera, const glm::mat4& transform) {
		LNX_PROFILE_FUNCTION();

		s_Data.CameraPosition = glm::vec3(transform[3]);
		s_Data.ViewMatrix = glm::inverse(transform);
		s_Data.ProjectionMatrix = camera.GetProjection();

		s_Data.CameraBuffer.ViewProjection = camera.GetProjection() * s_Data.ViewMatrix;
		s_Data.CameraBuffer.View = s_Data.ViewMatrix;
		s_Data.CameraBuffer.Projection = s_Data.ProjectionMatrix;
		s_Data.CameraBuffer.ViewPos = s_Data.CameraPosition;
		s_Data.CameraUniformBuffer->SetData(&s_Data.CameraBuffer, sizeof(DeferredRendererData::CameraData));
		s_Data.CameraFrustum = ViewFrustum::FromViewProjection(s_Data.CameraBuffer.ViewProjection);
		s_Data.Motion.BeginView();
		Mesh::NewFrame();
		s_Data.Lod = LodView::ForCamera(s_Data.ProjectionMatrix, s_Data.CameraPosition, static_cast<float>(s_Data.GBuffer.GetHeight()));

		ShadowSystem::Get().BindForSceneRendering();
	}

	void DeferredRenderer::EndScene() {
		LNX_PROFILE_FUNCTION();
	}

	// ============================================================================
	// GEOMETRY PASS
	// ============================================================================

	// Meshes are recorded for the motion blur only while it is on
	static bool TracksMotion() { return PostProcessRenderer::ForView().EnableMotionBlur; }

	// The light the shafts come from: the directional light marked as sun, else the first active one
	static PostProcessFrameInputs::SunLight FindSun() {
		PostProcessFrameInputs::SunLight sun;
		const LightSystem& lights = LightSystem::Get();
		if (lights.HasSunLight()) {
			sun.Present = true;
			sun.Direction = lights.GetSunLightDirection();
			sun.Radiance = lights.GetSunLightColor() * lights.GetSunLightIntensity();
			return sun;
		}
		for (const LightEntry& light : lights.GetAllLights()) {
			if (!light.IsActive || light.Properties.Type != LightType::Directional) continue;
			sun.Present = true;
			sun.Direction = light.WorldDirection;
			sun.Radiance = light.Properties.Color * light.Properties.Intensity;
			break;
		}
		return sun;
	}

	// Draws every submesh of a model whose world AABB intersects the camera frustum.
	static void DrawModelCulled(Model& model, const glm::mat4& transform, const Ref<Shader>& shader, bool bindMeshTextures = true) {
		for (const auto& mesh : model.GetMeshes()) {
			// Skinned meshes deform beyond their bind-pose bounds: never cull them
			if (s_Data.FrustumCullingEnabled && !mesh->IsSkinned()) {
				glm::vec3 wMin, wMax;
				Mesh::TransformAABB(transform, mesh->GetAABBMin(), mesh->GetAABBMax(), wMin, wMax);
				if (!s_Data.CameraFrustum.IntersectsAABB(wMin, wMax)) {
					s_Data.Stats.CulledMeshes++;
					continue;
				}
			}
			const int level = mesh->LevelFor(transform, s_Data.Lod);
			const uint32_t drawn = bindMeshTextures ? mesh->Draw(shader, level) : mesh->DrawGeometry(level);
			s_Data.Stats.GeometryDrawCalls++;
			s_Data.Stats.MeshCount++;
			s_Data.Stats.TriangleCount += drawn / 3;
		}
	}

	// Whether any of the model can be seen: checked before a mesh sets up anything (transform, material,
	// program, textures), so the meshes out of view cost only this. Skinned models are never culled
	static bool IsModelVisible(const Model& model, const glm::mat4& transform) {
		if (!s_Data.FrustumCullingEnabled || model.IsSkinned()) return true;
		const auto& meshes = model.GetMeshes();
		if (meshes.empty()) return false;
		glm::vec3 lo(std::numeric_limits<float>::max()), hi(-std::numeric_limits<float>::max());
		for (const auto& mesh : meshes) {
			if (mesh->IsSkinned()) return true;
			lo = glm::min(lo, mesh->GetAABBMin());
			hi = glm::max(hi, mesh->GetAABBMax());
		}
		glm::vec3 wMin, wMax;
		Mesh::TransformAABB(transform, lo, hi, wMin, wMax);
		if (s_Data.CameraFrustum.IntersectsAABB(wMin, wMax)) return true;
		s_Data.Stats.CulledMeshes += static_cast<uint32_t>(meshes.size());
		return false;
	}

	void DeferredRenderer::SetFrustumCullingEnabled(bool enabled) { s_Data.FrustumCullingEnabled = enabled; }
	bool DeferredRenderer::IsFrustumCullingEnabled() { return s_Data.FrustumCullingEnabled; }

	void DeferredRenderer::BeginGeometryPass() {
		LNX_PROFILE_FUNCTION();

		if (!s_Data.GBuffer.IsInitialized()) {
			return;
		}

		s_Data.ForwardQueue.clear();
		s_Data.GBuffer.Bind();

		// G-Buffer targets store data in alpha (metallic, roughness, AO, specular): blending
		// must be off, whatever the previous pass (2D overlays, UI) left enabled.
		glDisable(GL_BLEND);

		auto* cmdList = RHI::GetImmediateCommandList();
		if (cmdList) {
			cmdList->SetViewport(0.0f, 0.0f, 
				static_cast<float>(s_Data.GBuffer.GetWidth()), 
				static_cast<float>(s_Data.GBuffer.GetHeight()));
			cmdList->SetClearColor(glm::vec4(0.0f, 0.0f, 0.0f, 0.0f));
			cmdList->Clear();
		}

		s_Data.GBuffer.ClearEntityID();
	}

	void DeferredRenderer::EndGeometryPass() {
		LNX_PROFILE_FUNCTION();
		s_Data.GBuffer.Unbind();
	}

	template<typename TUniformData>
	static void FillMaterialBuffer(const TUniformData& u) {
		auto& m = s_Data.MaterialBuffer;
		m.Color = u.Albedo;
		m.Metallic = u.Metallic;
		m.Roughness = u.Roughness;
		m.Specular = u.Specular;
		m.EmissionIntensity = u.EmissionIntensity;
		m.EmissionColor = u.EmissionColor;
		m.NormalIntensity = u.NormalIntensity;
		m.ViewPos = s_Data.CameraPosition;

		m.UseAlbedoMap = u.UseAlbedoMap;
		m.UseNormalMap = u.UseNormalMap;
		m.UseMetallicMap = u.UseMetallicMap;
		m.UseRoughnessMap = u.UseRoughnessMap;
		m.UseSpecularMap = u.UseSpecularMap;
		m.UseEmissionMap = u.UseEmissionMap;
		m.UseAOMap = u.UseAOMap;

		m.MetallicMultiplier = u.MetallicMultiplier;
		m.RoughnessMultiplier = u.RoughnessMultiplier;
		m.SpecularMultiplier = u.SpecularMultiplier;
		m.AOMultiplier = u.AOMultiplier;

		m.DetailNormalCount = u.DetailNormalCount;
		m.UseLayeredTexture = u.UseLayeredTexture;
		m.LayeredMetallicChannel = u.LayeredMetallicChannel;
		m.LayeredRoughnessChannel = u.LayeredRoughnessChannel;
		m.LayeredAOChannel = u.LayeredAOChannel;
		m.LayeredUseMetallic = u.LayeredUseMetallic;
		m.LayeredUseRoughness = u.LayeredUseRoughness;
		m.LayeredUseAO = u.LayeredUseAO;
		m.DetailNormalIntensities = u.DetailNormalIntensities;
		m.DetailNormalTilingX = u.DetailNormalTilingX;
		m.DetailNormalTilingY = u.DetailNormalTilingY;
		m.SubsurfaceColorAmount = u.SubsurfaceColorAmount;
		m.UVTilingOffset = u.UVTilingOffset;

		s_Data.MaterialUniformBuffer->SetData(&s_Data.MaterialBuffer, sizeof(DeferredRendererData::MaterialUniformData));
	}

	static void UploadTransform(const glm::mat4& transform, const MeshComponent& mesh, int entityID, const std::vector<glm::mat4>* bones) {
		s_Data.TransformBuffer.Transform = transform;
		s_Data.TransformBuffer.NormalMatrix = glm::transpose(glm::inverse(transform));
		s_Data.TransformBuffer.EntityID = entityID;
		s_Data.TransformBuffer.Skinned = mesh.DrawnModel()->IsSkinned() ? SkinningBuffer::Upload(bones) : SkinningBuffer::UploadWind(mesh);
		s_Data.TransformBuffer.DebugBone = s_Data.TransformBuffer.Skinned ? SkinningBuffer::GetDebugBone() : -1;
		s_Data.TransformUniformBuffer->SetData(&s_Data.TransformBuffer, sizeof(DeferredRendererData::TransformData));
	}

	static void BindMaterialAssetTextures(const Ref<MaterialAsset>& mat) {
		if (mat->HasAlbedoMap()) mat->GetAlbedoMap()->Bind(0); else Texture2D::UnbindSlot(0);
		if (mat->HasNormalMap()) mat->GetNormalMap()->Bind(1); else Texture2D::UnbindSlot(1);
		if (mat->HasMetallicMap()) mat->GetMetallicMap()->Bind(2); else Texture2D::UnbindSlot(2);
		if (mat->HasRoughnessMap()) mat->GetRoughnessMap()->Bind(3); else Texture2D::UnbindSlot(3);
		if (mat->HasSpecularMap()) mat->GetSpecularMap()->Bind(4); else Texture2D::UnbindSlot(4);
		if (mat->HasEmissionMap()) mat->GetEmissionMap()->Bind(5); else Texture2D::UnbindSlot(5);
		if (mat->HasAOMap()) mat->GetAOMap()->Bind(6); else Texture2D::UnbindSlot(6);
		if (mat->HasLayeredTexture()) mat->GetLayeredTextureConfig().Texture->Bind(7); else Texture2D::UnbindSlot(7);
	}

	// Node-graph materials render with their own generated program. Returns null when the
	// material has no (working) graph: the caller then uses the shared geometry shader.
	static Ref<Shader> BindGraphMaterial(const Ref<MaterialAsset>& asset, const MaterialInstance* instance) {
		if (!asset) return nullptr;
		MaterialGraph::GraphRuntime* runtime = asset->GetGraphRuntime();
		if (!runtime) return nullptr;
		return runtime->Bind(true, *asset->GetNodeGraph(), instance ? &instance->GetGraphParameters() : nullptr);
	}

	// What is out of view still has its programs made and its textures loaded: in the first frame of a scene,
	// not the first time the player turns to it
	static void PrepareMaterials(const MeshComponent& mesh, const Ref<MaterialAsset>& own) {
		auto prepare = [](const Ref<MaterialAsset>& asset) { if (auto* runtime = asset ? asset->GetGraphRuntime() : nullptr) runtime->Prepare(); };
		if (own) prepare(own);
		else for (const auto& material : mesh.SubmeshMaterials()) prepare(material);
	}

	static bool IsForwardMaterial(const Ref<MaterialAsset>& asset) {
		if (!asset || !asset->GetNodeGraph()) return false;
		MaterialGraph::GraphRuntime* runtime = asset->GetGraphRuntime();
		return runtime && runtime->IsForward();
	}

	static void QueueForward(const glm::mat4& transform, MeshComponent& meshComponent, const Ref<MaterialAsset>& asset,
	                         const Ref<MaterialInstance>& instance, int submesh, int entityID, const std::vector<glm::mat4>* bones) {
		DeferredRendererData::ForwardItem item;
		item.Transform = transform;
		item.Mesh = &meshComponent;
		item.Asset = asset;
		item.Instance = instance;
		item.Submesh = submesh;
		item.EntityID = entityID;
		if (bones) { item.Bones = *bones; item.HasBones = true; }
		item.Blended = asset->GetGraphRuntime()->IsBlended();
		item.Distance = glm::length(glm::vec3(transform[3]) - s_Data.CameraPosition);
		s_Data.ForwardQueue.push_back(std::move(item));
	}

	static bool IsSubmeshCulled(const Ref<Mesh>& mesh, const glm::mat4& transform) {
		// Skinned meshes deform beyond their bind-pose bounds: never cull them
		if (!s_Data.FrustumCullingEnabled || mesh->IsSkinned()) return false;
		glm::vec3 wMin, wMax;
		Mesh::TransformAABB(transform, mesh->GetAABBMin(), mesh->GetAABBMax(), wMin, wMax);
		if (s_Data.CameraFrustum.IntersectsAABB(wMin, wMax)) return false;
		s_Data.Stats.CulledMeshes++;
		return true;
	}

	// Imported models: one material per submesh. `fallback` binds the entity material when a
	// submesh has none (may be null -> default material).
	static void DrawPerSubmeshMaterials(const glm::mat4& transform, MeshComponent& meshComponent, MaterialInstance* fallback,
	                                    int entityID, const std::vector<glm::mat4>* bones) {
		const auto& meshes = meshComponent.DrawnModel()->GetMeshes();
		for (size_t i = 0; i < meshes.size(); i++) {
			if (IsSubmeshCulled(meshes[i], transform)) continue;

			const int level = meshes[i]->LevelFor(transform, s_Data.Lod);
			Ref<MaterialAsset> submeshMaterial = meshComponent.GetSubmeshMaterial(static_cast<uint32_t>(i));
			if (submeshMaterial && IsForwardMaterial(submeshMaterial)) {
				QueueForward(transform, meshComponent, submeshMaterial, nullptr, static_cast<int>(i), entityID, bones);
				continue;
			}
			if (submeshMaterial) {
				FillMaterialBuffer(submeshMaterial->GetUniformData());
				if (Ref<Shader> graphShader = BindGraphMaterial(submeshMaterial, nullptr)) {
					meshes[i]->DrawGeometry(level);
					s_Data.Stats.GeometryDrawCalls++;
					s_Data.Stats.MeshCount++;
					continue;
				}
				s_Data.GeometryShader->Bind();
				BindMaterialAssetTextures(submeshMaterial);
			}
			else if (fallback) {
				FillMaterialBuffer(fallback->GetUniformData());
				if (Ref<Shader> graphShader = BindGraphMaterial(fallback->GetBaseAsset(), fallback)) {
					meshes[i]->DrawGeometry(level);
					s_Data.Stats.GeometryDrawCalls++;
					s_Data.Stats.MeshCount++;
					continue;
				}
				s_Data.GeometryShader->Bind();
				fallback->BindTextures();
			}
			else {
				s_Data.GeometryShader->Bind();
				for (int slot = 0; slot < 8; slot++) Texture2D::UnbindSlot(slot);
			}

			const uint32_t drawn = meshes[i]->Draw(s_Data.GeometryShader, level);
			s_Data.Stats.GeometryDrawCalls++;
			s_Data.Stats.MeshCount++;
			s_Data.Stats.TriangleCount += drawn / 3;
		}
	}

	void DeferredRenderer::SubmitMesh(const glm::mat4& transform, MeshComponent& meshComponent,
									  MaterialComponent& materialComponent, int entityID, const std::vector<glm::mat4>* bones) {
		if (!meshComponent.MeshModel || !materialComponent.Instance)
			return;

		if (!s_Data.GeometryShader || !s_Data.GeometryShader->IsValid() || !s_Data.GBuffer.IsInitialized())
			return;
		if (TracksMotion()) s_Data.Motion.Record(entityID, transform);
		PrepareMaterials(meshComponent, meshComponent.DrawsSubmeshMaterials(!materialComponent.IsDefaultMaterial()) ? nullptr : materialComponent.Instance->GetBaseAsset());
		if (!IsModelVisible(*meshComponent.DrawnModel(), transform))
			return;

		UploadTransform(transform, meshComponent, entityID, bones);

		// Imported per-submesh materials only while no material was assigned to the entity
		if (meshComponent.DrawsSubmeshMaterials(!materialComponent.IsDefaultMaterial())) {
			DrawPerSubmeshMaterials(transform, meshComponent, materialComponent.Instance.get(), entityID, bones);
			return;
		}

		// Glass / transmission / blended alpha / Shader to RGB: drawn after the lighting pass
		if (IsForwardMaterial(materialComponent.Instance->GetBaseAsset())) {
			QueueForward(transform, meshComponent, materialComponent.Instance->GetBaseAsset(), materialComponent.Instance, -1, entityID, bones);
			return;
		}

		FillMaterialBuffer(materialComponent.Instance->GetUniformData());
		if (Ref<Shader> graphShader = BindGraphMaterial(materialComponent.Instance->GetBaseAsset(), materialComponent.Instance.get())) {
			DrawModelCulled(*meshComponent.DrawnModel(), transform, graphShader, false);
			s_Data.GeometryShader->Bind();   // later draws expect the shared program
			return;
		}
		s_Data.GeometryShader->Bind();
		materialComponent.Instance->BindTextures();
		DrawModelCulled(*meshComponent.DrawnModel(), transform, s_Data.GeometryShader);
	}

	void DeferredRenderer::SubmitMesh(const glm::mat4& transform, MeshComponent& meshComponent, int entityID, const std::vector<glm::mat4>* bones) {
		if (!meshComponent.MeshModel)
			return;

		if (!s_Data.GeometryShader || !s_Data.GeometryShader->IsValid() || !s_Data.GBuffer.IsInitialized())
			return;
		if (TracksMotion()) s_Data.Motion.Record(entityID, transform);
		if (!IsModelVisible(*meshComponent.DrawnModel(), transform))
			return;

		UploadTransform(transform, meshComponent, entityID, bones);

		// Default material (also the fallback for submeshes without an imported material)
		memset(&s_Data.MaterialBuffer, 0, sizeof(DeferredRendererData::MaterialUniformData));
		s_Data.MaterialBuffer.Color = glm::vec4(1.0f);
		s_Data.MaterialBuffer.Roughness = 0.5f;
		s_Data.MaterialBuffer.Specular = 0.5f;
		s_Data.MaterialBuffer.NormalIntensity = 1.0f;
		s_Data.MaterialBuffer.MetallicMultiplier = 1.0f;
		s_Data.MaterialBuffer.RoughnessMultiplier = 1.0f;
		s_Data.MaterialBuffer.SpecularMultiplier = 1.0f;
		s_Data.MaterialBuffer.AOMultiplier = 1.0f;
		s_Data.MaterialBuffer.UVTilingOffset = glm::vec4(1.0f, 1.0f, 0.0f, 0.0f);
		s_Data.MaterialBuffer.ViewPos = s_Data.CameraPosition;
		s_Data.MaterialUniformBuffer->SetData(&s_Data.MaterialBuffer, sizeof(DeferredRendererData::MaterialUniformData));

		if (meshComponent.DrawsSubmeshMaterials(false)) {
			DrawPerSubmeshMaterials(transform, meshComponent, nullptr, entityID, bones);
			return;
		}

		s_Data.GeometryShader->Bind();
		DrawModelCulled(*meshComponent.DrawnModel(), transform, s_Data.GeometryShader);
	}

	// ============================================================================
	// LIGHTING PASS
	// ============================================================================

	bool DeferredRenderer::IsPostProcessingActive() {
		// The composite pass always runs so exposure / tone-map operator / gamma settings
		// apply even when no other effect is enabled. The lighting pass then outputs linear HDR.
		return PostProcessRenderer::IsInitialized();
	}

	void DeferredRenderer::ExecuteLightingPass(const Ref<Framebuffer>& targetFramebuffer, Scene* scene) {
		LNX_PROFILE_FUNCTION();

		if (!s_Data.LightingShader || !s_Data.LightingShader->IsValid()) {
			LNX_LOG_ERROR("DeferredRenderer: Lighting shader not available, skipping lighting pass");
			return;
		}

		if (!s_Data.GBuffer.IsInitialized()) {
			return;
		}

		// Bind the target framebuffer (scene FB)
		s_Data.LastTarget = targetFramebuffer;
		targetFramebuffer->Bind();

		auto* cmdList = RHI::GetImmediateCommandList();
		if (cmdList) {
			// Only write to color attachment 0 (not entity ID at attachment 1)
			// This prevents the lighting quad from clobbering entity IDs
			cmdList->SetDrawBuffers({ 0 });

			// Disable depth test for full-screen quad
			cmdList->SetDepthTestEnabled(false);
			cmdList->SetDepthMask(false);
		}

		// ? FIX: Disable blending for the lighting pass.
		glDisable(GL_BLEND);

		// Sky lighting/reflections (IBL). Bound here every frame: the deferred path used to
		// rely on whatever state Renderer3D left behind, and the material preview renderer
		// unbinds the environment, which turned sky reflections off for the whole scene.
		{
			auto environment = SkyboxRenderer::GetGlobalEnvironment();
			if (environment && environment->IsLoaded()) Renderer3D::BindEnvironment(environment);
			else Renderer3D::UnbindEnvironment();
		}

		// Bind the lighting shader: with the light of the user, if the scene has one
		StyleView look;
		look.View = s_Data.ViewMatrix;
		look.ViewProjection = s_Data.CameraBuffer.ViewProjection;
		look.Camera = s_Data.CameraPosition;
		look.Size = { targetFramebuffer->GetSpecification().Width, targetFramebuffer->GetSpecification().Height };
		StylePass::Begin(scene, look);
		const Ref<Shader>& lighting = StylePass::LightingShader(s_Data.LightingShader);
		lighting->Bind();

		// When post-processing is active, output linear HDR (composite pass handles tone mapping)
		// When inactive, the lighting shader applies tone mapping + gamma itself
		bool postProcessActive = IsPostProcessingActive();
		s_Data.PostProcessControlBuffer.SkipToneMapGamma = postProcessActive ? 1 : 0;
		const PostProcessConfig& pp = PostProcessRenderer::ForView();
		const bool contact = postProcessActive && pp.EnableContactShadows;
		s_Data.PostProcessControlBuffer.ContactLength = contact ? pp.ContactShadowLength : 0.0f;
		s_Data.PostProcessControlBuffer.ContactThickness = pp.ContactShadowThickness;
		s_Data.PostProcessControlBuffer.ContactStrength = pp.ContactShadowThin ? pp.ContactShadowStrength : -pp.ContactShadowStrength;
		s_Data.PostProcessControlUniformBuffer->SetData(&s_Data.PostProcessControlBuffer, sizeof(DeferredRendererData::PostProcessControlData));

		// Bind G-Buffer textures for sampling
		lighting->SetInt("gAlbedoMetallic",   0);
		lighting->SetInt("gNormalRoughness",  1);
		lighting->SetInt("gEmissionAO",       2);
		lighting->SetInt("gPositionSpecular", 3);
		lighting->SetInt("gDepth",            4);

		// Bind G-Buffer textures to sampler units via RHI
		auto* rhiFB = s_Data.GBuffer.GetFramebuffer()->GetRHIFramebuffer();
		if (rhiFB) {
			auto albedoMet = rhiFB->GetColorAttachment(static_cast<uint32_t>(GBufferAttachment::AlbedoMetallic));
			auto normalRough = rhiFB->GetColorAttachment(static_cast<uint32_t>(GBufferAttachment::NormalRoughness));
			auto emissionAO = rhiFB->GetColorAttachment(static_cast<uint32_t>(GBufferAttachment::EmissionAO));
			auto posSpec = rhiFB->GetColorAttachment(static_cast<uint32_t>(GBufferAttachment::PositionSpecular));
			auto depth = rhiFB->GetDepthAttachment();
			auto subsurface = rhiFB->GetColorAttachment(static_cast<uint32_t>(GBufferAttachment::Subsurface));
			auto anisotropy = rhiFB->GetColorAttachment(static_cast<uint32_t>(GBufferAttachment::Anisotropy));
			auto coatSheen = rhiFB->GetColorAttachment(static_cast<uint32_t>(GBufferAttachment::CoatSheen));

			if (albedoMet)   albedoMet->Bind(0);
			if (normalRough) normalRough->Bind(1);
			if (emissionAO)  emissionAO->Bind(2);
			if (posSpec)     posSpec->Bind(3);
			if (depth)       depth->Bind(4);
			if (subsurface)  subsurface->Bind(5);
			if (coatSheen)   coatSheen->Bind(6);
			if (anisotropy)  anisotropy->Bind(7);
		}

		// Draw full-screen quad (6 vertices = 2 triangles)
		s_Data.QuadVAO->Bind();
		if (cmdList) {
			cmdList->DrawArrays(6);
		}

		s_Data.Stats.LightingDrawCalls++;

		// Restore depth state and draw buffers
		if (cmdList) {
			cmdList->SetDepthTestEnabled(true);
			cmdList->SetDepthMask(true);
			// Restore all draw buffers for subsequent rendering (skybox, billboards, etc.)
			cmdList->SetDrawBuffers({ 0, 1 });
		}

		// Copy ONLY depth from G-Buffer to target framebuffer for forward pass elements (skybox, grid, etc.)
		if (rhiFB && targetFramebuffer->GetRHIFramebuffer()) {
			auto* glSrc = dynamic_cast<RHI::OpenGLRHIFramebuffer*>(rhiFB);
			auto* glDst = dynamic_cast<RHI::OpenGLRHIFramebuffer*>(targetFramebuffer->GetRHIFramebuffer());
			if (glSrc && glDst) {
				glBlitNamedFramebuffer(
					glSrc->GetFramebufferID(), glDst->GetFramebufferID(),
					0, 0, s_Data.GBuffer.GetWidth(), s_Data.GBuffer.GetHeight(),
					0, 0, targetFramebuffer->GetSpecification().Width, targetFramebuffer->GetSpecification().Height,
					GL_DEPTH_BUFFER_BIT,
					GL_NEAREST
				);
			}
		}

		targetFramebuffer->Bind();
	}

	// ============================================================================
	// FORWARD / TRANSPARENT PASS
	// ============================================================================

	static void DrawForwardItem(const DeferredRendererData::ForwardItem& item) {
		const auto& meshes = item.Mesh->DrawnModel()->GetMeshes();
		auto draw = [&](const Ref<Mesh>& mesh) {
			const uint32_t drawn = mesh->DrawGeometry(mesh->LevelFor(item.Transform, s_Data.Lod));
			s_Data.Stats.GeometryDrawCalls++;
			s_Data.Stats.MeshCount++;
			s_Data.Stats.TriangleCount += drawn / 3;
		};
		if (item.Submesh >= 0) {
			if (item.Submesh < static_cast<int>(meshes.size())) draw(meshes[item.Submesh]);
			return;
		}
		for (const auto& mesh : meshes)
			if (!IsSubmeshCulled(mesh, item.Transform)) draw(mesh);
	}

	// The lit scene, mipmapped (s_Data.SceneCopyTex)
	static void CopySceneColor(GLuint source, uint32_t w, uint32_t h) {
		if (s_Data.SceneCopyW != w || s_Data.SceneCopyH != h) {
			if (s_Data.SceneCopyTex) glDeleteTextures(1, &s_Data.SceneCopyTex);
			if (!s_Data.SceneCopyFBO) glCreateFramebuffers(1, &s_Data.SceneCopyFBO);
			glCreateTextures(GL_TEXTURE_2D, 1, &s_Data.SceneCopyTex);
			const GLsizei levels = 1 + static_cast<GLsizei>(std::floor(std::log2(static_cast<float>(std::max(w, h)))));
			glTextureStorage2D(s_Data.SceneCopyTex, levels, GL_RGBA16F, w, h);
			glTextureParameteri(s_Data.SceneCopyTex, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
			glTextureParameteri(s_Data.SceneCopyTex, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
			glTextureParameteri(s_Data.SceneCopyTex, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
			glTextureParameteri(s_Data.SceneCopyTex, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
			glNamedFramebufferTexture(s_Data.SceneCopyFBO, GL_COLOR_ATTACHMENT0, s_Data.SceneCopyTex, 0);
			s_Data.SceneCopyW = w;
			s_Data.SceneCopyH = h;
		}
		glNamedFramebufferReadBuffer(source, GL_COLOR_ATTACHMENT0);
		glBlitNamedFramebuffer(source, s_Data.SceneCopyFBO, 0, 0, w, h, 0, 0, w, h, GL_COLOR_BUFFER_BIT, GL_LINEAR);
		glGenerateTextureMipmap(s_Data.SceneCopyTex);
	}

	void DeferredRenderer::RenderWater(Scene& scene) {
		if (!s_Data.LastTarget || s_Data.WaterFailed) return;
		const std::vector<const WaterSurface*> waters = WaterSurfacesOf(scene);
		if (waters.empty()) return;
		if (!s_Data.WaterShader) {
			s_Data.WaterShader = Shader::Create("assets/shaders/opengl/forward/water.glsl");
			s_Data.WaterFailed = !s_Data.WaterShader || !s_Data.WaterShader->IsValid();
			if (s_Data.WaterFailed) { LNX_LOG_ERROR("Water: no shader, it is not drawn"); return; }
		}
		const Ref<Framebuffer>& target = s_Data.LastTarget;
		const uint32_t w = target->GetSpecification().Width, h = target->GetSpecification().Height;
		auto* glTarget = dynamic_cast<RHI::OpenGLRHIFramebuffer*>(target->GetRHIFramebuffer());
		auto* glGBuffer = s_Data.GBuffer.GetFramebuffer() ? dynamic_cast<RHI::OpenGLRHIFramebuffer*>(s_Data.GBuffer.GetFramebuffer()->GetRHIFramebuffer()) : nullptr;
		if (!glTarget || !glGBuffer || w == 0 || h == 0) return;
		CopySceneColor(glTarget->GetFramebufferID(), w, h);

		target->Bind();
		glViewport(0, 0, w, h);
		const GLuint fbo = glTarget->GetFramebufferID();
		const GLenum color[1] = { GL_COLOR_ATTACHMENT0 };
		s_Data.CameraUniformBuffer->SetData(&s_Data.CameraBuffer, sizeof(DeferredRendererData::CameraData));
		ShadowSystem::Get().BindForSceneRendering();
		{
			auto environment = SkyboxRenderer::GetGlobalEnvironment();
			if (environment && environment->IsLoaded()) Renderer3D::BindEnvironment(environment);
			else Renderer3D::UnbindEnvironment();
		}
		StylePass::WaterShader(s_Data.WaterShader)->Bind();
		glBindTextureUnit(16, s_Data.SceneCopyTex);
		// (the depth of the opaque scene is still in the G-buffer)
		glBindTextureUnit(0, s_Data.GBuffer.GetDepthAttachmentRendererID());
		const GLboolean cullWasEnabled = glIsEnabled(GL_CULL_FACE);
		glDisable(GL_CULL_FACE);
		glEnablei(GL_BLEND, 0);
		glDisablei(GL_BLEND, 1);
		glBlendFuncSeparatei(0, GL_ONE, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);   // (a river ends little by little)
		glEnable(GL_DEPTH_TEST);
		glDepthFunc(GL_LESS);
		glDepthMask(GL_TRUE);

		std::vector<uint8_t> bytes;
		const WaterEye eye = WaterAroundEye(scene, s_Data.CameraBuffer.ViewPos, s_Data.CameraBuffer.ViewProjection);
		const auto draw = [&](const WaterSurface& water, bool inside) {
			WaterLook look = water.Look;
			if (inside) look.Grid.z = 2;
			look.Eye = eye.Plane;
			const size_t vertices = inside ? sizeof(WaterVertex) : water.Vertices.size() * sizeof(WaterVertex);
			bytes.resize(sizeof(look) + vertices);
			std::memcpy(bytes.data(), &look, sizeof(look));
			std::memcpy(bytes.data() + sizeof(look), water.Vertices.data(), vertices);
			if (!s_Data.WaterBuffer) glCreateBuffers(1, &s_Data.WaterBuffer);
			glNamedBufferData(s_Data.WaterBuffer, static_cast<GLsizeiptr>(bytes.size()), bytes.data(), GL_STREAM_DRAW);
			glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 7, s_Data.WaterBuffer);
			glDrawArrays(GL_TRIANGLES, 0, inside ? 3 : static_cast<GLsizei>(water.DrawCount()));
		};
		if (!s_Data.WaterVAO) glCreateVertexArrays(1, &s_Data.WaterVAO);
		glBindVertexArray(s_Data.WaterVAO);   // (no attributes: they are read by their number)
		const ViewFrustum frustum = ViewFrustum::FromViewProjection(s_Data.CameraBuffer.ViewProjection);
		std::vector<const WaterSurface*> seen;
		for (const WaterSurface* water : waters)
			if (frustum.IntersectsAABB(water->Min, water->Max)) seen.push_back(water);
		glNamedFramebufferDrawBuffers(fbo, 1, color);
		for (const WaterSurface* water : seen) draw(*water, false);

		if (const WaterSurface* around = eye.Of) {
			// (with the water in it, seen from below; nothing writes it while it is read)
			glDepthMask(GL_FALSE);
			glDisable(GL_DEPTH_TEST);
			glTextureBarrier();
			glBindTextureUnit(0, static_cast<GLuint>(glTarget->GetDepthAttachmentID()));
			glEnable(GL_BLEND);
			glBlendFuncSeparatei(0, GL_ONE, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
			draw(*around, true);
			glDisable(GL_BLEND);
			glEnable(GL_DEPTH_TEST);
			glDepthMask(GL_TRUE);
		}

		glDisable(GL_BLEND);
		// Its entity IDs into the G-buffer, which picking reads, and its depth, which the effects read
		if (!seen.empty()) {
			const GLuint ids = glGBuffer->GetFramebufferID();
			const GLenum idOnly[8] = { GL_NONE, GL_COLOR_ATTACHMENT4, GL_NONE, GL_NONE, GL_NONE, GL_NONE, GL_NONE, GL_NONE };
			const GLenum all[8] = { GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1, GL_COLOR_ATTACHMENT2, GL_COLOR_ATTACHMENT3,
				GL_COLOR_ATTACHMENT4, GL_COLOR_ATTACHMENT5, GL_COLOR_ATTACHMENT6, GL_COLOR_ATTACHMENT7 };
			glBindTextureUnit(0, 0);
			glBindFramebuffer(GL_FRAMEBUFFER, ids);
			glNamedFramebufferDrawBuffers(ids, 8, idOnly);
			glViewport(0, 0, s_Data.GBuffer.GetWidth(), s_Data.GBuffer.GetHeight());
			for (const WaterSurface* water : seen) draw(*water, false);
			glNamedFramebufferDrawBuffers(ids, 8, all);
		}
		glBindVertexArray(0);
		if (cullWasEnabled) glEnable(GL_CULL_FACE);
		target->Bind();
		glViewport(0, 0, w, h);
		uint32_t attachments = 0;
		for (const auto& a : target->GetSpecification().Attachments.Attachments)
			if (a.TextureFormat != FramebufferTextureFormat::DEPTH24STENCIL8) attachments++;
		const GLenum both[2] = { GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1 };
		glNamedFramebufferDrawBuffers(fbo, attachments >= 2 ? 2 : 1, both);
	}

	void DeferredRenderer::RenderForwardPass() {
		LNX_PROFILE_FUNCTION();
		auto& queue = s_Data.ForwardQueue;
		if (queue.empty() || !s_Data.LastTarget) return;

		const Ref<Framebuffer>& target = s_Data.LastTarget;
		const uint32_t w = target->GetSpecification().Width, h = target->GetSpecification().Height;
		auto* glTarget = dynamic_cast<RHI::OpenGLRHIFramebuffer*>(target->GetRHIFramebuffer());
		if (!glTarget || w == 0 || h == 0) return;

		// 1. Opaque scene (lit + sky), mipmapped: what refraction sees through glass
		const bool anyBlended = std::any_of(queue.begin(), queue.end(), [](const auto& i) { return i.Blended; });
		if (anyBlended) {
			CopySceneColor(glTarget->GetFramebufferID(), w, h);
		}

		// 2. Opaque forward materials first, then blended ones back to front
		std::stable_sort(queue.begin(), queue.end(), [](const auto& a, const auto& b) {
			if (a.Blended != b.Blended) return !a.Blended;
			return a.Blended && a.Distance > b.Distance;
		});

		// 3. Draw into the scene target (color + entity ID when it has one)
		target->Bind();
		uint32_t colorAttachments = 0;
		for (const auto& a : target->GetSpecification().Attachments.Attachments)
			if (a.TextureFormat != FramebufferTextureFormat::DEPTH24STENCIL8) colorAttachments++;
		auto* cmdList = RHI::GetImmediateCommandList();
		if (cmdList) {
			cmdList->SetViewport(0.0f, 0.0f, static_cast<float>(w), static_cast<float>(h));
			if (colorAttachments >= 2) cmdList->SetDrawBuffers({ 0, 1 });
			else cmdList->SetDrawBuffers({ 0 });
		}
		glEnable(GL_DEPTH_TEST);
		glDepthFunc(GL_LEQUAL);

		// UBOs / textures the previous passes (sky, previews) may have replaced
		s_Data.CameraUniformBuffer->SetData(&s_Data.CameraBuffer, sizeof(DeferredRendererData::CameraData));
		ShadowSystem::Get().BindForSceneRendering();
		{
			auto environment = SkyboxRenderer::GetGlobalEnvironment();
			if (environment && environment->IsLoaded()) Renderer3D::BindEnvironment(environment);
			else Renderer3D::UnbindEnvironment();
		}
		if (s_Data.SceneCopyTex) glBindTextureUnit(16, s_Data.SceneCopyTex);
		const GLboolean cullWasEnabled = glIsEnabled(GL_CULL_FACE);
		GLint cullFaceWas = GL_BACK;
		glGetIntegerv(GL_CULL_FACE_MODE, &cullFaceWas);

		for (const auto& item : queue) {
			MaterialGraph::GraphRuntime* runtime = item.Asset->GetGraphRuntime();
			if (!runtime || !item.Mesh || !item.Mesh->DrawnModel()) continue;
			if (item.Blended) {
				glEnable(GL_BLEND);
				glBlendFuncSeparatei(0, GL_ONE, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);   // premultiplied; target alpha (bloom mask) kept
				glDepthMask(GL_FALSE);
			}
			else {
				glDisable(GL_BLEND);
				glDepthMask(GL_TRUE);
			}
			UploadTransform(item.Transform, *item.Mesh, item.EntityID, item.HasBones ? &item.Bones : nullptr);
			if (item.Instance) FillMaterialBuffer(item.Instance->GetUniformData());
			else FillMaterialBuffer(item.Asset->GetUniformData());
			Ref<Shader> shader = runtime->Bind(MaterialGraph::GraphRuntime::Mode::ForwardHDR, *item.Asset->GetNodeGraph(),
				item.Instance ? &item.Instance->GetGraphParameters() : nullptr);
			if (!shader) continue;
			if (item.Blended) {
				// No depth writes while blending: draw the far side first, then the near side, so the
				// back faces of a glass object never cover its front faces
				glEnable(GL_CULL_FACE);
				glCullFace(GL_FRONT);
				DrawForwardItem(item);
				glCullFace(GL_BACK);
				DrawForwardItem(item);
			}
			else {
				if (cullWasEnabled) glEnable(GL_CULL_FACE); else glDisable(GL_CULL_FACE);
				glCullFace(cullFaceWas);
				DrawForwardItem(item);
			}
		}
		if (cullWasEnabled) glEnable(GL_CULL_FACE); else glDisable(GL_CULL_FACE);
		glCullFace(cullFaceWas);
		glDisable(GL_BLEND);
		glDepthMask(GL_TRUE);

		// 4. Entity IDs into the G-Buffer (picking reads it): visible parts of the forward objects
		auto* glGBuffer = s_Data.GBuffer.GetFramebuffer() ? dynamic_cast<RHI::OpenGLRHIFramebuffer*>(s_Data.GBuffer.GetFramebuffer()->GetRHIFramebuffer()) : nullptr;
		if (glGBuffer && s_Data.GeometryShader && s_Data.GeometryShader->IsValid()) {
			const GLuint fbo = glGBuffer->GetFramebufferID();
			const GLenum idOnly[8] = { GL_NONE, GL_NONE, GL_NONE, GL_NONE, GL_COLOR_ATTACHMENT4, GL_NONE, GL_NONE, GL_NONE };
			const GLenum all[8] = { GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1, GL_COLOR_ATTACHMENT2, GL_COLOR_ATTACHMENT3,
				GL_COLOR_ATTACHMENT4, GL_COLOR_ATTACHMENT5, GL_COLOR_ATTACHMENT6, GL_COLOR_ATTACHMENT7 };
			glBindFramebuffer(GL_FRAMEBUFFER, fbo);
			glNamedFramebufferDrawBuffers(fbo, 8, idOnly);
			glViewport(0, 0, s_Data.GBuffer.GetWidth(), s_Data.GBuffer.GetHeight());
			glDepthMask(GL_FALSE);
			memset(&s_Data.MaterialBuffer, 0, sizeof(DeferredRendererData::MaterialUniformData));
			s_Data.MaterialBuffer.Color = glm::vec4(1.0f);
			s_Data.MaterialBuffer.UVTilingOffset = glm::vec4(1.0f, 1.0f, 0.0f, 0.0f);
			s_Data.MaterialUniformBuffer->SetData(&s_Data.MaterialBuffer, sizeof(DeferredRendererData::MaterialUniformData));
			s_Data.GeometryShader->Bind();
			for (int slot = 0; slot < 8; slot++) Texture2D::UnbindSlot(slot);
			for (const auto& item : queue) {
				if (!item.Mesh || !item.Mesh->DrawnModel()) continue;
				UploadTransform(item.Transform, *item.Mesh, item.EntityID, item.HasBones ? &item.Bones : nullptr);
				const auto& meshes = item.Mesh->DrawnModel()->GetMeshes();
				// (the levels of the color pass: its depth must match)
				const auto draw = [&](const Ref<Mesh>& mesh) { mesh->DrawGeometry(mesh->LevelFor(item.Transform, s_Data.Lod)); };
				if (item.Submesh >= 0) { if (item.Submesh < static_cast<int>(meshes.size())) draw(meshes[item.Submesh]); }
				else for (const auto& mesh : meshes) draw(mesh);
			}
			glNamedFramebufferDrawBuffers(fbo, 8, all);
			glDepthMask(GL_TRUE);
		}
		glDepthFunc(GL_LESS);
		target->Bind();
		if (cmdList) {
			cmdList->SetViewport(0.0f, 0.0f, static_cast<float>(w), static_cast<float>(h));
			if (colorAttachments >= 2) cmdList->SetDrawBuffers({ 0, 1 });
		}
	}

	// ============================================================================
	// POST-PROCESSING PASS (called AFTER all overlays are rendered)
	// ============================================================================

	void DeferredRenderer::ExecutePostProcessing(const Ref<Framebuffer>& targetFramebuffer) {
		LNX_PROFILE_FUNCTION();

		if (!IsPostProcessingActive()) return;

		// Get the scene color texture that contains the complete scene (lighting + overlays)
		uint32_t sceneColorTexID = targetFramebuffer->GetColorAttachmentRendererID(0);
		uint32_t width = targetFramebuffer->GetSpecification().Width;
		uint32_t height = targetFramebuffer->GetSpecification().Height;

		PostProcessFrameInputs inputs;
		inputs.AlbedoMetallicTex   = s_Data.GBuffer.GetAttachmentRendererID(GBufferAttachment::AlbedoMetallic);
		inputs.NormalRoughnessTex  = s_Data.GBuffer.GetAttachmentRendererID(GBufferAttachment::NormalRoughness);
		inputs.PositionSpecularTex = s_Data.GBuffer.GetAttachmentRendererID(GBufferAttachment::PositionSpecular);
		inputs.DepthTex            = s_Data.GBuffer.GetDepthAttachmentRendererID();
		inputs.EntityTex           = s_Data.GBuffer.GetAttachmentRendererID(GBufferAttachment::EntityID);
		inputs.View                = s_Data.ViewMatrix;
		inputs.Projection          = s_Data.ProjectionMatrix;
		if (TracksMotion())
			inputs.Motion = s_Data.Motion.EndView(targetFramebuffer->GetRendererID(), s_Data.CameraBuffer.ViewProjection);
		inputs.Sun = FindSun();
		PostProcessRenderer::SetFrameInputs(inputs);

		PostProcessRenderer::Execute(sceneColorTexID, targetFramebuffer, width, height);

		targetFramebuffer->Bind();
	}

	// ============================================================================
	// ENVIRONMENT
	// ============================================================================

	void DeferredRenderer::BindEnvironment(const Ref<EnvironmentMap>& environment) {
		if (!environment || !environment->IsLoaded()) {
			UnbindEnvironment();
			return;
		}

		if (environment->GetIrradianceMap()) {
			environment->GetIrradianceMap()->Bind(8);
		}
		if (environment->GetPrefilteredMap()) {
			environment->GetPrefilteredMap()->Bind(9);
		}
		if (environment->GetBRDFLUT()) {
			environment->GetBRDFLUT()->Bind(10);
		}
	}

	void DeferredRenderer::UnbindEnvironment() {
		// Environment textures at 8, 9, 10 will just be left unbound
	}

	// ============================================================================
	// G-BUFFER ACCESS
	// ============================================================================

	GBuffer& DeferredRenderer::GetGBuffer() {
		return s_Data.GBuffer;
	}

	void DeferredRenderer::OnViewportResize(uint32_t width, uint32_t height) {
		if (!s_Data.GBuffer.IsInitialized()) {
			s_Data.GBuffer.Initialize(width, height);
		} else {
			s_Data.GBuffer.Resize(width, height);
		}
		PostProcessRenderer::OnViewportResize(width, height);
	}

	int DeferredRenderer::ReadEntityID(int x, int y) {
		return s_Data.GBuffer.ReadEntityID(x, y);
	}

	std::vector<int> DeferredRenderer::ReadEntityIDs(int x, int y, int width, int height) {
		return s_Data.GBuffer.ReadEntityIDs(x, y, width, height);
	}

	// ============================================================================
	// STATISTICS
	// ============================================================================

	void DeferredRenderer::ResetStats() {
		memset(&s_Data.Stats, 0, sizeof(DeferredRenderer::Statistics));
	}

	DeferredRenderer::Statistics DeferredRenderer::GetStats() {
		return s_Data.Stats;
	}

} // namespace Lunex