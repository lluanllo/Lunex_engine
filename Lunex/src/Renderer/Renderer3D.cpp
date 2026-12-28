#include "stpch.h"
#include "Renderer3D.h"

#include "RHI/RHI.h"
#include "Renderer/UniformBuffer.h"
#include "Renderer/StorageBuffer.h"
#include "Assets/Materials/MaterialRegistry.h"
#include "Resources/Mesh/Model.h"
#include "Renderer/GridRenderer.h"
#include "Renderer/SkyboxRenderer.h"
#include "Renderer/Shadows/ShadowSystem.h"
#include "Renderer/Lighting/LightClusterBuffer.h"
#include "Scene/Components.h"
#include "Scene/Entity.h"
#include "Scene/Lighting/LightTypes.h"
#include "Scene/Lighting/LightSystem.h"
#include "Renderer/SkinningBuffer.h"
#include "Assets/Materials/MaterialGraphCompiler.h"
#include "Log/Log.h"

#define GLM_ENABLE_EXPERIMENTAL
#include <glm/gtx/quaternion.hpp>

namespace Lunex {
	namespace {
		// How far a light of the lights storage buffer shines (an inactive one: nowhere)
		LightReach ReachOf(const LightData& light) {
			if (light.Color.a <= 0.0f) return LightReach::None();
			const auto type = static_cast<LightType>(static_cast<int>(light.Position.w + 0.5f));
			const float range = light.Direction.w;
			if (type == LightType::Directional || range <= 0.0f) return LightReach::All();
			return LightReach::Sphere(glm::vec3(light.Position), range);
		}
	}

	struct Renderer3DData {
		struct CameraData {
			glm::mat4 ViewProjection;
			glm::mat4 View;
			glm::mat4 Projection;
			glm::vec3 ViewPos;
			float _padding = 0.0f;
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

		struct MaterialUniformData {
			glm::vec4 Color;
			float Metallic;
			float Roughness;
			float Specular;
			float EmissionIntensity;
			glm::vec3 EmissionColor;
			float NormalIntensity;
			glm::vec3 ViewPos;

			// Texture flags
			int UseAlbedoMap;
			int UseNormalMap;
			int UseMetallicMap;
			int UseRoughnessMap;
			int UseSpecularMap;
			int UseEmissionMap;
			int UseAOMap;
			float _padding2;

			// Texture multipliers
			float MetallicMultiplier;
			float RoughnessMultiplier;
			float SpecularMultiplier;
			float AOMultiplier;

			// Detail normals & layered
			int DetailNormalCount;
			int UseLayeredTexture;
			int LayeredMetallicChannel;
			int LayeredRoughnessChannel;

			int LayeredAOChannel;
			int LayeredUseMetallic;
			int LayeredUseRoughness;
			int LayeredUseAO;

			// std140 requires vec4 to be 16-byte aligned; the 8 ints above
			// end at a non-16-byte-aligned offset, so we need explicit padding
			float _detailPad0;

			glm::vec4 DetailNormalIntensities;
			glm::vec4 DetailNormalTilingX;
			glm::vec4 DetailNormalTilingY;

			glm::vec4 SubsurfaceColorAmount;   // rgb color, a amount
			glm::vec4 UVTilingOffset = { 1.0f, 1.0f, 0.0f, 0.0f };
		};

		struct IBLUniformData {
			float Intensity;
			float Rotation;
			int UseIBL;
			float _padding;
		};

		struct LightsStorageData {
			int NumLights;
			float _padding1, _padding2, _padding3;
		};

		CameraData CameraBuffer;
		TransformData TransformBuffer;
		MaterialUniformData MaterialBuffer;
		IBLUniformData IBLBuffer;

		std::vector<uint8_t> LightsBufferData;
		int CurrentLightCount = 0;
		static constexpr int MaxLights = 10000;

		Ref<UniformBuffer> CameraUniformBuffer;
		Ref<UniformBuffer> TransformUniformBuffer;
		Ref<UniformBuffer> MaterialUniformBuffer;
		Ref<UniformBuffer> IBLUniformBuffer;
		Ref<StorageBuffer> LightsStorageBuffer;
		// Lights of each cluster of the view: built in BeginScene, from the reach of the uploaded lights
		std::vector<LightReach> LightReaches;
		LightClusterBuffer LightClusters;

		Ref<Shader> MeshShader;

		glm::vec3 CameraPosition = { 0.0f, 0.0f, 0.0f };

		Ref<EnvironmentMap> CurrentEnvironment;
		LodView Lod;   // of the camera

		Renderer3D::Statistics Stats;
	};

	static Renderer3DData s_Data;

	static void BeginLods(const glm::mat4& projection) {
		int viewport[4] = {};
		if (auto* cmdList = RHI::GetImmediateCommandList()) cmdList->GetViewport(viewport);
		Mesh::NewFrame();
		s_Data.Lod = LodView::ForCamera(projection, s_Data.CameraPosition, static_cast<float>(viewport[3]));
	}

	// Every submesh at its level; returns the triangles drawn
	static uint32_t DrawLeveled(const Model& model, const glm::mat4& transform, const Ref<Shader>& shader) {
		uint32_t indices = 0;
		for (const auto& mesh : model.GetMeshes()) indices += mesh->Draw(shader, mesh->LevelFor(transform, s_Data.Lod));
		return indices / 3;
	}

