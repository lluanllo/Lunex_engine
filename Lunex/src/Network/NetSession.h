#pragma once

/**
 * @file NetSession.h
 * @brief Multiplayer: a server (the host, who also plays) and the clients that join it.
 *
 * The session outlives scenes: it opens with Host or Join and closes with Leave, when the game
 * ends (runtime) or Play stops (editor). Each running scene attaches to it (NetworkSystem).
 *
 * The server owns the truth and sends it:
 *   - its scene: clients load the scene the server is in, and the next one when it changes
 *   - objects (NetworkObjectComponent): spawns from prefabs, despawns, owners, and their state
 *     (Tick Rate a second, unreliable): where they are, their animator, the properties they
 *     synchronize, what broke of them (NetReplication.h). Only what changed goes, until the other
 *     side says it has it (NetState.h); the important and near objects first when the bandwidth of a
 *     player (MaxKBs) is not enough. Clients show them a little in the past (Interpolation Delay)
 *     between two states, so they move smoothly
 *   - the sky of its scene: the hour, the clouds and the fog
 *   - network variables of objects (reliable, on change; late joiners get them all)
 * Clients send what they own with Client Authority (their character), their spawn requests and
 * their network events. Network events go to everyone, the server, the others or one player,
 * and reach scripts (OnNetworkEvent) and blueprints (On Network Event).
 *
 * Players are numbers: 1 is the host, clients get 2, 3... in the order they joined.
 *
 * Lobby: each player says Ready and has properties (their character, team...), the session has
 * its own (map, mode); everyone sees them, and On Lobby Changed tells when they change.
 *
 * Finding games: a public host answers LAN searches (the discovery port) and, with a master
 * server (Lunex-MasterServer), is listed on the internet; joining through the master opens the
 * host's router to the client (hole punching). FindGames gathers both.
 *
 * Objects a client moves (Client Authority) move at once on its machine: the server checks them
 * (Max Speed) and sends back a correction when a move was impossible. Remote objects keep moving
 * on their last speed for a moment when snapshots are late.
 *
 * What a player aims at is where it was on its screen, a moment ago. BeginRewind(player) puts the bodies of
 * the shared objects back there for the queries of the server, until EndRewind.
 */

