#include "stpch.h"
#include "AudioWwise.h"

#include "Log/Log.h"

#include <yaml-cpp/yaml.h>

#include <algorithm>
#include <fstream>
#include <unordered_set>

#ifdef LNX_HAS_WWISE
#include <AK/SoundEngine/Common/AkMemoryMgr.h>
#include <AK/SoundEngine/Common/AkMemoryMgrModule.h>
#include <AK/SoundEngine/Common/AkStreamMgrModule.h>
#include <AK/SoundEngine/Common/AkSoundEngine.h>
#include <AK/SoundEngine/Common/IAkStreamMgr.h>
#include <AK/MusicEngine/Common/AkMusicEngine.h>
#include <AK/SpatialAudio/Common/AkSpatialAudio.h>
#include <AK/Tools/Common/AkPlatformFuncs.h>
#include <AK/AkWwiseSDKVersion.h>
// Sample file package I/O hook shipped with the SDK (SDK/samples/SoundEngine, compiled by premake)
#include <AkFilePackageLowLevelIODeferred.h>
#include <AK/Plugin/AkVorbisDecoderFactory.h>
#include <AK/Plugin/AkOpusDecoderFactory.h>
#include <AK/Plugin/AkRoomVerbFXFactory.h>
#include <AK/Plugin/AkCompressorFXFactory.h>
#include <AK/Plugin/AkDelayFXFactory.h>
#include <AK/Plugin/AkMeterFXFactory.h>
#include <AK/Plugin/AkParametricEQFXFactory.h>
#include <AK/Plugin/AkPeakLimiterFXFactory.h>
#include <AK/Plugin/AkSilenceSourceFactory.h>
#include <AK/Plugin/AkToneSourceFactory.h>
#ifndef AK_OPTIMIZED
#include <AK/Comm/AkCommunication.h>
#pragma comment(lib, "CommunicationCentral.lib")
#pragma comment(lib, "ws2_32.lib")
#endif
#pragma comment(lib, "AkSoundEngine.lib")
#pragma comment(lib, "AkMemoryMgr.lib")
#pragma comment(lib, "AkStreamMgr.lib")
#pragma comment(lib, "AkMusicEngine.lib")
#pragma comment(lib, "AkSpatialAudio.lib")
#pragma comment(lib, "AkVorbisDecoder.lib")
#pragma comment(lib, "AkOpusDecoder.lib")
#pragma comment(lib, "AkRoomVerbFX.lib")
#pragma comment(lib, "AkCompressorFX.lib")
#pragma comment(lib, "AkDelayFX.lib")
#pragma comment(lib, "AkMeterFX.lib")
#pragma comment(lib, "AkParametricEQFX.lib")
#pragma comment(lib, "AkPeakLimiterFX.lib")
#pragma comment(lib, "AkSilenceSource.lib")
#pragma comment(lib, "AkToneSource.lib")
#endif

namespace Lunex::Wwise {

	namespace {
		std::string s_Error;
		std::vector<std::string> s_Banks;
		bool s_Running = false;

#ifdef LNX_HAS_WWISE
		constexpr AkGameObjectID kListener = 1;
		constexpr AkGameObjectID kGlobal = 2;
		CAkFilePackageLowLevelIODeferred s_IO;
		std::unordered_set<AkGameObjectID> s_Objects;
		std::unordered_set<AkPlayingID> s_Playing;

		AkGameObjectID ObjectOf(uint64_t entity) {
			if (!entity) return kGlobal;
			const AkGameObjectID id = entity;
			if (s_Objects.insert(id).second) AK::SoundEngine::RegisterGameObj(id);
			return id;
		}
		// Lunex is right handed (-Z forward), Wwise left handed (+Z forward): flip Z
		AkVector ToAk(const glm::vec3& v) { AkVector r; r.X = v.x; r.Y = v.y; r.Z = -v.z; return r; }
		AkSoundPosition Transform(const glm::vec3& position, const glm::vec3& forward, const glm::vec3& up) {
			AkSoundPosition t;
			const glm::vec3 f = glm::length(forward) > 1e-5f ? glm::normalize(forward) : glm::vec3(0.0f, 0.0f, -1.0f);
			glm::vec3 r = glm::cross(f, up);
			r = glm::length(r) > 1e-5f ? glm::normalize(r) : glm::vec3(1.0f, 0.0f, 0.0f);
			t.Set(ToAk(position), ToAk(f), ToAk(glm::cross(r, f)));
			return t;
		}
		void OnEnd(AkCallbackType type, AkCallbackInfo* info) {
			(void)type; (void)info;   // playing IDs are polled in Update
		}
#endif
	}

	bool IsBuilt() {
#ifdef LNX_HAS_WWISE
		return true;
#else
		return false;
#endif
	}

	const char* GetVersion() {
#ifdef LNX_HAS_WWISE
		return AK_WWISESDK_VERSIONNAME;
#else
		return "";
#endif
	}

	bool IsRunning() { return s_Running; }
	const std::string& GetError() { return s_Error; }
	const std::vector<std::string>& GetLoadedBanks() { return s_Banks; }

#ifdef LNX_HAS_WWISE

