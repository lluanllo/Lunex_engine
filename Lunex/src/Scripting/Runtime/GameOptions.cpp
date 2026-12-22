#include "stpch.h"
#include "GameOptions.h"
#include "GameOptionsFile.h"
#include "GameSettings.h"
#include "Scene/SaveGame.h"

#include <fstream>
#include <sstream>

namespace Lunex::GameOptions {

	namespace {
		struct Data {
			GameOptionsFile::Options Saved;   // what the file holds
			GameOptionsFile::Options Base;    // the value of each saved option without the file
			GameOptionsFile::Options User;    // "User.*"
		};
		Data& D() { static Data data; return data; }

		std::filesystem::path File() { return SaveGame::GetFolder() / "Options.yaml"; }

		// To another file first: a game that closes half way leaves the old one whole
		bool Write() {
			std::error_code ec;
			const std::filesystem::path file = File(), temporary = file.string() + ".tmp";
			std::filesystem::create_directories(file.parent_path(), ec);
			{
				std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
				out << GameOptionsFile::Write(D().Saved);
				out.close();
				if (!out) { LNX_LOG_ERROR("Options: could not write {0}", temporary.string()); return false; }
			}
			std::filesystem::rename(temporary, file, ec);
			if (ec) { LNX_LOG_ERROR("Options: could not write {0}: {1}", file.string(), ec.message()); return false; }
			return true;
		}

		// The option without the file, the first time it matters
		void RememberBase(const std::string& path) {
			SettingValue value;
			if (OwnsUser(path) || D().Base.count(path)) return;
			if (GameSettings::GetOriginal(path, value) || GameSettings::Get(path, value)) D().Base[path] = value;
		}

		void Restore(const std::string& path) {
			if (OwnsUser(path)) { D().User.erase(path); return; }
			SettingValue value;
			const auto base = D().Base.find(path);
			if (base != D().Base.end()) value = base->second;
			else if (!GameSettings::GetOriginal(path, value)) return;
			GameSettings::Set(path, value);
			GameSettings::Accept(path);
		}
	}

	void Begin(bool ignoreFile) {
		D() = {};
		if (ignoreFile) return;
		std::ifstream in(File(), std::ios::binary);
		if (!in) return;
		std::stringstream text;
		text << in.rdbuf();
		std::string error;
		if (!GameOptionsFile::Read(text.str(), D().Saved, error)) LNX_LOG_WARN("Options: {0} is damaged, the defaults are used ({1})", File().string(), error);
	}

	int Apply() {
		int applied = 0;
		for (const auto& [path, value] : D().Saved) {
			RememberBase(path);
			if (GameSettings::Set(path, value)) applied++;
			else LNX_LOG_WARN("Options: {0} is not an option of this game, or its value does not fit", path);
		}
		if (applied) LNX_LOG_INFO("Options: {0} saved options of the player", applied);
		return applied;
	}

	bool Save(const std::string& path) {
		SettingValue value;
		if (!GameSettings::CanSet(path) || !GameSettings::Get(path, value)) return false;
		RememberBase(path);
		D().Saved[path] = value;
		GameSettings::Accept(path);
		return Write();
	}

	bool Reset(const std::string& path) {
		if (!GameSettings::CanSet(path)) return false;
		Restore(path);
		return D().Saved.erase(path) == 0 || Write();
	}

	void ResetAll() {
		for (const auto& [path, value] : GameOptionsFile::Options(D().Saved)) Restore(path);
		D().User.clear();
		D().Saved.clear();
		std::error_code ec;
		if (std::filesystem::exists(File(), ec)) Write();
	}

	bool IsSaved(const std::string& path) { return D().Saved.count(path) != 0; }

	bool OwnsUser(const std::string& path) { return path.size() > 5 && path.rfind("User.", 0) == 0; }

	bool GetUser(const std::string& path, SettingValue& out) {
		const auto found = D().User.find(path);
		if (found == D().User.end()) return false;
		out = found->second;
		return true;
	}

	bool SetUser(const std::string& path, const SettingValue& value) {
		if (!OwnsUser(path)) return false;
		for (int i = 0; i < value.Count; i++) if (!std::isfinite(value.Numbers[i])) return false;
		D().User[path] = value;
		return true;
	}

}
