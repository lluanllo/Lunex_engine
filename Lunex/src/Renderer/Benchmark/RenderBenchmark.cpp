#include "stpch.h"
#include "RenderBenchmark.h"

#include "Log/Log.h"
#include "Renderer/Pipeline/RenderPipeline.h"
#include "Renderer/PostProcess/PostProcessRenderer.h"
#include "Renderer/Vulkan/VulkanPathTracer.h"
#include "Renderer/Vulkan/VulkanSceneRenderer.h"
#include "Renderer/Shadows/ShadowSystem.h"
#include "RHI/RHI.h"
#include "RHI/RHITexture.h"
#include "Core/FrameProfiler.h"
#include "Scene/Camera/EditorCamera.h"
#include "Scene/Components.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"

#include <thread>
#include <chrono>
#include <glm/gtc/matrix_transform.hpp>
#include <yaml-cpp/yaml.h>

#include <algorithm>
#include <fstream>

namespace Lunex {

	namespace {
		glm::vec3 Vec3(const YAML::Node& n, const glm::vec3& fallback) {
			return n && n.IsSequence() && n.size() == 3 ? glm::vec3(n[0].as<float>(), n[1].as<float>(), n[2].as<float>()) : fallback;
		}
	}

	bool RenderBenchmark::Load() {
		const char* path = std::getenv("LUNEX_BENCHMARK");
		if (!path || !*path) return false;
		try {
			YAML::Node root = YAML::LoadFile(path);
			m_Output = root["Output"].as<std::string>();
			if (root["Width"]) m_Width = root["Width"].as<uint32_t>();
			if (root["Height"]) m_Height = root["Height"].as<uint32_t>();
			if (root["Dt"]) m_Dt = root["Dt"].as<float>();
			if (root["Rest"]) m_Rest = root["Rest"].as<int>();
			for (const YAML::Node& n : root["Tests"]) {
				Test t;
				t.Name = n["Name"].as<std::string>();
				t.Scene = n["Scene"].as<std::string>();
				if (n["Play"]) t.Play = n["Play"].as<bool>();
				if (YAML::Node c = n["Camera"]) {
					t.Eye = Vec3(c["Eye"], t.Eye);
					t.Target = Vec3(c["Target"], t.Target);
					t.Velocity = Vec3(c["Velocity"], t.Velocity);
					if (c["Fov"]) t.Fov = c["Fov"].as<float>();
					if (c["Lens"]) t.Lens = c["Lens"].as<float>();
					if (c["Focus"]) t.Focus = c["Focus"].as<float>();
				}
				for (const YAML::Node& m : n["Move"]) {
					Motion motion;
					motion.Entity = m["Entity"].as<std::string>();
					motion.Amplitude = Vec3(m["Amplitude"], motion.Amplitude);
					motion.Spin = Vec3(m["Spin"], motion.Spin);
					if (m["Frequency"]) motion.Frequency = m["Frequency"].as<float>();
					t.Motions.push_back(motion);
				}
				if (n["Engine"]) t.Raster = n["Engine"].as<std::string>() == "Raster";
				const auto readFields = [](const YAML::Node& c, std::unordered_map<std::string, float>& fields) {
					for (auto it = c.begin(); it != c.end(); ++it) {
						const std::string v = it->second.as<std::string>();
						fields[it->first.as<std::string>()] = v == "true" ? 1.0f : v == "false" ? 0.0f : std::stof(v);
					}
				};
				if (YAML::Node c = n["Config"]) readFields(c, t.Config);
				if (YAML::Node c = n["Post"]) readFields(c, t.Post);
				if (n["Frames"]) t.Frames = n["Frames"].as<int>();
				if (n["Warmup"]) t.Warmup = n["Warmup"].as<int>();
				if (n["Capture"]) t.Capture = n["Capture"].as<std::vector<int>>();
				if (n["CaptureView"]) t.CaptureView = n["CaptureView"].as<bool>();
				if (n["Reference"]) t.Reference = n["Reference"].as<std::vector<int>>();
				if (n["ReferenceSamples"]) t.ReferenceSamples = n["ReferenceSamples"].as<int>();
				m_Tests.push_back(std::move(t));
			}
		}
		catch (const std::exception& e) { LNX_LOG_ERROR("Benchmark {0}: {1}", path, e.what()); return false; }
		std::error_code ec;
		std::filesystem::create_directories(m_Output, ec);
		m_Active = !m_Tests.empty();
		m_Delay = 180;   // the first scene compiles its materials meanwhile
		RenderPipelineRegistry::SetRequested(RenderEngineType::PathTracer);
		LNX_LOG_INFO("Benchmark: {0} tests", m_Tests.size());
		return m_Active;
	}

