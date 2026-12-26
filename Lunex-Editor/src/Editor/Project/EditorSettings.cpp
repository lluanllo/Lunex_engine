#include "stpch.h"
#include "EditorSettings.h"

#include "Editor/Preferences/FramePacing.h"
#include "Editor/Preferences/OverlayPreferences.h"
#include "Panels/ContentBrowser/ContentBrowserPanel.h"
#include "Panels/GizmoSettingsPanel.h"
#include "Project/Settings/ProjectSettings.h"
#include "Renderer/GridRenderer.h"
#include "Renderer/Outline/OutlineRenderer.h"

namespace Lunex::EditorSettings {

	namespace {

		// Keys of the first project files (one block with the outline and the overlay colors)
		void OutlineFields(OverlayPreferences& p, OutlineRenderer::Config& outline, SettingsFieldVisitor& v) {
			v.Field("OutlineColor", p.OutlineColor);
			v.Field("KernelSize", outline.KernelSize);
			v.Field("Hardness", outline.OutlineHardness);
			v.Field("InsideAlpha", outline.InsideAlpha);
			v.Field("ShowBehindObjects", outline.ShowBehindObjects);
			v.Field("Collider2DColor", p.Collider2DColor);
			v.Field("Collider3DColor", p.Collider3DColor);
			v.Field("ColliderLineWidth", p.ColliderLineWidth);
			v.Field("GizmoLineWidth", p.GizmoLineWidth);
		}

		void GridFields(GridRenderer::GridSettings& g, SettingsFieldVisitor& v) {
			v.Field("Color", g.GridColor);
			v.Field("Scale", g.GridScale);
			v.Field("MinorLineThickness", g.MinorLineThickness);
			v.Field("MajorLineThickness", g.MajorLineThickness);
			v.Field("FadeDistance", g.FadeDistance);
		}

	}

	void RegisterSections(const EditorSettingsTargets& targets) {
		OverlayPreferences& overlays = targets.Overlays;
		GizmoSettingsPanel& gizmos = targets.Gizmos;

		ProjectSettings::Register(SettingsSection("OutlinePreferences",
			[&overlays](SettingsFieldVisitor& v) { OutlineFields(overlays, OutlineRenderer::Get().GetConfig(), v); },
			[&overlays] { overlays = {}; OutlineRenderer::Get().GetConfig() = {}; }));

		ProjectSettings::Register(SettingsSection::ForConfig<GridRenderer::GridSettings>("Grid",
			[]() -> GridRenderer::GridSettings& { return GridRenderer::GetSettings(); }, GridFields));

		ProjectSettings::Register(SettingsSection("Gizmo",
			[&gizmos](SettingsFieldVisitor& v) {
				PivotPoint pivot = gizmos.GetPivotPoint();
				TransformOrientation orientation = gizmos.GetOrientation();
				v.Field("PivotPoint", pivot);
				v.Field("Orientation", orientation);
				gizmos.SetPivotPoint(pivot);
				gizmos.SetOrientation(orientation);
			},
			[&gizmos] { gizmos.SetPivotPoint(PivotPoint::MedianPoint); gizmos.SetOrientation(TransformOrientation::Global); }));

		ProjectSettings::Register(SettingsSection::ForConfig<ContentBrowserPreferences>("ContentBrowser",
			[&targets = targets.ContentBrowser]() -> ContentBrowserPreferences& { return targets; },
			[](ContentBrowserPreferences& p, SettingsFieldVisitor& v) {
				v.Field("View", p.View);
				v.Field("ThumbnailSize", p.ThumbnailSize);
				v.Field("SidebarWidth", p.SidebarWidth);
			}));

		ProjectSettings::Register(SettingsSection::ForConfig<FramePacingPreferences>("EditorPerformance",
			[&pacing = targets.Pacing]() -> FramePacingPreferences& { return pacing; },
			[](FramePacingPreferences& p, SettingsFieldVisitor& v) {
				v.Field("FrameRateLimit", p.FrameRateLimit);
				v.Field("SlowInBackground", p.SlowInBackground);
			}));

		ProjectSettings::Register(SettingsSection("ViewportOverlays",
			[&overlays](SettingsFieldVisitor& v) {
				v.Field("Colliders2D", overlays.ShowColliders2D);
				v.Field("Colliders3D", overlays.ShowColliders3D);
				v.Field("Navigation", overlays.ShowNavigation);
			},
			[&overlays] { overlays.ShowColliders2D = false; overlays.ShowColliders3D = false; overlays.ShowNavigation = false; }));
	}

}
