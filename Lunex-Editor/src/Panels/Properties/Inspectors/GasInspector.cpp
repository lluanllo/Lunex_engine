#include "stpch.h"
#include "Panels/Properties/Inspectors.h"

#include "RHI/RHI.h"
#include "Renderer/Gas/GasGrid.h"
#include "Renderer/Quality.h"
#include "Scene/Components.h"
#include "UI/Components/ComponentDrawer.h"
#include "UI/LunexUI.h"

#include <imgui.h>

#include <cstdio>

// Fire, smoke and explosions: the box they are simulated in and what feeds them

namespace Lunex::Inspectors {

	namespace {
		// The black body at `kelvin`, as bright as a screen shows it
		ImU32 FlameColor(float kelvin) {
			const auto planck = [&](float um, float weight) { return weight / (std::exp(std::min(14387.77f / um / kelvin, 80.0f)) - 1.0f); };
			glm::vec3 c(planck(0.610f, 1.0f), planck(0.549f, 1.694f), planck(0.468f, 3.762f));
			c = glm::pow(c / std::max(c.r, std::max(c.g, c.b)), glm::vec3(1.0f / 2.2f));
			return ImGui::GetColorU32(ImVec4(c.r, c.g, c.b, 1.0f));
		}

		// From cold to the hottest: what color the fire has at each temperature
		void FlameBar(const GasDomainComponent& d) {
			const ImVec2 at = ImGui::GetCursorScreenPos(), size(ImGui::GetContentRegionAvail().x, 10.0f);
			ImDrawList* draw = ImGui::GetWindowDrawList();
			constexpr int parts = 24;
			for (int i = 0; i < parts; i++) {
				const auto color = [&](int k) { return FlameColor(d.FlameTemperature * (0.4f + 1.2f * static_cast<float>(k) / parts)); };
				const ImU32 a = color(i), b = color(i + 1);
				draw->AddRectFilledMultiColor({ at.x + size.x * i / parts, at.y }, { at.x + size.x * (i + 1) / parts, at.y + size.y }, a, b, b, a);
			}
			ImGui::Dummy(size);
			ImGui::SetItemTooltip("Color of the gas from cold (left) to its hottest (right)");
		}

		void RestartWithSources(Entity domain) {
			domain.GetComponent<GasDomainComponent>().Restart();
			Scene* scene = domain.GetScene();
			for (auto e : scene->GetAllEntitiesWith<GasSourceComponent>()) Entity{ e, scene }.GetComponent<GasSourceComponent>().Age = 0.0;
			// The particles that go with it start again too
			for (const UUID& id : domain.GetComponent<RelationshipComponent>().ChildrenIDs)
				if (Entity child = scene->GetEntityByUUID(id); child && child.HasComponent<ParticleSystemComponent>()) {
					auto& ps = child.GetComponent<ParticleSystemComponent>();
					ps.Clear();
					ps.Play();
				}
		}
	}