	void Renderer3D::Init() {
		LNX_PROFILE_FUNCTION();

		s_Data.MeshShader = Shader::Create("assets/shaders/opengl/forward/mesh.glsl");

		s_Data.CameraUniformBuffer = UniformBuffer::Create(sizeof(Renderer3DData::CameraData), 0);
		s_Data.TransformUniformBuffer = UniformBuffer::Create(sizeof(Renderer3DData::TransformData), 1);
		s_Data.MaterialUniformBuffer = UniformBuffer::Create(sizeof(Renderer3DData::MaterialUniformData), 2);
		s_Data.IBLUniformBuffer = UniformBuffer::Create(sizeof(Renderer3DData::IBLUniformData), 5);

		// Create storage buffer for lights (header + MaxLights * LightData)
		uint32_t lightsBufferSize = sizeof(Renderer3DData::LightsStorageData) +
			(s_Data.MaxLights * sizeof(LightData));
		s_Data.LightsStorageBuffer = StorageBuffer::Create(lightsBufferSize, 3);

		s_Data.LightsBufferData.resize(lightsBufferSize);

		s_Data.CurrentLightCount = 0;
		Renderer3DData::LightsStorageData* header =
			reinterpret_cast<Renderer3DData::LightsStorageData*>(s_Data.LightsBufferData.data());
		header->NumLights = 0;
		s_Data.LightsStorageBuffer->SetData(s_Data.LightsBufferData.data(), lightsBufferSize);
		s_Data.LightClusters.Disable();

		s_Data.IBLBuffer.UseIBL = 0;
		s_Data.IBLBuffer.Intensity = 1.0f;
		s_Data.IBLBuffer.Rotation = 0.0f;
		s_Data.IBLUniformBuffer->SetData(&s_Data.IBLBuffer, sizeof(Renderer3DData::IBLUniformData));

		GridRenderer::Init();

		// Initialize Shadow System
		ShadowSystem::Get().Initialize();
	}

	void Renderer3D::Shutdown() {
		LNX_PROFILE_FUNCTION();
		ShadowSystem::Get().Shutdown();
		GridRenderer::Shutdown();
	}

	void Renderer3D::BeginScene(const OrthographicCamera& camera) {
		LNX_PROFILE_FUNCTION();
		s_Data.CameraBuffer.ViewProjection = camera.GetViewProjectionMatrix();
		s_Data.CameraBuffer.View = glm::mat4(1.0f);
		s_Data.CameraBuffer.Projection = glm::mat4(1.0f);
		s_Data.CameraBuffer.ViewPos = glm::vec3(0.0f);
		s_Data.CameraPosition = glm::vec3(0.0f);
		s_Data.CameraUniformBuffer->SetData(&s_Data.CameraBuffer, sizeof(Renderer3DData::CameraData));
		s_Data.LightClusters.Disable();
		s_Data.Lod = {};

		auto globalEnv = SkyboxRenderer::GetGlobalEnvironment();
		if (globalEnv && globalEnv->IsLoaded()) {
			BindEnvironment(globalEnv);
		}
		else {
			UnbindEnvironment();
		}
	}

	void Renderer3D::BeginScene(const Camera& camera, const glm::mat4& transform) {
		LNX_PROFILE_FUNCTION();
		glm::mat4 viewMatrix = glm::inverse(transform);
		s_Data.CameraBuffer.ViewProjection = camera.GetProjection() * viewMatrix;
		s_Data.CameraBuffer.View = viewMatrix;
		s_Data.CameraBuffer.Projection = camera.GetProjection();
		s_Data.CameraBuffer.ViewPos = glm::vec3(transform[3]);
		s_Data.CameraPosition = glm::vec3(transform[3]);
		s_Data.CameraUniformBuffer->SetData(&s_Data.CameraBuffer, sizeof(Renderer3DData::CameraData));
		s_Data.LightClusters.Upload(s_Data.LightReaches, viewMatrix, camera.GetProjection());
		BeginLods(camera.GetProjection());

		auto globalEnv = SkyboxRenderer::GetGlobalEnvironment();
		if (globalEnv && globalEnv->IsLoaded()) {
			BindEnvironment(globalEnv);
		}
		else {
			UnbindEnvironment();
		}

		// Bind shadow atlas for reading during scene rendering
		ShadowSystem::Get().BindForSceneRendering();
	}

	void Renderer3D::BeginScene(const EditorCamera& camera) {
		LNX_PROFILE_FUNCTION();
		s_Data.CameraBuffer.ViewProjection = camera.GetViewProjection();
		s_Data.CameraBuffer.View = camera.GetViewMatrix();
		s_Data.CameraBuffer.Projection = camera.GetProjection();
		s_Data.CameraBuffer.ViewPos = camera.GetPosition();
		s_Data.CameraPosition = camera.GetPosition();
		s_Data.CameraUniformBuffer->SetData(&s_Data.CameraBuffer, sizeof(Renderer3DData::CameraData));
		s_Data.LightClusters.Upload(s_Data.LightReaches, camera.GetViewMatrix(), camera.GetProjection());
		BeginLods(camera.GetProjection());

		auto globalEnv = SkyboxRenderer::GetGlobalEnvironment();
		if (globalEnv && globalEnv->IsLoaded()) {
			BindEnvironment(globalEnv);
		}
		else {
			UnbindEnvironment();
		}

		// Bind shadow atlas for reading during scene rendering
		ShadowSystem::Get().BindForSceneRendering();
	}

	void Renderer3D::DrawWholeMeshes() { s_Data.Lod = {}; }

	void Renderer3D::EndScene() {
		LNX_PROFILE_FUNCTION();
	}

	void Renderer3D::BindEnvironment(const Ref<EnvironmentMap>& environment) {
		if (!environment || !environment->IsLoaded()) {
			UnbindEnvironment();
			return;
		}

		s_Data.CurrentEnvironment = environment;

		if (environment->GetIrradianceMap()) {
			environment->GetIrradianceMap()->Bind(8);
		}
		if (environment->GetPrefilteredMap()) {
			environment->GetPrefilteredMap()->Bind(9);
		}
		if (environment->GetBRDFLUT()) {
			environment->GetBRDFLUT()->Bind(10);
		}

		s_Data.IBLBuffer.UseIBL = 1;
		s_Data.IBLBuffer.Intensity = environment->GetIntensity();
		s_Data.IBLBuffer.Rotation = environment->GetRotation();
		s_Data.IBLUniformBuffer->SetData(&s_Data.IBLBuffer, sizeof(Renderer3DData::IBLUniformData));
	}

	void Renderer3D::UnbindEnvironment() {
		s_Data.CurrentEnvironment = nullptr;
		s_Data.IBLBuffer.UseIBL = 0;
		s_Data.IBLBuffer.Intensity = 1.0f;
		s_Data.IBLBuffer.Rotation = 0.0f;
		s_Data.IBLUniformBuffer->SetData(&s_Data.IBLBuffer, sizeof(Renderer3DData::IBLUniformData));
	}

