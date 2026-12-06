#pragma once

/**
 * @file SettingsSection.h
 * @brief One block of options saved in the project file under its own key: render settings,
 * physics, editor preferences...
 *
 * A section is its key plus three strategies: Visit lists the live values (SettingsFieldVisitor),
 * Reset puts the defaults back (loading starts from them, so options a file lacks are the
 * defaults, not what the previous project had), Applied runs after loading (push the values to
 * the system that uses them).
 */

#include "SettingsFieldVisitor.h"

#include <functional>
#include <string>

namespace YAML { class Emitter; class Node; }

namespace Lunex {

	class SettingsSection {
	public:
		using Visit = std::function<void(SettingsFieldVisitor&)>;
		using Action = std::function<void()>;

		SettingsSection(std::string key, Visit visit, Action reset = {}, Action applied = {});

		const std::string& GetKey() const { return m_Key; }
		void Save(YAML::Emitter& out) const;
		// Null node: the defaults
		void Load(const YAML::Node& node) const;
		// The live values through any visitor (SettingsAccess), then what applying them takes
		void VisitFields(SettingsFieldVisitor& visitor) const { m_Visit(visitor); }
		void Apply() const { if (m_Applied) m_Applied(); }

		// A struct reached by reference (e.g. PostProcessRenderer::GetConfig()): reset = Config{}
		template<typename Config>
		static SettingsSection ForConfig(std::string key, std::function<Config&()> access,
			std::function<void(Config&, SettingsFieldVisitor&)> fields, Action applied = {}) {
			return SettingsSection(std::move(key),
				[access, fields](SettingsFieldVisitor& v) { fields(access(), v); },
				[access] { access() = Config{}; },
				std::move(applied));
		}

	private:
		std::string m_Key;
		Visit m_Visit;
		Action m_Reset, m_Applied;
	};

}
