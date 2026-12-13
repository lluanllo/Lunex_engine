#pragma once

/**
 * @file RenderComponents.h
 * @brief What is drawn and how it is seen: sprites, text, cameras, lights, environment.
 */

#include "Scene/Camera/SceneCamera.h"
#include "Scene/Camera/CameraData.h"
#include "Scene/Lighting/Light.h"
#include "Scene/Lighting/LightTypes.h"
#include "Renderer/Texture.h"
#include "Renderer/EnvironmentMap.h"
#include "Renderer/Text/TextLayout.h"
#include "Log/Log.h"
#include <glm/glm.hpp>

namespace Lunex {

	struct SpriteRendererComponent {
		glm::vec4 Color{ 1.0f, 1.0f, 1.0f, 1.0f };
		Ref<Texture2D> Texture;
		float TilingFactor = 1.0f;

		SpriteRendererComponent() = default;
		SpriteRendererComponent(const SpriteRendererComponent&) = default;
		SpriteRendererComponent(const glm::vec4& color)
			: Color(color) {
		}
	};

	struct CircleRendererComponent {
		glm::vec4 Color{ 1.0f, 1.0f, 1.0f, 1.0f };
		float Thickness = 1.0f;
		float Fade = 0.005f;

		CircleRendererComponent() = default;
		CircleRendererComponent(const CircleRendererComponent&) = default;
	};

	// Text in the world: in the entity's XY plane, centered on it
	struct TextComponent {
		std::string Text = "Text";
		std::string FontPath;                       // .ttf / .otf (project assets); empty = engine font
		glm::vec4 Color{ 1.0f, 1.0f, 1.0f, 1.0f };
		float Size = 1.0f;                          // em height, world units
		float LineSpacing = 1.0f;
		float MaxWidth = 0.0f;                      // wrap width, world units (0 = no wrap)
		TextAlign Align = TextAlign::Center;

		TextLayoutSettings Layout() const { return { Size, LineSpacing, MaxWidth, Align }; }
	};

	struct CameraComponent {
		SceneCamera Camera;
		bool Primary = true;
		bool FixedAspectRatio = false;
		// Depth of field
		bool DepthOfField = false;
		float FocusDistance = 10.0f;     // what is sharp (world units from the camera)
		float FStop = 2.8f;              // aperture: smaller = more blur
		int ApertureBlades = 0;          // shape of the blur (0 = round)
		Ref<Texture2D> IconTexture;

		// Radius of the lens in world units (35 mm film); 0 = everything in focus
		float GetLensRadius() const {
			if (!DepthOfField || Camera.GetProjectionType() != SceneCamera::ProjectionType::Perspective) return 0.0f;
			const float focalLength = 0.012f / glm::tan(Camera.GetPerspectiveVerticalFOV() * 0.5f);
			return focalLength / (2.0f * glm::max(FStop, 0.01f));
		}

		CameraComponent() {
			LoadIcon();
		}
		
		CameraComponent(const CameraComponent& other)
			: Camera(other.Camera),
			  Primary(other.Primary),
			  FixedAspectRatio(other.FixedAspectRatio),
			  DepthOfField(other.DepthOfField), FocusDistance(other.FocusDistance), FStop(other.FStop), ApertureBlades(other.ApertureBlades),
			  IconTexture(other.IconTexture) {
		}

		void LoadIcon() {
			IconTexture = Texture2D::Create("Resources/Icons/HierarchyPanel/CameraIcon.png");
			if (!IconTexture || !IconTexture->IsLoaded()) {
				LNX_LOG_ERROR("Failed to load Camera Icon from Resources/Icons/HierarchyPanel/CameraIcon.png");
				LNX_LOG_ERROR("  -> Check that the file exists at this path");
			}
			else {
				LNX_LOG_INFO("Camera Icon loaded successfully: {0}x{1}", IconTexture->GetWidth(), IconTexture->GetHeight());
			}
		}
	};

	struct LightComponent {
		Ref<Light> LightInstance;
		Ref<Texture2D> IconTexture;

		LightComponent()
			: LightInstance(CreateRef<Light>()) {
			LoadIcon();
		}

		LightComponent(const LightComponent& other)
			: LightInstance(CreateRef<Light>(*other.LightInstance)),
			IconTexture(other.IconTexture) {
		}

		LightComponent(LightType type)
			: LightInstance(CreateRef<Light>(type)) {
			LoadIcon();
		}

