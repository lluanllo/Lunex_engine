#pragma once

/**
 * @file HairYaml.h
 * @brief A HairStyle and its HairPhysics as YAML, for the component in a scene and for the .luhair (HairAsset).
 */

#include "Nature/Hair.h"

#include <yaml-cpp/yaml.h>

namespace Lunex::HairYaml {

	// Keys of the map that is open, its combing too
	void WriteStyle(YAML::Emitter& out, const Nature::HairStyle& style);
	// `who`: named in the warnings
	void ReadStyle(const YAML::Node& node, Nature::HairStyle& style, const char* who);
	// A whole map: the value of a "Physics" key
	void WritePhysics(YAML::Emitter& out, const Nature::HairPhysics& physics);
	void ReadPhysics(const YAML::Node& node, Nature::HairPhysics& physics, const char* who);

}
