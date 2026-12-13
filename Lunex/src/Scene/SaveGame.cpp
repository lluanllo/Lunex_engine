#include "stpch.h"
#include "SaveGame.h"

#include "Scene.h"
#include "SceneSnapshot.h"
#include "Entity.h"
#include "Components.h"
#include "Physics/Physics.h"
#include "Project/Project.h"

#include <yaml-cpp/yaml.h>

#include <cstdlib>
#include <ctime>
#include <fstream>
#include <sstream>

namespace Lunex {

	namespace {
		struct State {
			std::unordered_map<std::string, double> Numbers;
			std::unordered_map<std::string, std::string> Strings;
			std::string Scene;
			std::string PendingSlot, PendingScene;
			bool Pending = false;
		};
		State& S() { static State s; return s; }

		// Slot names become file names: nothing outside the save folder
		std::filesystem::path SlotPath(const std::string& slot) {
			std::string safe;
			for (char c : slot) safe += (std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-' || c == ' ') ? c : '_';
			if (safe.empty()) safe = "slot";
			return SaveGame::GetFolder() / (safe + ".lusave");
		}

		RigidBodyComponent* Body(Entity e) {
			return e.HasComponent<Rigidbody3DComponent>() ? static_cast<RigidBodyComponent*>(e.GetComponent<Rigidbody3DComponent>().RuntimeBody) : nullptr;
		}
	}

	std::filesystem::path SaveGame::GetFolder() {
		char* appData = nullptr;
		size_t len = 0;
		std::filesystem::path base = ".";
		if (_dupenv_s(&appData, &len, "APPDATA") == 0 && appData) base = appData;
		free(appData);
		std::string project = "Default";
		if (Project::GetActive()) {
			project.clear();
			for (char c : Project::GetActive()->GetConfig().Name) project += std::isalnum(static_cast<unsigned char>(c)) ? c : '_';
			if (project.empty()) project = "Default";
		}
		return base / "Lunex" / "Saves" / project;
	}

	bool SaveGame::Save(Scene& scene, const std::string& slot) {
		std::error_code ec;
		std::filesystem::create_directories(GetFolder(), ec);
		Ref<SceneSnapshot> snapshot = SceneSnapshot::Capture(scene);

		YAML::Emitter out;
		out << YAML::BeginMap;
		out << YAML::Key << "Version" << YAML::Value << 1;
		const std::time_t now = std::time(nullptr);
		std::tm local{};
		localtime_s(&local, &now);
		char date[32];
		std::strftime(date, sizeof(date), "%Y-%m-%d %H:%M:%S", &local);
		out << YAML::Key << "Date" << YAML::Value << date;
		out << YAML::Key << "Scene" << YAML::Value << S().Scene;
		out << YAML::Key << "Numbers" << YAML::Value << YAML::BeginMap;
		for (const auto& [k, v] : S().Numbers) out << YAML::Key << k << YAML::Value << v;
		out << YAML::EndMap;
		out << YAML::Key << "Strings" << YAML::Value << YAML::BeginMap;
		for (const auto& [k, v] : S().Strings) out << YAML::Key << k << YAML::Value << YAML::DoubleQuoted << v;
		out << YAML::EndMap;
		out << YAML::Key << "Velocities" << YAML::Value << YAML::BeginMap;
		for (auto e : scene.GetAllEntitiesWith<Rigidbody3DComponent>()) {
			Entity entity{ e, &scene };
			RigidBodyComponent* body = Body(entity);
			if (!body || entity.GetComponent<Rigidbody3DComponent>().Type != Rigidbody3DComponent::BodyType::Dynamic) continue;
			const glm::vec3 v = body->GetLinearVelocity(), w = body->GetAngularVelocity();
			out << YAML::Key << static_cast<uint64_t>(entity.GetUUID()) << YAML::Value << YAML::Flow << YAML::BeginSeq << v.x << v.y << v.z << w.x << w.y << w.z << YAML::EndSeq;
		}
		out << YAML::EndMap;
		out << YAML::EndMap;

		// Written next to the slot and swapped: a crash never leaves half a save
		const std::filesystem::path path = SlotPath(slot), temp = path.string() + ".tmp";
		{
			std::ofstream file(temp);
			if (!file) { LNX_LOG_ERROR("Save game: could not write {0}", path.string()); return false; }
			file << out.c_str() << "\n" << snapshot->ToText();
		}
		std::filesystem::rename(temp, path, ec);
		if (ec) { std::filesystem::copy_file(temp, path, std::filesystem::copy_options::overwrite_existing, ec); std::filesystem::remove(temp, ec); }
		LNX_LOG_INFO("Game saved: {0}", path.string());
		return true;
	}

