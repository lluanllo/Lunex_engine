#pragma once

/**
 * @file NetworkComponents.h
 * @brief An entity every player of a multiplayer game shares (Network/NetSession.h).
 *
 * The server owns the truth: where it is (snapshots, interpolated on the clients), its network
 * variables, when it is spawned and destroyed. A player can own it (spawned for them); with
 * Client Authority its owner moves it and the server passes that on, the way a player's
 * character works without waiting for the server.
 *
 * Entities of the scene file are shared by their ID (every player loads the same scene);
 * spawned ones come from a prefab (net.Spawn).
 */

#include <cstdint>
#include <string>
#include <vector>

namespace Lunex {

	struct NetworkObjectComponent {
		bool SyncTransform = true;       // where it is goes to the other players
		bool ClientAuthority = false;    // its owner moves it (the server passes it on)
		bool DestroyWithOwner = true;    // spawned for a player: destroyed when they leave
		float MaxSpeed = 0.0f;           // Client Authority: faster moves are refused and corrected (m/s; 0: trusted)
		bool SyncAnimator = true;        // the parameters, triggers and montages of its Animator go to the other players
		std::vector<std::string> SyncProperties;   // other things of it that do: "Light Intensity" (Cinematics::Properties)
		float Priority = 1.0f;           // how often it goes when everything does not fit in the bandwidth
		float DetailDistance = 0.0f;     // farther than this from a player, it goes to them five times a second (m; 0: always all)

		// Runtime (NetSession)
		uint64_t NetID = 0;              // the same on every machine
		uint32_t Owner = 0;              // player; 0: the server
		std::string Prefab;              // spawned from it; empty: from the scene
	};
#define LNX_NETWORK_OBJECT_FIELDS(F) F(SyncTransform) F(ClientAuthority) F(DestroyWithOwner) F(MaxSpeed) F(SyncAnimator) F(SyncProperties) F(Priority) F(DetailDistance)

}