	namespace {
		bool IsVulkan() { return RHI::GetCurrentAPI() == RHI::GraphicsAPI::Vulkan; }

		// OpenGL: the render sections of the frame (FrameProfiler) and their columns (GPU _ms, CPU _cpu); the
		// editor's panels are not part of it
		struct GLSection { const char* Name; const char* Column; };
		constexpr GLSection kGLSections[] = {
			{ "Shadow maps", "shadows" }, { "Geometry (G-Buffer)", "geometry" }, { "Lighting", "lighting" },
			{ "Sky, sprites, particles", "sky" }, { "Transparent / forward", "forward" }, { "Post-processing", "post" },
		};
	}

	bool RenderBenchmark::Applies() const {
		return m_Active && m_Delay == 0 && m_Current < m_Tests.size();
	}

	void RenderBenchmark::StartTest() {
		const Test& t = m_Tests[m_Current];
		if (OnStop) OnStop();
		// (opening the project chose its own)
		RenderPipelineRegistry::SetRequested(t.Raster ? RenderEngineType::Rasterizer : RenderEngineType::PathTracer);
		PostProcessConfig& pp = PostProcessRenderer::GetConfig();
		if (!m_ProjectPost) { m_ProjectPost = std::make_unique<PostProcessConfig>(pp); m_ProjectQuality = Quality::Get(); }
		pp = *m_ProjectPost;
		Quality::Get() = m_ProjectQuality;
		for (const auto& [name, value] : t.Post) if (!SetPostProcessField(pp, name, value) && !Quality::SetField(Quality::Get(), name, value)) LNX_LOG_ERROR("Benchmark: unknown post setting {0}", name);
		PathTracerConfig config;   // defaults, then what the test sets
		for (const auto& [name, value] : t.Config) if (!SetPathTracerField(config, name, value)) LNX_LOG_ERROR("Benchmark: unknown setting {0}", name);
		pp.PathTracer = config;
		if (OnOpenScene) OnOpenScene(t.Scene);
		// OpenGL draws Play through the game's camera: simulated instead, through the editor camera
		if (t.Play && t.Raster && !IsVulkan() && OnSimulate) OnSimulate();
		else if (t.Play && OnPlay) OnPlay();
		m_Frame = 0;
		m_Frozen = m_Taking = false;
		m_Started = false;
		m_Settle = 45;          // nothing moves: new materials compile, BVH is built and compacted
		m_Origin.clear();
		m_OriginRotation.clear();
		if (t.Raster && !IsVulkan()) {
			m_Csv = "frame,frozen,total_ms,cpu_ms,draws,shadow_draws,triangles";
			for (const GLSection& s : kGLSections) m_Csv += std::string(",") + s.Column + "_ms";
			for (const GLSection& s : kGLSections) m_Csv += std::string(",") + s.Column + "_cpu";
			m_Csv += "\n";
			return;
		}
		if (t.Raster) {
			m_Csv = "frame,frozen,total_ms,cpu_ms,draws,shadow_draws,graph_draws,transparent_draws,triangles,culled,meshes,lights";
			for (uint32_t i = 0; i < VulkanSceneRenderer::Statistics::kPassGroups; i++) m_Csv += std::string(",") + VulkanSceneRenderer::PassName(i) + "_ms";
			m_Csv += "\n";
			return;
		}
		m_Csv = "frame,frozen,skin_blas_ms,tlas_ms,trace_ms,cache_ms,caustics_ms,temporal_ms,atrous_ms,resolve_ms,total_ms,samples,radiance_rays,shadow_rays,sss_rays,callables,paths,bounces,saved_rays,probe_camera,probe_diffuse,probe_shadow,arm,switches,tlas_skipped,visible_ms,chain_ms,first_ms,shade_ms,rest_ms,bounce_ms,wave_ms,next_ms,sum_ms,batches,path_mb,video_mb,budget_mb,f_detect,f_sums,f_temporal,f_direct,f_a0,f_a1,f_a2,f_a3,f_a4,f_a5,f_comp,f_resolve,more,bvh_mb,triangles";
		for (const auto& use : FrameProfiler::GetVideoMemoryUses()) m_Csv += std::string(",") + use.Column;
		m_Csv += ",cpu_ms";
		for (uint32_t i = 0; i < VulkanSceneRenderer::Statistics::kPassGroups; i++) m_Csv += std::string(",view_") + VulkanSceneRenderer::PassName(i) + "_ms";   // the whole view, the traced part in "scene"
		if (std::getenv("LUNEX_PT_CLOCK")) for (int i = 0; i < 96; i++) m_Csv += ",t" + std::to_string(i);
		m_Csv += "\n";
	}