		void LoadIcon() {
			IconTexture = Texture2D::Create("Resources/Icons/EntityIcons/LightIcon.png");
			if (!IconTexture || !IconTexture->IsLoaded()) {
				LNX_LOG_ERROR("Failed to load Light Icon from Resources/Icons/EntityIcons/LightIcon.png");
				LNX_LOG_ERROR("  -> Check that the file exists at this path");
			}
			else {
				LNX_LOG_INFO("Light Icon loaded successfully: {0}x{1}", IconTexture->GetWidth(), IconTexture->GetHeight());
			}
		}

		// ========================================
		// BASIC LIGHT PROPERTIES
		// ========================================
		void SetType(LightType type) { LightInstance->SetType(type); }
		void SetColor(const glm::vec3& color) { LightInstance->SetColor(color); }
		void SetIntensity(float intensity) { LightInstance->SetIntensity(intensity); }
		void SetRange(float range) { LightInstance->SetRange(range); }
		void SetAttenuation(const glm::vec3& attenuation) { LightInstance->SetAttenuation(attenuation); }
		void SetInnerConeAngle(float angle) { LightInstance->SetInnerConeAngle(angle); }
		void SetOuterConeAngle(float angle) { LightInstance->SetOuterConeAngle(angle); }
		void SetCastShadows(bool cast) { LightInstance->SetCastShadows(cast); }

		LightType GetType() const { return LightInstance->GetType(); }
		const glm::vec3& GetColor() const { return LightInstance->GetColor(); }
		float GetIntensity() const { return LightInstance->GetIntensity(); }
		float GetRange() const { return LightInstance->GetRange(); }
		const glm::vec3& GetAttenuation() const { return LightInstance->GetAttenuation(); }
		float GetInnerConeAngle() const { return LightInstance->GetInnerConeAngle(); }
		float GetOuterConeAngle() const { return LightInstance->GetOuterConeAngle(); }
		bool GetCastShadows() const { return LightInstance->GetCastShadows(); }
		
		// ========================================
		// SUN/SKY SETTINGS (Directional Light only)
		// ========================================
		
		// Mark this light as the "Sun" that controls the skybox
		void SetIsSunLight(bool isSun) { LightInstance->SetIsSunLight(isSun); }
		bool IsSunLight() const { return LightInstance->IsSunLight(); }
		
		// Link to skybox rotation
		void SetLinkToSkyboxRotation(bool link) { LightInstance->SetLinkToSkyboxRotation(link); }
		bool GetLinkToSkyboxRotation() const { return LightInstance->GetLinkToSkyboxRotation(); }
		
		// Skybox intensity multiplier
		void SetSkyboxIntensityMultiplier(float mult) { LightInstance->SetSkyboxIntensityMultiplier(mult); }
		float GetSkyboxIntensityMultiplier() const { return LightInstance->GetSkyboxIntensityMultiplier(); }
		
		// Atmosphere settings
		void SetAffectAtmosphere(bool affect) { LightInstance->SetAffectAtmosphere(affect); }
		bool GetAffectAtmosphere() const { return LightInstance->GetAffectAtmosphere(); }
		
		void SetAtmosphericDensity(float density) { LightInstance->SetAtmosphericDensity(density); }
		float GetAtmosphericDensity() const { return LightInstance->GetAtmosphericDensity(); }
		
		// Sun disk appearance (for procedural sky)
		void SetRenderSunDisk(bool render) { LightInstance->SetRenderSunDisk(render); }
		bool GetRenderSunDisk() const { return LightInstance->GetRenderSunDisk(); }
		
		void SetSunDiskSize(float size) { LightInstance->SetSunDiskSize(size); }
		float GetSunDiskSize() const { return LightInstance->GetSunDiskSize(); }
		
		void SetSunDiskIntensity(float intensity) { LightInstance->SetSunDiskIntensity(intensity); }
		float GetSunDiskIntensity() const { return LightInstance->GetSunDiskIntensity(); }
		
		// Ambient contribution
		void SetContributeToAmbient(bool contribute) { LightInstance->SetContributeToAmbient(contribute); }
		bool GetContributeToAmbient() const { return LightInstance->GetContributeToAmbient(); }
		
		void SetAmbientContribution(float contribution) { LightInstance->SetAmbientContribution(contribution); }
		float GetAmbientContribution() const { return LightInstance->GetAmbientContribution(); }
		
		void SetGroundColor(const glm::vec3& color) { LightInstance->SetGroundColor(color); }
		const glm::vec3& GetGroundColor() const { return LightInstance->GetGroundColor(); }
		
		// Time of day
		void SetUseTimeOfDay(bool use) { LightInstance->SetUseTimeOfDay(use); }
		bool GetUseTimeOfDay() const { return LightInstance->GetUseTimeOfDay(); }
		