	bool Start(const std::filesystem::path& banks, const std::string& language) {
		if (s_Running) return true;
		s_Error.clear();
		auto fail = [](const char* what) { s_Error = what; LNX_LOG_ERROR("Wwise: {0}", what); return false; };
		AkMemSettings mem;
		AK::MemoryMgr::GetDefaultSettings(mem);
		if (AK::MemoryMgr::Init(&mem) != AK_Success) return fail("the memory manager did not start");
		AkStreamMgrSettings stream;
		AK::StreamMgr::GetDefaultSettings(stream);
		if (!AK::StreamMgr::Create(stream)) return fail("the stream manager did not start");
		AkDeviceSettings device;
		AK::StreamMgr::GetDefaultDeviceSettings(device);
		if (s_IO.Init(device) != AK_Success) return fail("file access did not start");
		s_IO.SetBasePath((banks.wstring() + L"\\").c_str());
		AK::StreamMgr::SetCurrentLanguage(std::wstring(language.begin(), language.end()).c_str());

		AkInitSettings init;
		AkPlatformInitSettings platform;
		AK::SoundEngine::GetDefaultInitSettings(init);
		AK::SoundEngine::GetDefaultPlatformInitSettings(platform);
		if (AK::SoundEngine::Init(&init, &platform) != AK_Success) return fail("the sound engine did not start");
		AkMusicSettings music;
		AK::MusicEngine::GetDefaultInitSettings(music);
		if (AK::MusicEngine::Init(&music) != AK_Success) return fail("the music engine did not start");
		AkSpatialAudioInitSettings spatial;
		AK::SpatialAudio::Init(spatial);
#ifndef AK_OPTIMIZED
		// Profiling from the Wwise authoring tool
		AkCommSettings comm;
		AK::Comm::GetDefaultInitSettings(comm);
		AKPLATFORM::SafeStrCpy(comm.szAppNetworkName, "Lunex", AK_COMM_SETTINGS_MAX_STRING_SIZE);
		AK::Comm::Init(comm);
#endif
		AK::SoundEngine::RegisterGameObj(kListener, "Listener");
		AK::SoundEngine::RegisterGameObj(kGlobal, "Global");
		AK::SoundEngine::SetDefaultListeners(&kListener, 1);
		s_Running = true;
		if (!LoadBank("Init")) { const std::string error = "Init.bnk was not found in " + banks.string(); Stop(); return fail(error.c_str()); }
		LNX_LOG_INFO("Wwise {0} running", AK_WWISESDK_VERSIONNAME);
		return true;
	}

	void Stop() {
		if (!s_Running) return;
		s_Running = false;
		AK::SoundEngine::StopAll();
		AK::SoundEngine::RenderAudio();
		AK::SoundEngine::ClearBanks();
#ifndef AK_OPTIMIZED
		AK::Comm::Term();
#endif
		AK::MusicEngine::Term();
		AK::SoundEngine::UnregisterAllGameObj();
		AK::SoundEngine::Term();
		s_IO.Term();
		if (AK::IAkStreamMgr::Get()) AK::IAkStreamMgr::Get()->Destroy();
		AK::MemoryMgr::Term();
		s_Banks.clear();
		s_Objects.clear();
		s_Playing.clear();
	}

	void Update() { if (s_Running) AK::SoundEngine::RenderAudio(); }

	bool LoadBank(const std::string& name) {
		if (!s_Running) return false;
		AkBankID id;
		const std::string file = name.size() > 4 && name.substr(name.size() - 4) == ".bnk" ? name : name + ".bnk";
		const AKRESULT r = AK::SoundEngine::LoadBank(file.c_str(), id);
		if (r != AK_Success && r != AK_BankAlreadyLoaded) { s_Error = file + " could not be loaded"; LNX_LOG_WARN("Wwise: {0}", s_Error); return false; }
		if (std::find(s_Banks.begin(), s_Banks.end(), name) == s_Banks.end()) s_Banks.push_back(name);
		return true;
	}

	void UnloadBank(const std::string& name) {
		if (!s_Running) return;
		AK::SoundEngine::UnloadBank((name + ".bnk").c_str(), nullptr);
		std::erase(s_Banks, name);
	}

	uint32_t PostEvent(const std::string& name, uint64_t entity) {
		if (!s_Running) return 0;
		const AkUniqueID id = AK::SoundEngine::GetIDFromString(name.c_str());
		const AkPlayingID playing = AK::SoundEngine::PostEvent(id, ObjectOf(entity), AK_EnableGetSourcePlayPosition | AK_EndOfEvent, OnEnd);
		if (playing != AK_INVALID_PLAYING_ID) s_Playing.insert(playing);
		return playing;
	}

	void StopPlaying(uint32_t playingID, int fadeMs) {
		if (!s_Running) return;
		AK::SoundEngine::StopPlayingID(playingID, fadeMs);
		s_Playing.erase(playingID);
	}

	void StopAll() { if (s_Running) { AK::SoundEngine::StopAll(); s_Playing.clear(); } }
	void StopEntity(uint64_t entity) { if (s_Running && s_Objects.count(entity)) AK::SoundEngine::StopAll(entity); }

