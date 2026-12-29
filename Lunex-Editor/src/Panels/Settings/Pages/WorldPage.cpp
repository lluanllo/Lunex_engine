#include "stpch.h"
#include "WorldPage.h"

#include "Panels/ContentBrowser/ContentBrowserPayload.h"
#include "Panels/Settings/SettingsSection.h"
#include "Panels/World/CloudMapPanel.h"
#include "UI/LunexUI.h"
#include "UI/UIDragDrop.h"

#include "Renderer/Sky/Lightning.h"
#include "Renderer/SkyboxRenderer.h"
#include "Scene/Lighting/LightSystem.h"
#include "Project/Project.h"
#include "Scene/World/World.h"
#include "Assets/Materials/NodeTypes/WorldNodeTypes.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <initializer_list>

namespace Lunex {

	using namespace UI;

	namespace {
		// The inputs of a World node as properties; the ones a node feeds are edited in World Nodes
		class NodeFields {
		public:
			NodeFields(Graph::NodeGraph& graph, Graph::Node& node) : m_Graph(graph), m_Node(node) {}

			void Color(const char* name, const char* tooltip) {
				Graph::Pin* pin = Own(name);
				if (!pin) return;
				glm::vec3 value(pin->DefaultValue);
				if (PropertyColor(name, value, tooltip)) { pin->DefaultValue = glm::vec4(value, 1.0f); m_Graph.Touch(); }
			}
			void Number(const char* name, float speed, float min, float max, const char* tooltip) {
				Graph::Pin* pin = Own(name);
				if (!pin) return;
				float value = pin->DefaultValue.x;
				if (PropertyFloat(name, value, speed, min, max, tooltip)) { pin->DefaultValue = glm::vec4(value); m_Graph.Touch(); }
			}
			void Slider(const char* name, float min, float max, const char* format, const char* tooltip, const char* label = nullptr) {
				Graph::Pin* pin = Own(name);
				if (!pin) return;
				float value = pin->DefaultValue.x;
				if (PropertySlider(label ? label : name, value, min, max, format, tooltip)) { pin->DefaultValue = glm::vec4(value); m_Graph.Touch(); }
			}
			void Set(const char* name, float value) {
				if (Graph::Pin* pin = m_Node.FindInput(name)) { pin->DefaultValue = glm::vec4(value); m_Graph.Touch(); }
			}

		private:
			Graph::Pin* Own(const char* name) {
				Graph::Pin* pin = m_Node.FindInput(name);
				return pin && !m_Graph.GetSource(pin->PinID).first ? pin : nullptr;
			}
			Graph::NodeGraph& m_Graph;
			Graph::Node& m_Node;
		};

		std::string Clock(float hour) {
			const int minutes = static_cast<int>(DaySky::WrapHour(hour) * 60.0f + 0.5f) % 1440;
			char text[8];
			std::snprintf(text, sizeof(text), "%02d:%02d", minutes / 60, minutes % 60);
			return text;
		}

