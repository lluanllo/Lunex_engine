#include "stpch.h"
#include "Panels/Properties/Inspectors.h"

#include "UI/LunexUI.h"
#include "UI/Components/ComponentDrawer.h"
#include "Scene/Components.h"

// Volume: a box or sphere of smoke, cloud or glowing medium (the transform places and stretches it)

namespace Lunex::Inspectors {

	void DrawVolume(Entity entity, InspectorContext&) {
		using namespace UI;
		ComponentDrawer::Draw<VolumeComponent>("Volume", entity, [](VolumeComponent& v) {
			ComponentDrawer::DrawSectionHeader("", "Medium");
			ComponentDrawer::BeginIndent();
			static const char* shapes[] = { "Box", "Sphere" };
			int shape = static_cast<int>(v.Shape);
			if (PropertyDropdown("Shape", shape, shapes, 2, "Unit box or sphere, scaled by the transform")) v.Shape = static_cast<VolumeComponent::VolumeShape>(shape);
			PropertyFloat("Density", v.Density, 0.02f, 0.0f, 1000.0f, "How much light it stops per unit of length where it is full");
			PropertyColor("Color", v.Color, "Color of the light it scatters (darker: it absorbs more)");
			PropertySlider("Anisotropy", v.Anisotropy, -0.95f, 0.95f, "%.2f", "Above 0 it glows toward the light behind it, below 0 back at it");
			PropertySlider("Edge Softness", v.EdgeSoftness, 0.0f, 1.0f, "%.2f", "Share of the shape over which it fades out");
			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "Noise");
			ComponentDrawer::BeginIndent();
			PropertyFloat("Scale", v.NoiseScale, 0.01f, 0.0f, 100.0f, "Features per unit of the world (0: no noise)");
			PropertySlider("Strength", v.NoiseStrength, 0.0f, 1.0f, "%.2f", "0: uniform, 1: only where the noise is");
			PropertyVec3("Drift", v.NoiseVelocity, 0.01f, "How fast the noise moves while playing (units per second)");
			PropertyInt("Seed", v.Seed, 1.0f, 0, 100000, "Another pattern of the same noise");
			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "Emission");
			ComponentDrawer::BeginIndent();
			PropertyColor("Color##Emission", v.EmissionColor, "Color of the light it gives off");
			PropertyFloat("Strength##Emission", v.EmissionStrength, 0.05f, 0.0f, 1000.0f, "Light given off per unit of density (fire, magic)");
			ComponentDrawer::EndIndent();
		});
	}

}
