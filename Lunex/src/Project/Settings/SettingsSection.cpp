#include "stpch.h"
#include "SettingsSection.h"

#include "Serialization/YamlMath.h"
#include "Log/Log.h"

#include <yaml-cpp/yaml.h>

namespace Lunex {

	namespace {

		class Writer : public SettingsFieldVisitor {
		public:
			explicit Writer(YAML::Emitter& out) : m_Out(out) {}
			bool IsReading() const override { return false; }
			bool Field(const char* key, bool& v) override { return Put(key, v); }
			bool Field(const char* key, int& v) override { return Put(key, v); }
			bool Field(const char* key, uint32_t& v) override { return Put(key, v); }
			bool Field(const char* key, float& v) override { return Put(key, v); }
			bool Field(const char* key, std::string& v) override { return Put(key, v); }
			bool Field(const char* key, glm::vec2& v) override { return Put(key, v); }
			bool Field(const char* key, glm::vec3& v) override { return Put(key, v); }
			bool Field(const char* key, glm::vec4& v) override { return Put(key, v); }
			void Group(const char* key, const std::function<void(SettingsFieldVisitor&)>& fields) override {
				m_Out << YAML::Key << key << YAML::Value << YAML::BeginMap;
				fields(*this);
				m_Out << YAML::EndMap;
			}

		private:
			template<typename T>
			bool Put(const char* key, const T& value) {
				m_Out << YAML::Key << key << YAML::Value << value;
				return true;
			}
			YAML::Emitter& m_Out;
		};

		class Reader : public SettingsFieldVisitor {
		public:
			Reader(const YAML::Node& node, const std::string& section) : m_Node(node), m_Section(section) {}
			bool IsReading() const override { return true; }
			bool Field(const char* key, bool& v) override { return Get(key, v); }
			bool Field(const char* key, int& v) override { return Get(key, v); }
			bool Field(const char* key, uint32_t& v) override { return Get(key, v); }
			bool Field(const char* key, float& v) override { return Get(key, v); }
			bool Field(const char* key, std::string& v) override { return Get(key, v); }
			bool Field(const char* key, glm::vec2& v) override { return Get(key, v); }
			bool Field(const char* key, glm::vec3& v) override { return Get(key, v); }
			bool Field(const char* key, glm::vec4& v) override { return Get(key, v); }
			void Group(const char* key, const std::function<void(SettingsFieldVisitor&)>& fields) override {
				const YAML::Node child = m_Node[key];
				if (!child || !child.IsMap()) return;
				Reader reader(child, m_Section);
				fields(reader);
			}

		private:
			// A value of the wrong type (hand-edited file, older format) keeps the default
			template<typename T>
			bool Get(const char* key, T& value) {
				const YAML::Node child = m_Node[key];
				if (!child) return false;
				try { value = child.as<T>(); return true; }
				catch (const YAML::Exception&) {
					LNX_LOG_WARN("Project settings {0}: '{1}' has the wrong type, using the default", m_Section, key);
					return false;
				}
			}
			YAML::Node m_Node;
			const std::string& m_Section;
		};

	}

	SettingsSection::SettingsSection(std::string key, Visit visit, Action reset, Action applied)
		: m_Key(std::move(key)), m_Visit(std::move(visit)), m_Reset(std::move(reset)), m_Applied(std::move(applied)) {}

	void SettingsSection::Save(YAML::Emitter& out) const {
		out << YAML::BeginMap;
		Writer writer(out);
		m_Visit(writer);
		out << YAML::EndMap;
	}

	void SettingsSection::Load(const YAML::Node& node) const {
		if (m_Reset) m_Reset();
		if (node && node.IsMap()) {
			Reader reader(node, m_Key);
			m_Visit(reader);
		}
		if (m_Applied) m_Applied();
	}

}