		// The whole day in one bar: the color of the sky at every hour, the path of the sun and where it is now.
		// Click or drag to go to an hour (Ctrl: every quarter of an hour)
		bool DayBar(const DaySkySettings& settings, float& hour) {
			const ImVec2 at = ImGui::GetCursorScreenPos();
			const ImVec2 size(std::max(ImGui::GetContentRegionAvail().x, 80.0f), 62.0f);
			ImGui::InvisibleButton("##DayBar", size);
			const bool held = ImGui::IsItemActive(), hovered = ImGui::IsItemHovered();
			bool changed = false;
			if (held) {
				float to = std::clamp((ImGui::GetMousePos().x - at.x) / size.x, 0.0f, 1.0f) * 24.0f;
				if (ImGui::GetIO().KeyCtrl) to = std::round(to * 4.0f) / 4.0f;
				to = std::min(to, 23.999f);
				changed = to != hour;
				hour = to;
			}
			ImDrawList* dl = ImGui::GetWindowDrawList();
			const ImVec2 end(at.x + size.x, at.y + size.y);
			auto sky = [&](float h, bool low) {
				const float up = DaySky::At(settings, h).Sun.y;
				const float day = glm::smoothstep(-0.05f, 0.35f, up), dusk = std::exp(-up * up / 0.018f);
				glm::vec3 c = glm::mix(glm::vec3(0.03f, 0.045f, 0.11f), low ? glm::vec3(0.62f, 0.78f, 0.93f) : glm::vec3(0.20f, 0.45f, 0.82f), day);
				c = glm::mix(c, low ? glm::vec3(0.98f, 0.55f, 0.22f) : glm::vec3(0.42f, 0.30f, 0.45f), dusk * (low ? 0.9f : 0.6f));
				return ImGui::ColorConvertFloat4ToU32(ImVec4(c.r, c.g, c.b, 1.0f));
			};
			auto x = [&](float h) { return at.x + h / 24.0f * size.x; };
			const float horizon = at.y + size.y * 0.66f;
			auto y = [&](float up) { return horizon - up * size.y * (up > 0.0f ? 0.54f : 0.26f); };
			constexpr int kSteps = 72;
			for (int i = 0; i < kSteps; i++) {
				const float a = 24.0f * i / kSteps, b = 24.0f * (i + 1) / kSteps;
				dl->AddRectFilledMultiColor(ImVec2(x(a), at.y), ImVec2(x(b) + 0.5f, end.y), sky(a, false), sky(b, false), sky(b, true), sky(a, true));
			}
			dl->AddRectFilled(ImVec2(at.x, horizon), end, IM_COL32(12, 14, 18, 110));
			dl->AddLine(ImVec2(at.x, horizon), ImVec2(end.x, horizon), IM_COL32(255, 255, 255, 90));
			ImVec2 path[kSteps + 1];
			for (int i = 0; i <= kSteps; i++) { const float h = 24.0f * i / kSteps; path[i] = ImVec2(x(h), y(DaySky::At(settings, h).Sun.y)); }
			dl->AddPolyline(path, kSteps + 1, IM_COL32(255, 235, 180, 170), 0, 1.5f);
			for (int h = 3; h < 24; h += 3) {
				dl->AddLine(ImVec2(x(static_cast<float>(h)), end.y - 5.0f), ImVec2(x(static_cast<float>(h)), end.y), IM_COL32(255, 255, 255, 140));
			}
			const float up = DaySky::At(settings, hour).Sun.y;
			const ImVec2 sun(std::clamp(x(hour), at.x + 7.0f, end.x - 7.0f), y(up));
			dl->AddLine(ImVec2(sun.x, at.y), ImVec2(sun.x, end.y), IM_COL32(255, 255, 255, held ? 200 : 110), 1.0f);
			if (up > 0.0f) dl->AddCircleFilled(sun, 11.0f, IM_COL32(255, 210, 90, 70), 24);
			dl->AddCircleFilled(sun, 7.0f, IM_COL32(20, 20, 24, 200), 24);
			dl->AddCircleFilled(sun, 5.5f, up > 0.0f ? IM_COL32(255, 222, 110, 255) : IM_COL32(190, 205, 240, 255), 24);
			const std::string text = Clock(hour);
			const ImVec2 t = ImGui::CalcTextSize(text.c_str());
			const float left = sun.x + 14.0f + t.x < end.x ? sun.x + 10.0f : sun.x - 10.0f - t.x;
			dl->AddRectFilled(ImVec2(left - 4.0f, at.y + 3.0f), ImVec2(left + t.x + 4.0f, at.y + 5.0f + t.y), IM_COL32(15, 15, 18, 190), 3.0f);
			dl->AddText(ImVec2(left, at.y + 4.0f), IM_COL32(255, 255, 255, 255), text.c_str());
			dl->AddRect(at, end, hovered || held ? UI::Colors::Primary().ToImU32() : UI::Colors::BorderLight().ToImU32(), 3.0f);
			if (hovered && !held) ImGui::SetTooltip("Drag to change the hour. In the viewport: hold Ctrl+L and move the mouse");
			ImGui::Dummy(ImVec2(0.0f, 2.0f));
			return changed;
		}

		// A row of buttons that set values at once; the one pressed, or -1
		int Choices(const char* id, std::initializer_list<const char*> names) {
			ImGui::PushID(id);
			const float gap = ImGui::GetStyle().ItemSpacing.x * 0.5f;
			const float width = (ImGui::GetContentRegionAvail().x - gap * static_cast<float>(names.size() - 1)) / static_cast<float>(names.size());
			int pressed = -1, i = 0;
			for (const char* name : names) {
				if (i > 0) ImGui::SameLine(0.0f, gap);
				if (Button(name, ButtonVariant::Default, ButtonSize::Small, Size(width, 0))) pressed = i;
				i++;
			}
			ImGui::PopID();
			return pressed;
		}
	}

