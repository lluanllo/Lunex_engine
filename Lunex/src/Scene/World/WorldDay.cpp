#include "stpch.h"
#include "World.h"
#include "WorldInputs.h"
#include "Renderer/Sky/Lightning.h"

#include <algorithm>
#include <cmath>

// The Day Night Sky and the Volumetric Clouds of the World

namespace Lunex {

	using Graph::Node;
	using namespace WorldInputs;

	// ------------------------------------------------------------------------
	// Day and night
	// ------------------------------------------------------------------------

	Graph::Node* World::FindDaySky() {
		Node* background = FindBackground();
		if (!background || background->TypeName != WorldNodes::Background) return nullptr;
		const Node* source = m_Graph->GetSource(background->FindInput("Color")->PinID).first;
		return source && source->TypeName == WorldNodes::DaySky ? m_Graph->FindNode(source->NodeID) : nullptr;
	}

	void World::SetDaySkyEnabled(bool enabled) {
		Node* existing = FindDaySky();
		if (enabled == (existing != nullptr)) return;
		if (existing) {
			m_Graph->RemoveNode(existing->NodeID);
			m_Graph->Touch();
			return;
		}
		ClearHDRI();
		Node* background = EnsureBackground();
		const Graph::ID backgroundID = background->NodeID;
		const glm::vec2 at = background->Position - glm::vec2(300.0f, 0.0f);
		// Another one that feeds something else, or nothing: there can only be one
		Node* sky = m_Graph->FindNodeByType(WorldNodes::DaySky);
		if (!sky) sky = m_Graph->AddNode(WorldNodes::DaySky, at);
		m_Graph->Connect(sky->FindOutput("Color")->PinID, m_Graph->FindNode(backgroundID)->FindInput("Color")->PinID);
		m_Graph->Touch();
	}

	std::optional<DaySkySettings> World::EvaluateDaySky() const {
		const Node* n = FindDaySky();
		if (!n) return std::nullopt;
		DaySkySettings s;
		s.DayOfYear = FloatOf(*n, "Day of Year", s.DayOfYear);
		s.Latitude = FloatOf(*n, "Latitude", s.Latitude);
		s.North = FloatOf(*n, "North", s.North);
		s.SunIntensity = std::max(FloatOf(*n, "Sun Intensity", s.SunIntensity), 0.0f);
		s.SunSize = FloatOf(*n, "Sun Size", s.SunSize);
		s.Air = glm::max(glm::vec3(FloatOf(*n, "Air", 1.0f), FloatOf(*n, "Dust", 1.0f), FloatOf(*n, "Ozone", 1.0f)), glm::vec3(0.0f));
		s.Ground = ColorOf(*m_Graph, *n, "Ground", s.Ground);
		s.MoonPhase = FloatOf(*n, "Moon Phase", s.MoonPhase);
		s.MoonLight = std::max(FloatOf(*n, "Moon Light", s.MoonLight), 0.0f);
		s.MoonSize = FloatOf(*n, "Moon Size", s.MoonSize);
		s.Stars = std::max(FloatOf(*n, "Stars", s.Stars), 0.0f);
		s.StarAmount = FloatOf(*n, "Star Amount", s.StarAmount);
		s.MilkyWay = std::max(FloatOf(*n, "Milky Way", s.MilkyWay), 0.0f);
		s.NightLight = std::max(FloatOf(*n, "Night Light", s.NightLight), 0.0f);
		return s;
	}

	float World::GetTimeOfDay() const {
		const Node* n = FindDaySky();
		return DaySky::WrapHour((n ? FloatOf(*n, "Time", 10.0f) : 10.0f) + m_HoursPassed);
	}

	void World::SetTimeOfDay(float hour) {
		const Node* n = FindDaySky();
		m_HoursPassed = hour - (n ? FloatOf(*n, "Time", 10.0f) : 10.0f);
	}

	float World::GetDayLength() const {
		if (m_DayLength) return *m_DayLength;
		const Node* n = FindDaySky();
		return n ? std::max(FloatOf(*n, "Day Length", 0.0f), 0.0f) : 0.0f;
	}

	void World::SetDayLength(float minutes) { m_DayLength = std::max(minutes, 0.0f); }

	void World::ResetTime() {
		m_HoursPassed = 0.0f;
		m_DayLength.reset();
		WorldClouds::Get().Drift = glm::vec2(0.0f);
		WorldLightning::Reset();
	}

	void World::Advance(float seconds) {
		if (const float minutes = GetDayLength(); minutes > 0.0f)
			m_HoursPassed = std::fmod(m_HoursPassed + seconds * 24.0f / (minutes * 60.0f), 24.0f);
		WorldLightning::Advance(seconds);
		WorldClouds::State& clouds = WorldClouds::Get();
		if (!clouds.Enabled) return;
		clouds.Drift += clouds.Params.Wind * seconds;
		// Wrapped far away (keeping the sign, so a wind blowing backwards does not jump at the start)
		clouds.Drift -= glm::trunc(clouds.Drift / 1048576.0f) * 1048576.0f;
	}

