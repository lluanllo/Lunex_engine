#pragma once

/**
 * @file RenderBenchmark.h
 * @brief Reproducible rendering experiments (environment variable LUNEX_BENCHMARK = script).
 *
 * Runs a list of tests with a fixed time step, resolution, camera and seeds, records the GPU time of
 * every pass and the number of rays, and stores HDR images to compare with a converged reference.
 *
 * Script (YAML):
 *   Output: folder
 *   Width, Height, Dt, Rest (ms asleep per frame, for a GPU that heats up; not in the measured times)
 *   Tests:
 *     - Name: room_static
 *       Scene: path to .lunex
 *       Play: true
 *       Camera: { Eye: [x,y,z], Target: [x,y,z], Fov: 50, Velocity: [x,y,z], Lens: 0, Focus: 10 }
 *       Move: [ { Entity: Tag, Amplitude: [x,y,z], Frequency: 0.5, Spin: [x,y,z] } ]
 *       Engine: PathTracer                   or Raster (GPU and CPU time of the frame, image before bloom)
 *                                            OpenGL: Raster only, through the editor camera (Play simulates:
 *                                            the game's camera would draw), GPU time of the profiler's sections,
 *                                            the finished image
 *       Config: { MaxBounces: 12, ... }      (fields of PathTracerConfig)
 *       Post: { EnableSSR: false, ... }      (fields of PostProcessConfig, over the project's)
 *       Frames: 120                          measured frames
 *       Warmup: 30                           frames before measuring (the scene already moves)
 *       Capture: [60, 119]                   image of these frames (PathTracer: what it traced, without the sprites
 *                                            and billboard particles that are drawn over it afterwards)
 *       CaptureView: true                    PathTracer: the finished view instead, with all that is drawn over it
 *       Reference: [60]                      image of these frames converged (the time stops there)
 *       ReferenceSamples: 2048
 */

#include "Renderer/PostProcess/PostProcessRenderer.h"
#include "Renderer/Quality.h"

#include <glm/glm.hpp>

#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace Lunex {

	class Scene;
	class EditorCamera;
	struct VulkanRenderView;
	namespace RHI { class RHITexture2D; }

	class RenderBenchmark {
	public:
		// Reads the script of the environment, if any
		bool Load();
		bool IsActive() const { return m_Active; }

		// Start of a frame: time step of the simulation
		float BeginFrame(float ts);
		void Animate(Scene& scene);
		void Override(VulkanRenderView& view) const;
		// OpenGL draws through the editor camera: the test's camera and size on it
		void OverrideCamera(EditorCamera& camera) const;
		void OverrideViewportSize(glm::vec2& size) const;
		// After the frame is drawn
		void EndFrame();

		std::function<void(const std::filesystem::path&)> OnOpenScene;
		std::function<void()> OnPlay, OnSimulate, OnStop, OnFinished;
		std::function<void(const std::filesystem::path&)> OnCaptureView;   // OpenGL: the finished image of this frame (WriteImage)

		// An RGBA16F image in the benchmark's format (PTIM, width, height, half floats; rows bottom-up)
		static bool WriteImage(const std::filesystem::path& path, const RHI::RHITexture2D& image);

	private:
		struct Motion { std::string Entity; glm::vec3 Amplitude{ 0.0f }, Spin{ 0.0f }; float Frequency = 0.0f; };
		struct Test {
			std::string Name;
			std::filesystem::path Scene;
			bool Play = true;
			glm::vec3 Eye{ 0.0f }, Target{ 0.0f }, Velocity{ 0.0f };
			float Fov = 50.0f, Lens = 0.0f, Focus = 10.0f;
			std::vector<Motion> Motions;
			bool Raster = false;
			std::unordered_map<std::string, float> Config, Post;
			int Frames = 120, Warmup = 30, ReferenceSamples = 2048;
			std::vector<int> Capture, Reference;
			bool CaptureView = false;     // path traced: the finished view, with the water and fire drawn over it
		};
		void StartTest();
		void RecordFrame(const Test& t, int measured);
		void RecordOpenGLFrame(int measured);
		bool Applies() const;   // a test is running (not waiting, not done)
		void FinishTest();

		bool m_Active = false;
		std::filesystem::path m_Output;
		uint32_t m_Width = 1920, m_Height = 1080;
		float m_Dt = 1.0f / 60.0f;
		int m_Rest = 0;                       // ms asleep before each frame: long runs without heating the card up
		std::vector<Test> m_Tests;
		size_t m_Current = 0;
		int m_Frame = 0;              // simulated frames of the test
		int m_Delay = 0;              // frames before the test starts (shaders, BVH)
		int m_Settle = 0;
		int m_Linger = 0;
		bool m_Frozen = false, m_Taking = false;        // converging a reference
		bool m_Started = false;
		std::unordered_map<std::string, glm::vec3> m_Origin, m_OriginRotation;
		std::string m_Csv;
		std::filesystem::path m_PendingCapture;   // OpenGL: taken once the frame is drawn
		std::unique_ptr<PostProcessConfig> m_ProjectPost;   // the project's settings, under each test's Post
		QualityConfig m_ProjectQuality;
	};

}
