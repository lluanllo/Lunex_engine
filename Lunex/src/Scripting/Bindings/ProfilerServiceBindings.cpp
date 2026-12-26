#include "stpch.h"
#include "ScriptBindings.h"
#include "ScriptWarnings.h"

#include "Core/FrameProfiler.h"
#include "Scene/SaveGame.h"

#include <cstring>
#include <filesystem>
#include <fstream>

// "Lunex.Profiler": FrameProfiler, for the benchmarks a game makes of itself

namespace Lunex::ScriptBindings {

	void BindProfilerService() {
		static ProfilerService t{};
		t.Size = sizeof(ProfilerService);
		t.GetSections = [](ProfilerSection* out, int max) {
			const auto& sections = FrameProfiler::GetSections();
			for (int i = 0; out && i < max && i < static_cast<int>(sections.size()); i++) {
				const auto& s = sections[static_cast<size_t>(i)];
				CopyText(s.Name, out[i].Name, static_cast<int>(sizeof(out[i].Name)));
				out[i].CpuMs = s.CpuMs;
				out[i].GpuMs = s.GpuMs;
				out[i].Depth = s.Depth;
			}
			return static_cast<int>(sections.size());
		};
		t.GetFrame = [](ProfilerFrame* out) {
			if (!out) return;
			const auto& c = FrameProfiler::GetRenderCounters();
			*out = {};
			out->AverageMs = FrameProfiler::GetAverageMs();
			out->MaxMs = FrameProfiler::GetMaxMs();
			out->OnePercentLowFps = FrameProfiler::GetOnePercentLowFps();
			out->DrawCalls = c.GeometryDrawCalls + c.LightingDrawCalls + c.DrawCalls2D;
			out->Meshes = c.Meshes;
			out->CulledMeshes = c.CulledMeshes;
			out->Triangles = c.Triangles;
			out->ProcessMemory = FrameProfiler::GetProcessWorkingSet();
			FrameProfiler::GetVideoMemory(out->VideoMemoryTotal, out->VideoMemoryFree);
		};
		t.Write = [](const char* path) {
			if (!path || !*path) return false;
			std::filesystem::path file(path);
			if (file.is_relative()) file = SaveGame::GetFolder() / file;
			std::error_code error;
			std::filesystem::create_directories(file.parent_path(), error);
			std::ofstream out(file);
			if (!out) { WarnCall("profiler.Write", "could not write", path); return false; }
			out << "section,depth,cpu_ms,gpu_ms\n";
			for (const auto& s : FrameProfiler::GetSections()) out << '"' << s.Name << "\"," << s.Depth << ',' << s.CpuMs << ',' << s.GpuMs << '\n';
			return static_cast<bool>(out);
		};
		RegisterService("Lunex.Profiler", &t);
	}

}
