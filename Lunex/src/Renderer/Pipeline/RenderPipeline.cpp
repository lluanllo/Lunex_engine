#include "stpch.h"
#include "RenderPipeline.h"

#include "RHI/RHI.h"
#include "Renderer/Vulkan/VulkanPathTracer.h"
#include "Log/Log.h"

namespace Lunex {

	const char* RenderEngineToString(RenderEngineType type) {
		switch (type) {
			case RenderEngineType::PathTracer: return "PathTracer";
			default: return "Rasterizer";
		}
	}

	RenderEngineType RenderEngineFromString(const std::string& s) {
		return s == "PathTracer" ? RenderEngineType::PathTracer : RenderEngineType::Rasterizer;
	}

	namespace {
		class RasterPipeline final : public IRenderPipeline {
		public:
			RenderEngineType GetType() const override { return RenderEngineType::Rasterizer; }
			const char* GetName() const override { return "Lunex Raster"; }
			const char* GetDescription() const override {
				return "Real-time deferred rasterizer: PBR, cascaded shadows, IBL, SSR, SSS and post-processing.";
			}
			bool IsAvailable() const override { return true; }
			RenderPipelineFeatures GetFeatures() const override { return { true, false, false, true }; }
			const char* GetShaderDirectory() const override { return "assets/shaders/opengl"; }
		};

		class PathTracerPipeline final : public IRenderPipeline {
		public:
			RenderEngineType GetType() const override { return RenderEngineType::PathTracer; }
			const char* GetName() const override { return "Lunex Path Tracer"; }
			const char* GetDescription() const override {
				return "Hardware path tracer: every light, shadow, reflection and refraction comes from rays. Filtered in real time, "
					"converges to the exact image while nothing moves. Same materials and editor as the raster engine.";
			}
			bool IsAvailable() const override { return VulkanPathTracer::IsSupported(); }
			std::string GetUnavailableReason() const override {
				return RHI::GetCurrentAPI() == RHI::GraphicsAPI::Vulkan ? "This GPU has no hardware ray tracing." : "Needs the Vulkan graphics API: choose it below and restart.";
			}
			std::string GetStatus() const override {
				if (!IsAvailable()) return {};
				const auto& s = VulkanPathTracer::Get().GetStatistics();
				char text[384];
				snprintf(text, sizeof(text), "%u samples, %u instances, %u triangles, %u emissive meshes\n%u BVH (%.1f MB), %u materials%s%s\nBVH %.2f ms, rays %.2f ms, filter %.2f ms", s.Samples, s.Instances, s.Triangles, s.Emissive,
					s.Blas, static_cast<double>(s.BlasBytes) / (1024.0 * 1024.0), s.Materials, s.Reordering ? ", reordering" : "", s.Compiling ? ", compiling..." : "", s.BlasMs + s.TlasMs, s.TraceMs, s.TemporalMs + s.AtrousMs + s.ResolveMs);
				return text;
			}
			RenderPipelineFeatures GetFeatures() const override { return { true, true, true, false }; }
			const char* GetShaderDirectory() const override { return "assets/shaders/vulkan/pathtracer"; }
		};

		RasterPipeline s_Raster;
		PathTracerPipeline s_PathTracer;
		RenderEngineType s_Requested = RenderEngineType::Rasterizer;
	}

	const std::vector<IRenderPipeline*>& RenderPipelineRegistry::GetAll() {
		static std::vector<IRenderPipeline*> all = { &s_Raster, &s_PathTracer };
		return all;
	}

	IRenderPipeline* RenderPipelineRegistry::Get(RenderEngineType type) {
		for (auto* p : GetAll()) if (p->GetType() == type) return p;
		return &s_Raster;
	}

	void RenderPipelineRegistry::SetRequested(RenderEngineType type) {
		if (type == s_Requested) return;
		IRenderPipeline* before = GetActive();
		s_Requested = type;
		IRenderPipeline* after = GetActive();
		if (before != after) {
			before->OnDeactivate();
			after->OnActivate();
		}
		if (!Get(type)->IsAvailable())
			LNX_LOG_WARN("Render engine '{0}' is not available ({1}); using '{2}'", Get(type)->GetName(), Get(type)->GetUnavailableReason(), after->GetName());
	}

	RenderEngineType RenderPipelineRegistry::GetRequested() { return s_Requested; }

	IRenderPipeline* RenderPipelineRegistry::GetActive() {
		IRenderPipeline* p = Get(s_Requested);
		return p->IsAvailable() ? p : &s_Raster;
	}

} // namespace Lunex
