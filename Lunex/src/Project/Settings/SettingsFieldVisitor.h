#pragma once

/**
 * @file SettingsFieldVisitor.h
 * @brief One list of fields per settings struct, used to write and to read it.
 *
 * A settings section lists its fields once:
 *
 *   v.Field("Gravity", config.Gravity);
 *   v.Field("FixedTimestep", config.FixedTimestep);
 *   v.Group("PathTracer", [&](SettingsFieldVisitor& g) { ... });
 *
 * The writer emits them, the reader fills them (a missing or malformed value keeps what the
 * field held: the default, since sections reset before loading).
 */

#include <glm/glm.hpp>

#include <cstdint>
#include <functional>
#include <string>
#include <type_traits>

namespace Lunex {

	class SettingsFieldVisitor {
	public:
		virtual ~SettingsFieldVisitor() = default;

		virtual bool IsReading() const = 0;

		// True when the value was written / read (false: not in the file)
		virtual bool Field(const char* key, bool& value) = 0;
		virtual bool Field(const char* key, int& value) = 0;
		virtual bool Field(const char* key, uint32_t& value) = 0;
		virtual bool Field(const char* key, float& value) = 0;
		virtual bool Field(const char* key, std::string& value) = 0;
		virtual bool Field(const char* key, glm::vec2& value) = 0;
		virtual bool Field(const char* key, glm::vec3& value) = 0;
		virtual bool Field(const char* key, glm::vec4& value) = 0;

		// Enums are stored as integers
		template<typename Enum, typename = std::enable_if_t<std::is_enum_v<Enum>>>
		bool Field(const char* key, Enum& value) {
			int stored = static_cast<int>(value);
			const bool done = Field(key, stored);
			value = static_cast<Enum>(stored);
			return done;
		}

		// A nested map; reading skips it when the file has none
		virtual void Group(const char* key, const std::function<void(SettingsFieldVisitor&)>& fields) = 0;
	};

}