	float RenderBenchmark::BeginFrame(float ts) {
		if (!m_Active) return ts;
		if (m_Rest > 0) std::this_thread::sleep_for(std::chrono::milliseconds(m_Rest));
		if (m_Delay > 0) {
			if (--m_Delay == 0) StartTest();
			return 0.0f;
		}
		const auto& stats = VulkanSceneRenderer::Get().GetStats();
		if (m_Settle > 0) {
			// Until everything is compiled (raster views: the path tracer of their light probes too)
			const Test& t = m_Tests[m_Current];
			if (t.Raster ? !stats.PathTraced && !stats.ProbesStarting : stats.PathTraced && stats.PathCompiling == 0) m_Settle--;
			if (m_Settle == 0) { VulkanSceneRenderer::Get().ResetPathTracer(); m_Started = true; }
			return 0.0f;
		}
		if (m_Frozen) return 0.0f;
		const Test& t = m_Tests[m_Current];
		const int measured = m_Frame - t.Warmup;
		if (m_Linger == 0 && std::find(t.Capture.begin(), t.Capture.end(), measured) != t.Capture.end()) {
			const std::string path = (m_Output / (t.Name + "_" + std::to_string(measured) + ".hdr16")).string();
			if (t.Raster && !IsVulkan()) m_PendingCapture = path;
			else if (t.Raster || t.CaptureView) VulkanSceneRenderer::Get().CaptureView(path);
			else VulkanSceneRenderer::Get().CapturePathTracer(path);
		}
		return m_Dt;
	}

	void RenderBenchmark::Animate(Scene& scene) {
		if (!m_Active || m_Delay > 0 || m_Current >= m_Tests.size()) return;
		const Test& t = m_Tests[m_Current];
		const float time = static_cast<float>(m_Frame) * m_Dt;
		for (const Motion& m : t.Motions) {
			auto view = scene.GetAllEntitiesWith<TagComponent, TransformComponent>();
			for (auto handle : view) {
				Entity e{ handle, &scene };
				if (e.GetComponent<TagComponent>().Tag != m.Entity) continue;
				auto& tc = e.GetComponent<TransformComponent>();
				if (!m_Origin.count(m.Entity)) { m_Origin[m.Entity] = tc.Translation; m_OriginRotation[m.Entity] = tc.Rotation; }
				tc.Translation = m_Origin[m.Entity] + m.Amplitude * std::sin(time * m.Frequency * 6.2831853f);
				tc.Rotation = m_OriginRotation[m.Entity] + m.Spin * time;
			}
		}
	}

	void RenderBenchmark::Override(VulkanRenderView& view) const {
		if (!m_Active || m_Delay > 0 || m_Current >= m_Tests.size()) return;
		const Test& t = m_Tests[m_Current];
		const glm::vec3 offset = t.Velocity * (static_cast<float>(m_Frame) * m_Dt);
		view.Width = m_Width;
		view.Height = m_Height;
		view.CameraPosition = t.Eye + offset;
		view.View = glm::lookAt(t.Eye + offset, t.Target + offset, glm::vec3(0, 1, 0));
		view.Projection = glm::perspective(glm::radians(t.Fov), static_cast<float>(m_Width) / static_cast<float>(m_Height), 0.05f, 500.0f);
		view.LensRadius = t.Lens;
		view.LensFocus = t.Focus;
		view.DrawGrid = false;
		view.DrawOverlays2D = false;   // the editor's icons and gizmos (the scene's sprites and text are drawn)
		view.PickX = view.PickY = -1;
		view.Selected.clear();
	}

