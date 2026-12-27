#pragma once

/**
 * @file CloudLayer.h
 * @brief The volumetric clouds of the sky (the World's Volumetric Clouds, WorldClouds): a layer of the atmosphere that curves with
 * the planet, made of tiling 3D noise and lit by the sun and the environment.
 *
 * Each frame traces one ray of every 4 x 4 pixels (raster/volume/cloud_march.comp); cloud_resolve.comp puts four
 * frames together at half resolution, moved with the camera and the wind, and the volume pass lays the result over
 * the sky. Their shadow on the scene is a map of the plane of their base around the camera (cloud_shadow.comp), in
 * set 0 of the frame, with the clouds in every direction (cloud_dome.comp, shared/cloud_dome.glsl): what surfaces
 * reflect and the light of an overcast sky, also for the path tracer.
 */

#include "Renderer/Vulkan/SceneRenderer/Resources/Image3D.h"
#include "Renderer/Sky/CloudWeather.h"
#include "RHI/Vulkan/VulkanTexture.h"

#include <memory>

namespace Lunex::VulkanScene {

	struct FrameUBO;

	// What the scene asks for (Gather/VolumeGatherer), meters
	struct CloudSettings {
		bool Enabled = false;
		float Base = 1500.0f, Thickness = 2500.0f, Ground = 0.0f;   // world heights of the base and the ground
		float Coverage = 0.5f, Type = 0.6f, Density = 1.0f, Detail = 0.35f, Cirrus = 0.3f;
		float ShapeSize = 6000.0f, WeatherSize = 40000.0f, Haze = 60000.0f;
		float Shadow = 0.8f;
		glm::vec3 Color{ 1.0f }, AbsorptionColor{ 1.0f };
		float Absorption = 0.0f, Variation = 0.0f;
		glm::vec2 Wind{ 0.0f };          // how far it took them
		int Seed = 0;
		std::shared_ptr<const CloudMap> Map;   // painted (null: none)
		glm::vec2 MapCenter{ 0.0f };
		float MapSize = 20000.0f;
		uint64_t Flash = 0;              // the lightning whose light they get ready (0 = none)
		int SunLight = -1;               // index in the frame's lights (-1 = no sun)
		glm::vec3 ToSun{ 0.0f, 1.0f, 0.0f }, SunColor{ 0.0f };
	};

	// The clouds of one view (images of two slices: light + transmittance; distance in km, hidden by a surface,
	// frames seen, light of a lightning of brightness 1)
	struct CloudView {
		std::unique_ptr<Image3D> Traced;       // this frame's rays: a quarter of the view's size
		std::unique_ptr<Image3D> History[2];   // half its size, [0] = newest
		bool Valid = false;                    // History[0] is last frame's
		glm::vec2 Wind{ 0.0f };
		uint32_t Frame = 0;
		uint64_t Flash = 0;                    // CloudSettings::Flash of the last frame, and for how many
		int FlashFrames = 0;
	};

	struct CloudInput {
		VkDescriptorPool Pool = VK_NULL_HANDLE;
		VkDescriptorSet FrameSet = VK_NULL_HANDLE;
		VulkanTexture2D* Depth = nullptr;      // in its read-only layout
		bool KeepHistory = false;              // the view is the same one every frame
	};

	class CloudLayer {
	public:
		// The images of set 0 (every frame has them) exist from the start
		bool EnsureResources();
		VkImageView GetShadowView() const { return m_Shadow ? m_Shadow->GetView() : VK_NULL_HANDLE; }
		VkImageView GetDomeView() const { return m_Dome ? m_Dome->GetView() : VK_NULL_HANDLE; }
		VkImageView GetAmbientView() const { return m_Ambient ? m_Ambient->GetView() : VK_NULL_HANDLE; }
		// The constants of the shadow in the frame (none without clouds)
		void Place(const CloudSettings& clouds, const glm::vec3& camera, FrameUBO& frame) const;
		// Fills the shadow map, before the passes that light the scene. `depth`: any depth image in its read-only layout
		void UpdateShadow(VkCommandBuffer cmd, VkDescriptorSetLayout frameLayout, const CloudSettings& clouds, const glm::vec3& camera, const CloudInput& in);
		// The clouds all around the camera, a part of them each frame (the main view's: every view reads them)
		void UpdateDome(VkCommandBuffer cmd, VkDescriptorSetLayout frameLayout, const CloudSettings& clouds, const glm::vec3& camera, const CloudInput& in);
		// Leaves view.History[0] readable by the fragment shaders; false when there is nothing to draw
		bool Update(VkCommandBuffer cmd, VkDescriptorSetLayout frameLayout, CloudView& view, const CloudSettings& clouds, uint32_t width, uint32_t height, const CloudInput& in);

	private:
		enum Step { March, Resolve, Shadow, Dome, kSteps };
		struct Push;

		bool EnsurePipelines(VkDescriptorSetLayout frameLayout);
		bool EnsureNoise(VkCommandBuffer cmd, VkDescriptorPool pool, int seed);
		void EnsureMap(const CloudSettings& clouds);
		void Noise(VkCommandBuffer cmd, VkDescriptorPool pool, Image3D& image, int kind, int seed);
		static Push MakePush(const CloudSettings& clouds, const glm::vec3& camera);
		VkDescriptorSet MakeSet(const CloudInput& in, const Image3D* traced, const Image3D* history, const Image3D& out) const;
		void Run(VkCommandBuffer cmd, Step step, const CloudInput& in, VkDescriptorSet set, const Push& push, uint32_t width, uint32_t height) const;

		std::unique_ptr<Image3D> m_Shape, m_Detail, m_Weather, m_Shadow, m_Dome, m_Ambient;
		std::unique_ptr<VulkanTexture2D> m_Painted;   // CloudSettings::Map
		uint64_t m_PaintedVersion = 0;
		int m_Seed = 0;
		uint32_t m_DomeFrame = 0;
		bool m_DomeFilled = false, m_DomeRays = false;   // (its last step was that of the rays)
		VkDescriptorSetLayout m_SetLayout = VK_NULL_HANDLE, m_NoiseSetLayout = VK_NULL_HANDLE;
		VkPipelineLayout m_Layout = VK_NULL_HANDLE, m_NoiseLayout = VK_NULL_HANDLE;
		VkPipeline m_Pipelines[kSteps] = {}, m_NoisePipeline = VK_NULL_HANDLE;
		bool m_Failed = false;
	};

}
