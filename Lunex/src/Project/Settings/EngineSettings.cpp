#include "stpch.h"
#include "EngineSettings.h"

#include "ProjectSettings.h"
#include "Renderer/PostProcess/PostProcessRenderer.h"
#include "Renderer/Deferred/DeferredRenderer.h"
#include "Rendering/RenderSystem.h"
#include "Physics/PhysicsCore.h"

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
			#undef LNX_X
			v.Group("PathTracer", [&c](SettingsFieldVisitor& g) { PathTracerFields(c.PathTracer, g); });
		}

		// Only the options the settings panel edits (the rest of the struct is runtime state)
		void RenderingFields(RenderSystemConfig& c, SettingsFieldVisitor& v) {
			v.Field("EnableHDR", c.EnableHDR);
			v.Field("EnableMSAA", c.EnableMSAA);
			v.Field("MSAASamples", c.MSAASamples);
			v.Field("EnableSSAO", c.EnableSSAO);
			v.Field("ParallelDrawCollection", c.EnableParallelDrawCollection);
			bool culling = DeferredRenderer::IsFrustumCullingEnabled();
			if (v.Field("FrustumCulling", culling) && v.IsReading()) DeferredRenderer::SetFrustumCullingEnabled(culling);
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
			[](SettingsFieldVisitor& v) { RenderingFields(RenderSystem::GetConfig(), v); },
			[] {
				const RenderSystemConfig d;
				RenderSystemConfig& c = RenderSystem::GetConfig();
				c.EnableHDR = d.EnableHDR; c.EnableMSAA = d.EnableMSAA; c.MSAASamples = d.MSAASamples;
				c.EnableSSAO = d.EnableSSAO; c.EnableParallelDrawCollection = d.EnableParallelDrawCollection;
				DeferredRenderer::SetFrustumCullingEnabled(true);
			}));

		// The physics world takes a copy: edited here, handed back after reading
		ProjectSettings::Register(SettingsSection("Physics",
			[](SettingsFieldVisitor& v) {
				PhysicsConfig c = PhysicsCore::Get().GetConfig();
				PhysicsFields(c, v);
				if (v.IsReading()) PhysicsCore::Get().SetConfig(c);
			},
			[] { PhysicsCore::Get().SetConfig(PhysicsConfig{}); }));
	}

}
