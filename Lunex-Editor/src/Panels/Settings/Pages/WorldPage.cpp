#include "stpch.h"
#include "WorldPage.h"

#include "Panels/Settings/SettingsSection.h"
#include "UI/LunexUI.h"
#include "UI/UIDragDrop.h"

#include "Renderer/SkyboxRenderer.h"
#include "Scene/Lighting/LightSystem.h"
#include "Scene/World/World.h"
#include "Assets/Materials/NodeTypes/WorldNodeTypes.h"

#include <filesystem>

namespace Lunex {

	using namespace UI;

	void WorldPage::Draw(const SettingsContext& context) {
		DrawSurface(context);
		DrawVolume();
		DrawSunLink();
	}

	void WorldPage::DrawSurface(const SettingsContext& context) {
		if (!Settings::BeginSection("Surface")) return;
		World& world = World::Get();

		bool enabled = world.IsEnabled();
		if (PropertyCheckbox("Show Sky", enabled, "Draw the world behind the scene (its light stays)"))
			world.SetEnabled(enabled);

		Graph::NodeGraph& graph = *world.GetGraph();
		Graph::Node* background = world.FindBackground();
		if (!background || background->TypeName != WorldNodes::Background) {
			TextWrapped("No Background feeds the Surface of the World Output: the world is black.", TextVariant::Muted);
			if (Button("Use a Background")) world.Reset();
		}
		else {
			DrawBackground(graph, *background);
		}

		AddSpacing(SpacingValues::SM);
		if (context.OnOpenWorldNodes && Button("Open World Nodes", ButtonVariant::Default, ButtonSize::Medium, Size(-1, 0)))
			context.OnOpenWorldNodes();
		Settings::EndSection();
	}

	bool WorldPage::DrawBackground(Graph::NodeGraph& graph, Graph::Node& background) {
		World& world = World::Get();
		Graph::Pin* color = background.FindInput("Color");
		Graph::Pin* strength = background.FindInput("Strength");
		if (!color || !strength) return true;

		// Color: a plain color, an RGB node or an environment texture (Blender's "Color" socket menu)
		Graph::Node* environment = world.FindEnvironmentTexture();
		const Graph::Node* source = graph.GetSource(color->PinID).first;
		const bool fromOtherNode = source && !environment && source->TypeName != WorldNodes::RGB;
		static const std::vector<std::string> modes = { "Color", "Environment Texture" };
		int mode = environment ? 1 : 0;
		if (!fromOtherNode && PropertyDropdown("Color Source", mode, modes, "What gives the world its color")) {
			if (mode == 1) world.SetHDRI("");
			else world.ClearHDRI();
			return false;
		}

		if (environment) {
			if (!DrawEnvironment(graph, *environment)) return false;
		}
		else if (fromOtherNode) {
			TextWrapped(("Color comes from the node " + source->TypeName + " (World Nodes).").c_str(), TextVariant::Muted);
		}
		else {
			Graph::Node* rgb = source ? graph.FindNode(source->NodeID) : nullptr;
			glm::vec4& value = rgb ? rgb->Value : color->DefaultValue;
			glm::vec3 rgbValue(value);
			if (PropertyColor("Color", rgbValue, rgb ? "From the RGB node" : "Color of the sky")) {
				value = glm::vec4(rgbValue, 1.0f);
				graph.Touch();
			}
		}

		float strengthValue = strength->DefaultValue.x;
		if (PropertyFloat("Strength", strengthValue, 0.01f, 0.0f, 10.0f, "Brightness of the world and of the light it gives")) {
			strength->DefaultValue = glm::vec4(strengthValue);
			graph.Touch();
		}
		return true;
	}