#include "Scene/Entity.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace Lunex {

	class Scene;

	namespace NetSession {

		enum class Role { Offline = 0, Server, Client };
		enum class State { Offline = 0, Connecting, Connected };

		// Who a network event goes to (or a player number > 0)
		enum Target : int { ToAll = -1, ToServer = -2, ToOthers = -3 };

		struct Player {
			uint32_t Id = 0;
			std::string Name;
			float PingMs = 0.0f;
			float LossPercent = 0.0f;    // of the states the server sends to it
			bool InScene = false;    // loaded the server's scene and got its objects
			bool Ready = false;      // lobby
			std::map<std::string, std::string> Properties;
		};

		// A game found by FindGames
		struct Listing {
			std::string Session, Scene, Address;
			uint16_t Port = 0;
			uint16_t Players = 0, MaxPlayers = 0;
			uint64_t MasterId = 0;           // 0: found on the LAN; else listed by the master server
			bool Online() const { return MasterId != 0; }
		};

		struct Settings {
			std::string PlayerName = "Player";
			std::string BindAddress;             // server: the address it listens on (empty: every one)
			std::string SessionName;             // what FindGames shows (empty: "<player>'s game")
			bool Public = true;                  // answers LAN searches and registers with the master server
			uint16_t DiscoveryPort = 7778;       // LAN searches
			std::string MasterServer;            // "address:port" of a Lunex-MasterServer (empty: LAN only)
			uint32_t MaxPlayers = 8;
			float TickRate = 30.0f;              // snapshots a second
			float InterpolationDelay = 0.1f;     // seconds clients show objects in the past
			float MaxKBs = 256.0f;               // of states to each player, in a second (0: no limit)
			bool SyncSky = true;                 // the hour, the clouds and the fog of the server
			float TimeoutSeconds = 5.0f;         // a join that gets no answer fails
			float SimulatedLatencyMs = 0.0f;     // testing: a worse network than the real one
			float SimulatedJitterMs = 0.0f;
			float SimulatedLossPercent = 0.0f;
		};

		struct Value {                           // a network variable: numbers (1 to 4) or text
			float Numbers[4]{};
			int Count = 0;
			std::string Text;
		};

		struct Stats {
			float SentKBs = 0.0f, ReceivedKBs = 0.0f;   // kilobytes a second, the last second
			uint64_t BytesSent = 0, BytesReceived = 0, PacketsDropped = 0;
			uint32_t Objects = 0;                        // shared objects of the scene
			float PingMs = 0.0f;                         // client: to the server
			uint32_t Corrections = 0;                    // moves of clients the server refused (Max Speed)
			uint32_t Sent = 0, Waiting = 0;              // objects of the last tick: sent, and left for the next ones
			float LossPercent = 0.0f;                    // of the states sent
		};

		// What a shared object costs (editor, developer tools)
		struct ObjectInfo {
			Entity Object;
			uint32_t Owner = 0;
			float KBs = 0.0f;                            // sent of it, to every player
			bool Rest = false;                           // nothing of it is being sent
		};
		std::vector<ObjectInfo> GetObjects();

		Settings& GetSettings();

		// Opens the session; the scene that is running is the one players join
		bool Host(uint16_t port, std::string* error = nullptr);
		bool Join(const std::string& address, uint16_t port, std::string* error = nullptr);
		void Leave();
		// The game ended: Leave and forget the scene
		void Shutdown();

		Role GetRole();
		State GetState();
		bool IsServer();
		bool IsClient();
		bool IsConnected();             // server: hosting; client: joined
		uint32_t LocalPlayer();         // 0 offline
		const std::vector<Player>& GetPlayers();
		const Player* FindPlayer(uint32_t id);
		std::string LastError();
		Stats GetStats();
		uint16_t GetPort();

		// ---- Objects (the scene attached) ----
		// Server: spawns for everyone; client: asks the server (null entity here, it arrives spawned)
		Entity Spawn(const std::string& prefab, const glm::vec3& position, const glm::vec3& rotationDegrees, uint32_t owner);
		// Server, or a client for what it owns
		bool Despawn(Entity entity);
		uint32_t GetOwner(Entity entity);
		bool SetOwner(Entity entity, uint32_t owner);      // server
		// This machine decides about it: the server, or its owner when it has Client Authority
		bool HasAuthority(Entity entity);
		bool IsOwner(Entity entity);
		// The player's object (their character): of what they own, what they move (Client Authority)
		// before the rest, the first one spawned
		Entity FindPlayerObject(uint32_t player);

		bool SetVar(Entity entity, const std::string& name, const Value& value);   // with authority
		bool GetVar(Entity entity, const std::string& name, Value& out);

		// entity empty: to every entity with a script or a blueprint
		void SendEvent(Entity entity, const std::string& name, float value, const std::string& text, int target);

		// With authority (offline: here): an explosion on every machine. Bodies, destructibles, soft bodies, water and
		// snow (PhysicsExplosion)
		void Explode(const glm::vec3& center, float radius, float force, float upwards = 0.0f);

		// Server: the shared objects back to where that player saw them when what it did was sent (its ping and the
		// interpolation), for physics queries. How many seconds back; 0: nothing to do (the host, offline). One second
		// is kept. Always followed by EndRewind (the end of the frame does it too)
		float BeginRewind(uint32_t player);
		void EndRewind();

		// Server: every player goes to this scene
		bool LoadScene(const std::string& scene);

		// ---- Lobby ----
		void SetReady(bool ready);                        // this player
		bool IsReady(uint32_t player);
		bool AllReady();                                  // every player (at least one)
		// Its own properties: anyone; another player's: the server
		bool SetPlayerProperty(uint32_t player, const std::string& key, const std::string& value);
		std::string GetPlayerProperty(uint32_t player, const std::string& key);
		bool SetSessionProperty(const std::string& key, const std::string& value);   // server
		std::string GetSessionProperty(const std::string& key);

		// ---- Finding games ----
		// LAN (and the master server when there is one), for `seconds`; the list grows meanwhile
		bool FindGames(float seconds = 2.0f);
		bool IsSearching();
		const std::vector<Listing>& FoundGames();
		bool JoinListing(const Listing& game);
		uint64_t MasterId();                              // server: its number on the master server (0: not listed)

		// ---- NetworkSystem ----
		void AttachScene(Scene& scene);
		void DetachScene(Scene& scene);
		void Receive(Scene& scene);       // before the scripts: what arrived
		void Send(Scene& scene);          // after everything moved: what changed

	}

}