	void Renderer3D::UpdateLights(Scene* scene) {
		LNX_PROFILE_FUNCTION();

		// ? SYNC WITH LIGHT SYSTEM for sun light detection and skybox sync
		LightSystem::Get().SyncFromScene(scene);

		// Upload lights in LightSystem order. ShadowSystem indexes the same list, so
		// a shadow's light index == the light's position in this SSBO.
		const auto& lights = LightSystem::Get().GetAllLights();

		int lightCount = static_cast<int>(lights.size());
		if (lightCount > s_Data.MaxLights) {
			LNX_LOG_WARN("Light count exceeded maximum of {0}. Some lights will not be rendered.", s_Data.MaxLights);
			lightCount = s_Data.MaxLights;
		}

		Renderer3DData::LightsStorageData* header =
			reinterpret_cast<Renderer3DData::LightsStorageData*>(s_Data.LightsBufferData.data());
		header->NumLights = lightCount;

		// FIXED: Use LightData directly instead of Light::LightData
		LightData* lightsArray = reinterpret_cast<LightData*>(
			s_Data.LightsBufferData.data() + sizeof(Renderer3DData::LightsStorageData)
			);

		s_Data.LightReaches.resize(lightCount);
		for (int i = 0; i < lightCount; i++) {
			const auto& light = lights[i];
			lightsArray[i] = light.Properties.ToGPUData(light.WorldPosition, light.WorldDirection);
			if (!light.IsActive) {
				lightsArray[i].Color.a = 0.0f; // keep slot (index stability), contribute nothing
			}
			s_Data.LightReaches[i] = ReachOf(lightsArray[i]);
		}
		// The clusters held the previous lights: BeginScene builds them again for this camera
		s_Data.LightClusters.Disable();

		s_Data.CurrentLightCount = lightCount;

		// FIXED: Use LightData directly
		uint32_t dataSize = sizeof(Renderer3DData::LightsStorageData) +
			(lightCount * sizeof(LightData));
		s_Data.LightsStorageBuffer->SetData(s_Data.LightsBufferData.data(), dataSize);
	}

	void Renderer3D::UpdateShadows(Scene* scene, const EditorCamera& camera) {
		if (!scene) return;
		ShadowSystem::Get().Update(scene, camera);
	}

	void Renderer3D::UpdateShadows(Scene* scene, const Camera& camera, const glm::mat4& cameraTransform) {
		if (!scene) return;
		ShadowSystem::Get().Update(scene, camera, cameraTransform);
	}

	// ============================================================================
	// NEW MATERIAL SYSTEM - DrawMesh overloads
	// ============================================================================

	void Renderer3D::DrawMesh(const glm::mat4& transform, MeshComponent& meshComponent, int entityID, const std::vector<glm::mat4>* bones) {
		if (!meshComponent.MeshModel)
			return;

		// Check if model has per-submesh materials from import
		if (meshComponent.DrawsSubmeshMaterials(false)) {
			const_cast<Model*>(meshComponent.DrawnModel().get())->SetEntityID(entityID);
			const auto& meshes = meshComponent.DrawnModel()->GetMeshes();
			
			for (size_t i = 0; i < meshes.size(); i++) {
				Ref<MaterialAsset> submeshMaterial = meshComponent.GetSubmeshMaterial(static_cast<uint32_t>(i));
				
				s_Data.TransformBuffer.Transform = transform;
				s_Data.TransformBuffer.NormalMatrix = glm::transpose(glm::inverse(transform));
				s_Data.TransformBuffer.EntityID = entityID;
				s_Data.TransformBuffer.Skinned = meshComponent.DrawnModel()->IsSkinned() ? SkinningBuffer::Upload(bones) : SkinningBuffer::UploadWind(meshComponent);
				s_Data.TransformBuffer.DebugBone = s_Data.TransformBuffer.Skinned ? SkinningBuffer::GetDebugBone() : -1;
				s_Data.TransformUniformBuffer->SetData(&s_Data.TransformBuffer, sizeof(Renderer3DData::TransformData));
				
				if (submeshMaterial) {
					auto uniformData = submeshMaterial->GetUniformData();
					
					s_Data.MaterialBuffer.Color = uniformData.Albedo;
					s_Data.MaterialBuffer.Metallic = uniformData.Metallic;
					s_Data.MaterialBuffer.Roughness = uniformData.Roughness;
					s_Data.MaterialBuffer.Specular = uniformData.Specular;
					s_Data.MaterialBuffer.EmissionIntensity = uniformData.EmissionIntensity;
					s_Data.MaterialBuffer.EmissionColor = uniformData.EmissionColor;
					s_Data.MaterialBuffer.NormalIntensity = uniformData.NormalIntensity;
					s_Data.MaterialBuffer.ViewPos = s_Data.CameraPosition;
					
					s_Data.MaterialBuffer.UseAlbedoMap = uniformData.UseAlbedoMap;
					s_Data.MaterialBuffer.UseNormalMap = uniformData.UseNormalMap;
					s_Data.MaterialBuffer.UseMetallicMap = uniformData.UseMetallicMap;
					s_Data.MaterialBuffer.UseRoughnessMap = uniformData.UseRoughnessMap;
					s_Data.MaterialBuffer.UseSpecularMap = uniformData.UseSpecularMap;
					s_Data.MaterialBuffer.UseEmissionMap = uniformData.UseEmissionMap;
					s_Data.MaterialBuffer.UseAOMap = uniformData.UseAOMap;
					
					s_Data.MaterialBuffer.MetallicMultiplier = uniformData.MetallicMultiplier;
					s_Data.MaterialBuffer.RoughnessMultiplier = uniformData.RoughnessMultiplier;
					s_Data.MaterialBuffer.SpecularMultiplier = uniformData.SpecularMultiplier;
					s_Data.MaterialBuffer.AOMultiplier = uniformData.AOMultiplier;
					
					s_Data.MaterialBuffer.DetailNormalCount = uniformData.DetailNormalCount;
					s_Data.MaterialBuffer.UseLayeredTexture = uniformData.UseLayeredTexture;
					s_Data.MaterialBuffer.LayeredMetallicChannel = uniformData.LayeredMetallicChannel;
					s_Data.MaterialBuffer.LayeredRoughnessChannel = uniformData.LayeredRoughnessChannel;
					s_Data.MaterialBuffer.LayeredAOChannel = uniformData.LayeredAOChannel;
					s_Data.MaterialBuffer.LayeredUseMetallic = uniformData.LayeredUseMetallic;
					s_Data.MaterialBuffer.LayeredUseRoughness = uniformData.LayeredUseRoughness;
					s_Data.MaterialBuffer.LayeredUseAO = uniformData.LayeredUseAO;
					s_Data.MaterialBuffer.DetailNormalIntensities = uniformData.DetailNormalIntensities;
					s_Data.MaterialBuffer.DetailNormalTilingX = uniformData.DetailNormalTilingX;
					s_Data.MaterialBuffer.DetailNormalTilingY = uniformData.DetailNormalTilingY;
					
					s_Data.MaterialUniformBuffer->SetData(&s_Data.MaterialBuffer, sizeof(Renderer3DData::MaterialUniformData));
					
					s_Data.MeshShader->Bind();
					
					// Bind textures from MaterialAsset
					if (submeshMaterial->HasAlbedoMap()) submeshMaterial->GetAlbedoMap()->Bind(0);
					else Texture2D::UnbindSlot(0);
					if (submeshMaterial->HasNormalMap()) submeshMaterial->GetNormalMap()->Bind(1);
					else Texture2D::UnbindSlot(1);
					if (submeshMaterial->HasMetallicMap()) submeshMaterial->GetMetallicMap()->Bind(2);
					else Texture2D::UnbindSlot(2);
					if (submeshMaterial->HasRoughnessMap()) submeshMaterial->GetRoughnessMap()->Bind(3);
					else Texture2D::UnbindSlot(3);
					if (submeshMaterial->HasSpecularMap()) submeshMaterial->GetSpecularMap()->Bind(4);
					else Texture2D::UnbindSlot(4);
					if (submeshMaterial->HasEmissionMap()) submeshMaterial->GetEmissionMap()->Bind(5);
					else Texture2D::UnbindSlot(5);
					if (submeshMaterial->HasAOMap()) submeshMaterial->GetAOMap()->Bind(6);
					else Texture2D::UnbindSlot(6);
					if (submeshMaterial->HasLayeredTexture()) submeshMaterial->GetLayeredTextureConfig().Texture->Bind(7);
					else Texture2D::UnbindSlot(7);
				} else {
					// Fallback to default
					memset(&s_Data.MaterialBuffer, 0, sizeof(Renderer3DData::MaterialUniformData));
					s_Data.MaterialBuffer.Color = meshComponent.Color;
					s_Data.MaterialBuffer.Roughness = 0.5f;
					s_Data.MaterialBuffer.Specular = 0.5f;
					s_Data.MaterialBuffer.NormalIntensity = 1.0f;
					s_Data.MaterialBuffer.ViewPos = s_Data.CameraPosition;
					s_Data.MaterialBuffer.MetallicMultiplier = 1.0f;
					s_Data.MaterialBuffer.RoughnessMultiplier = 1.0f;
					s_Data.MaterialBuffer.SpecularMultiplier = 1.0f;
					s_Data.MaterialBuffer.AOMultiplier = 1.0f;
					s_Data.MaterialUniformBuffer->SetData(&s_Data.MaterialBuffer, sizeof(Renderer3DData::MaterialUniformData));
					
					s_Data.MeshShader->Bind();
					for (uint32_t slot = 0; slot <= 7; ++slot) Texture2D::UnbindSlot(slot);
				}
				
				const uint32_t drawn = meshes[i]->Draw(s_Data.MeshShader, meshes[i]->LevelFor(transform, s_Data.Lod));
				
				s_Data.Stats.DrawCalls++;
				s_Data.Stats.TriangleCount += drawn / 3;
			}
			
			s_Data.Stats.MeshCount += (uint32_t)meshes.size();
			return;
		}

		// No per-submesh materials: use default material
		auto defaultMaterial = MaterialRegistry::Get().GetDefaultMaterial();
		DrawModel(transform, meshComponent.DrawnModel(), defaultMaterial->GetAlbedo(), entityID, bones);
	}

