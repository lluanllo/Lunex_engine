#pragma once

/**
 * @file FrameGeneration.h
 * @brief DLSS Frame Generation through NVIDIA Streamline (Vulkan, manual hooking): what a game uses.
 *
 * Streamline is loaded only when a game asks for it before the window opens (Request): it has to
 * sit between the engine and the swapchain from the start. VulkanContext then builds the instance
 * and the device with what it needs and calls the swapchain through it (FrameGenerationHooks.h).
 * Every frame the game hands the scene's colour (without UI), depth and motion with its camera
 * (TagFrame); Streamline presents a generated frame between every two rendered ones. Turning it
 * on and off while playing is SetEnabled. Without LNX_HAS_STREAMLINE every call does nothing.
 */

#include <glm/glm.hpp>

#include <cstdint>
#include <string>

namespace Lunex::RHI::Vk {

	class VulkanTexture2D;

	class FrameGeneration {
	public:
		// ---- Before the window opens ----
		// The game wants frame generation: Streamline is loaded when the Vulkan context starts
		static void Request(bool wanted);
		static bool IsRequested();
		// The engine was built with Streamline (vendor/Streamline, scripts/Streamline.py)
		static bool IsBuilt();

		// ---- While playing ----
		// Loaded and supported by this GPU, driver and Windows (hardware GPU scheduling on)
		static bool IsAvailable();
		static void SetEnabled(bool enabled);
		static bool IsEnabled();
		// Why it is not available (empty when it is)
		static const std::string& GetUnavailableReason();
		// Frames shown per frame rendered: 2 with generation on (1 off)
		static uint32_t GetMultiplier();
		// Presented frames per second (rendered + generated), measured by Streamline
		static float GetPresentedFps();

		// Frame markers of Reflex / PC Latency (the context sends the others itself)
		enum class Marker { SimulationEnd, RenderSubmitStart, RenderSubmitEnd, PresentStart, PresentEnd };
		static void Mark(Marker marker);

		// The scene of this frame, recorded in the frame's commands after it was rendered. Images
		// are in the renderer's GL row order (bottom-up); they are flipped to the window's own.
		struct FrameInputs {
			const VulkanTexture2D* Color = nullptr;    // tone mapped, without the UI (RGBA8)
			const VulkanTexture2D* Depth = nullptr;    // D32F, 0 near .. 1 far
			const VulkanTexture2D* Motion = nullptr;   // RG16F, this frame's uv - last frame's
			glm::mat4 View{ 1.0f }, Projection{ 1.0f };   // GL clip space (z -1..1), without jitter
			glm::vec3 CameraPosition{ 0.0f };
			float Near = 0.1f, Far = 1000.0f;
			bool Reset = false;              // camera cut, new scene
			bool CameraMotionOnly = false;   // Motion has no objects (path tracer): Streamline rebuilds the camera's from the depth
		};
		static void TagFrame(const FrameInputs& inputs);
	};

}
