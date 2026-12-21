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
 *   - objects (NetworkObjectComponent): spawns from prefabs, despawns, owners, and snapshots
 *     of where they are (Tick Rate a second, unreliable); clients show them a little in the
 *     past (Interpolation Delay) between two snapshots, so they move smoothly
 *   - network variables of objects (reliable, on change; late joiners get them all)
 * Clients send what they own with Client Authority (their character), their spawn requests and
 * their network events. Network events go to everyone, the server, the others or one player,
 * and reach scripts (OnNetworkEvent) and blueprints (On Network Event).
 *
 * Players are numbers: 1 is the host, clients get 2, 3... in the order they joined.
 */

#include "Scene/Entity.h"

#include <glm/glm.hpp>

#include <cstdint>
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
			bool InScene = false;    // loaded the server's scene and got its objects
		};

		struct Settings {
			std::string PlayerName = "Player";
			std::string BindAddress;             // server: the address it listens on (empty: every one)
			uint32_t MaxPlayers = 8;
			float TickRate = 30.0f;              // snapshots a second
			float InterpolationDelay = 0.1f;     // seconds clients show objects in the past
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
		};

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

		// Server: every player goes to this scene
		bool LoadScene(const std::string& scene);

		// ---- NetworkSystem ----
		void AttachScene(Scene& scene);
		void DetachScene(Scene& scene);
		void Receive(Scene& scene);       // before the scripts: what arrived
		void Send(Scene& scene);          // after everything moved: what changed

	}

}
