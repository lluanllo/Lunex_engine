#include "stpch.h"
#include "Panels/Properties/Inspectors.h"
#include "UI/Controls/PickerMenu.h"

#include "UI/LunexUI.h"
#include "UI/Components/ComponentDrawer.h"
#include "UI/Controls/PropertyFields.h"
#include "UI/Controls/VertexGroupField.h"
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
#include "Scene/Components/ParticlePresets.h"

#include <glm/gtc/type_ptr.hpp>
#include <imgui.h>

#include <algorithm>
#include <filesystem>

#include <algorithm>
#include <cmath>
#include <string>

// Particle system

namespace Lunex::Inspectors {

	void DrawParticleSystem(Entity entity, InspectorContext&) {
		using namespace UI;
		using PSC = ParticleSystemComponent;

		ComponentDrawer::Draw<PSC>("Particle System", entity, [entity](auto& ps) mutable {
			// Live controls
			{
				if (Button(ps.Playing ? "Stop" : "Play", ButtonVariant::Primary, ButtonSize::Small)) { if (ps.Playing) ps.Stop(); else ps.Play(); }
				SameLine();
				if (Button("Burst x10", ButtonVariant::Default, ButtonSize::Small)) ps.Emit(10);
				SameLine();
				if (Button("Clear", ButtonVariant::Default, ButtonSize::Small)) ps.Clear();
				SameLine();
				TextStyled(std::to_string(ps.CountAlive()) + " alive", TextVariant::Muted);
				if (Button("Start From An Effect...", ButtonVariant::Default, ButtonSize::Small)) ImGui::OpenPopup("ParticlePresets");
				if (PickerMenu::Begin("ParticlePresets")) {
					std::vector<PickerItem> items;
					for (const auto& preset : ParticlePresets::All())
						items.push_back({ "Effects", preset.Name, preset.Help, Icon::EntityParticles, IM_COL32(255, 170, 60, 255), [&ps, &preset] { ParticlePresets::Apply(ps, preset); } });
					PickerMenu::Draw("ParticlePresets", "Which effect?", items);
					PickerMenu::End();
				}
			}
			const bool gpu = ps.Simulation == PSC::SimulationMode::GPU && (ps.Mode == PSC::RenderMode::Billboard || ps.Mode == PSC::RenderMode::Mesh);
			const int most = ps.Mode == PSC::RenderMode::Mesh ? PSC::kMaxGpuModels : PSC::kMaxGpuParticles;
			if (ps.Simulation == PSC::SimulationMode::GPU && !gpu) TextWrapped("The GPU simulation draws sprites and models: with this kind of particle the CPU moves them.", TextVariant::Warning);
			else if (gpu && !ps.UsesGpu()) TextWrapped("On OpenGL the CPU moves these particles: 4000 at most, without collisions with the scene, swirls, light or soft edges. Vulkan shows them whole.", TextVariant::Warning);

			ComponentDrawer::DrawSectionHeader("", "Emission");
			ComponentDrawer::BeginIndent();
			PropertyCheckbox("Play On Start", ps.PlayOnStart);
			PropertyCheckbox("Preview In Editor", ps.PreviewInEditor, "Simulate in Edit mode (simple simulation, no entities)");
			PropertyCheckbox("Looping", ps.Looping);
			PropertyFloat("Duration", ps.Duration, 0.05f, 0.1f, 600.0f, "Seconds per emission cycle");
			PropertyFloat("Delay", ps.Delay, 0.05f, 0.0f, 600.0f, "Seconds from Play to the first particle");
			PropertyFloat("Rate", ps.Rate, 0.5f, 0.0f, 1000000.0f, "Particles per second");
			float burst = static_cast<float>(ps.Burst);
			if (PropertyFloat("Burst", burst, 1.0f, 0.0f, 1000000.0f, "Particles emitted when each cycle starts")) ps.Burst = static_cast<int>(burst);
			float maxP = static_cast<float>(ps.MaxParticles);
			if (PropertyFloat("Max Particles", maxP, 10.0f, 1.0f, gpu ? static_cast<float>(most) : 100000.0f)) ps.MaxParticles = std::max(1, static_cast<int>(maxP));
			// Full, it emits less than its rate
			const float life = std::max(ps.Lifetime.x, ps.Lifetime.y), cycle = std::max(ps.Duration, 0.1f);
			const double wanted = std::ceil(ps.Rate * (ps.Looping ? life : std::min(life, cycle)) + ps.Burst * (ps.Looping ? std::ceil(life / cycle) : 1.0f));
			const int room = static_cast<int>(std::min(wanted, gpu ? static_cast<double>(most) : 100000.0));
			if (ps.MaxParticles < room) {
				TextWrapped(("Max Particles is short for this rate and lifetime: " + std::to_string(room) + " fit them.").c_str(), TextVariant::Warning);
				if (Button("Make Room", ButtonVariant::Default, ButtonSize::Small)) ps.MaxParticles = room;
			}
			PropertyCheckbox("World Space", ps.WorldSpace, "Particles stay where they were born when the emitter moves");
			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "Shape");
			ComponentDrawer::BeginIndent();
			static const char* shapes[] = { "Point", "Sphere", "Box", "Cone", "Surface" };
			int shape = static_cast<int>(ps.Shape);
			if (PropertyDropdown("Shape", shape, shapes, 5)) ps.Shape = static_cast<PSC::EmitterShape>(shape);
			if (ps.Shape == PSC::EmitterShape::Surface) {
				Scene* scene = entity.GetScene();
				PropertyEntity("Mesh Of", scene, ps.SurfaceEntity, "This entity or its parent", false);
				Entity of = ps.SurfaceEntity ? scene->GetEntityByUUID(ps.SurfaceEntity)
					: entity.HasComponent<MeshComponent>() ? entity : scene->GetParent(entity);
				if (!of || !of.HasComponent<MeshComponent>()) TextWrapped("No mesh to emit from: choose an entity with one.", TextVariant::Warning);
				VertexGroupField("Density Group", ps.DensityGroup, &ps.DensityInvert, of, "Vertex group: how many are born where. A skinned mesh emits from its rest pose, moved by the entity", entity);
				VertexGroupField("Size Group", ps.SizeGroup, nullptr, of, "Vertex group: scales the size at birth", entity, 1.0f);
				PropertySlider("Angle", ps.ConeAngle, 0.0f, 90.0f, "%.0f deg", "Spread around the normal of the surface (a skinned mesh emits from its rest pose)");
			}
			else if (ps.Shape == PSC::EmitterShape::Box) PropertyVec3("Size", ps.BoxSize, 0.05f);
			else if (ps.Shape != PSC::EmitterShape::Point) PropertyFloat("Radius", ps.ShapeRadius, 0.01f, 0.0f, 1000.0f);
			if (ps.Shape == PSC::EmitterShape::Cone) PropertySlider("Angle", ps.ConeAngle, 0.0f, 90.0f, "%.0f deg");
			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "Particles");
			ComponentDrawer::BeginIndent();
			PropertyRange("Lifetime", ps.Lifetime, 0.05f, "Min / max seconds");
			PropertyRange("Speed", ps.Speed, 0.05f, "Min / max initial speed");
			PropertyRange("Start Size", ps.StartSize, 0.01f, "Min / max size");
			PropertySlider("End Size", ps.EndSizeScale, 0.0f, 3.0f, "%.2fx", "Size multiplier at the end of the life");
			PropertyRange("Rotation", ps.StartRotation, 1.0f, "Min / max degrees they are born turned. 0 and 0: upright, for a texture with an up side");
			PropertyRange("Spin", ps.AngularSpeed, 1.0f, "Min / max degrees per second");
			PropertyRGBA("Start Color", ps.StartColor);
			PropertySlider("Middle At", ps.MidPoint, 0.0f, 0.95f, "%.2f", "Share of the life at which it has the middle color. 0: from the start color straight to the end one");
			if (ps.MidPoint > 0.0f) PropertyRGBA("Middle Color", ps.MidColor);
			PropertyRGBA("End Color", ps.EndColor);
			PropertyFloat("Intensity", ps.Intensity, 0.05f, 0.0f, 1000.0f, "Multiplies the colors. Above 1 they glow");
			PropertySlider("Fade In", ps.FadeIn, 0.0f, 1.0f, "%.2f", "Share of the life they take to appear");
			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "Forces");
			ComponentDrawer::BeginIndent();
			PropertyFloat("Gravity Scale", ps.GravityScale, 0.01f, -10.0f, 10.0f);
			PropertyFloat("Drag", ps.Drag, 0.01f, 0.0f, 20.0f);
			PropertyCheckbox("Collide With Ground", ps.CollideWithGround, "Simple simulation: bounce on a horizontal plane");
			if (ps.CollideWithGround) {
				PropertyFloat("Ground Height", ps.GroundHeight, 0.05f, -10000.0f, 10000.0f);
			}
			if (gpu) {
				PropertyCheckbox("Collide With Scene", ps.CollideWithScene, "Bounce on the surfaces of the scene. Without ray tracing hardware, or with the light probes off, only on those the camera sees");
				if (ps.CollideWithGround || ps.CollideWithScene) PropertySlider("Collision Radius", ps.CollisionRadius, 0.0f, 0.5f, "%.2f", "Of the size of the particle");
			}
			if (ps.CollideWithGround || (gpu && ps.CollideWithScene)) PropertySlider("Bounce", ps.Bounce, 0.0f, 1.0f);
			if (gpu) {
				PropertyFloat("Turbulence", ps.Turbulence, 0.02f, 0.0f, 100.0f, "Pushes them along a flow of swirls");
				if (ps.Turbulence > 0.0f) {
					PropertyFloat("Swirl Size", ps.TurbulenceSize, 0.02f, 0.01f, 1000.0f, "World units");
					PropertyFloat("Swirl Speed", ps.TurbulenceSpeed, 0.01f, 0.0f, 100.0f, "How fast the flow changes");
				}
				PropertyFloat("Carried By Gas", ps.GasPull, 0.05f, 0.0f, 100.0f, "How fast they take the speed of the gas domain they are in: embers in a fire");
				if (ps.WorldSpace) PropertySlider("Inherit Motion", ps.InheritVelocity, 0.0f, 1.0f, "%.2f", "Share of the motion of the emitter they are born with");
			}
			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "Render");
			ComponentDrawer::BeginIndent();
			static const char* modes[] = { "Billboard", "Mesh (.lumesh)", "Prefab (.luprefab)", "Volume (smoke, fire)" };
			int mode = static_cast<int>(ps.Mode);
			if (PropertyDropdown("Particle", mode, modes, 4, "What every particle is")) ps.Mode = static_cast<PSC::RenderMode>(mode);
			static const char* sims[] = { "Simple (CPU)", "Physics (Rigidbody)", "GPU (up to a million)" };
			int sim = static_cast<int>(ps.Simulation);
			if (PropertyDropdown("Simulation", sim, sims, 3, "GPU: sprites and models moved by the graphics card, lit and colliding with the scene. Physics spawns real Rigidbody entities (Play mode)")) ps.Simulation = static_cast<PSC::SimulationMode>(sim);
			if (ps.Mode == PSC::RenderMode::Billboard) {
				PropertyAssetPath("Texture", ps.TexturePath, { ".png", ".jpg", ".jpeg", ".tga" });
				PropertyCheckbox("Additive", ps.AdditiveBlend, "Additive blending (fire, sparks, magic)");
				if (gpu) {
					PropertyCheckbox("Lit", ps.Lit, "Takes the light and the shadows of the scene (smoke, dust, snow)");
					if (!ps.AdditiveBlend) PropertyCheckbox("Cast Shadow", ps.CastShadow, "They darken what is behind them from the sun, and each other (smoke, dust)");
					PropertyFloat("Softness", ps.Softness, 0.01f, 0.0f, 100.0f, "Distance to a surface at which it starts to fade: no hard line where it goes into it");
					PropertySlider("Break Up", ps.BreakUp, 0.0f, 1.0f, "%.2f", "Noise eats its edges, more as it ages (smoke, fire)");
					PropertyFloat("Stretch", ps.Stretch, 0.001f, 0.0f, 1.0f, "Seconds of its motion it is drawn along (sparks, rain). 0: a sprite that spins");
					if (!ps.TexturePath.empty()) {
						PropertyInt("Sheet Columns", ps.SheetColumns, 0.1f, 1, 64, "Frames of an animated texture, from its top left corner");
						PropertyInt("Sheet Rows", ps.SheetRows, 0.1f, 1, 64);
						if (ps.SheetColumns * ps.SheetRows > 1) {
							PropertyFloat("Times Played", ps.SheetCycles, 0.02f, 0.0f, 100.0f, "Over the life of the particle");
							PropertyCheckbox("Random Start", ps.SheetRandomStart, "Each particle starts at another frame");
						}
					}
				}
			}
			if (ps.Mode == PSC::RenderMode::Billboard) {
				PropertyFloat("Light", ps.LightIntensity, 0.02f, 0.0f, 1000.0f, "Light they give to the scene, in their color (sparks, embers, magic). 0: none");
				if (ps.LightIntensity > 0.0f) PropertyInt("Lights", ps.LightCount, 0.1f, 1, 64, "How many of them give it: they are spread over those alive");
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