	const Graph::NodeGraph& World::SolveDaySky() {
		const std::optional<DaySkySettings> settings = EvaluateDaySky();
		DaySkyFrame frame;
		if (!settings) {
			m_Solved.reset();
			WorldDaySky::Set(frame);
			return *m_Graph;
		}
		const Node* node = FindDaySky();
		const auto property = [&](const char* key) { auto it = node->Properties.find(key); return it != node->Properties.end() ? it->second : std::string(); };
		frame.Active = true;
		frame.Settings = *settings;
		frame.FollowsLight = property(WorldNodes::SunFromProperty) == WorldNodes::SunFromLight;
		frame.LightsScene = property(WorldNodes::LightsSceneProperty) == "1";
		frame.State = frame.FollowsLight ? DaySky::WithSun(*settings, WorldDaySky::SceneSun()) : DaySky::At(*settings, GetTimeOfDay());
		WorldDaySky::Set(frame);

		// The graph of the scene is not touched by the hour: a copy gets the sun and the moon
		if (!m_Solved || m_SolvedVersion != m_Graph->GetVersion()) {
			m_Solved = std::make_unique<Graph::NodeGraph>(*m_Graph);
			m_SolvedVersion = m_Graph->GetVersion();
		}
		if (Node* solved = m_Solved->FindNodeByType(WorldNodes::DaySky)) {
			const float lit = 0.5f * (1.0f - glm::dot(frame.State.Sun, frame.State.Moon));
			solved->FindInput(WorldNodes::SunInput)->DefaultValue = glm::vec4(frame.State.Sun, settings->SunIntensity);
			solved->FindInput(WorldNodes::MoonInput)->DefaultValue = glm::vec4(frame.State.Moon,
				settings->MoonLight * lit * glm::smoothstep(-0.05f, 0.1f, frame.State.Moon.y) * DaySky::Darkness(frame.State.Sun));
			m_Solved->Touch();
		}
		return *m_Solved;
	}

	// ------------------------------------------------------------------------
	// Clouds
	// ------------------------------------------------------------------------

	Graph::Node* World::FindClouds() { return FindInto("Clouds", WorldNodes::Clouds); }

	void World::SetCloudsEnabled(bool enabled) { SetInto("Clouds", WorldNodes::Clouds, "Clouds", enabled, 480.0f); }

	std::optional<CloudParams> World::EvaluateClouds() const {
		const Node* n = const_cast<World&>(*this).FindClouds();
		if (!n) return std::nullopt;
		CloudParams c;
		c.Coverage = FloatOf(*n, "Coverage", c.Coverage);
		c.Type = FloatOf(*n, "Cloud Type", c.Type);
		c.Density = FloatOf(*n, "Density", c.Density);
		c.Cirrus = FloatOf(*n, "Cirrus", c.Cirrus);
		c.Altitude = FloatOf(*n, "Altitude", c.Altitude);
		c.Thickness = FloatOf(*n, "Thickness", c.Thickness);
		c.ShapeScale = FloatOf(*n, "Shape Scale", c.ShapeScale);
		c.WeatherScale = FloatOf(*n, "Weather Scale", c.WeatherScale);
		c.Detail = FloatOf(*n, "Detail", c.Detail);
		c.Wind = { FloatOf(*n, "Wind X", c.Wind.x), FloatOf(*n, "Wind Z", c.Wind.y) };
		c.Color = ColorOf(*m_Graph, *n, "Color", c.Color);
		c.Absorption = FloatOf(*n, "Absorption", c.Absorption);
		c.AbsorptionColor = ColorOf(*m_Graph, *n, "Absorption Color", c.AbsorptionColor);
		c.Variation = FloatOf(*n, "Variation", c.Variation);
		c.Shadow = FloatOf(*n, "Shadow", c.Shadow);
		c.Haze = FloatOf(*n, "Haze", c.Haze);
		c.Ground = FloatOf(*n, "Ground Height", c.Ground);
		c.Seed = static_cast<int>(FloatOf(*n, "Seed", 0.0f));
		c.Lightning = FloatOf(*n, "Lightning", c.Lightning);
		c.LightningPower = FloatOf(*n, "Lightning Power", c.LightningPower);
		c.Thunder = FloatOf(*n, "Thunder", c.Thunder);
		c.MapSize = FloatOf(*n, "Map Size", c.MapSize);
		c.MapCenter = { FloatOf(*n, "Map X", c.MapCenter.x), FloatOf(*n, "Map Z", c.MapCenter.y) };
		return c;
	}

	void World::SetStarterSky() {
		Reset();
		m_Enabled = true;
		ResetTime();
		SetDaySkyEnabled(true);
		SetCloudsEnabled(true);
	}

}
