#pragma once

/**
 * @file AudioWwise.h
 * @brief Audiokinetic Wwise integration
 *
 * Compiled in when premake finds the Wwise SDK (WWISESDK environment variable, as set by the Wwise
 * launcher): LNX_HAS_WWISE. Without it every call does nothing and IsBuilt() is false; the contents
 * of generated sound banks can still be listed.
 */

#include <glm/glm.hpp>

#include <filesystem>
#include <string>
#include <vector>

namespace Lunex::Wwise {

	bool IsBuilt();
	const char* GetVersion();
	bool IsRunning();
	const std::string& GetError();

	// `banks`: folder with the generated banks of the Windows platform
	bool Start(const std::filesystem::path& banks, const std::string& language);
	void Stop();
	void Update();                      // once per frame: renders audio

	bool LoadBank(const std::string& name);
	void UnloadBank(const std::string& name);
	const std::vector<std::string>& GetLoadedBanks();

	// Returns the playing ID (0 = failed / unknown event)
	uint32_t PostEvent(const std::string& name, uint64_t entity);
	void StopPlaying(uint32_t playingID, int fadeMs);
	void StopAll();
	void StopEntity(uint64_t entity);
	bool IsPlaying(uint32_t playingID);

	void SetListener(const glm::vec3& position, const glm::vec3& forward, const glm::vec3& up);
	void SetEntityTransform(uint64_t entity, const glm::vec3& position, const glm::vec3& forward, const glm::vec3& up);
	void RemoveEntity(uint64_t entity);

	void SetParameter(const std::string& name, float value, uint64_t entity);
	void SetSwitch(const std::string& group, const std::string& value, uint64_t entity);
	void SetState(const std::string& group, const std::string& value);
	void PostTrigger(const std::string& name, uint64_t entity);

	// From SoundbanksInfo.json / .xml: what a project can post (works without the SDK)
	struct BankInfo { std::string Name; std::vector<std::string> Events; };
	std::vector<BankInfo> ReadBanks(const std::filesystem::path& banks);

}
