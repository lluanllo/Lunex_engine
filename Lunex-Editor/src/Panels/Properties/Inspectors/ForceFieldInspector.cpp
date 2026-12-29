#include "stpch.h"
#include "Panels/Properties/Inspectors.h"

#include "Scene/Components.h"
#include "UI/Components/ComponentDrawer.h"
#include "UI/Controls/PropertyFields.h"
#include "UI/LunexUI.h"

#include <imgui.h>

// Wind, pushes, magnets, whirlwinds, eddies and thick air

namespace Lunex::Inspectors {

	void DrawForceField(Entity entity, InspectorContext&) {
		using namespace UI;
		ComponentDrawer::Draw<ForceFieldComponent>("Force Field", entity, [&](ForceFieldComponent& f) {
			using Kind = ForceFieldComponent::FieldKind;
			ComponentDrawer::BeginIndent();
			PropertyCheckbox("Enabled", f.Enabled);
			PropertyEnum("Type", f.Kind, { "Wind", "Push", "Attract", "Vortex", "Turbulence", "Thick Air" });
			static const char* const kHelp[] = {
				"Air that blows forwards (the blue arrow). What is large and light goes with it, what is heavy hardly moves.",
				"Pushes everything the same, whatever it weighs: another gravity, a jump pad, a conveyor.",
				"Pulls towards its middle. A negative strength pushes away.",
				"Air that turns around its green axis, goes in and rises.",
				"Air in eddies, to every side.",
				"Holds back what moves in it, like honey."
			};
			TextWrapped(kHelp[glm::clamp(static_cast<int>(f.Kind), 0, 5)], TextVariant::Muted);
			PropertyEnum("Area", f.Area, { "Everywhere", "Box", "Sphere", "Cone" });
			if (f.Area != ForceFieldComponent::FieldArea::Everywhere) {
				TextStyled("Its size is the scale of the entity", TextVariant::Muted);
				PropertySlider("Falloff", f.Falloff, 0.0f, 1.0f, "%.2f", "0: the same up to its edge. 1: all in the middle, nothing at the edge");
			}
			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "Strength");
			ComponentDrawer::BeginIndent();
			switch (f.Kind) {
				case Kind::Wind:       PropertyFloat("Speed", f.Strength, 0.1f, -100.0f, 100.0f, "m/s: 5 moves leaves, 15 is hard to walk against, 30 is a storm"); break;
				case Kind::Push:       PropertyFloat("Acceleration", f.Strength, 0.1f, -200.0f, 200.0f, "m/s2. Upwards, 9.81 cancels the weight"); break;
				case Kind::Attract:    PropertyFloat("Acceleration", f.Strength, 0.1f, -200.0f, 200.0f, "m/s2 towards its middle. Negative: away from it"); break;
				case Kind::Vortex:
					PropertyFloat("Spin", f.Strength, 0.1f, -100.0f, 100.0f, "m/s of the air around the axis");
					PropertyFloat("Pull", f.Pull, 0.1f, -100.0f, 100.0f, "m/s inwards");
					PropertyFloat("Lift", f.Lift, 0.1f, -100.0f, 100.0f, "m/s along the axis");
					break;
				case Kind::Turbulence: PropertyFloat("Speed", f.Strength, 0.1f, 0.0f, 100.0f, "m/s of the eddies"); break;
				case Kind::Thick:      PropertyFloat("Hold", f.Strength, 0.05f, 0.0f, 50.0f, "Share of the speed lost per second"); break;
			}
			if (f.Kind == Kind::Wind) PropertySlider("Gusts", f.Gusts, 0.0f, 1.0f, "%.2f", "How much of its speed comes and goes");
			if (f.Kind == Kind::Wind || f.Kind == Kind::Turbulence) PropertyFloat(f.Kind == Kind::Wind ? "Gust Size" : "Eddy Size", f.DetailSize, 0.05f, 0.1f, 200.0f, "Metres");
			if (f.Kind == Kind::Wind || f.Kind == Kind::Vortex || f.Kind == Kind::Turbulence)
				PropertyFloat("Grip On Bodies", f.Grip, 0.05f, 0.0f, 100.0f, "1: what real air pushes. More moves heavier things");
			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "Acts On");
			ComponentDrawer::BeginIndent();
			PropertyCheckbox("Bodies", f.OnBodies, "Rigid bodies, broken pieces and ragdolls");
			PropertyCheckbox("Cloth", f.OnCloth);
			PropertyCheckbox("Soft Bodies", f.OnSoft);
			PropertyCheckbox("Particles", f.OnParticles);
			PropertyCheckbox("Fire And Smoke", f.OnGas);
			PropertyCheckbox("Water", f.OnWater, "Lakes and rivers");
			PropertyCheckbox("Snow And Sand", f.OnGround, "Loose Ground: it carries it, and drifts grow behind what stands in its way");
			PropertyCheckbox("Plants", f.OnPlants, "What is made with Nature. It is seen in the raster");
			PropertyCheckbox("Stopped By Walls", f.StoppedByWalls, "Something still and solid in between shelters bodies, cloth and soft bodies. Not particles nor gas");
			ComponentDrawer::EndIndent();
		});
	}

}