	void Renderer3D::DrawMesh(const glm::mat4& transform, MeshComponent& meshComponent, MaterialComponent& materialComponent, int entityID, const std::vector<glm::mat4>* bones) {
		if (!meshComponent.MeshModel || !materialComponent.Instance)
			return;


		// Imported per-submesh materials only while no material was assigned to the entity
		if (meshComponent.DrawsSubmeshMaterials(!materialComponent.IsDefaultMaterial())) {
			// Per-submesh rendering: each submesh gets its own imported material
			const auto& meshes = meshComponent.DrawnModel()->GetMeshes();
			
			for (size_t i = 0; i < meshes.size(); i++) {
				// Get the material for this submesh
				Ref<MaterialAsset> submeshMaterial = meshComponent.GetSubmeshMaterial(static_cast<uint32_t>(i));
				
				// Update Transform uniform buffer
				s_Data.TransformBuffer.Transform = transform;
				s_Data.TransformBuffer.NormalMatrix = glm::transpose(glm::inverse(transform));
				s_Data.TransformBuffer.EntityID = entityID;
				s_Data.TransformBuffer.Skinned = meshComponent.DrawnModel()->IsSkinned() ? SkinningBuffer::Upload(bones) : SkinningBuffer::UploadWind(meshComponent);
				s_Data.TransformBuffer.DebugBone = s_Data.TransformBuffer.Skinned ? SkinningBuffer::GetDebugBone() : -1;
				s_Data.TransformUniformBuffer->SetData(&s_Data.TransformBuffer, sizeof(Renderer3DData::TransformData));
				
				if (submeshMaterial) {
					// Use the imported submesh material
					auto uniformData = submeshMaterial->GetUniformData();
					
					s_Data.MaterialBuffer.Color = uniformData.Albedo;
					s_Data.MaterialBuffer.Metallic = uniformData.Metallic;
					s_Data.MaterialBuffer.Roughness = uniformData.Roughness;
					s_Data.MaterialBuffer.Specular = uniformData.Specular;
					s_Data.MaterialBuffer.EmissionIntensity = uniformData.EmissionIntensity;
					s_Data.MaterialBuffer.EmissionColor = uniformData.EmissionColor;
					s_Data.MaterialBuffer.NormalIntensity = uniformData.NormalIntensity;
					s_Data.MaterialBuffer.ViewPos = s_Data.CameraPosition;
					
					s_Data.MaterialBuffer.UseAlbedoMap = uniformData.UseAlbedoMap;
					s_Data.MaterialBuffer.UseNormalMap = uniformData.UseNormalMap;
					s_Data.MaterialBuffer.UseMetallicMap = uniformData.UseMetallicMap;
					s_Data.MaterialBuffer.UseRoughnessMap = uniformData.UseRoughnessMap;
					s_Data.MaterialBuffer.UseSpecularMap = uniformData.UseSpecularMap;
					s_Data.MaterialBuffer.UseEmissionMap = uniformData.UseEmissionMap;
					s_Data.MaterialBuffer.UseAOMap = uniformData.UseAOMap;
					
					s_Data.MaterialBuffer.MetallicMultiplier = uniformData.MetallicMultiplier;
					s_Data.MaterialBuffer.RoughnessMultiplier = uniformData.RoughnessMultiplier;
					s_Data.MaterialBuffer.SpecularMultiplier = uniformData.SpecularMultiplier;
					s_Data.MaterialBuffer.AOMultiplier = uniformData.AOMultiplier;
					
					s_Data.MaterialBuffer.DetailNormalCount = uniformData.DetailNormalCount;
					s_Data.MaterialBuffer.UseLayeredTexture = uniformData.UseLayeredTexture;
					s_Data.MaterialBuffer.LayeredMetallicChannel = uniformData.LayeredMetallicChannel;
					s_Data.MaterialBuffer.LayeredRoughnessChannel = uniformData.LayeredRoughnessChannel;
					s_Data.MaterialBuffer.LayeredAOChannel = uniformData.LayeredAOChannel;
					s_Data.MaterialBuffer.LayeredUseMetallic = uniformData.LayeredUseMetallic;
					s_Data.MaterialBuffer.LayeredUseRoughness = uniformData.LayeredUseRoughness;
					s_Data.MaterialBuffer.LayeredUseAO = uniformData.LayeredUseAO;
					s_Data.MaterialBuffer.DetailNormalIntensities = uniformData.DetailNormalIntensities;
					s_Data.MaterialBuffer.DetailNormalTilingX = uniformData.DetailNormalTilingX;
					s_Data.MaterialBuffer.DetailNormalTilingY = uniformData.DetailNormalTilingY;
					
					s_Data.MaterialUniformBuffer->SetData(&s_Data.MaterialBuffer, sizeof(Renderer3DData::MaterialUniformData));
					
					// Bind shader and bind textures from the submesh material
					s_Data.MeshShader->Bind();
					
					// Bind textures directly from MaterialAsset
					uint32_t slot = 0;
					if (submeshMaterial->HasAlbedoMap()) {
						submeshMaterial->GetAlbedoMap()->Bind(slot);
					} else {
						Texture2D::UnbindSlot(slot);
					}
					slot = 1;
					if (submeshMaterial->HasNormalMap()) {
						submeshMaterial->GetNormalMap()->Bind(slot);
					} else {
						Texture2D::UnbindSlot(slot);
					}
					slot = 2;
					if (submeshMaterial->HasMetallicMap()) {
						submeshMaterial->GetMetallicMap()->Bind(slot);
					} else {
						Texture2D::UnbindSlot(slot);
					}
					slot = 3;
					if (submeshMaterial->HasRoughnessMap()) {
						submeshMaterial->GetRoughnessMap()->Bind(slot);
					} else {
						Texture2D::UnbindSlot(slot);
					}
					slot = 4;
					if (submeshMaterial->HasSpecularMap()) {
						submeshMaterial->GetSpecularMap()->Bind(slot);
					} else {
						Texture2D::UnbindSlot(slot);
					}
					slot = 5;
					if (submeshMaterial->HasEmissionMap()) {
						submeshMaterial->GetEmissionMap()->Bind(slot);
					} else {
						Texture2D::UnbindSlot(slot);
					}
					slot = 6;
					if (submeshMaterial->HasAOMap()) {
						submeshMaterial->GetAOMap()->Bind(slot);
					} else {
						Texture2D::UnbindSlot(slot);
					}
					// Slot 7: layered texture
					if (submeshMaterial->HasLayeredTexture()) {
						submeshMaterial->GetLayeredTextureConfig().Texture->Bind(7);
					} else {
						Texture2D::UnbindSlot(7);
					}
				} else {
					// Fallback: use the entity's MaterialComponent
					auto uniformData = materialComponent.Instance->GetUniformData();
					
					s_Data.MaterialBuffer.Color = uniformData.Albedo;
					s_Data.MaterialBuffer.Metallic = uniformData.Metallic;
					s_Data.MaterialBuffer.Roughness = uniformData.Roughness;
					s_Data.MaterialBuffer.Specular = uniformData.Specular;
					s_Data.MaterialBuffer.EmissionIntensity = uniformData.EmissionIntensity;
					s_Data.MaterialBuffer.EmissionColor = uniformData.EmissionColor;
					s_Data.MaterialBuffer.NormalIntensity = uniformData.NormalIntensity;
					s_Data.MaterialBuffer.ViewPos = s_Data.CameraPosition;
					
					s_Data.MaterialBuffer.UseAlbedoMap = uniformData.UseAlbedoMap;
					s_Data.MaterialBuffer.UseNormalMap = uniformData.UseNormalMap;
					s_Data.MaterialBuffer.UseMetallicMap = uniformData.UseMetallicMap;
					s_Data.MaterialBuffer.UseRoughnessMap = uniformData.UseRoughnessMap;
					s_Data.MaterialBuffer.UseSpecularMap = uniformData.UseSpecularMap;
					s_Data.MaterialBuffer.UseEmissionMap = uniformData.UseEmissionMap;
					s_Data.MaterialBuffer.UseAOMap = uniformData.UseAOMap;
					
					s_Data.MaterialBuffer.MetallicMultiplier = uniformData.MetallicMultiplier;
					s_Data.MaterialBuffer.RoughnessMultiplier = uniformData.RoughnessMultiplier;
					s_Data.MaterialBuffer.SpecularMultiplier = uniformData.SpecularMultiplier;
					s_Data.MaterialBuffer.AOMultiplier = uniformData.AOMultiplier;
					
					s_Data.MaterialBuffer.DetailNormalCount = uniformData.DetailNormalCount;
					s_Data.MaterialBuffer.UseLayeredTexture = uniformData.UseLayeredTexture;
					s_Data.MaterialBuffer.LayeredMetallicChannel = uniformData.LayeredMetallicChannel;
					s_Data.MaterialBuffer.LayeredRoughnessChannel = uniformData.LayeredRoughnessChannel;
					s_Data.MaterialBuffer.LayeredAOChannel = uniformData.LayeredAOChannel;
					s_Data.MaterialBuffer.LayeredUseMetallic = uniformData.LayeredUseMetallic;
					s_Data.MaterialBuffer.LayeredUseRoughness = uniformData.LayeredUseRoughness;
					s_Data.MaterialBuffer.LayeredUseAO = uniformData.LayeredUseAO;
					s_Data.MaterialBuffer.DetailNormalIntensities = uniformData.DetailNormalIntensities;
					s_Data.MaterialBuffer.DetailNormalTilingX = uniformData.DetailNormalTilingX;
					s_Data.MaterialBuffer.DetailNormalTilingY = uniformData.DetailNormalTilingY;
					
					s_Data.MaterialUniformBuffer->SetData(&s_Data.MaterialBuffer, sizeof(Renderer3DData::MaterialUniformData));
					
					s_Data.MeshShader->Bind();
					materialComponent.Instance->BindTextures();
				}
				
				// Draw only this submesh
				const uint32_t drawn = meshes[i]->Draw(s_Data.MeshShader, meshes[i]->LevelFor(transform, s_Data.Lod));
				
				s_Data.Stats.DrawCalls++;
				s_Data.Stats.TriangleCount += drawn / 3;
			}
			
		 s_Data.Stats.MeshCount += (uint32_t)meshes.size();
			return;
		}

		// Single material path (no per-submesh materials)
		// Update Transform uniform buffer
		s_Data.TransformBuffer.Transform = transform;
		s_Data.TransformBuffer.NormalMatrix = glm::transpose(glm::inverse(transform));
		s_Data.TransformBuffer.EntityID = entityID;
		s_Data.TransformBuffer.Skinned = meshComponent.DrawnModel()->IsSkinned() ? SkinningBuffer::Upload(bones) : SkinningBuffer::UploadWind(meshComponent);
		s_Data.TransformBuffer.DebugBone = s_Data.TransformBuffer.Skinned ? SkinningBuffer::GetDebugBone() : -1;
		s_Data.TransformUniformBuffer->SetData(&s_Data.TransformBuffer, sizeof(Renderer3DData::TransformData));

		// Get material uniform data from MaterialInstance (con overrides aplicados)
		auto uniformData = materialComponent.Instance->GetUniformData();

		// Upload material data
		s_Data.MaterialBuffer.Color = uniformData.Albedo;
		s_Data.MaterialBuffer.Metallic = uniformData.Metallic;
		s_Data.MaterialBuffer.Roughness = uniformData.Roughness;
		s_Data.MaterialBuffer.Specular = uniformData.Specular;
		s_Data.MaterialBuffer.EmissionIntensity = uniformData.EmissionIntensity;
		s_Data.MaterialBuffer.EmissionColor = uniformData.EmissionColor;
		s_Data.MaterialBuffer.NormalIntensity = uniformData.NormalIntensity;
		s_Data.MaterialBuffer.ViewPos = s_Data.CameraPosition;

		s_Data.MaterialBuffer.UseAlbedoMap = uniformData.UseAlbedoMap;
		s_Data.MaterialBuffer.UseNormalMap = uniformData.UseNormalMap;
		s_Data.MaterialBuffer.UseMetallicMap = uniformData.UseMetallicMap;
		s_Data.MaterialBuffer.UseRoughnessMap = uniformData.UseRoughnessMap;
		s_Data.MaterialBuffer.UseSpecularMap = uniformData.UseSpecularMap;
		s_Data.MaterialBuffer.UseEmissionMap = uniformData.UseEmissionMap;
		s_Data.MaterialBuffer.UseAOMap = uniformData.UseAOMap;

		s_Data.MaterialBuffer.MetallicMultiplier = uniformData.MetallicMultiplier;
		s_Data.MaterialBuffer.RoughnessMultiplier = uniformData.RoughnessMultiplier;
		s_Data.MaterialBuffer.SpecularMultiplier = uniformData.SpecularMultiplier;
		s_Data.MaterialBuffer.AOMultiplier = uniformData.AOMultiplier;

		s_Data.MaterialBuffer.DetailNormalCount = uniformData.DetailNormalCount;
		s_Data.MaterialBuffer.UseLayeredTexture = uniformData.UseLayeredTexture;
		s_Data.MaterialBuffer.LayeredMetallicChannel = uniformData.LayeredMetallicChannel;
		s_Data.MaterialBuffer.LayeredRoughnessChannel = uniformData.LayeredRoughnessChannel;
		s_Data.MaterialBuffer.LayeredAOChannel = uniformData.LayeredAOChannel;
		s_Data.MaterialBuffer.LayeredUseMetallic = uniformData.LayeredUseMetallic;
		s_Data.MaterialBuffer.LayeredUseRoughness = uniformData.LayeredUseRoughness;
		s_Data.MaterialBuffer.LayeredUseAO = uniformData.LayeredUseAO;
		s_Data.MaterialBuffer.DetailNormalIntensities = uniformData.DetailNormalIntensities;
		s_Data.MaterialBuffer.DetailNormalTilingX = uniformData.DetailNormalTilingX;
		s_Data.MaterialBuffer.DetailNormalTilingY = uniformData.DetailNormalTilingY;
		s_Data.MaterialBuffer.SubsurfaceColorAmount = uniformData.SubsurfaceColorAmount;
		s_Data.MaterialBuffer.UVTilingOffset = uniformData.UVTilingOffset;

		s_Data.MaterialUniformBuffer->SetData(&s_Data.MaterialBuffer, sizeof(Renderer3DData::MaterialUniformData));

		// Node-graph material: generated forward program (falls back to Mesh3D on failure)
		Ref<Shader> graphShader;
		if (auto base = materialComponent.Instance->GetBaseAsset()) {
			if (auto* runtime = base->GetGraphRuntime())
				graphShader = runtime->Bind(false, *base->GetNodeGraph(), &materialComponent.Instance->GetGraphParameters());
		}

		uint32_t indices = 0;
		if (graphShader) {
			for (const auto& mesh : meshComponent.DrawnModel()->GetMeshes()) indices += mesh->DrawGeometry(mesh->LevelFor(transform, s_Data.Lod));
			s_Data.MeshShader->Bind();
		}
		else {
			// Bind shader and textures
			s_Data.MeshShader->Bind();
			materialComponent.Instance->BindTextures();

			// Draw the model
			indices = DrawLeveled(*meshComponent.DrawnModel(), transform, s_Data.MeshShader) * 3;
		}

		s_Data.Stats.DrawCalls++;
		s_Data.Stats.MeshCount += (uint32_t)meshComponent.DrawnModel()->GetMeshes().size();

		s_Data.Stats.TriangleCount += indices / 3;
	}