	bool WorldPage::DrawEnvironment(Graph::NodeGraph& graph, Graph::Node& environment) {
		World& world = World::Get();
		const std::string& image = environment.Properties[WorldNodes::ImageProperty];
		const std::string label = image.empty() ? std::string("Drop an HDRI here (.hdr, .exr)")
			: std::filesystem::path(image).filename().string();
		const DropZoneResult drop = HDRIDropZone("##WorldHDRI", label);
		if (ImGui::IsItemHovered() && !image.empty()) ImGui::SetTooltip("%s", image.c_str());
		if (drop.wasDropped) {
			world.SetHDRI(drop.droppedPath);
			return false;
		}
		if (!image.empty() && !SkyboxRenderer::HasEnvironmentLoaded())
			TextColored(Colors::Warning(), "The image could not be loaded");

		if (SkyboxRenderer::IsSyncWithSunLight()) {
			float rotation = SkyboxRenderer::GetCalculatedSkyboxRotation();
			BeginDisabled(true);
			PropertyFloat("Rotation (Sun)", rotation, 1.0f, -180.0f, 180.0f);
			EndDisabled();
			if (IsItemHovered())
				SetTooltip("The sun light turns the sky.\nDisable 'Link to Skybox' on the light to turn it by hand.");
		}
		else {
			float rotation = WorldNodes::GetFloat(environment, WorldNodes::RotationProperty);
			if (PropertyFloat("Rotation", rotation, 1.0f, -180.0f, 180.0f, "Turn of the sky around the up axis (degrees)")) {
				WorldNodes::SetFloat(environment, WorldNodes::RotationProperty, rotation);
				graph.Touch();
			}
		}

		float blur = WorldNodes::GetFloat(environment, WorldNodes::BlurProperty);
		if (PropertySlider("Blur", blur, 0.0f, 1.0f, "%.2f", "Blur of the sky seen behind the scene")) {
			WorldNodes::SetFloat(environment, WorldNodes::BlurProperty, blur);
			graph.Touch();
		}
		if (Graph::Pin* tint = environment.FindInput("Tint"); tint && !graph.GetSource(tint->PinID).first) {
			glm::vec3 tintValue(tint->DefaultValue);
			if (PropertyColor("Tint", tintValue, "Multiplies the colors of the image")) {
				tint->DefaultValue = glm::vec4(tintValue, 1.0f);
				graph.Touch();
			}
		}
		return true;
	}

	void WorldPage::DrawVolume() {
		if (!Settings::BeginSection("Volume", false)) return;
		World& world = World::Get();
		Graph::Node* volume = world.FindVolume();
		bool enabled = volume != nullptr;
		if (PropertyCheckbox("Fog", enabled, "A World Volume into the Volume of the World Output: the air scatters and absorbs light")) {
			world.SetVolumeEnabled(enabled);
			Settings::EndSection();
			return;
		}
		if (!volume) {
			TextWrapped("Clear air. The fog lights up with the sun, the lights and the sky (raster and path tracer).", TextVariant::Muted);
			Settings::EndSection();
			return;
		}

		Graph::NodeGraph& graph = *world.GetGraph();
		// Inputs of the World Volume node; the ones a node feeds are edited in World Nodes
		auto color = [&](const char* name, const char* tooltip) {
			Graph::Pin* pin = volume->FindInput(name);
			if (!pin || graph.GetSource(pin->PinID).first) return;
			glm::vec3 value(pin->DefaultValue);
			if (PropertyColor(name, value, tooltip)) { pin->DefaultValue = glm::vec4(value, 1.0f); graph.Touch(); }
		};
		auto number = [&](const char* name, float speed, float min, float max, const char* tooltip) {
			Graph::Pin* pin = volume->FindInput(name);
			if (!pin || graph.GetSource(pin->PinID).first) return;
			float value = pin->DefaultValue.x;
			if (PropertyFloat(name, value, speed, min, max, tooltip)) { pin->DefaultValue = glm::vec4(value); graph.Touch(); }
		};
		color("Color", "Color of the light the fog scatters");
		number("Density", 0.001f, 0.0f, 1.0f, "How thick the fog is (per unit of distance)");
		number("Anisotropy", 0.01f, -0.95f, 0.95f, "Positive: bright halo looking toward the lights. Negative: light thrown back");
		color("Absorption", "Light the fog swallows (darker fog, like smoke)");
		AddSpacing(SpacingValues::XS);
		color("Emission", "Color of the light the fog gives off by itself");
		number("Emission Strength", 0.01f, 0.0f, 10.0f, "Glow of the fog");
		AddSpacing(SpacingValues::XS);
		number("Height", 0.1f, -1000.0f, 1000.0f, "Below this height the fog has its full density");
		number("Falloff", 0.005f, 0.0f, 5.0f, "How fast it thins above the height (0: the same everywhere)");
		number("Distance", 1.0f, 1.0f, 100000.0f, "How far the fog reaches in front of the sky");
		Settings::EndSection();
	}

	void WorldPage::DrawSunLink() {
		if (!Settings::BeginSection("Sun Light", false)) return;
		if (LightSystem::Get().HasSunLight()) {
			TextColored(Colors::Success(), "Sun light in the scene");
			Text("  Elevation: %.1f deg", SkyboxRenderer::GetSunElevation());
			Text("  Azimuth: %.1f deg", SkyboxRenderer::GetSunAzimuth());
			if (SkyboxRenderer::IsSyncWithSunLight())
				Text("  Sky rotation: %.1f deg (linked)", SkyboxRenderer::GetCalculatedSkyboxRotation());
			AddSpacing(SpacingValues::XS);
			TextWrapped("The Directional Light's 'Link to Skybox' turns the sky with the sun.", TextVariant::Muted);
		}
		else {
			TextColored(Colors::Warning(), "No sun light in the scene");
			TextWrapped("Add a Directional Light and enable 'Is Sun Light' to turn the sky with it.", TextVariant::Muted);
		}
		Settings::EndSection();
	}

}