	void DrawGasDomain(Entity entity, InspectorContext&) {
		using namespace UI;
		ComponentDrawer::Draw<GasDomainComponent>("Gas Domain", entity, [&](GasDomainComponent& d) {
			if (RHI::GetCurrentAPI() != RHI::GraphicsAPI::Vulkan) TextWrapped("Fire and smoke are simulated on Vulkan only: OpenGL does not show them.", TextVariant::Warning);
			if (Button("Replay", ButtonVariant::Primary, ButtonSize::Small)) RestartWithSources(entity);
			ImGui::SetItemTooltip("Empties the box and starts every source again");
			SameLine();
			char text[96];
			std::snprintf(text, sizeof(text), "%.1f of %.1f million voxels in use", d.State.Voxels.x * 1e-6, d.State.Voxels.y * 1e-6);
			TextStyled(text, TextVariant::Muted);

			ComponentDrawer::DrawSectionHeader("", "Domain");
			ComponentDrawer::BeginIndent();
			PropertyInt("Resolution", d.Resolution, 1.0f, 32, 256, "Voxels along the longest side. Twice as many cost eight times as much");
			const glm::mat4 world = entity.GetScene()->GetWorldTransform(entity);
			const GasGrid grid = GasGrid::Fit({ glm::length(glm::vec3(world[0])), glm::length(glm::vec3(world[1])), glm::length(glm::vec3(world[2])) }, Quality::Scaled(d.Resolution, Quality::Get().GasResolution));
			std::snprintf(text, sizeof(text), "%d x %d x %d voxels of %.1f cm", grid.Voxels().x, grid.Voxels().y, grid.Voxels().z, grid.CellSize * 50.0f);
			TextStyled(text, TextVariant::Muted);
			PropertySlider("Speed", d.TimeScale, 0.0f, 2.0f, "%.2f", "Slower looks bigger");
			PropertyCheckbox("Preview In Editor", d.PreviewInEditor);
			PropertyCheckbox("Open Top", d.OpenTop, "The gas leaves through it: off, it is a ceiling");
			PropertyCheckbox("Open Sides", d.OpenSides);
			PropertyCheckbox("Open Bottom", d.OpenBottom);
			PropertyCheckbox("Collide With Scene", d.Collide, "The meshes in the box are walls, and push the gas as they move");
			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "Burning");
			ComponentDrawer::BeginIndent();
			PropertySlider("Ignition", d.Ignition, 0.0f, 1.0f, "%.2f", "Temperature the fuel catches fire at (1 is the one of the flame)");
			PropertyFloat("Burn Rate", d.BurnRate, 0.02f, 0.0f, 50.0f, "How fast the fuel burns: low for tall flames, high for short ones");
			PropertyFloat("Heat", d.Heat, 0.01f, 0.0f, 10.0f, "Temperature the fuel gives as it burns");
			PropertyFloat("Soot", d.Soot, 0.01f, 0.0f, 10.0f, "Smoke the fuel leaves as it burns");
			PropertyFloat("Expansion", d.Expansion, 0.02f, 0.0f, 50.0f, "How much the gas grows where it burns: what makes an explosion");
			PropertyFloat("Cooling", d.Cooling, 0.01f, 0.0f, 20.0f, "How fast the hot gas goes out");
			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "Motion");
			ComponentDrawer::BeginIndent();
			PropertySlider("Lift", d.Lift, -1.0f, 3.0f, "%.2f", "How much the hot gas rises");
			PropertySlider("Smoke Weight", d.SmokeWeight, 0.0f, 1.0f, "%.2f", "How much the smoke falls");
			PropertySlider("Swirl", d.Swirl, 0.0f, 2.0f, "%.2f", "Keeps the small eddies alive");
			PropertyFloat("Turbulence", d.Turbulence, 0.05f, 0.0f, 100.0f, "Stirs the gas (m/s2)");
			PropertyFloat("Turbulence Size", d.TurbulenceSize, 0.01f, 0.02f, 20.0f, "Meters");
			PropertyVec3("Wind", d.Wind, 0.02f, "Meters per second");
			PropertyFloat("Air Drag", d.AirDrag, 0.01f, 0.0f, 20.0f, "How fast the gas takes the speed of the wind");
			PropertyFloat("Smoke Fade", d.SmokeFade, 0.005f, 0.0f, 10.0f, "Share of the smoke that goes away each second");
			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "Look");
			ComponentDrawer::BeginIndent();
			PropertyColor("Smoke Color", d.SmokeColor, "Share of the light it scatters (darker: it absorbs more)");
			PropertyFloat("Smoke Density", d.SmokeDensity, 0.05f, 0.0f, 200.0f, "Light it stops per meter");
			PropertySlider("Anisotropy", d.Anisotropy, -0.9f, 0.9f, "%.2f", "Above 0 it glows toward the light behind it");
			PropertyFloat("Flame Temperature", d.FlameTemperature, 5.0f, 600.0f, 10000.0f, "Kelvin of the flame: its color");
			FlameBar(d);
			PropertyColor("Fire Tint", d.FireTint, "Over the color of the temperature");
			PropertyFloat("Fire Intensity", d.FireIntensity, 0.1f, 0.0f, 1000.0f);
			PropertySlider("Light On The Scene", d.LightIntensity, 0.0f, 4.0f, "%.2f", "What the fire lights around it");
			PropertyCheckbox("Smoke Casts Shadow", d.CastShadow, "The smoke darkens what is behind it from the sun");
			PropertyCheckbox("Light Casts Shadows", d.LightShadows, "A shadow map that is drawn again every frame");
			ComponentDrawer::EndIndent();
		});
	}

	void DrawGasSource(Entity entity, InspectorContext&) {
		using namespace UI;
		ComponentDrawer::Draw<GasSourceComponent>("Gas Source", entity, [&](GasSourceComponent& s) {
			if (Button("Restart", ButtonVariant::Primary, ButtonSize::Small)) s.Age = 0.0;
			SameLine();
			TextStyled(s.IsFeeding() ? "Feeding" : s.Enabled ? "Waiting" : "Off", s.IsFeeding() ? TextVariant::Success : TextVariant::Muted);
			PropertyCheckbox("Enabled", s.Enabled);

			ComponentDrawer::DrawSectionHeader("", "Shape");
			ComponentDrawer::BeginIndent();
			static const char* shapes[] = { "Sphere", "Box", "Disc", "Particles" };
			int shape = static_cast<int>(s.Shape);
			if (PropertyDropdown("Shape", shape, shapes, 4, "Sphere, box, disc: of side 1, stretched by the transform. Particles: those of its emitter, each along its way")) s.Shape = static_cast<GasSourceComponent::SourceShape>(shape);
			const bool particles = s.Shape == GasSourceComponent::SourceShape::Particles;
			if (particles) {
				const bool gpu = entity.HasComponent<ParticleSystemComponent>() && entity.GetComponent<ParticleSystemComponent>().UsesGpu();
				if (!gpu) TextWrapped("Needs a Particle System with Simulation = GPU on this entity.", TextVariant::Warning);
				PropertyFloat("Radius", s.ParticleRadius, 0.005f, 0.01f, 10.0f, "Meters of gas around each particle (at least a voxel or two)");
			}
			else {
			PropertySlider("Break Up", s.BreakUp, 0.0f, 1.0f, "%.2f", "Noise that eats into it: uneven flames");
			PropertyFloat("Break Up Size", s.BreakUpSize, 0.005f, 0.01f, 10.0f, "Meters");
			}
			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "What It Gives");
			ComponentDrawer::BeginIndent();
			PropertyFloat("Fuel", s.Fuel, 0.02f, 0.0f, 8.0f, "It burns once it is hot enough");
			PropertyFloat("Temperature", s.Temperature, 0.01f, 0.0f, 8.0f, "1 is the one of the flame");
			PropertyFloat("Smoke", s.Smoke, 0.02f, 0.0f, 32.0f);
			PropertyFloat("Flow", s.Flow, 0.2f, 0.0f, 200.0f, "How fast it fills its shape: high for a blast");
			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "Push");
			ComponentDrawer::BeginIndent();
			if (!particles) PropertyVec3("Velocity", s.Velocity, 0.05f, "Meters per second, in the axes of the entity");
			if (!particles) PropertyFloat("Burst", s.Burst, 0.1f, -100.0f, 100.0f, "Meters per second outward from its middle");
			PropertySlider("Inherit Velocity", s.InheritVelocity, 0.0f, 2.0f, "%.2f", "Share of its own speed that the gas takes as it moves");
			PropertyFloat("Push Bodies", s.Force, 1.0f, 0.0f, 100000.0f, "Impulse (N s) for the bodies around it each time it starts, and what breaks what can break. 0: none");
			if (s.Force > 0.0f) PropertyFloat("Push Radius", s.ForceRadius, 0.05f, 0.1f, 1000.0f, "Metres it reaches");
			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "When");
			ComponentDrawer::BeginIndent();
			PropertyFloat("Delay", s.Delay, 0.01f, 0.0f, 600.0f, "Seconds");
			PropertyFloat("Duration", s.Duration, 0.01f, 0.0f, 600.0f, "Seconds it feeds (0: always)");
			if (s.Duration > 0.0f) PropertyFloat("Repeat Every", s.Repeat, 0.05f, 0.0f, 600.0f, "Seconds from one start to the next (0: once)");
			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "Sound");
			ComponentDrawer::BeginIndent();
			PropertySlider("Volume##GasSource", s.Sound, 0.0f, 2.0f, "%.2f", s.IsBlast() ? "The bang of the blast, made by the engine: larger, lower and from further away. 0: silent" : "Its fire crackles and breathes, made by the engine: larger, louder and lower. 0: silent. What gives no fuel makes no noise");
			ComponentDrawer::EndIndent();
		});
	}

}