	// DEPRECATED: Este método mantiene compatibilidad con TextureComponent legacy
	void Renderer3D::DrawMesh(const glm::mat4& transform, MeshComponent& meshComponent, MaterialComponent& materialComponent, TextureComponent& textureComponent, int entityID) {
		// Por compatibilidad temporal, renderizar con MaterialComponent ignorando TextureComponent
		LNX_LOG_WARN("DrawMesh with TextureComponent is deprecated. Migrate to MaterialAsset.");
		DrawMesh(transform, meshComponent, materialComponent, entityID);
	}

	// ================================================================================
	// DrawModel overloads (internal use)
	// ================================================================================

	void Renderer3D::DrawModel(const glm::mat4& transform, const Ref<Model>& model, const glm::vec4& color, int entityID, const std::vector<glm::mat4>* bones) {
		LNX_PROFILE_FUNCTION();

		if (!model || model->GetMeshes().empty())
			return;


		// Update Transform uniform buffer
		s_Data.TransformBuffer.Transform = transform;
		s_Data.TransformBuffer.NormalMatrix = glm::transpose(glm::inverse(transform));
		s_Data.TransformBuffer.EntityID = entityID;
		s_Data.TransformBuffer.Skinned = model->IsSkinned() ? SkinningBuffer::Upload(bones) : 0;
		s_Data.TransformBuffer.DebugBone = s_Data.TransformBuffer.Skinned ? SkinningBuffer::GetDebugBone() : -1;
		s_Data.TransformUniformBuffer->SetData(&s_Data.TransformBuffer, sizeof(Renderer3DData::TransformData));

		// Update Material uniform buffer with default values
		memset(&s_Data.MaterialBuffer, 0, sizeof(Renderer3DData::MaterialUniformData));
		s_Data.MaterialBuffer.Color = color;
		s_Data.MaterialBuffer.Metallic = 0.0f;
		s_Data.MaterialBuffer.Roughness = 0.5f;
		s_Data.MaterialBuffer.Specular = 0.5f;
		s_Data.MaterialBuffer.EmissionIntensity = 0.0f;
		s_Data.MaterialBuffer.EmissionColor = glm::vec3(0.0f);
		s_Data.MaterialBuffer.NormalIntensity = 1.0f;
		s_Data.MaterialBuffer.ViewPos = s_Data.CameraPosition;

		s_Data.MaterialBuffer.MetallicMultiplier = 1.0f;
		s_Data.MaterialBuffer.RoughnessMultiplier = 1.0f;
		s_Data.MaterialBuffer.SpecularMultiplier = 1.0f;
		s_Data.MaterialBuffer.AOMultiplier = 1.0f;

		s_Data.MaterialUniformBuffer->SetData(&s_Data.MaterialBuffer, sizeof(Renderer3DData::MaterialUniformData));

		// Unbind all texture slots to prevent bleeding from previous draws
		s_Data.MeshShader->Bind();
		for (uint32_t slot = 0; slot <= 7; ++slot) {
			Texture2D::UnbindSlot(slot);
		}
		for (uint32_t slot = 12; slot <= 15; ++slot) {
			Texture2D::UnbindSlot(slot);
		}

		// Draw the model
		const uint32_t triangles = DrawLeveled(*model, transform, s_Data.MeshShader);

		s_Data.Stats.DrawCalls++;
		s_Data.Stats.MeshCount += (uint32_t)model->GetMeshes().size();

		s_Data.Stats.TriangleCount += triangles;
	}

