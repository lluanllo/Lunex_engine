#pragma once

/**
 * @file PlayNetwork.h
 * @brief Multiplayer Play: the editor hosts the game and opens a runtime window for each other
 * player, which joins it on this machine (Lunex-Runtime --project ... --join 127.0.0.1).
 *
 * The client windows load the scene from its file: what is not saved, they don't have.
 * Stop closes the session (the clients quit with it) and any window still open.
 */

#include <cstdint>
#include <filesystem>
#include <string>

namespace Lunex::PlayNetwork {

	struct Options {
		int Players = 1;                 // 1: Play as always, offline
		uint16_t Port = 7777;
		float LagMs = 0.0f, JitterMs = 0.0f, LossPercent = 0.0f;   // a worse network, for every player
	};

	Options& Get();

	// After Play started the scene: hosts and opens the clients. False (and why) when it could not
	bool Start(const std::filesystem::path& scenePath, std::string& error);
	// Play stopped
	void Stop();

	int RunningClients();
	const std::string& LastError();

}
