#include "stpch.h"
#include "SoakTest.h"

#include "Audio/AudioEngine.h"
#include "Core/FrameProfiler.h"
#include "Physics/PhysicsCore.h"
#include "Project/Project.h"
#include "Log/Log.h"
#include "Renderer/PostProcess/PostProcessRenderer.h"
#include "Renderer/Vulkan/VulkanSceneRenderer.h"
#include "RHI/Vulkan/VulkanContext.h"
#include "Scene/Components.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"

#include <algorithm>
#include <cstdlib>
#include <fstream>

#ifdef LNX_PLATFORM_WINDOWS
	#include <Windows.h>
	#include <Psapi.h>
	#pragma comment(lib, "psapi.lib")
#endif

namespace Lunex {

	bool SoakTest::Load() {
		const char* output = std::getenv("LUNEX_SOAK");
		if (!output || !*output) return false;
		m_Output = output;
		std::error_code ec;
		std::filesystem::create_directories(m_Output, ec);
		if (const char* v = std::getenv("LUNEX_SOAK_SCENE")) m_Scene = v;
		if (const char* v = std::getenv("LUNEX_SOAK_SECONDS")) m_Seconds = static_cast<float>(std::atof(v));
		if (const char* v = std::getenv("LUNEX_SOAK_IMAGE_EVERY")) m_ImageEvery = static_cast<float>(std::atof(v));
		if (const char* v = std::getenv("LUNEX_SOAK_HITCH")) m_Hitch = std::max(static_cast<float>(std::atof(v)), 1.0f);
		if (const char* v = std::getenv("LUNEX_SOAK_SIZE")) std::sscanf(v, "%ux%u", &m_Width, &m_Height);
		if (const char* v = std::getenv("LUNEX_SOAK_STRESS")) m_Stress = std::atoi(v) != 0;
		m_Csv = "time,playing,fps,frame_p50,frame_p95,frame_p99,frame_max,pt_ms,trace_ms,blas_ms,samples,ram_mb,handles,video_mb,budget_mb,path_mb,entities,bodies,contacts,meshes,voices\n";
		std::ofstream(m_Output / "soak.csv") << m_Csv;
		std::ofstream(m_Output / "events.txt") << "";
		std::ofstream(m_Output / "frames.csv") << "time,frame,fence,acquire,submit,present,immediate,immediates,uploads\n";
		m_Active = true;
		return true;
	}

	void SoakTest::Event(const std::string& text) {
		char at[32];
		snprintf(at, sizeof(at), "%.1f ", m_Time);
		std::ofstream(m_Output / "events.txt", std::ios::app) << at << text << "\n";
		LNX_LOG_INFO("Soak test: {0} {1}", at, text);
	}

	void SoakTest::Row(Scene* scene) {
		std::sort(m_Frames.begin(), m_Frames.end());
		auto at = [&](float p) { return m_Frames.empty() ? 0.0f : m_Frames[std::min(static_cast<size_t>(p * static_cast<float>(m_Frames.size())), m_Frames.size() - 1)]; };
		const auto& s = VulkanSceneRenderer::Get().GetStats();
		const auto& p = s.Path;
		float ram = 0.0f;
		uint32_t handles = 0;
#ifdef LNX_PLATFORM_WINDOWS
		PROCESS_MEMORY_COUNTERS_EX memory{};
		if (GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory), sizeof(memory))) ram = static_cast<float>(memory.PrivateUsage) / 1048576.0f;
		DWORD count = 0;
		if (GetProcessHandleCount(GetCurrentProcess(), &count)) handles = count;