	void RenderBenchmark::OverrideCamera(EditorCamera& camera) const {
		if (!Applies()) return;
		const Test& t = m_Tests[m_Current];
		const glm::vec3 offset = t.Velocity * (static_cast<float>(m_Frame) * m_Dt);
		camera.SetFieldOfView(t.Fov);
		camera.SetViewportSize(static_cast<float>(m_Width), static_cast<float>(m_Height));
		camera.SetFromTransform(t.Eye + offset, t.Target - t.Eye);
	}

	void RenderBenchmark::OverrideViewportSize(glm::vec2& size) const {
		if (Applies()) size = glm::vec2(static_cast<float>(m_Width), static_cast<float>(m_Height));
	}

	void RenderBenchmark::EndFrame() {
		if (!m_PendingCapture.empty()) {
			if (OnCaptureView) OnCaptureView(m_PendingCapture);
			m_PendingCapture.clear();
		}
		if (!m_Active || m_Delay > 0 || m_Settle > 0 || !m_Started || m_Current >= m_Tests.size()) return;
		const Test& t = m_Tests[m_Current];
		// The last images are written a few frames later
		if (m_Linger > 0) { if (--m_Linger == 0) FinishTest(); return; }
		auto& renderer = VulkanSceneRenderer::Get();
		const auto& s = renderer.GetStats();
		const int measured = m_Frame - t.Warmup;

		if (m_Frozen) {
			// Time stays stopped until the image has been taken: the next frame is already another one
			if (m_Taking) { m_Taking = m_Frozen = false; }
			else {
				if (static_cast<int>(s.PathSamples) >= t.ReferenceSamples) {
					renderer.CapturePathTracer((m_Output / (t.Name + "_ref_" + std::to_string(measured) + ".hdr16")).string());
					m_Taking = true;
				}
				return;
			}
		}
		else {
			if (measured >= 0) RecordFrame(t, measured);
			if (std::find(t.Reference.begin(), t.Reference.end(), measured) != t.Reference.end()) { m_Frozen = true; return; }
		}
		m_Frame++;
		if (measured + 1 >= t.Frames) m_Linger = 8;
	}

	void RenderBenchmark::RecordFrame(const Test& t, int measured) {
		if (t.Raster && !IsVulkan()) { RecordOpenGLFrame(measured); return; }
		const auto& s = VulkanSceneRenderer::Get().GetStats();
		char line[768];
		if (t.Raster) {
			snprintf(line, sizeof(line), "%d,0,%.4f,%.4f,%u,%u,%u,%u,%u,%u,%u,%u", measured, s.GpuMs, s.CpuMs, s.DrawCalls, s.ShadowDrawCalls, s.GraphDraws,
				s.TransparentDraws, s.Triangles, s.Culled, s.Meshes, s.Lights);
			m_Csv += line;
			for (const float ms : s.PassMs) { snprintf(line, sizeof(line), ",%.4f", ms); m_Csv += line; }
			m_Csv += "\n";
			return;
		}
		const VulkanSceneRenderer::PathTimes& p = s.Path;
		snprintf(line, sizeof(line), "%d,0,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%u,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%.4f,%.4f,%.4f,%d,%u,%u,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%u,%.1f,%.1f,%.1f", measured, p.Blas, p.Tlas, p.Trace, p.Cache, p.Caustics, p.Temporal, p.Atrous, p.Resolve,
			p.Blas + p.Tlas + p.Trace + p.Cache + p.Caustics + p.Temporal + p.Atrous + p.Resolve, s.PathSamples,
			(unsigned long long)p.RadianceRays, (unsigned long long)p.ShadowRays, (unsigned long long)p.SubsurfaceRays, (unsigned long long)p.Callables,
			(unsigned long long)p.Paths, (unsigned long long)p.Bounces, (unsigned long long)p.SavedRays, p.Probe[0], p.Probe[1], p.Probe[2], p.Arm, p.Switches, p.TlasSkipped, p.Stage[0], p.Stage[1], p.Stage[2], p.Stage[3], p.Stage[4], p.Stage[5], p.Stage[6], p.Stage[7], p.Stage[8], p.Batches, p.PathMB, p.VideoMB, p.BudgetMB);
		m_Csv += line;
		for (const float ms : p.Filter) { snprintf(line, sizeof(line), ",%.4f", ms); m_Csv += line; }
		m_Csv += "," + std::to_string(p.MoreSamples) + "," + std::to_string(p.StructureMB) + "," + std::to_string(p.Triangles);
		for (const auto& use : FrameProfiler::GetVideoMemoryUses()) m_Csv += "," + std::to_string(use.Bytes / 1048576);
		snprintf(line, sizeof(line), ",%.4f", s.CpuMs);
		m_Csv += line;
		for (const float ms : s.PassMs) { snprintf(line, sizeof(line), ",%.4f", ms); m_Csv += line; }
		if (std::getenv("LUNEX_PT_CLOCK")) for (const uint32_t ticks : p.Ticks) m_Csv += "," + std::to_string(ticks);
		m_Csv += "\n";
	}

