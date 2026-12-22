#pragma once

/**
 * @file SequenceProperties.h
 * @brief What a sequence can animate: a list of properties by name, each with how it is read and
 * written on an entity (or on the screen and the time of the game, for the ones of the sequence).
 */

#include "Scene/Entity.h"

#include <glm/glm.hpp>

#include <functional>
#include <string>
#include <vector>

namespace Lunex {
	class Scene;
}

namespace Lunex::Cinematics {

	// What is drawn over the game while sequences play
	struct ScreenState {
		float Fade = 0.0f;                        // 1: the screen is all FadeColor
		glm::vec3 FadeColor{ 0.0f };
		float Bars = 0.0f;                        // black bars: 1 is a picture of 2.39 : 1
		float Interface = 1.0f;                   // opacity of the canvases of the game
		std::string Subtitle, Speaker;
		float SubtitleAlpha = 0.0f;
	};

	struct PropertyDef {
		enum class Kind { Number, Switch, Color };
		std::string Name;                         // unique ("Light Intensity")
		std::string Group;                        // menu ("Light"); empty: of the sequence
		Kind What = Kind::Number;
		std::vector<const char*> Channels;        // names
		float Step = 0.05f;                       // of the fields of the editor
		float Min = 0.0f, Max = 0.0f;             // none when they are the same
		bool NeedsParam = false;                  // "Shape Key" + which one
		bool Live = false;                        // the engine writes it as well: a change is not of the user

		std::function<bool(Entity)> Has;
		std::function<bool(Entity, const std::string& param, float* out)> Get;
		std::function<void(Entity, const std::string& param, const float* values)> Set;
		std::function<std::vector<std::string>(Entity)> Params;

		// Of the sequence: on the screen and the time
		std::function<void(ScreenState&, const float* values)> SetScreen;
		std::vector<float> Usual;                 // value without a track

		bool Steps() const { return What == Kind::Switch; }
		int Count() const { return static_cast<int>(Channels.size()); }
		bool OfSequence() const { return Group.empty(); }
	};

	const std::vector<PropertyDef>& Properties();
	const PropertyDef* FindProperty(const std::string& name);

	inline constexpr const char* kTimeScale = "Time Scale";

}
