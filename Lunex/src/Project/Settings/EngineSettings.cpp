#include "stpch.h"
#include "EngineSettings.h"

#include "ProjectSettings.h"
#include "Interface/LoadingView.h"
#include "Renderer/PostProcess/PostProcessRenderer.h"
#include "Renderer/Deferred/DeferredRenderer.h"
#include "Renderer/Quality.h"
#include "Renderer/RenderOptions.h"
#include "Physics/PhysicsCore.h"
#include "Physics/PhysicsLayers.h"

#include <algorithm>

namespace Lunex::EngineSettings {

	namespace {

		// Projects saved before the settings had a version kept values that were never touched:
		// those become the newer defaults
		void UpgradeFirstVersion(PathTracerConfig& c) {
			const PathTracerConfig d;
			if (c.RealtimeBounces == 3) c.RealtimeBounces = d.RealtimeBounces;
			if (c.FilterWide) c.FilterWide = d.FilterWide;
			if (c.AntiLagThreshold == 3.0f) c.AntiLagThreshold = d.AntiLagThreshold;
			if (c.HistoryFrames == 32 || c.HistoryFrames == 24) c.HistoryFrames = d.HistoryFrames;
			if (c.CacheHistory == 256) c.CacheHistory = d.CacheHistory;
			c.RadianceCache = d.RadianceCache;
		}

		void PathTracerFields(PathTracerConfig& c, SettingsFieldVisitor& v) {
			int version = PathTracerConfig::kVersion;
			const bool versioned = v.Field("Version", version);
			#define LNX_X(f) v.Field(#f, c.f);
			LNX_PATH_TRACER_FIELDS(LNX_X)
			#undef LNX_X
			if (!v.IsReading()) return;
			if (!versioned) UpgradeFirstVersion(c);
			c.DebugView = 0;   // a project never opens in a debug view
		}

		void PostProcessFields(PostProcessConfig& c, SettingsFieldVisitor& v) {
			#define LNX_X(f) v.Field(#f, c.f);
			LNX_POST_PROCESS_FIELDS(LNX_X)
			LNX_POST_PROCESS_COLORS(LNX_X)
			#undef LNX_X
			v.Group("PathTracer", [&c](SettingsFieldVisitor& g) { PathTracerFields(c.PathTracer, g); });
		}

		// Only the options the settings panel edits (the rest of the struct is runtime state)
		void RenderingFields(RenderOptions& c, SettingsFieldVisitor& v) {
			v.Field("ParallelDrawCollection", c.ParallelDrawCollection);
			v.Field("TextureStreaming", c.TextureStreaming);
			v.Field("VirtualGeometry", c.VirtualGeometry);
			v.Field("VoxelFoliage", c.VoxelFoliage);
			v.Field("ClusterError", c.ClusterError);
			v.Field("VoxelError", c.VoxelError);
			v.Field("ShadowError", c.ShadowError);
			v.Field("FoliageShadowError", c.FoliageShadowError);
			v.Field("ClusterOcclusion", c.ClusterOcclusion);
			v.Field("ClusterMinTriangles", c.ClusterMinTriangles);
			v.Field("TracedWind", c.TracedWind);
			v.Field("TracedWindBudget", c.TracedWindBudget);
			if (v.IsReading()) {
				c.ClusterError = std::clamp(c.ClusterError, 0.25f, 8.0f);
				c.VoxelError = std::clamp(c.VoxelError, 0.5f, 4.0f);
				c.ShadowError = std::clamp(c.ShadowError, 0.5f, 16.0f);
				c.FoliageShadowError = std::clamp(c.FoliageShadowError, 0.5f, 16.0f);
				c.ClusterMinTriangles = std::clamp(c.ClusterMinTriangles, 512, 1000000);
				c.TracedWindBudget = std::clamp(c.TracedWindBudget, 0.0f, 20.0f);
			}
			v.Field("VideoMemoryLimit", c.VideoMemoryLimit);
			bool culling = DeferredRenderer::IsFrustumCullingEnabled();
			if (v.Field("FrustumCulling", culling) && v.IsReading()) DeferredRenderer::SetFrustumCullingEnabled(culling);
		}