		void SetTimeOfDay(float time) { LightInstance->SetTimeOfDay(time); }
		float GetTimeOfDay() const { return LightInstance->GetTimeOfDay(); }
		
		void SetTimeOfDaySpeed(float speed) { LightInstance->SetTimeOfDaySpeed(speed); }
		float GetTimeOfDaySpeed() const { return LightInstance->GetTimeOfDaySpeed(); }
		
		// Get full Sun/Sky settings
		const SunSkySettings& GetSunSkySettings() const { return LightInstance->GetSunSkySettings(); }
		SunSkySettings& GetSunSkySettings() { return LightInstance->GetSunSkySettings(); }
	};

	// ========================================
	// ENVIRONMENT COMPONENT (Skybox/HDRI/IBL)
	// ========================================
	// 
	// Provides Image-Based Lighting (IBL) for the scene.
	// Only ONE EnvironmentComponent should be active per scene.
	// If multiple exist, the first one found will be used.
	// ========================================
	struct EnvironmentComponent {
		// The environment map (contains cubemap, irradiance, prefiltered maps)
		Ref<EnvironmentMap> Environment;
		
		// Path to the HDRI file (for serialization)
		std::string HDRIPath;
		
		// Is this the active environment? (only one can be active)
		bool IsActive = true;
		
		// Render as skybox background?
		bool RenderSkybox = true;
		
		// Use for IBL lighting?
		bool UseForLighting = true;
		
		// Resolution for cubemap (higher = better quality, more VRAM)
		uint32_t CubemapResolution = 1024;
		
		EnvironmentComponent() {
			Environment = CreateRef<EnvironmentMap>();
		}
		
		EnvironmentComponent(const EnvironmentComponent& other)
			: Environment(other.Environment)
			, HDRIPath(other.HDRIPath)
			, IsActive(other.IsActive)
			, RenderSkybox(other.RenderSkybox)
			, UseForLighting(other.UseForLighting)
			, CubemapResolution(other.CubemapResolution)
		{
		}
		
		EnvironmentComponent(const std::string& hdriPath, uint32_t resolution = 1024)
			: HDRIPath(hdriPath)
			, CubemapResolution(resolution)
		{
			Environment = CreateRef<EnvironmentMap>();
			if (!hdriPath.empty()) {
				LoadHDRI(hdriPath);
			}
		}
		
		// ========== LOADING ==========
		
		bool LoadHDRI(const std::string& path) {
			HDRIPath = path;
			if (!Environment) {
				Environment = CreateRef<EnvironmentMap>();
			}
			bool success = Environment->LoadFromHDRI(path, CubemapResolution);
			if (success) {
				LNX_LOG_INFO("Environment loaded: {0}", path);
			} else {
				LNX_LOG_ERROR("Failed to load environment: {0}", path);
			}
			return success;
		}
		
		bool LoadFromFaces(const std::array<std::string, 6>& facePaths) {
			if (!Environment) {
				Environment = CreateRef<EnvironmentMap>();
			}
			bool success = Environment->LoadFromFaces(facePaths);
			if (success) {
				HDRIPath = facePaths[0]; // Use first face as identifier
			}
			return success;
		}
		
		// ========== SETTINGS ==========
		
		void SetIntensity(float intensity) {
			if (Environment) Environment->SetIntensity(intensity);
		}
		
		float GetIntensity() const {
			return Environment ? Environment->GetIntensity() : 1.0f;
		}
		
		void SetRotation(float rotationDegrees) {
			if (Environment) Environment->SetRotation(glm::radians(rotationDegrees));
		}
		
		float GetRotation() const {
			return Environment ? glm::degrees(Environment->GetRotation()) : 0.0f;
		}
		
		void SetTint(const glm::vec3& tint) {
			if (Environment) Environment->SetTint(tint);
		}
		
		glm::vec3 GetTint() const {
			return Environment ? Environment->GetTint() : glm::vec3(1.0f);
		}
		
		void SetBlur(float blur) {
			if (Environment) Environment->SetBlur(blur);
		}
		
		float GetBlur() const {
			return Environment ? Environment->GetBlur() : 0.0f;
		}
		
		// ========== STATE ==========
		
		bool IsLoaded() const {
			return Environment && Environment->IsLoaded();
		}
		
		Ref<TextureCube> GetEnvironmentMap() const {
			return Environment ? Environment->GetEnvironmentMap() : nullptr;
		}
		
		Ref<TextureCube> GetIrradianceMap() const {
			return Environment ? Environment->GetIrradianceMap() : nullptr;
		}
		
		Ref<TextureCube> GetPrefilteredMap() const {
			return Environment ? Environment->GetPrefilteredMap() : nullptr;
		}
	};

}