	void WorldPage::Draw(const SettingsContext& context) {
		DrawSurface(context);
		DrawDaySky();
		DrawClouds();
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
		const bool daySky = world.FindDaySky() != nullptr;
		const bool fromOtherNode = source && !environment && !daySky && source->TypeName != WorldNodes::RGB;
		static const std::vector<std::string> modes = { "Color", "Environment Texture", "Day and Night Sky" };
		int mode = environment ? 1 : daySky ? 2 : 0;
		if (!fromOtherNode && PropertyDropdown("Color Source", mode, modes, "What gives the world its color")) {
			world.SetDaySkyEnabled(mode == 2);
			if (mode == 1) world.SetHDRI("");
			else world.ClearHDRI();
			return false;
		}

		if (environment) {
			if (!DrawEnvironment(graph, *environment)) return false;
		}
		else if (daySky) {
			TextWrapped("The hour, the sun, the moon and the stars are below.", TextVariant::Muted);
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

	void WorldPage::DrawDaySky() {
		World& world = World::Get();
		Graph::Node* sky = world.FindDaySky();
		if (!sky || !Settings::BeginSection("Day and Night")) return;
		Graph::NodeGraph& graph = *world.GetGraph();
		NodeFields fields(graph, *sky);
		const bool byLight = sky->Properties[WorldNodes::SunFromProperty] == WorldNodes::SunFromLight;

		if (!byLight) {
			const Graph::Pin* time = sky->FindInput("Time");
			const DaySkySettings settings = world.EvaluateDaySky().value_or(DaySkySettings{});
			if (float hour = DaySky::WrapHour(time->DefaultValue.x); DayBar(settings, hour)) fields.Set("Time", hour);
			float sunrise = 6.0f, sunset = 18.0f;
			bool up = false;
			const bool sets = DaySky::SunriseSunset(settings, sunrise, sunset, up);
			switch (Choices("Hours", { "Dawn", "Noon", "Sunset", "Night" })) {
				case 0: fields.Set("Time", DaySky::WrapHour(sunrise + 0.35f)); break;
				case 1: fields.Set("Time", 12.0f); break;
				case 2: fields.Set("Time", DaySky::WrapHour(sunset - 0.35f)); break;
				case 3: fields.Set("Time", 0.0f); break;
				default: break;
			}
			if (sets) Text("  Sunrise %s, sunset %s", Clock(sunrise).c_str(), Clock(sunset).c_str());
			else TextColored(Colors::Warning(), up ? "The sun does not set that day" : "The sun does not rise that day");
			if (const float now = world.GetTimeOfDay(); std::abs(now - DaySky::WrapHour(time->DefaultValue.x)) > 0.01f)
				Text("  The game is at %s", Clock(now).c_str());
			fields.Number("Day Length", 0.1f, 0.0f, 1440.0f, "Minutes a whole day lasts while the game runs. 0: the time stands still");
			AddSpacing(SpacingValues::XS);
		}
		static const std::vector<std::string> sources = { WorldNodes::SunFromTime, WorldNodes::SunFromLight };
		int source = byLight ? 1 : 0;
		if (PropertyDropdown("Sun From", source, sources, "Time of Day: the hour moves the sun. Sun Light: the sun is where the directional light of the scene points from")) {
			sky->Properties[WorldNodes::SunFromProperty] = sources[source];
			graph.Touch();
		}
		bool lights = sky->Properties[WorldNodes::LightsSceneProperty] == "1";
		if (PropertyCheckbox("Light the Scene", lights, "The sun light of the scene goes with this sky: where it is, its color and its strength; at night it is the moon")) {
			sky->Properties[WorldNodes::LightsSceneProperty] = lights ? "1" : "0";
			graph.Touch();
		}
		if (lights && !LightSystem::Get().HasDirectionalLight())
			TextColored(Colors::Warning(), "No directional light in the scene to be the sun: + Create > Light > Directional");

		if (!byLight) fields.Number("Sun Intensity", 0.05f, 0.0f, 50.0f, "Strength of the sun before the air takes some of it");
		fields.Slider("Sun Size", 0.1f, 10.0f, "%.2f deg", "How big the sun is seen (the real one: 0.55)");
		AddSpacing(SpacingValues::XS);
		fields.Slider("Latitude", -90.0f, 90.0f, "%.0f deg", "0 the equator, 90 the north pole: how high the sun climbs and how long the days are");
		fields.Slider("Day of Year", 1.0f, 365.0f, "%.0f", "172: the longest day in the north; 355: the shortest");
		fields.Slider("North", -180.0f, 180.0f, "%.0f deg", "Turns the compass (0: north is -Z, the sun rises at +X)");
		AddSpacing(SpacingValues::XS);
		fields.Slider("Air", 0.0f, 5.0f, "%.2f", "How much air: more makes a redder sunset and a whiter day");
		fields.Slider("Dust", 0.0f, 10.0f, "%.2f", "Haze around the sun and at the horizon");
		fields.Slider("Ozone", 0.0f, 5.0f, "%.2f", "Keeps the sky blue when the sun is low");
		fields.Color("Ground", "Color of the land under the horizon");
		AddSpacing(SpacingValues::XS);
		fields.Slider("Moon Phase", 0.0f, 1.0f, "%.2f", "0 new, 0.25 first quarter, 0.5 full, 0.75 last quarter");
		fields.Slider("Moon Light", 0.0f, 2.0f, "%.2f", "How much the full moon lights the scene");
		fields.Slider("Moon Size", 0.1f, 10.0f, "%.2f deg", "How big the moon is seen (the real one: 0.5)");
		fields.Slider("Stars", 0.0f, 5.0f, "%.2f", "Brightness of the stars");
		fields.Slider("Star Amount", 0.0f, 1.0f, "%.2f", "How many stars");
		fields.Slider("Milky Way", 0.0f, 5.0f, "%.2f", "Brightness of the Milky Way");
		fields.Slider("Night Light", 0.0f, 10.0f, "%.2f", "How bright the darkest night is");
		Settings::EndSection();
	}

	void WorldPage::DrawClouds() {
		if (!Settings::BeginSection("Clouds")) return;
		World& world = World::Get();
		Graph::Node* clouds = world.FindClouds();
		bool enabled = clouds != nullptr;
		if (PropertyCheckbox("Volumetric Clouds", enabled, "A layer of clouds over the world, with volume and shadow (Vulkan)")) {
			world.SetCloudsEnabled(enabled);
			Settings::EndSection();
			return;
		}
		if (!clouds) { Settings::EndSection(); return; }

		NodeFields fields(*world.GetGraph(), *clouds);
		// coverage, type, density, cirrus, altitude, thickness, absorption, lightning
		static constexpr float kWeathers[4][8] = { { 0.25f, 0.8f, 1.0f, 0.4f, 1500.0f, 1800.0f, 0.2f, 0.0f }, { 0.45f, 0.6f, 1.0f, 0.3f, 1500.0f, 2500.0f, 0.35f, 0.0f },
			{ 0.95f, 0.15f, 1.0f, 0.0f, 900.0f, 1200.0f, 0.5f, 0.0f }, { 0.8f, 1.0f, 2.0f, 0.2f, 700.0f, 6000.0f, 0.9f, 12.0f } };
		if (const int weather = Choices("Weather", { "Fair", "Cloudy", "Overcast", "Storm" }); weather >= 0) {
			static constexpr const char* kNames[8] = { "Coverage", "Cloud Type", "Density", "Cirrus", "Altitude", "Thickness", "Absorption", "Lightning" };
			for (int i = 0; i < 8; i++) fields.Set(kNames[i], kWeathers[weather][i]);
		}
		fields.Slider("Coverage", 0.0f, 1.0f, "%.2f", "How much of the sky they cover");
		fields.Slider("Cloud Type", 0.0f, 1.0f, "%.2f", "0 a flat layer (stratus), 1 tall towers (cumulus)");
		fields.Slider("Density", 0.0f, 5.0f, "%.2f", "How thick they are to the light: dark bases");
		fields.Slider("Cirrus", 0.0f, 1.0f, "%.2f", "Thin veils of ice high above");
		fields.Slider("Detail", 0.0f, 1.0f, "%.2f", "How torn their edges are");
		AddSpacing(SpacingValues::XS);
		fields.Number("Altitude", 10.0f, 50.0f, 20000.0f, "Meters from the ground to their base");
		fields.Number("Thickness", 10.0f, 100.0f, 20000.0f, "Meters from their base to the highest tops");
		fields.Number("Shape Scale", 0.1f, 0.5f, 100.0f, "Size of a cloud (kilometers)");
		fields.Number("Weather Scale", 0.5f, 1.0f, 500.0f, "Size of the clear and the cloudy zones (kilometers)");
		AddSpacing(SpacingValues::XS);
		fields.Number("Wind X", 0.5f, -200.0f, 200.0f, "Meters per second, while the game runs");
		fields.Number("Wind Z", 0.5f, -200.0f, 200.0f, "Meters per second, while the game runs");
		AddSpacing(SpacingValues::XS);
		fields.Color("Color", "Color of the clouds");
		fields.Slider("Absorption", 0.0f, 1.0f, "%.2f", "Light lost inside them: 0 white all through, 1 dark hearts and bases");
		fields.Color("Absorption Color", "Of the light that is left after crossing them");
		fields.Slider("Variation", 0.0f, 1.0f, "%.2f", "How much tone and thickness change from one cloud to another");
		fields.Slider("Shadow", 0.0f, 1.0f, "%.2f", "How dark their shadow on the ground is");
		fields.Number("Haze", 1.0f, 1.0f, 500.0f, "Kilometers at which they fade into the sky");
		fields.Number("Ground Height", 1.0f, -10000.0f, 10000.0f, "Height of the land the altitude is measured from");
		fields.Slider("Seed", 0.0f, 100.0f, "%.0f", "Another sky with the same weather");
		AddSpacing(SpacingValues::XS);
		DrawCloudMap();
		AddSpacing(SpacingValues::XS);
		fields.Slider("Lightning", 0.0f, Lightning::kMostPerMinute, "%.0f /min", "Strikes per minute while the game runs, inside the clouds and down to the ground");
		fields.Slider("Lightning Power", 0.0f, 5.0f, "%.2f", "How bright they are, and how much they light the scene");
		fields.Slider("Thunder", 0.0f, 2.0f, "%.2f", "How loud it is. It comes as late as the lightning is far");
		if (Button("Strike One", ButtonVariant::Default, ButtonSize::Medium, Size(-1, 0))) {
			const WorldLightning::State& seen = WorldLightning::Get();
			const glm::vec2 ahead(seen.Ahead.x, seen.Ahead.z);
			const glm::vec2 way = glm::length(ahead) > 1e-3f ? glm::normalize(ahead) : glm::vec2(0.0f, -1.0f);
			WorldLightning::Strike({ seen.Eye.x + way.x * 1800.0f, WorldClouds::Get().Params.Ground, seen.Eye.z + way.y * 1800.0f });
		}
		if (ImGui::IsItemHovered()) ImGui::SetTooltip("A lightning in front of the camera, to see it without playing");
		Settings::EndSection();
	}

	void WorldPage::DrawCloudMap() {
		World& world = World::Get();
		const std::string path = world.GetCloudMapPath();
		const float gap = ImGui::GetStyle().ItemSpacing.x, whole = ImGui::GetContentRegionAvail().x;
		if (Button(path.empty() ? "Paint Where They Are" : "Paint Cloud Map", ButtonVariant::Default, ButtonSize::Medium, Size(path.empty() ? whole : (whole - gap) * 0.7f, 0)))
			CloudMapPanel::Open();
		if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", path.empty() ? "A map of the world seen from above, to say where there are clouds and how tall.\nAn image can be dropped here too (white: many and tall, black: none)" : path.c_str());
		if (ImGui::BeginDragDropTarget()) {
			if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("CONTENT_BROWSER_ITEM")) {
				const auto* data = static_cast<const ContentBrowserPayload*>(payload->Data);
				std::string extension = data->Extension;
				std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
				for (const char* image : { ".png", ".jpg", ".jpeg", ".tga", ".bmp" })
					if (!data->IsDirectory && extension == image) world.SetCloudMapPath(Project::StoredAssetPath(data->FilePath));
			}
			ImGui::EndDragDropTarget();
		}
		if (path.empty()) return;
		ImGui::SameLine();
		if (Button("Remove", ButtonVariant::Default, ButtonSize::Medium, Size((whole - gap) * 0.3f, 0))) world.SetCloudMapPath("");
		if (ImGui::IsItemHovered()) ImGui::SetTooltip("The clouds follow the settings again. The image stays in the project");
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
		NodeFields fields(graph, *volume);
		fields.Color("Color", "Color of the light the fog scatters");
		fields.Number("Density", 0.001f, 0.0f, 1.0f, "How thick the fog is (per unit of distance)");
		fields.Number("Anisotropy", 0.01f, -0.95f, 0.95f, "Positive: bright halo looking toward the lights. Negative: light thrown back");
		fields.Color("Absorption", "Light the fog swallows (darker fog, like smoke)");
		AddSpacing(SpacingValues::XS);
		fields.Color("Emission", "Color of the light the fog gives off by itself");
		fields.Number("Emission Strength", 0.01f, 0.0f, 10.0f, "Glow of the fog");
		AddSpacing(SpacingValues::XS);
		fields.Number("Height", 0.1f, -1000.0f, 1000.0f, "Below this height the fog has its full density");
		fields.Number("Falloff", 0.005f, 0.0f, 5.0f, "How fast it thins above the height (0: the same everywhere)");
		fields.Number("Distance", 1.0f, 1.0f, 100000.0f, "How far the fog reaches in front of the sky");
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