#endif
		size_t entities = 0;
		if (scene) for (auto e : scene->GetAllEntitiesWith<TagComponent>()) { (void)e; entities++; }
		PhysicsWorld* world = PhysicsCore::Get().GetWorld();
		char line[512];
		snprintf(line, sizeof(line), "%.1f,%d,%.1f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%u,%.0f,%u,%.0f,%.0f,%.0f,%zu,%d,%d,%u,%d\n", m_Time, m_Playing ? 1 : 0, m_Frames.empty() ? 0.0f : static_cast<float>(m_Frames.size()) / std::max(m_Second, 1e-3f),
			at(0.5f), at(0.95f), at(0.99f), m_Frames.empty() ? 0.0f : m_Frames.back(), p.Blas + p.Tlas + p.Trace + p.Cache + p.Caustics + p.Temporal + p.Atrous + p.Resolve, p.Trace, p.Blas, s.PathSamples, ram, handles, p.VideoMB, p.BudgetMB, p.PathMB,
			entities, world ? world->GetNumRigidBodies() : 0, world ? world->GetNumManifolds() : 0, s.Meshes, static_cast<int>(AudioEngine::GetVoices().size()));
		std::ofstream(m_Output / "soak.csv", std::ios::app) << line;
		std::ofstream(m_Output / "frames.csv", std::ios::app) << m_FrameLog;
		m_FrameLog.clear();
		// What the frame is spent on, now and then
		if (m_Rows++ % 20 == 5) {
			std::ofstream profile(m_Output / "profile.csv", std::ios::app);
			for (const auto& section : FrameProfiler::GetSections()) {
				snprintf(line, sizeof(line), "%.1f,%d,%.3f,%.3f,", m_Time, section.Depth, section.CpuMs, section.GpuMs);
				profile << line << section.Name << std::endl;
			}
		}
		m_Frames.clear();
		m_Second = 0.0f;
	}

	void SoakTest::Update(float seconds, Scene* scene) {
		// Before the project of the command line is open there may be an empty one
		if (!m_Active || !Project::GetActive() || Project::GetActiveAssetDirectory().empty()) return;
		const auto& stats = VulkanSceneRenderer::Get().GetStats();
		if (!m_Started) {
			// The project is open: its scene, and then everything compiled
			m_Wait += std::min(seconds, 0.1f);   // the first frame comes after the whole start
			if (m_Wait < 2.0f) return;
			if (!m_Scene.empty()) {
				const auto path = Project::GetActiveAssetDirectory() / m_Scene;
				m_Scene.clear();
				if (OnOpenScene) OnOpenScene(path);
				return;
			}
			if (stats.PathCompiling > 0 && m_Wait < 120.0f) return;
			if (--m_Settle > 0) return;
			m_Started = true;
			m_Settings = PostProcessRenderer::GetConfig().PathTracer;
			if (OnPlay) OnPlay();
			m_Playing = true;
			Event("play");
			return;
		}
		m_Time += seconds;
		m_Second += seconds;
		m_Frames.push_back(seconds * 1000.0f);
		{
			const auto& ft = RHI::Vk::VulkanContext::Get().GetFrameTimes();
			
			char line[160];
			snprintf(line, sizeof(line), "%.3f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%u,%u\n", m_Time, seconds * 1000.0f, ft.Fence, ft.Acquire, ft.Submit, ft.Present, ft.Immediate, ft.Immediates, ft.Uploads);
			
			m_FrameLog += line;
			if (seconds * 1000.0f > m_Hitch) {
				// What a long frame was spent on
				std::ofstream hitches(m_Output / "hitches.csv", std::ios::app);
				for (const auto& section : FrameProfiler::GetLastFrame()) {
					if (section.CpuMs < 0.02f * m_Hitch) continue;
					snprintf(line, sizeof(line), "%.2f,%.1f,%d,%.2f,", m_Time, seconds * 1000.0f, section.Depth, section.CpuMs);
					hitches << line << section.Name << std::endl;
				}
			}
		}
		if (m_Second >= 1.0f) Row(scene);
		if (m_ImageEvery > 0.0f && m_Time >= m_NextImage) {
			m_NextImage += m_ImageEvery;
			char name[32];
			snprintf(name, sizeof(name), "t%04d.hdr16", static_cast<int>(m_Time));
			VulkanSceneRenderer::Get().CapturePathTracer((m_Output / name).string());
		}
		if (m_Stress && m_Time >= m_NextStress && m_Time < m_Seconds - 10.0f) {
			m_NextStress += 30.0f;
			PathTracerConfig& c = PostProcessRenderer::GetConfig().PathTracer;
			switch (m_StressStep++ % 8) {
				case 0: c.SamplesPerPixel = 2; Event("2 samples per pixel"); break;
				case 1: c.SamplesPerPixel = 4; Event("4 samples per pixel"); break;
				case 2: c.SamplesPerPixel = 1; c.MovingScale = 1.0f; Event("1 sample, full resolution"); break;
				case 3: c.MovingScale = 0.5f; Event("half resolution"); break;
				case 4: c.MovingScale = 0.75f; if (OnStop) OnStop(); m_Playing = false; Event("stop"); break;
				case 5: if (OnPlay) OnPlay(); m_Playing = true; Event("play"); break;
				case 6: c.Denoise = false; Event("no filter"); break;
				case 7: c.Denoise = true; Event("filter"); break;
			}
		}
		if (m_Time >= m_Seconds) {
			m_Active = false;
			if (m_Playing && OnStop) OnStop();
			PostProcessRenderer::GetConfig().PathTracer = m_Settings;
			Event("done");
			if (OnFinished) OnFinished();
		}
	}

}
