#include "stpch.h"
#include "Blackboard.h"

#include "Scene/Entity.h"
#include "Scene/Scene.h"

namespace Lunex::AI {

	namespace {
		bool IsNumber(const std::string& type) { return type == "Float" || type == "Int" || type == "Bool"; }

		void Fit(const std::string& type, Value& value) {
			if (type == "Int") value.V = glm::vec4(std::round(value.V.x));
			else if (type == "Bool") value.V = glm::vec4(value.V.x != 0.0f ? 1.0f : 0.0f);
		}
	}

	const std::vector<std::string>& BlackboardTypes() {
		static const std::vector<std::string> types = { "Float", "Int", "Bool", "Vector", "String", "Entity" };
		return types;
	}

	Graph::PinType PinTypeOf(const std::string& type) {
		using Graph::PinType;
		return type == "Int" ? PinType::Int : type == "Bool" ? PinType::Bool : type == "Vector" ? PinType::Vec3 :
			type == "String" ? PinType::String : type == "Entity" ? PinType::Entity : PinType::Float;
	}

	void Blackboard::Declare(const std::vector<BlackboardKey>& keys, const std::map<std::string, std::string>& changed) {
		for (const BlackboardKey& key : keys) {
			if (key.Name.empty() || m_Entries.count(key.Name)) continue;
			const auto own = changed.find(key.Name);
			const std::string& text = own != changed.end() ? own->second : key.Default;
			Entry entry{ key.Type, Blueprint::ParseValue(key.Type, text), !text.empty() };
			Fit(key.Type, entry.Data);
			m_Entries[key.Name] = entry;
		}
	}

	const Blackboard::Entry* Blackboard::Find(const std::string& key) const {
		const auto it = m_Entries.find(key);
		return it != m_Entries.end() ? &it->second : nullptr;
	}

	bool Blackboard::Set(const std::string& key, const std::string& type, const Value& value) {
		if (key.empty()) return false;
		auto [it, added] = m_Entries.try_emplace(key, Entry{ type });
		Entry& entry = it->second;
		if (entry.Type != type && !(IsNumber(entry.Type) && IsNumber(type))) return false;
		entry.Data = value;
		entry.Filled = true;
		Fit(entry.Type, entry.Data);
		return true;
	}

	bool Blackboard::SetNumber(const std::string& key, float value) { Value v; v.V = glm::vec4(value); return Set(key, "Float", v); }
	bool Blackboard::SetVector(const std::string& key, const glm::vec3& value) { Value v; v.V = glm::vec4(value, 0.0f); return Set(key, "Vector", v); }
	bool Blackboard::SetEntity(const std::string& key, Entity value) {
		if (!value) { Clear(key); return true; }
		Value v;
		v.Entity = static_cast<uint64_t>(value.GetUUID());
		return Set(key, "Entity", v);
	}

	void Blackboard::Clear(const std::string& key) {
		const auto it = m_Entries.find(key);
		if (it == m_Entries.end()) return;
		it->second.Data = {};
		it->second.Filled = false;
	}

	float Blackboard::Number(const std::string& key) const { const Entry* e = Find(key); return e ? e->Data.V.x : 0.0f; }
	glm::vec3 Blackboard::Vector(const std::string& key) const { const Entry* e = Find(key); return e ? glm::vec3(e->Data.V) : glm::vec3(0.0f); }

	Entity Blackboard::EntityOf(Scene& scene, const std::string& key) const {
		const Entry* e = Find(key);
		return e && e->Type == "Entity" && e->Data.Entity ? scene.GetEntityByUUID(UUID(e->Data.Entity)) : Entity{};
	}

	bool Blackboard::IsSet(Scene& scene, const std::string& key) const {
		const Entry* e = Find(key);
		if (!e) return false;
		if (e->Type == "Entity") return static_cast<bool>(EntityOf(scene, key));
		if (e->Type == "String") return !e->Data.S.empty();
		if (e->Type == "Vector") return e->Filled;
		return e->Data.V.x != 0.0f;
	}

	std::string Blackboard::Text(Scene& scene, const std::string& key) const {
		const Entry* e = Find(key);
		if (!e) return "?";
		if (e->Type == "String") return e->Data.S;
		if (e->Type == "Vector" && !e->Filled) return "none";
		return Blueprint::FormatValue(PinTypeOf(e->Type), e->Data, &scene);
	}

	std::string Blackboard::Format(Scene& scene, const std::string& text) const {
		std::string out;
		for (size_t at = 0; at < text.size();) {
			const size_t open = text.find('{', at), close = open == std::string::npos ? open : text.find('}', open);
			if (close == std::string::npos) return out + text.substr(at);
			const std::string key = text.substr(open + 1, close - open - 1);
			out += text.substr(at, open - at) + (Find(key) ? Text(scene, key) : text.substr(open, close - open + 1));
			at = close + 1;
		}
		return out;
	}

}