	bool SaveGame::Exists(const std::string& slot) { std::error_code ec; return std::filesystem::exists(SlotPath(slot), ec); }
	bool SaveGame::Delete(const std::string& slot) { std::error_code ec; return std::filesystem::remove(SlotPath(slot), ec); }

	std::vector<SaveGame::SlotInfo> SaveGame::List() {
		std::vector<SlotInfo> slots;
		std::error_code ec;
		if (!std::filesystem::exists(GetFolder(), ec)) return slots;
		for (const auto& e : std::filesystem::directory_iterator(GetFolder(), ec)) {
			if (e.path().extension() != ".lusave") continue;
			SlotInfo info{ e.path().stem().string() };
			try {
				const YAML::Node data = YAML::LoadFile(e.path().string());
				info.Scene = data["Scene"].as<std::string>("");
				info.Date = data["Date"].as<std::string>("");
			}
			catch (const YAML::Exception&) { continue; }
			slots.push_back(std::move(info));
		}
		return slots;
	}

	bool SaveGame::RequestLoad(const std::string& slot) {
		if (!Exists(slot)) { LNX_LOG_WARN("Load game: slot '{0}' does not exist", slot); return false; }
		try {
			const YAML::Node data = YAML::LoadFile(SlotPath(slot).string());
			S().PendingScene = data["Scene"].as<std::string>("");
		}
		catch (const YAML::Exception& e) { LNX_LOG_ERROR("Load game: {0}", e.what()); return false; }
		S().PendingSlot = slot;
		S().Pending = true;
		return true;
	}

	bool SaveGame::ConsumePendingLoad(std::string& outSlot, std::string& outScenePath) {
		if (!S().Pending) return false;
		S().Pending = false;
		outSlot = S().PendingSlot;
		outScenePath = S().PendingScene;
		return true;
	}

	bool SaveGame::Restore(Scene& scene, const std::string& slot) {
		std::ifstream file(SlotPath(slot));
		if (!file) return false;
		std::stringstream text;
		text << file.rdbuf();
		YAML::Node data;
		try { data = YAML::Load(text.str()); }
		catch (const YAML::Exception& e) { LNX_LOG_ERROR("Load game: {0}", e.what()); return false; }

		S().Numbers.clear();
		S().Strings.clear();
		for (auto it : data["Numbers"]) S().Numbers[it.first.as<std::string>()] = it.second.as<double>(0.0);
		for (auto it : data["Strings"]) S().Strings[it.first.as<std::string>()] = it.second.as<std::string>("");

		Ref<SceneSnapshot> snapshot = SceneSnapshot::FromText(text.str());
		if (!snapshot) return false;
		snapshot->Apply(scene);
		LNX_LOG_INFO("Game loaded: {0}", slot);
		return true;
	}

	void SaveGame::RestoreVelocities(Scene& scene, const std::string& slot) {
		YAML::Node data;
		try { data = YAML::LoadFile(SlotPath(slot).string()); }
		catch (const YAML::Exception&) { return; }
		const YAML::Node velocities = data["Velocities"];
		for (auto e : scene.GetAllEntitiesWith<Rigidbody3DComponent>()) {
			Entity entity{ e, &scene };
			RigidBodyComponent* body = Body(entity);
			if (!body) continue;
			const YAML::Node v = velocities ? velocities[std::to_string(static_cast<uint64_t>(entity.GetUUID()))] : YAML::Node();
			if (v && v.IsSequence() && v.size() >= 6) {
				body->SetLinearVelocity({ v[0].as<float>(), v[1].as<float>(), v[2].as<float>() });
				body->SetAngularVelocity({ v[3].as<float>(), v[4].as<float>(), v[5].as<float>() });
			}
		}
	}

	void SaveGame::SetNumber(const std::string& key, double value) { S().Numbers[key] = value; }
	double SaveGame::GetNumber(const std::string& key, double fallback) { auto it = S().Numbers.find(key); return it != S().Numbers.end() ? it->second : fallback; }
	void SaveGame::SetString(const std::string& key, const std::string& value) { S().Strings[key] = value; }
	std::string SaveGame::GetString(const std::string& key, const std::string& fallback) { auto it = S().Strings.find(key); return it != S().Strings.end() ? it->second : fallback; }
	bool SaveGame::HasKey(const std::string& key) { return S().Numbers.count(key) || S().Strings.count(key); }
	void SaveGame::RemoveKey(const std::string& key) { S().Numbers.erase(key); S().Strings.erase(key); }
	void SaveGame::ClearValues() { S().Numbers.clear(); S().Strings.clear(); }
	void SaveGame::SetCurrentScene(const std::string& path) { S().Scene = path; }
	const std::string& SaveGame::GetCurrentScene() { return S().Scene; }

}
