#pragma once

/**
 * @file Footsteps.h
 * @brief When a foot touches the ground and what it is made of, without the scene (FootstepSystem has that part)
 */

#include <string>
#include <vector>

namespace Lunex::Footsteps {

	// The switch the clips of a footstep sound are sorted by (AudioAsset::SwitchGroup)
	inline constexpr const char* kSwitch = "Surface";

	// What a walker takes its steps from
	enum class Source { Automatic = 0, AnimationEvents, Feet, Distance };

	// One foot seen from its height. It has to be lifted clearly before it can step again, so a foot that
	// trembles or slides does not sound
	class Foot {
	public:
		// True the moment it comes down. `leg`: length of the leg, which says how much is a step
		bool Update(float height, float leg, float dt);
		void Reset() { m_Known = m_Up = false; }

	private:
		float m_Ground = 0.0f;   // lowest it has been lately
		bool m_Known = false, m_Up = false;
	};

	// Steps by the distance walked: longer the faster it goes
	class Stride {
	public:
		bool Update(float distance, float speed, float length);
		void Reset() { m_Walked = 0.0f; }

	private:
		float m_Walked = 0.0f;
	};

	// Walking is quieter than running. `loud`: speed of the full volume
	float Loudness(float speed, float loud);
	// "footstep_l", "Step", "FootDown": an animation event that is a step
	bool IsStepEvent(const std::string& name);

	// The usual surfaces, for the lists of the editor (any other name works too)
	const std::vector<std::string>& Surfaces();
	// "step_wood_03.wav" -> "Wood". Empty: the name says nothing
	std::string GuessSurface(const std::string& fileName);

}
