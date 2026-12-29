#pragma once

/**
 * @file NetReplication.h
 * @brief What of an entity travels with its state besides where it is: properties, its animator, whether it
 * is seen, what broke of it, and the sky of the scene. Each one is a slot of its state (NetState.h).
 *
 * The machine that decides about the object fills its slots every tick; only the ones that change are sent.
 * The others apply them at the same moment of the past at which they show where the object is, so a hand
 * lights up when it reaches the switch and not before.
 */

#include "NetBuffer.h"
#include "NetState.h"
#include "Scene/Entity.h"

#include <cstdint>
#include <deque>
#include <map>
#include <string>
#include <vector>

namespace Lunex {
	class Scene;
	struct TerrainComponent;
}

namespace Lunex::NetReplication {

	using Slots = std::map<uint8_t, Net::Blob>;

	// Numbers of the slots. Properties and parameters by their place in the list, the same on every machine
	inline constexpr uint8_t kProperties = 0, kMostProperties = 64;
	inline constexpr uint8_t kParameters = 64, kMostParameters = 120;
	inline constexpr uint8_t kTriggers = 192, kMontage = 193, kClip = 194, kHidden = 195, kHit = 199, kCuts = 200, kMostCuts = 40;
	// Of the scene (the object number 0)
	inline constexpr uint8_t kTime = 0, kClouds = 1, kFog = 2, kStorm = 3;

	// The values of one slot as they arrived, until it is their moment
	struct Track {
		struct Key { double Time; Net::Blob Value; };
		std::deque<Key> Keys;           // the first one is the one in force, once its time comes
		Net::Blob Applied;
		bool Any = false;               // something was applied
		uint32_t Sequence = 0;          // packet of the last key: older ones say nothing new

		void Push(double time, uint32_t sequence, Net::Blob value);
	};

	void Gather(Entity entity, Slots& out);
	// `at`: the moment that is shown; `tick`: seconds between two states
	void Apply(Entity entity, std::map<uint8_t, Track>& tracks, double at, double tick);

	// What was dug since the edit number `from`, up to kMostEdits; and on the other side, what is not there yet
	inline constexpr size_t kMostEdits = 60;
	void GatherGround(const TerrainComponent& terrain, size_t from, Net::Writer& w);
	void ApplyGround(TerrainComponent& terrain, Net::Reader& r);

	void GatherScene(double serverTime, Slots& out);
	void ApplyScene(std::map<uint8_t, Track>& tracks, double at);

	// The entity can have this property (Cinematics::Properties, "Light Intensity" or "Shape Key:Smile")
	bool HasProperty(Entity entity, const std::string& property);
	std::vector<std::string> PropertiesOf(Entity entity);

}