	bool IsPlaying(uint32_t playingID) {
		if (!s_Running) return false;
		AkTimeMs position = 0;
		return s_Playing.count(playingID) && AK::SoundEngine::GetSourcePlayPosition(playingID, &position) == AK_Success;
	}

	void SetListener(const glm::vec3& position, const glm::vec3& forward, const glm::vec3& up) {
		if (s_Running) AK::SoundEngine::SetPosition(kListener, Transform(position, forward, up));
	}
	void SetEntityTransform(uint64_t entity, const glm::vec3& position, const glm::vec3& forward, const glm::vec3& up) {
		if (s_Running) AK::SoundEngine::SetPosition(ObjectOf(entity), Transform(position, forward, up));
	}
	void RemoveEntity(uint64_t entity) { if (s_Running && s_Objects.erase(entity)) AK::SoundEngine::UnregisterGameObj(entity); }

	void SetParameter(const std::string& name, float value, uint64_t entity) {
		if (s_Running) AK::SoundEngine::SetRTPCValue(name.c_str(), value, entity ? ObjectOf(entity) : AK_INVALID_GAME_OBJECT);
	}
	void SetSwitch(const std::string& group, const std::string& value, uint64_t entity) { if (s_Running) AK::SoundEngine::SetSwitch(group.c_str(), value.c_str(), ObjectOf(entity)); }
	void SetState(const std::string& group, const std::string& value) { if (s_Running) AK::SoundEngine::SetState(group.c_str(), value.c_str()); }
	void PostTrigger(const std::string& name, uint64_t entity) { if (s_Running) AK::SoundEngine::PostTrigger(name.c_str(), ObjectOf(entity)); }

#else

	bool Start(const std::filesystem::path&, const std::string&) { s_Error = "this build has no Wwise SDK"; return false; }
	void Stop() {}
	void Update() {}
	bool LoadBank(const std::string&) { return false; }
	void UnloadBank(const std::string&) {}
	uint32_t PostEvent(const std::string&, uint64_t) { return 0; }
	void StopPlaying(uint32_t, int) {}
	void StopAll() {}
	void StopEntity(uint64_t) {}
	bool IsPlaying(uint32_t) { return false; }
	void SetListener(const glm::vec3&, const glm::vec3&, const glm::vec3&) {}
	void SetEntityTransform(uint64_t, const glm::vec3&, const glm::vec3&, const glm::vec3&) {}
	void RemoveEntity(uint64_t) {}
	void SetParameter(const std::string&, float, uint64_t) {}
	void SetSwitch(const std::string&, const std::string&, uint64_t) {}
	void SetState(const std::string&, const std::string&) {}
	void PostTrigger(const std::string&, uint64_t) {}

#endif

	// ============================================================================
	// GENERATED BANKS
	// ============================================================================

	std::vector<BankInfo> ReadBanks(const std::filesystem::path& banks) {
		std::vector<BankInfo> out;
		std::error_code ec;
		auto names = [](const YAML::Node& list, std::vector<std::string>& into) {
			if (!list || !list.IsSequence()) return;
			for (const auto& e : list) if (e["Name"]) into.push_back(e["Name"].as<std::string>(""));
		};
		// JSON (Wwise 2021 and later, YAML reads it)
		const auto json = banks / "SoundbanksInfo.json";
		if (std::filesystem::exists(json, ec)) {
			try {
				std::ifstream in(json);
				const YAML::Node root = YAML::Load(in)["SoundBanksInfo"];
				if (root) for (const auto& b : root["SoundBanks"]) {
					BankInfo info;
					info.Name = b["ShortName"].as<std::string>("");
					names(b["Events"], info.Events);
					names(b["IncludedEvents"], info.Events);
					if (!info.Name.empty()) out.push_back(std::move(info));
				}
			}
			catch (const YAML::Exception& e) { LNX_LOG_WARN("SoundbanksInfo.json: {0}", e.what()); }
		}
		// XML: only the names are needed
		const auto xml = banks / "SoundbanksInfo.xml";
		if (out.empty() && std::filesystem::exists(xml, ec)) {
			std::ifstream in(xml);
			std::string line;
			BankInfo* bank = nullptr;
			while (std::getline(in, line)) {
				if (line.find("<SoundBank ") != std::string::npos) { out.emplace_back(); bank = &out.back(); }
				if (!bank) continue;
				if (auto a = line.find("<ShortName>"); a != std::string::npos && bank->Name.empty())
					bank->Name = line.substr(a + 11, line.find("</ShortName>") - a - 11);
				if (auto a = line.find("<Event "); a != std::string::npos)
					if (auto n = line.find("Name=\"", a); n != std::string::npos) bank->Events.push_back(line.substr(n + 6, line.find('"', n + 6) - n - 6));
			}
		}
		// Neither: the files
		if (out.empty() && std::filesystem::exists(banks, ec))
			for (const auto& f : std::filesystem::directory_iterator(banks, ec)) if (f.path().extension() == ".bnk") out.push_back({ f.path().stem().string(), {} });
		return out;
	}

}
