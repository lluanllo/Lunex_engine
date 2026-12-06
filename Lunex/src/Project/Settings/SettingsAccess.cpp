#include "stpch.h"
#include "SettingsAccess.h"

#include "ProjectSettings.h"

#include <cmath>
#include <sstream>
#include <vector>

namespace Lunex::SettingsAccess {

	namespace {
		std::vector<std::string> Split(const std::string& path) {
			std::vector<std::string> parts;
			std::stringstream in(path);
			for (std::string part; std::getline(in, part, '.');) parts.push_back(part);
			return parts;
		}

		// ---- Value <-> field ----
		void Fetch(bool v, SettingValue& out) { out.Numbers[0] = v ? 1.0f : 0.0f; out.Count = 1; }
		void Fetch(int v, SettingValue& out) { out.Numbers[0] = static_cast<float>(v); out.Count = 1; }
		void Fetch(uint32_t v, SettingValue& out) { out.Numbers[0] = static_cast<float>(v); out.Count = 1; }
		void Fetch(float v, SettingValue& out) { out.Numbers[0] = v; out.Count = 1; }
		void Fetch(const std::string& v, SettingValue& out) { out.Text = v; out.Count = 0; }
		template<int N, typename Vec>
		void FetchVec(const Vec& v, SettingValue& out) { for (int i = 0; i < N; i++) out.Numbers[i] = v[i]; out.Count = N; }
		void Fetch(const glm::vec2& v, SettingValue& out) { FetchVec<2>(v, out); }
		void Fetch(const glm::vec3& v, SettingValue& out) { FetchVec<3>(v, out); }
		void Fetch(const glm::vec4& v, SettingValue& out) { FetchVec<4>(v, out); }

		bool Assign(bool& v, const SettingValue& in) { if (in.Count < 1) return false; v = in.Numbers[0] != 0.0f; return true; }
		bool Assign(int& v, const SettingValue& in) { if (in.Count < 1) return false; v = static_cast<int>(std::lround(in.Numbers[0])); return true; }
		bool Assign(uint32_t& v, const SettingValue& in) { if (in.Count < 1 || in.Numbers[0] < 0.0f) return false; v = static_cast<uint32_t>(std::lround(in.Numbers[0])); return true; }
		bool Assign(float& v, const SettingValue& in) { if (in.Count < 1) return false; v = in.Numbers[0]; return true; }
		bool Assign(std::string& v, const SettingValue& in) { if (in.Count != 0) return false; v = in.Text; return true; }
		template<int N, typename Vec>
		bool AssignVec(Vec& v, const SettingValue& in) { if (in.Count < N) return false; for (int i = 0; i < N; i++) v[i] = in.Numbers[i]; return true; }
		bool Assign(glm::vec2& v, const SettingValue& in) { return AssignVec<2>(v, in); }
		bool Assign(glm::vec3& v, const SettingValue& in) { return AssignVec<3>(v, in); }
		bool Assign(glm::vec4& v, const SettingValue& in) { return AssignVec<4>(v, in); }

		// Walks the fields of a section down to the one at the path. Writing is "reading into the
		// struct": every other field answers that it was there and keeps its value
		class PathVisitor final : public SettingsFieldVisitor {
		public:
			PathVisitor(std::vector<std::string> path, const SettingValue* write, SettingValue* read)
				: m_Path(std::move(path)), m_Write(write), m_Read(read) {}

			bool Found() const { return m_Found; }
			bool Fits() const { return m_Fits; }

			bool IsReading() const override { return m_Write != nullptr; }
			bool Field(const char* key, bool& value) override { return Visit(key, value); }
			bool Field(const char* key, int& value) override { return Visit(key, value); }
			bool Field(const char* key, uint32_t& value) override { return Visit(key, value); }
			bool Field(const char* key, float& value) override { return Visit(key, value); }
			bool Field(const char* key, std::string& value) override { return Visit(key, value); }
			bool Field(const char* key, glm::vec2& value) override { return Visit(key, value); }
			bool Field(const char* key, glm::vec3& value) override { return Visit(key, value); }
			bool Field(const char* key, glm::vec4& value) override { return Visit(key, value); }

			void Group(const char* key, const std::function<void(SettingsFieldVisitor&)>& fields) override {
				if (m_Depth + 1 >= m_Path.size() || m_Path[m_Depth] != key) return;
				m_Depth++;
				fields(*this);
				m_Depth--;
			}

		private:
			template<typename T>
			bool Visit(const char* key, T& value) {
				if (m_Depth + 1 != m_Path.size() || m_Path[m_Depth] != key || m_Found) return m_Write != nullptr;
				m_Found = true;
				if (m_Write) m_Fits = Assign(value, *m_Write);
				else Fetch(value, *m_Read);
				return true;
			}

			std::vector<std::string> m_Path;   // [0] = the section, visited from [1]
			const SettingValue* m_Write;
			SettingValue* m_Read;
			size_t m_Depth = 1;
			bool m_Found = false, m_Fits = true;
		};

		const SettingsSection* SectionOf(const std::vector<std::string>& path) {
			return path.size() >= 2 ? ProjectSettings::Find(path[0]) : nullptr;
		}
	}

	bool Get(const std::string& path, SettingValue& out) {
		const std::vector<std::string> parts = Split(path);
		const SettingsSection* section = SectionOf(parts);
		if (!section) return false;
		PathVisitor visitor(parts, nullptr, &out);
		section->VisitFields(visitor);
		return visitor.Found();
	}

	bool Set(const std::string& path, const SettingValue& value) {
		const std::vector<std::string> parts = Split(path);
		const SettingsSection* section = SectionOf(parts);
		if (!section) return false;
		PathVisitor visitor(parts, &value, nullptr);
		section->VisitFields(visitor);
		if (!visitor.Found() || !visitor.Fits()) return false;
		section->Apply();
		return true;
	}

}
