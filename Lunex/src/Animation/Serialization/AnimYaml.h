#pragma once

/**
 * @file AnimYaml.h
 * @brief YAML for the animation data: F-curves (keys and modifiers), bone constraints,
 * IK limits and drivers. Fields are written by name and read back leniently: a missing field
 * keeps its default, so files stay readable when fields are added.
 */

#include "Animation/Curves/Action.h"
#include "Animation/Curves/Driver.h"
#include "Animation/Rig/Constraints.h"
#include "Animation/Rig/RigSetup.h"

#include <yaml-cpp/yaml.h>

namespace Lunex::Anim::Yaml {

	void Write(YAML::Emitter& out, const FCurve& curve);
	void Read(const YAML::Node& node, FCurve& curve);

	void Write(YAML::Emitter& out, const Constraint& constraint);
	void Read(const YAML::Node& node, Constraint& constraint);

	void Write(YAML::Emitter& out, const IKLimits& limits);
	void Read(const YAML::Node& node, IKLimits& limits);

	void Write(YAML::Emitter& out, const DrivenProperty& driver);
	void Read(const YAML::Node& node, DrivenProperty& driver);

	void Write(YAML::Emitter& out, const Action& action);
	void Read(const YAML::Node& node, Action& action);

	// A rig setup as keys of the map being written (Bones, Drivers, Properties)
	void WriteFields(YAML::Emitter& out, const RigSetup& setup);
	void Read(const YAML::Node& node, RigSetup& setup);
}
