#include "stpch.h"
#include "Panels/Properties/Inspectors.h"

#include "UI/LunexUI.h"
#include "UI/Components/ComponentDrawer.h"
#include "UI/Controls/PropertyFields.h"
#include "UI/Graph/MaterialSurfaceUI.h"
#include "UI/Graph/NodeWidgets.h"
#include "Panels/ContentBrowser/ContentBrowserPayload.h"
#include "Panels/AnimationEditorPanel.h"
#include "Panels/BlueprintEditorPanel.h"
#include "Panels/AudioEditorPanel.h"
#include "Scripting/ScriptingEngine.h"
#include "Scripting/ScriptBuild.h"
#include "Scripting/ScriptReflection.h"
#include "Assets/Materials/MaterialRegistry.h"
#include "Assets/Animation/AnimationAsset.h"
#include "Assets/Mesh/MeshAsset.h"
#include "Project/ProjectManager.h"
#include "Project/Project.h"
#include "Scene/Components.h"

#include <glm/gtc/type_ptr.hpp>
#include <imgui.h>

#include <algorithm>
#include <filesystem>

// Particle system

namespace Lunex::Inspectors {

	void DrawParticleSystem(Entity entity, InspectorContext&) {
		using namespace UI;
		using PSC = ParticleSystemComponent;

		ComponentDrawer::Draw<PSC>("Particle System", entity, [](auto& ps) {
			// Live controls
			{
				if (Button(ps.Playing ? "Stop" : "Play", ButtonVariant::Primary, ButtonSize::Small)) { if (ps.Playing) ps.Stop(); else ps.Play(); }
				SameLine();
				if (Button("Burst x10", ButtonVariant::Default, ButtonSize::Small)) ps.Emit(10);
				SameLine();
				if (Button("Clear", ButtonVariant::Default, ButtonSize::Small)) ps.Clear();
				SameLine();
				TextStyled(std::to_string(ps.Particles.size()) + " alive", TextVariant::Muted);
			}

			ComponentDrawer::DrawSectionHeader("", "Emission");
			ComponentDrawer::BeginIndent();
			PropertyCheckbox("Play On Start", ps.PlayOnStart);
			PropertyCheckbox("Preview In Editor", ps.PreviewInEditor, "Simulate in Edit mode (simple simulation, no entities)");
			PropertyCheckbox("Looping", ps.Looping);
			PropertyFloat("Duration", ps.Duration, 0.05f, 0.1f, 600.0f, "Seconds per emission cycle");
			PropertyFloat("Rate", ps.Rate, 0.5f, 0.0f, 10000.0f, "Particles per second");
			float burst = static_cast<float>(ps.Burst);
			if (PropertyFloat("Burst", burst, 1.0f, 0.0f, 10000.0f, "Particles emitted when each cycle starts")) ps.Burst = static_cast<int>(burst);
			float maxP = static_cast<float>(ps.MaxParticles);
			if (PropertyFloat("Max Particles", maxP, 10.0f, 1.0f, 100000.0f)) ps.MaxParticles = std::max(1, static_cast<int>(maxP));
			PropertyCheckbox("World Space", ps.WorldSpace, "Particles stay where they were born when the emitter moves");
			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "Shape");
			ComponentDrawer::BeginIndent();
			static const char* shapes[] = { "Point", "Sphere", "Box", "Cone" };
			int shape = static_cast<int>(ps.Shape);
			if (PropertyDropdown("Shape", shape, shapes, 4)) ps.Shape = static_cast<PSC::EmitterShape>(shape);
			if (ps.Shape == PSC::EmitterShape::Box) PropertyVec3("Size", ps.BoxSize, 0.05f);
			else if (ps.Shape != PSC::EmitterShape::Point) PropertyFloat("Radius", ps.ShapeRadius, 0.01f, 0.0f, 1000.0f);
			if (ps.Shape == PSC::EmitterShape::Cone) PropertySlider("Angle", ps.ConeAngle, 0.0f, 90.0f, "%.0f deg");
			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "Particles");
			ComponentDrawer::BeginIndent();
			PropertyRange("Lifetime", ps.Lifetime, 0.05f, "Min / max seconds");
			PropertyRange("Speed", ps.Speed, 0.05f, "Min / max initial speed");
			PropertyRange("Start Size", ps.StartSize, 0.01f, "Min / max size");
			PropertySlider("End Size", ps.EndSizeScale, 0.0f, 3.0f, "%.2fx", "Size multiplier at the end of the life");
			PropertyRange("Spin", ps.AngularSpeed, 1.0f, "Min / max degrees per second");
			PropertyRGBA("Start Color", ps.StartColor);
			PropertyRGBA("End Color", ps.EndColor);
			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "Forces");
			ComponentDrawer::BeginIndent();
			PropertyFloat("Gravity Scale", ps.GravityScale, 0.01f, -10.0f, 10.0f);
			PropertyFloat("Drag", ps.Drag, 0.01f, 0.0f, 20.0f);
			PropertyCheckbox("Collide With Ground", ps.CollideWithGround, "Simple simulation: bounce on a horizontal plane");
			if (ps.CollideWithGround) {
				PropertyFloat("Ground Height", ps.GroundHeight, 0.05f, -10000.0f, 10000.0f);
				PropertySlider("Bounce", ps.Bounce, 0.0f, 1.0f);
			}
			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "Render");
			ComponentDrawer::BeginIndent();
			static const char* modes[] = { "Billboard", "Mesh (.lumesh)", "Prefab (.luprefab)", "Volume (smoke, fire)" };
			int mode = static_cast<int>(ps.Mode);
			if (PropertyDropdown("Particle", mode, modes, 4, "What every particle is")) ps.Mode = static_cast<PSC::RenderMode>(mode);
			static const char* sims[] = { "Simple (CPU)", "Physics (Rigidbody)" };
			int sim = static_cast<int>(ps.Simulation);
			if (PropertyDropdown("Simulation", sim, sims, 2, "Physics spawns real Rigidbody entities (Play mode)")) ps.Simulation = static_cast<PSC::SimulationMode>(sim);
			if (ps.Mode == PSC::RenderMode::Billboard) {
				PropertyAssetPath("Texture", ps.TexturePath, { ".png", ".jpg", ".jpeg", ".tga" });
				PropertyCheckbox("Additive", ps.AdditiveBlend, "Additive blending (fire, sparks, magic)");
			}
			else if (ps.Mode == PSC::RenderMode::Mesh) {
				PropertyAssetPath("Mesh", ps.MeshPath, { ".lumesh" });
				PropertyAssetPath("Material", ps.MaterialPath, { ".lumat" });
			}
			else if (ps.Mode == PSC::RenderMode::Volume) {
				PropertyFloat("Density", ps.VolumeDensity, 0.05f, 0.0f, 1000.0f, "Extinction per unit at the centre of a puff (scaled by the particle alpha)");
				PropertySlider("Anisotropy", ps.VolumeAnisotropy, -0.95f, 0.95f, "%.2f", "Above 0 it glows toward the light behind it");
				PropertyFloat("Glow", ps.VolumeGlow, 0.05f, 0.0f, 1000.0f, "Light given off in the particle color (fire)");
				PropertySlider("Noise", ps.VolumeNoise, 0.0f, 1.0f, "%.2f", "How much noise breaks the puffs up");
				TextWrapped("Each particle is a puff of medium of its size; its color is the color of the light it scatters. Mix it with Volume components and the World Volume.", TextVariant::Muted);
			}
			else {
				PropertyAssetPath("Prefab", ps.PrefabPath, { ".luprefab" });
				TextWrapped("Each particle instantiates the prefab (with its rigidbodies, colliders and scripts) in Play mode.", TextVariant::Muted);
			}
			if (ps.Simulation == PSC::SimulationMode::Physics) PropertyFloat("Particle Mass", ps.ParticleMass, 0.01f, 0.001f, 1000.0f);
			ComponentDrawer::EndIndent();
		});
	}

}