	void Renderer3D::DrawModel(const glm::mat4& transform, const Ref<Model>& model, MaterialComponent& materialComponent, int entityID) {
		LNX_PROFILE_FUNCTION();

		if (!model || model->GetMeshes().empty() || !materialComponent.Instance)
			return;


		// Update Transform uniform buffer
		s_Data.TransformBuffer.Transform = transform;
		s_Data.TransformBuffer.NormalMatrix = glm::transpose(glm::inverse(transform));
		s_Data.TransformBuffer.EntityID = entityID;
		s_Data.TransformBuffer.Skinned = 0;
		s_Data.TransformBuffer.DebugBone = s_Data.TransformBuffer.Skinned ? SkinningBuffer::GetDebugBone() : -1;
		s_Data.TransformUniformBuffer->SetData(&s_Data.TransformBuffer, sizeof(Renderer3DData::TransformData));

		// Get material uniform data from MaterialInstance
		auto uniformData = materialComponent.Instance->GetUniformData();

		// Copy to s_Data.MaterialBuffer
		s_Data.MaterialBuffer.Color = uniformData.Albedo;
		s_Data.MaterialBuffer.Metallic = uniformData.Metallic;
		s_Data.MaterialBuffer.Roughness = uniformData.Roughness;
		s_Data.MaterialBuffer.Specular = uniformData.Specular;
		s_Data.MaterialBuffer.EmissionIntensity = uniformData.EmissionIntensity;
		s_Data.MaterialBuffer.EmissionColor = uniformData.EmissionColor;
		s_Data.MaterialBuffer.NormalIntensity = uniformData.NormalIntensity;
		s_Data.MaterialBuffer.ViewPos = s_Data.CameraPosition;

		s_Data.MaterialBuffer.UseAlbedoMap = uniformData.UseAlbedoMap;
		s_Data.MaterialBuffer.UseNormalMap = uniformData.UseNormalMap;
		s_Data.MaterialBuffer.UseMetallicMap = uniformData.UseMetallicMap;
		s_Data.MaterialBuffer.UseRoughnessMap = uniformData.UseRoughnessMap;
		s_Data.MaterialBuffer.UseSpecularMap = uniformData.UseSpecularMap;
		s_Data.MaterialBuffer.UseEmissionMap = uniformData.UseEmissionMap;
		s_Data.MaterialBuffer.UseAOMap = uniformData.UseAOMap;

		s_Data.MaterialBuffer.MetallicMultiplier = uniformData.MetallicMultiplier;
		s_Data.MaterialBuffer.RoughnessMultiplier = uniformData.RoughnessMultiplier;
		s_Data.MaterialBuffer.SpecularMultiplier = uniformData.SpecularMultiplier;
		s_Data.MaterialBuffer.AOMultiplier = uniformData.AOMultiplier;

		s_Data.MaterialBuffer.DetailNormalCount = uniformData.DetailNormalCount;
		s_Data.MaterialBuffer.UseLayeredTexture = uniformData.UseLayeredTexture;
		s_Data.MaterialBuffer.LayeredMetallicChannel = uniformData.LayeredMetallicChannel;
		s_Data.MaterialBuffer.LayeredRoughnessChannel = uniformData.LayeredRoughnessChannel;
		s_Data.MaterialBuffer.LayeredAOChannel = uniformData.LayeredAOChannel;
		s_Data.MaterialBuffer.LayeredUseMetallic = uniformData.LayeredUseMetallic;
		s_Data.MaterialBuffer.LayeredUseRoughness = uniformData.LayeredUseRoughness;
		s_Data.MaterialBuffer.LayeredUseAO = uniformData.LayeredUseAO;
		s_Data.MaterialBuffer.DetailNormalIntensities = uniformData.DetailNormalIntensities;
		s_Data.MaterialBuffer.DetailNormalTilingX = uniformData.DetailNormalTilingX;
		s_Data.MaterialBuffer.DetailNormalTilingY = uniformData.DetailNormalTilingY;
		s_Data.MaterialBuffer.SubsurfaceColorAmount = uniformData.SubsurfaceColorAmount;
		s_Data.MaterialBuffer.UVTilingOffset = uniformData.UVTilingOffset;

		s_Data.MaterialUniformBuffer->SetData(&s_Data.MaterialBuffer, sizeof(Renderer3DData::MaterialUniformData));

		// Bind shader and textures
		s_Data.MeshShader->Bind();
		materialComponent.Instance->BindTextures();

		// Draw the model
		const uint32_t triangles = DrawLeveled(*model, transform, s_Data.MeshShader);

		s_Data.Stats.DrawCalls++;
		s_Data.Stats.MeshCount += (uint32_t)model->GetMeshes().size();

		s_Data.Stats.TriangleCount += triangles;
	}

