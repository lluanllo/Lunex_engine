#pragma once

/**
 * @file YamlFields.h
 * @brief Small helpers for the component serializers: optional fields, enums stored as
 * integers and the field lists of the components declared with X-macros
 * (LNX_PARTICLE_FIELDS, LNX_CLOTH_FIELDS...).
 */

#include "Serialization/YamlMath.h"
#include "Log/Log.h"

#include <type_traits>

namespace Lunex::YamlFields {

	// node[key] into value when present. A value of the wrong type (hand-edited file, older
	// format) keeps the default instead of aborting the load
	template<typename T>
	void Read(const YAML::Node& node, const char* key, T& value, const char* component) {
		if (!node[key]) return;
		try { value = node[key].as<T>(); }
		catch (const YAML::Exception&) {
			LNX_LOG_WARN("{0}: field '{1}' has the wrong type, using the default", component, key);
		}
	}

	// node[key] passed to apply (a setter) when present
	template<typename T, typename Apply>
	void ReadInto(const YAML::Node& node, const char* key, Apply apply) {
		if (node[key]) apply(node[key].as<T>());
	}

	template<typename Enum>
	void WriteEnum(YAML::Emitter& out, const char* key, Enum value) {
		out << YAML::Key << key << YAML::Value << static_cast<int>(value);
	}

	template<typename Enum>
	void ReadEnum(const YAML::Node& node, const char* key, Enum& value) {
		if (node[key]) value = static_cast<Enum>(node[key].as<int>());
	}

}

// Inside a writer with `out` and the component `c`: LNX_PARTICLE_FIELDS(LNX_YAML_WRITE_FIELD)
#define LNX_YAML_WRITE_FIELD(name) out << YAML::Key << #name << YAML::Value << c.name;
// Inside a reader with `node`, the component `c` and `const char* kName`
#define LNX_YAML_READ_FIELD(name) ::Lunex::YamlFields::Read(node, #name, c.name, kName);