	void RenderBenchmark::RecordOpenGLFrame(int measured) {
		// Smoothed by the profiler, a few frames late: the medians of a test are what counts
		float gpu = 0.0f, cpu = 0.0f;
		float section[std::size(kGLSections)] = {}, sectionCpu[std::size(kGLSections)] = {};
		for (const FrameProfiler::Section& s : FrameProfiler::GetSections()) {
			for (size_t i = 0; i < std::size(kGLSections); i++)
				if (s.Name == kGLSections[i].Name) { sectionCpu[i] += s.CpuMs; cpu += s.CpuMs; if (s.GpuMs >= 0.0f) section[i] += s.GpuMs; }
			if (s.GpuMs >= 0.0f) gpu += s.GpuMs;
		}
		const FrameProfiler::RenderCounters& c = FrameProfiler::GetRenderCounters();
		char line[256];
		snprintf(line, sizeof(line), "%d,0,%.4f,%.4f,%u,%u,%llu", measured, gpu, cpu, c.GeometryDrawCalls, ShadowSystem::Get().GetStatistics().ShadowDrawCalls,
			static_cast<unsigned long long>(c.Triangles));
		m_Csv += line;
		for (const float ms : section) { snprintf(line, sizeof(line), ",%.4f", ms); m_Csv += line; }
		for (const float ms : sectionCpu) { snprintf(line, sizeof(line), ",%.4f", ms); m_Csv += line; }
		m_Csv += "\n";
	}

	bool RenderBenchmark::WriteImage(const std::filesystem::path& path, const RHI::RHITexture2D& image) {
		if (image.GetFormat() != RHI::TextureFormat::RGBA16F) return false;
		const uint32_t w = image.GetWidth(), h = image.GetHeight();
		std::vector<uint8_t> pixels(static_cast<size_t>(w) * h * 8);
		image.GetData(pixels.data(), pixels.size());
		std::ofstream out(path, std::ios::binary);
		out.write("PTIM", 4);
		out.write(reinterpret_cast<const char*>(&w), 4);
		out.write(reinterpret_cast<const char*>(&h), 4);
		out.write(reinterpret_cast<const char*>(pixels.data()), static_cast<std::streamsize>(pixels.size()));
		return static_cast<bool>(out);
	}

	void RenderBenchmark::FinishTest() {
		std::ofstream(m_Output / (m_Tests[m_Current].Name + ".csv")) << m_Csv;
		LNX_LOG_INFO("Benchmark: {0} done", m_Tests[m_Current].Name);
		m_Current++;
		if (m_Current < m_Tests.size()) { StartTest(); return; }
		VulkanPathTracer::Get().FinishCaptures(true);
		std::ofstream(m_Output / "done.txt") << "done";
		// The editor is left as the project had it: no game running, the project's own settings
		if (OnStop) OnStop();
		if (m_ProjectPost) { PostProcessRenderer::GetConfig() = *m_ProjectPost; Quality::Get() = m_ProjectQuality; }
		m_Active = false;
		if (OnFinished) OnFinished();
	}

}