	// DEPRECATED: Para compatibilidad con TextureComponent legacy
	void Renderer3D::DrawModel(const glm::mat4& transform, const Ref<Model>& model, MaterialComponent& materialComponent, TextureComponent& textureComponent, int entityID) {
		LNX_PROFILE_FUNCTION();

		if (!model || model->GetMeshes().empty())
			return;


		// Update Transform uniform buffer
		s_Data.TransformBuffer.Transform = transform;
		s_Data.TransformBuffer.NormalMatrix = glm::transpose(glm::inverse(transform));
		s_Data.TransformBuffer.EntityID = entityID;
		s_Data.TransformBuffer.Skinned = 0;
		s_Data.TransformBuffer.DebugBone = s_Data.TransformBuffer.Skinned ? SkinningBuffer::GetDebugBone() : -1;
		s_Data.TransformUniformBuffer->SetData(&s_Data.TransformBuffer, sizeof(Renderer3DData::TransformData));

		// Get material from MaterialComponent (ignore TextureComponent - deprecated)
		if (materialComponent.Instance) {
			auto uniformData = materialComponent.Instance->GetUniformData();

			s_Data.MaterialBuffer.Color = uniformData.Albedo;
			s_Data.MaterialBuffer.Metallic = uniformData.Metallic;
		 s_Data.MaterialBuffer.Roughness = uniformData.Roughness;
			s_Data.MaterialBuffer.Specular = uniformData.Specular;
			s_Data.MaterialBuffer.EmissionIntensity = uniformData.EmissionIntensity;
			s_Data.MaterialBuffer.EmissionColor = uniformData.EmissionColor;
			s_Data.MaterialBuffer.NormalIntensity = uniformData.NormalIntensity;
			s_Data.MaterialBuffer.ViewPos = s_Data.CameraPosition;

			s_Data.MaterialBuffer.UseAlbedoMap = uniformData.UseAlbedoMap;
			s_Data.MaterialBuffer.UseNormalMap = uniformData.UseNormalMap;
			s_Data.MaterialBuffer.UseMetallicMap = uniformData.UseMetallicMap;
			s_Data.MaterialBuffer.UseRoughnessMap = uniformData.UseRoughnessMap;
			s_Data.MaterialBuffer.UseSpecularMap = uniformData.UseSpecularMap;
			s_Data.MaterialBuffer.UseEmissionMap = uniformData.UseEmissionMap;
			s_Data.MaterialBuffer.UseAOMap = uniformData.UseAOMap;

			s_Data.MaterialBuffer.MetallicMultiplier = uniformData.MetallicMultiplier;
		 s_Data.MaterialBuffer.RoughnessMultiplier = uniformData.RoughnessMultiplier;
			s_Data.MaterialBuffer.SpecularMultiplier = uniformData.SpecularMultiplier;
		    s_Data.MaterialBuffer.AOMultiplier = uniformData.AOMultiplier;

			s_Data.MaterialUniformBuffer->SetData(&s_Data.MaterialBuffer, sizeof(Renderer3DData::MaterialUniformData));

			// Bind shader and textures from MaterialInstance
			s_Data.MeshShader->Bind();
			materialComponent.Instance->BindTextures();
		}

		// Draw the model
		const uint32_t triangles = DrawLeveled(*model, transform, s_Data.MeshShader);

		s_Data.Stats.DrawCalls++;
		s_Data.Stats.MeshCount += (uint32_t)model->GetMeshes().size();

		s_Data.Stats.TriangleCount += triangles;
	}

	void Renderer3D::ResetStats() {
		memset(&s_Data.Stats, 0, sizeof(Statistics));
	}

	Renderer3D::Statistics Renderer3D::GetStats() {
		return s_Data.Stats;
	}
}