		// The level by name, then its factors (a file whose level is not one of ours has them)
		void QualityFields(QualityConfig& c, SettingsFieldVisitor& v) {
			std::string level = Quality::LevelName(c);
			if (v.Field("Level", level) && v.IsReading() && level != Quality::kCustom && !Quality::SetLevel(c, level))
				LNX_LOG_WARN("There is no quality level '{0}': Low, Medium, High or Ultra", level);
			#define LNX_X(f) v.Field(#f, c.f);
			LNX_QUALITY_FIELDS(LNX_X)
			#undef LNX_X
		}

		void LoadingScreenFields(LoadingScreenConfig& c, SettingsFieldVisitor& v) {
			v.Field("Enabled", c.Enabled);
			v.Field("Style", c.Style);
			v.Field("Picture", c.Picture);
			v.Field("PictureBrightness", c.PictureBrightness);
			v.Field("PictureMoves", c.PictureMoves);
			v.Field("Title", c.Title);
			v.Field("Tips", c.Tips);
			v.Field("TipSeconds", c.TipSeconds);
			v.Field("ShowStage", c.ShowStage);
			v.Field("ShowPercent", c.ShowPercent);
			v.Field("ShowDetail", c.ShowDetail);
			v.Field("Background", c.Background);
			v.Field("TextColor", c.TextColor);
			v.Field("BarColor", c.BarColor);
			v.Field("MinimumSeconds", c.MinimumSeconds);
			v.Field("FadeSeconds", c.FadeSeconds);
			v.Field("WaitForKey", c.WaitForKey);
			v.Field("WaitText", c.WaitText);
			v.Field("Interface", c.Interface);
		}

		void PhysicsFields(PhysicsConfig& c, SettingsFieldVisitor& v) {
			v.Field("Gravity", c.Gravity);
			v.Field("FixedTimestep", c.FixedTimestep);
			v.Field("MaxSubSteps", c.MaxSubSteps);
			v.Field("SolverIterations", c.SolverIterations);
			v.Field("WorldAabbMin", c.WorldAabbMin);
			v.Field("WorldAabbMax", c.WorldAabbMax);
			v.Field("CcdMotionThreshold", c.DefaultCcdMotionThreshold);
			v.Field("CcdSweptSphereRadius", c.DefaultCcdSweptSphereRadius);
			v.Field("DebugDraw", c.EnableDebugDraw);
		}

	}

	void RegisterSections() {
		ProjectSettings::Register(SettingsSection::ForConfig<PostProcessConfig>("PostProcessPreferences",
			[]() -> PostProcessConfig& { return PostProcessRenderer::GetConfig(); }, PostProcessFields));

		ProjectSettings::Register(SettingsSection("Rendering",
			[](SettingsFieldVisitor& v) { RenderingFields(RenderOptions::Get(), v); },
			[] {
				RenderOptions::Get() = RenderOptions{};
				DeferredRenderer::SetFrustumCullingEnabled(true);
			}));

		ProjectSettings::Register(SettingsSection::ForConfig<QualityConfig>("Quality",
			[]() -> QualityConfig& { return Quality::Get(); }, QualityFields));

		// The physics world takes a copy: edited here, handed back after reading
		ProjectSettings::Register(SettingsSection("Physics",
			[](SettingsFieldVisitor& v) {
				PhysicsConfig c = PhysicsCore::Get().GetConfig();
				PhysicsFields(c, v);
				if (v.IsReading()) PhysicsCore::Get().SetConfig(c);
			},
			[] { PhysicsCore::Get().SetConfig(PhysicsConfig{}); }));

		ProjectSettings::Register(SettingsSection::ForConfig<PhysicsLayers::Config>("CollisionLayers",
			[]() -> PhysicsLayers::Config& { return PhysicsLayers::Get(); }, PhysicsLayers::Fields));

		ProjectSettings::Register(SettingsSection::ForConfig<LoadingScreenConfig>("LoadingScreen",
			[]() -> LoadingScreenConfig& { return LoadingScreenConfig::Get(); }, LoadingScreenFields));
	}

}
