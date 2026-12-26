#include "stpch.h"
#include "ViewportPage.h"

#include "Panels/Settings/SettingsSection.h"
#include "UI/LunexUI.h"

#include "Editor/Preferences/FramePacing.h"
#include "Editor/Preferences/OverlayPreferences.h"
#include "Renderer/GridRenderer.h"

namespace Lunex {

	void ViewportPage::Draw(const SettingsContext& context) {
		using namespace UI;
		if (Settings::BeginSection("Grid")) {
			auto& gridSettings = GridRenderer::GetSettings();
			PropertyColor("Color", gridSettings.GridColor);
			PropertyFloat("Scale", gridSettings.GridScale, 0.1f, 0.1f, 100.0f, "Size of each grid cell in units");
			PropertyFloat("Extent", gridSettings.FadeDistance, 1.0f, 5.0f, 500.0f, "How far the grid extends");
			PropertyFloat("Minor Thickness", gridSettings.MinorLineThickness, 0.1f, 0.1f, 5.0f, "Minor grid line thickness");
			PropertyFloat("Major Thickness", gridSettings.MajorLineThickness, 0.1f, 0.1f, 5.0f, "Major grid line thickness (every 10 lines)");
			Settings::EndSection();
		}
		if (context.Overlays && Settings::BeginSection("Physics Overlays")) {
			PropertyCheckbox("2D Colliders", context.Overlays->ShowColliders2D, "Display Box2D colliders (F3 toggles both)");
			PropertyCheckbox("3D Colliders", context.Overlays->ShowColliders3D, "Display Bullet colliders (F3 toggles both)");
			PropertyCheckbox("Navigation", context.Overlays->ShowNavigation, "The navigation mesh, its volumes, links and obstacles, and the ways of the agents (F4)");
			Settings::EndSection();
		}
		if (context.Pacing && Settings::BeginSection("Editor Performance")) {
			PropertyInt("Frame Rate Limit", context.Pacing->FrameRateLimit, 1.0f, 0, 500, "Most frames per second the editor draws while you edit. 0: as many as it can (the card works at full power). A running game is not held back");
			PropertyCheckbox("Slow in Background", context.Pacing->SlowInBackground, "While another program has the focus the editor draws 10 frames per second: less heat and battery. Not while a game runs or a scene loads");
			Settings::EndSection();
		}
	}

}
