#include "stpch.h"
#include "Footsteps.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <utility>

namespace Lunex::Footsteps {

	namespace {
		std::string Lower(std::string s) {
			for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
			return s;
		}
	}

	bool Foot::Update(float height, float leg, float dt) {
		if (!m_Known) { m_Known = true; m_Ground = height; return false; }
		// The ground follows down at once and up slowly: a change of animation or a crouch settles in a while
		m_Ground = height < m_Ground ? height : std::min(height, m_Ground + leg * 0.05f * dt);
		const float lift = height - m_Ground;
		if (!m_Up) { m_Up = lift > leg * 0.07f; return false; }
		if (lift > leg * 0.03f) return false;
		m_Up = false;
		return true;
	}

	bool Stride::Update(float distance, float speed, float length) {
		if (speed < 0.15f) { m_Walked = std::min(m_Walked, length * 0.5f); return false; }   // standing: the next step is not at once
		m_Walked += distance;
		// `length` is the one of a walk (1.5 m/s)
		const float stride = std::max(length, 0.05f) * std::clamp(std::sqrt(speed / 1.5f), 0.6f, 2.5f);
		if (m_Walked < stride) return false;
		m_Walked = std::fmod(m_Walked, stride);
		return true;
	}

	float Loudness(float speed, float loud) {
		return 0.35f + 0.65f * std::clamp(speed / std::max(loud, 0.1f), 0.0f, 1.0f);
	}

	bool IsStepEvent(const std::string& name) {
		const std::string s = Lower(name);
		return s.find("step") != std::string::npos || s.find("foot") != std::string::npos;
	}

	const std::vector<std::string>& Surfaces() {
		static const std::vector<std::string> s_Names{ "Grass", "Dirt", "Sand", "Gravel", "Stone", "Concrete", "Wood", "Metal", "Tile", "Carpet", "Snow", "Mud", "Water", "Glass" };
		return s_Names;
	}

	std::string GuessSurface(const std::string& fileName) {
		const std::string s = Lower(fileName);
		for (const std::string& name : Surfaces()) if (s.find(Lower(name)) != std::string::npos) return name;
		static const std::pair<const char*, const char*> s_Others[] = {
			{ "leaves", "Grass" }, { "ground", "Dirt" }, { "earth", "Dirt" }, { "rock", "Stone" }, { "marble", "Tile" }, { "asphalt", "Concrete" }, { "cement", "Concrete" },
			{ "plank", "Wood" }, { "parquet", "Wood" }, { "grate", "Metal" }, { "steel", "Metal" }, { "iron", "Metal" }, { "rug", "Carpet" }, { "puddle", "Water" }, { "ice", "Snow" },
		};
		for (const auto& [word, name] : s_Others) if (s.find(word) != std::string::npos) return name;
		return {};
	}

}
