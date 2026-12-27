#include "stpch.h"
#include "NetSession.h"

#include "NetBuffer.h"
#include "NetRawProtocol.h"
#include "NetReplication.h"
#include "NetState.h"
#include "NetTransport.h"

#include "Asset/Prefab.h"
#include "Core/UUID.h"
#include "Gameplay/GameEvents.h"
#include "Log/Log.h"
#include "Physics/BodyOwner.h"
#include "Physics/Components/RigidBodyComponent.h"
#include "Physics/Physics.h"
#include "Physics/PhysicsExplosion.h"
#include "Project/Project.h"
#include "Scene/Components.h"
#include "Scene/SaveGame.h"
#include "Scene/Scene.h"
#include "Scripting/ScriptingEngine.h"

#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <chrono>
#include <deque>
#include <map>
#include <set>
#include <unordered_map>

namespace Lunex::NetSession {

	using namespace Lunex::Net;

	namespace {
		constexpr uint32_t kProtocol = 4;
		constexpr size_t kSnapshotBytes = 1100;   // under the usual UDP payload

		enum Msg : uint8_t {
			Hello = 1, Welcome, Reject, PlayerJoined, PlayerLeft, LoadSceneMsg, SceneReady, Synced,
			SpawnMsg, DespawnMsg, OwnerMsg, VarMsg, EventMsg, StateMsg, NumbersMsg, SpawnRequest,
			PlayerProp, ReadyMsg, SessionProp, Correction, ExplosionMsg, GroundMsg
		};

		entt::registry& Reg(Scene& scene) { return *scene.GetContext().Registry; }

		double Now() {
			return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
		}

		struct Sample { double Time; glm::vec3 P; glm::quat R; glm::vec3 S; bool Rest = false; };

		struct Shared {
			entt::entity Handle = entt::null;
			std::map<std::string, Value> Vars;
			std::deque<Sample> Samples;     // what arrived, to show between two of them
			bool Driven = false;            // moved by the network here (kinematic body, character left alone)
			size_t GroundSent = 0;          // changes of its terrain that went out
			uint64_t Order = 0;             // when it became shared here (FindPlayerObject: the first one)
			glm::vec3 Velocity{ 0.0f };     // of the last two samples: late snapshots keep it moving
			glm::vec3 LastAccepted{ 0.0f }; // server: the last move of its client that passed Max Speed
			double LastClientTime = -1.0;
			uint16_t Index = 0;             // its number in the states; 0: it has none yet
			// What arrived of it
			Sample Latest{ 0.0, glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), glm::vec3(1.0f), false };
			bool HasP = false;
			uint32_t SeqP = 0, SeqR = 0, SeqS = 0, SeqAny = 0;
			std::map<uint8_t, NetReplication::Track> Tracks;
			float Gap = 0.0f;               // seconds between its states while it moves: rare ones are shown later
			// What goes out
			NetReplication::Slots Slots;
			std::deque<Sample> History;     // server: the last second, for BeginRewind
			uint64_t LastBits = 0;
			float KBs = 0.0f;
		};

		// The states between this machine and another one
		struct Channels {
			StateSender Sender;
			AckTracker Acks;
			uint32_t AckSent = 0;
			bool AckPending = false;
			double ClockOffset = 0.0;       // the clock of the server minus the one of the other side
			bool ClockSet = false;
			void Reset() { *this = Channels(); }
		};

		struct SceneLink {
			Scene* Active = nullptr;
			std::string Path;
			std::unordered_map<uint64_t, Shared> Objects;
			std::unordered_map<uint16_t, uint64_t> ByIndex;
			std::set<uint16_t> Gone;                    // client: numbers whose object is not here any more, or never could be
			uint16_t NextIndex = 1;
			NetReplication::Slots Sky;                  // server
			std::map<uint8_t, NetReplication::Track> SkyTracks;   // client
			uint32_t Tick = 0;
			std::set<uint64_t> DespawnedSceneObjects;   // server: entities of the scene file it destroyed
			std::set<uint64_t> Warned;
		};

		struct Peer {
			uint32_t Transport = 0;
			uint32_t PlayerId = 0;       // 0 until it said Hello
			bool InScene = false;
			std::string Name;
			Channels States;
		};

		struct Pending {
			GameEvent Event;
			uint64_t Target = 0;          // net ID; 0: broadcast
		};

		struct Session {
			Settings Config;
			Transport Net;
			Role CurrentRole = Role::Offline;
			State CurrentState = State::Offline;
			uint32_t Local = 0;
			uint16_t Port = 0;
			std::vector<Player> Players;
			std::vector<Peer> Peers;           // server
			uint32_t NextPlayer = 2;
			std::string Error;

			SceneLink Link;
			std::string SceneOfServer;         // client: where the server is
			uint32_t SceneSerial = 0;          // which load of that scene
			bool ReadySent = false;
			bool Rejected = false;             // client: the server said no (its Disconnect needs no other status)
			double Started = 0.0;              // server: its clock starts at Host
			double NextTick = 0.0;
			double ConnectStarted = 0.0;
			std::deque<Pending> Events;        // for the scripts, once a scene is there
			std::map<std::string, std::string> SessionProps;
			uint32_t Corrections = 0;
			Channels States;                   // client
			struct Moved { btCollisionObject* Body; btTransform Was; };
			std::vector<Moved> Rewound;        // bodies that BeginRewind took to the past

			// Finding games
			Datagram Discovery;                // server: answers LAN searches
			std::string MasterAddress;         // the master server, when there is one
			uint16_t MasterPort = 0;
			double NextRegister = 0.0;         // server: the next time it tells the master it is there
			uint64_t MasterIdValue = 0;
			double SearchUntil = 0.0;          // client: FindGames
			std::vector<Listing> Found;
			bool WaitingGo = false;            // client: asked the master to join, waits for its Go

			// Bandwidth over the last second
			double RateStarted = 0.0;
			uint64_t RateSent = 0, RateReceived = 0;
			float SentKBs = 0.0f, ReceivedKBs = 0.0f;
		};

		Session& S() { static Session session; return session; }

		// ---- Helpers ----

		std::string NetworkScenePath(const std::string& path) {
			if (path.empty()) return path;
			std::filesystem::path p(path);
			if (p.is_absolute()) {
				if (Ref<Project> project = Project::GetActive()) {
					const std::filesystem::path relative = project->GetAssetRelativePath(p);
					if (!relative.empty() && !relative.is_absolute()) p = relative;
				}
			}
			return p.generic_string();
		}

		Player* FindPlayerMutable(uint32_t id) {
			for (Player& p : S().Players) if (p.Id == id) return &p;
			return nullptr;
		}

		Peer* PeerOfTransport(uint32_t transport) {
			for (Peer& p : S().Peers) if (p.Transport == transport) return &p;
			return nullptr;
		}

		Peer* PeerOfPlayer(uint32_t player) {
			for (Peer& p : S().Peers) if (p.PlayerId == player) return &p;
			return nullptr;
		}

		void Status(const std::string& status, const std::string& reason = {}) {
			Pending p;
			p.Event.What = GameEvent::Kind::NetworkStatus;
			p.Event.Name = status;
			p.Event.Text = reason;
			S().Events.push_back(p);
			if (reason.empty()) LNX_LOG_INFO("Network: {0}", status);
			else LNX_LOG_INFO("Network: {0} ({1})", status, reason);
		}

		void PlayerEvent(GameEvent::Kind kind, uint32_t id, const std::string& name) {
			Pending p;
			p.Event.What = kind;
			p.Event.Name = name;
			p.Event.Value = glm::vec4(static_cast<float>(id), 0.0f, 0.0f, 0.0f);
			S().Events.push_back(p);
		}

		// The handle is checked against the ID: entt hands out the handle of a destroyed entity again
		bool StillThere(entt::registry& registry, entt::entity handle, uint64_t id) {
			return registry.valid(handle) && registry.all_of<NetworkObjectComponent>(handle) && registry.get<NetworkObjectComponent>(handle).NetID == id;
		}

		// Lobby: a player's ready or properties changed (0: the session's properties)
		void LobbyEvent(uint32_t player) {
			Pending p;
			p.Event.What = GameEvent::Kind::PlayerUpdated;
			p.Event.Value = glm::vec4(static_cast<float>(player), 0.0f, 0.0f, 0.0f);
			S().Events.push_back(p);
		}

		void WriteProps(Writer& w, const std::map<std::string, std::string>& props) {
			w.U16(static_cast<uint16_t>(std::min<size_t>(props.size(), 0xFFFF)));
			for (const auto& [key, value] : props) { w.Str(key); w.Str(value); }
		}

		void ReadProps(Reader& r, std::map<std::string, std::string>& props) {
			props.clear();
			const uint16_t n = r.U16();
			for (uint16_t i = 0; i < n && r.Ok(); ++i) { std::string key = r.Str(); props[key] = r.Str(); }
		}

		std::string GameName() {
			Ref<Project> project = Project::GetActive();
			return project ? project->GetConfig().Name : std::string();
		}

		// "address:port" of the master server, resolved (its answers are recognized by their address)
		bool Master(std::string& address, uint16_t& port) {
			Session& s = S();
			if (s.Config.MasterServer.empty()) return false;
			if (s.MasterAddress.empty()) {
				const std::string& text = s.Config.MasterServer;
				const size_t colon = text.rfind(':');
				const std::string host = colon == std::string::npos ? text : text.substr(0, colon);
				const int p = colon == std::string::npos ? 0 : std::atoi(text.c_str() + colon + 1);
				s.MasterPort = p > 0 && p < 65536 ? static_cast<uint16_t>(p) : Raw::kDefaultMasterPort;
				if (!ResolveAddress(host, s.MasterAddress)) { LNX_LOG_WARN("Network: unknown master server {0}", host); return false; }
			}
			address = s.MasterAddress;
			port = s.MasterPort;
			return true;
		}

		Raw::GameInfoData OurInfo() {
			Session& s = S();
			Raw::GameInfoData g;
			g.Game = GameName();
			g.Session = s.Config.SessionName.empty() ? s.Config.PlayerName + "'s game" : s.Config.SessionName;
			g.Scene = s.Link.Path;
			g.Port = s.Port;
			g.Players = static_cast<uint16_t>(s.Players.size());
			g.MaxPlayers = static_cast<uint16_t>(s.Config.MaxPlayers);
			g.Version = kProtocol;
			return g;
		}

		void PushSample(Shared& shared, const Sample& sample) {
			auto& samples = shared.Samples;
			const double tick = 1.0 / std::max(1.0f, S().Config.TickRate);
			if (!samples.empty()) {
				// It was at rest and nothing came: it was still there until one tick ago
				if (samples.back().Rest && sample.Time - samples.back().Time > tick * 1.5) {
					Sample still = samples.back();
					still.Time = sample.Time - tick;
					samples.push_back(still);
				}
				const double dt = sample.Time - samples.back().Time;
				if (dt > 1e-4) shared.Velocity = (sample.P - samples.back().P) / static_cast<float>(dt);
				if (!samples.back().Rest) shared.Gap += (static_cast<float>(std::min(dt, 1.0)) - shared.Gap) * 0.2f;
			}
			if (sample.Rest) shared.Velocity = glm::vec3(0.0f);
			samples.push_back(sample);
			while (samples.size() > 64) samples.pop_front();
		}

		void Deliver(Scene& scene) {
			Session& s = S();
			while (!s.Events.empty()) {
				Pending p = std::move(s.Events.front());
				s.Events.pop_front();
				if (p.Target) {
					auto it = s.Link.Objects.find(p.Target);
					if (it == s.Link.Objects.end() || !StillThere(Reg(scene), it->second.Handle, p.Target)) continue;
					GameEvents::Send(scene, Entity{ it->second.Handle, &scene }, p.Event);
				}
				else GameEvents::Broadcast(scene, p.Event);
			}
		}

		Entity EntityOf(uint64_t id) {
			SceneLink& link = S().Link;
			if (!link.Active) return {};
			auto it = link.Objects.find(id);
			if (it == link.Objects.end() || !StillThere(Reg(*link.Active), it->second.Handle, id)) return {};
			return Entity{ it->second.Handle, link.Active };
		}

		NetworkObjectComponent* ObjectOf(Entity entity) {
			if (!entity || !entity.HasComponent<NetworkObjectComponent>()) return nullptr;
			auto& c = entity.GetComponent<NetworkObjectComponent>();
			return c.NetID ? &c : nullptr;
		}

		bool OwnedRemotely(const NetworkObjectComponent& c) {
			return c.ClientAuthority && c.Owner > 1;
		}

		// ---- Writing ----

		void WriteValue(Writer& w, const Value& v) {
			w.U8(static_cast<uint8_t>(v.Count));
			if (v.Count == 0) w.Str(v.Text);
			for (int i = 0; i < v.Count; ++i) w.F32(v.Numbers[i]);
		}

		Value ReadValue(Reader& r) {
			Value v;
			v.Count = std::min<int>(r.U8(), 4);
			if (v.Count == 0) v.Text = r.Str();
			for (int i = 0; i < v.Count; ++i) v.Numbers[i] = r.F32();
			return v;
		}

		void SendTo(uint32_t transport, Channel channel, const Writer& w) { S().Net.Send(transport, channel, w.Data()); }

		// Server: to the peers in the scene (except one player)
		void SendToPlayers(const Writer& w, uint32_t exceptPlayer = 0, bool onlyInScene = true) {
			for (const Peer& p : S().Peers)
				if (p.PlayerId && p.PlayerId != exceptPlayer && (!onlyInScene || p.InScene)) SendTo(p.Transport, Channel::Reliable, w);
		}

		void WriteSpawn(Writer& w, uint64_t id, Entity e) {
			const auto& c = e.GetComponent<NetworkObjectComponent>();
			const auto& t = e.GetComponent<TransformComponent>();
			w.U8(SpawnMsg);
			w.U64(id);
			w.U16(S().Link.Objects[id].Index);
			w.Str(c.Prefab);
			w.U32(c.Owner);
			w.Vec3(t.Translation);
			w.Vec3(t.Rotation);
			w.Vec3(t.Scale);
		}

		void WriteVar(Writer& w, uint64_t id, const std::string& name, const Value& v) {
			w.U8(VarMsg);
			w.U64(id);
			w.Str(name);
			WriteValue(w, v);
		}

		// The changes of its terrain from the number `from` on, in as many messages as they take
		template<typename Send>
		void SendGround(uint64_t id, Entity e, size_t from, Send&& send) {
			if (!e.HasComponent<TerrainComponent>()) return;
			const auto& terrain = e.GetComponent<TerrainComponent>();
			for (; from < terrain.Edits.size(); from += NetReplication::kMostEdits) {
				Writer w;
				w.U8(GroundMsg);
				w.U64(id);
				NetReplication::GatherGround(terrain, from, w);
				send(w);
			}
		}
		// What was dug since the last tick
		template<typename Send>
		void SendNewGround(uint64_t id, Entity e, Shared& shared, Send&& send) {
			if (!e.HasComponent<TerrainComponent>()) return;
			const size_t now = e.GetComponent<TerrainComponent>().Edits.size();
			if (shared.GroundSent < now) SendGround(id, e, shared.GroundSent, send);
			shared.GroundSent = now;
		}

		// ---- Objects ----

		void Track(Entity e, uint64_t id) {
			auto& c = e.GetComponent<NetworkObjectComponent>();
			c.NetID = id;
			static uint64_t s_Order = 0;
			Shared& shared = S().Link.Objects[id];
			shared.Handle = static_cast<entt::entity>(e);
			shared.Order = ++s_Order;
		}

		void SetIndex(uint64_t id, uint16_t index) {
			SceneLink& link = S().Link;
			auto it = link.Objects.find(id);
			if (it == link.Objects.end()) return;
			it->second.Index = index;
			link.ByIndex[index] = id;
			link.Gone.erase(index);
		}

		// Server: the next number that is free
		void GiveIndex(uint64_t id) {
			SceneLink& link = S().Link;
			for (int tries = 0; tries < 0xFFFF; ++tries) {
				const uint16_t index = link.NextIndex++;
				if (link.NextIndex == 0) link.NextIndex = 1;
				if (index == 0 || link.ByIndex.count(index)) continue;
				SetIndex(id, index);
				return;
			}
		}

		void ForgetIndex(uint16_t index) {
			Session& s = S();
			if (!index) return;
			s.Link.ByIndex.erase(index);
			for (Peer& p : s.Peers) p.States.Sender.Forget(index);
			s.States.Sender.Forget(index);
			if (s.CurrentRole == Role::Client) s.Link.Gone.insert(index);
		}

		// Moved by the network on this machine: its body follows the transform, its character waits
		void Drive(Entity e, Shared& shared, bool driven) {
			if (shared.Driven == driven) return;
			if (e.HasComponent<Rigidbody3DComponent>()) {
				auto& rb = e.GetComponent<Rigidbody3DComponent>();
				if (!rb.RuntimeBody) return;   // the body is created later: try again next frame
				if (rb.Type == Rigidbody3DComponent::BodyType::Dynamic)
					static_cast<RigidBodyComponent*>(rb.RuntimeBody)->SetKinematic(driven);
			}
			if (e.HasComponent<CharacterController3DComponent>()) e.GetComponent<CharacterController3DComponent>().NetworkDriven = driven;
			shared.Driven = driven;
		}

		Entity Instantiate(Scene& scene, const std::string& prefabPath, const glm::vec3& position) {
			const Ref<Prefab> prefab = Prefab::Shared(Project::ResolveAssetPath(prefabPath));
			if (!prefab) { LNX_LOG_WARN("Network: prefab not found: {0}", prefabPath); return {}; }
			Ref<Scene> ref(&scene, [](Scene*) {});   // not owned
			Entity e = prefab->Instantiate(ref, position);
			if (e && !e.HasComponent<NetworkObjectComponent>()) e.AddComponent<NetworkObjectComponent>();
			return e;
		}

		void DestroyShared(uint64_t id) {
			SceneLink& link = S().Link;
			Entity e = EntityOf(id);
			if (auto it = link.Objects.find(id); it != link.Objects.end()) ForgetIndex(it->second.Index);
			link.Objects.erase(id);
			if (e) link.Active->DestroyEntity(e);
		}

		// ---- States ----

		double Seconds(uint32_t ticks) { return ticks / 10000.0; }

		// Server: a move of a client that is faster than it can be goes back where it was (a cheat or a glitch)
		bool Accept(Shared& shared, const NetworkObjectComponent& c, uint64_t id, uint32_t player, const glm::vec3& p, double clientTime) {
			if (c.MaxSpeed > 0.0f && shared.LastClientTime >= 0.0) {
				const double dt = std::max(0.0, clientTime - shared.LastClientTime);
				const float allowed = c.MaxSpeed * static_cast<float>(dt) * 1.25f + 0.25f;
				if (glm::length(p - shared.LastAccepted) > allowed) {
					++S().Corrections;
					Writer w;
					w.U8(Correction);
					w.U64(id);
					w.Vec3(shared.LastAccepted);
					if (const Peer* peer = PeerOfPlayer(player)) SendTo(peer->Transport, Channel::Reliable, w);
					return false;
				}
			}
			shared.LastAccepted = p;
			shared.LastClientTime = clientTime;
			return true;
		}

		// A packet of states: from the server (`player` 0), or from a player with what it moves
		void ReceiveStates(Channels& channels, uint32_t player, Reader& r, const std::vector<uint8_t>& data) {
			Session& s = S();
			const uint8_t scene = r.U8();
			const uint32_t sequence = r.U32();
			const double sent = Seconds(r.U32());
			const bool answers = r.U8() != 0;
			uint32_t latest = 0;
			uint64_t before = 0;
			if (answers) { latest = r.U32(); before = r.U64(); }
			if (!r.Ok() || scene != static_cast<uint8_t>(s.SceneSerial) || !s.Link.Active) return;   // of the scene before
			if (player == 0 && !s.ReadySent) return;
			if (answers) channels.Sender.Acked(latest, before);

			// The clock of the server as seen here: the fastest packet tells it best. On the server, its own from the one of the player
			const double now = player ? Now() - s.Started : Now();
			const double offset = player ? now - sent : sent - now;
			const bool better = player ? offset < channels.ClockOffset : offset > channels.ClockOffset;
			if (!channels.ClockSet || better) channels.ClockOffset = offset;
			else channels.ClockOffset += (offset - channels.ClockOffset) * 0.02;
			channels.ClockSet = true;
			const double time = player ? sent + channels.ClockOffset : sent;
			if (!sequence) return;   // only the answer

			constexpr size_t kHeader = 1 + 1 + 4 + 4 + 1;
			const size_t at = kHeader + (answers ? 12 : 0);
			bool everything = true;
			ReadStates(data.data() + at, data.size() - at, [&](const StateUpdate& u) {
				if (u.Index == 0) {   // the scene
					if (player == 0 && s.Config.SyncSky) for (const auto& [slot, blob] : u.Slots) s.Link.SkyTracks[slot].Push(time, sequence, blob);
					return;
				}
				auto number = s.Link.ByIndex.find(u.Index);
				if (number == s.Link.ByIndex.end()) { everything &= s.Link.Gone.count(u.Index) != 0; return; }
				const uint64_t id = number->second;
				Entity e = EntityOf(id);
				NetworkObjectComponent* c = ObjectOf(e);
				if (!c) return;
				const bool ownedByIt = c->ClientAuthority && c->Owner == player;
				if (player) { if (!ownedByIt) return; }
				else if (c->ClientAuthority && c->Owner == s.Local) {
					// Ours, unless the news that it is not are still on their way: not answered, and it comes again
					everything = false;
					return;
				}
				Shared& shared = s.Link.Objects[id];
				for (const auto& [slot, blob] : u.Slots) shared.Tracks[slot].Push(time, sequence, blob);
				Sample& last = shared.Latest;
				bool changed = false;
				if (u.HasP && sequence > shared.SeqP) {
					shared.SeqP = sequence;
					if (player && !Accept(shared, *c, id, player, u.P, sent)) return;
					last.P = u.P;
					shared.HasP = changed = true;
				}
				if (u.HasR && sequence > shared.SeqR) { shared.SeqR = sequence; last.R = u.R; changed = true; }
				if (u.HasS && sequence > shared.SeqS) { shared.SeqS = sequence; last.S = u.S; changed = true; }
				if (sequence > shared.SeqAny) {
					shared.SeqAny = sequence;
					changed |= u.Rest && !last.Rest;
					last.Rest = u.Rest;
				}
				if (!changed || !shared.HasP || (!shared.Samples.empty() && shared.Samples.back().Time >= time)) return;
				last.Time = time;
				PushSample(shared, last);
			});
			// With an object that is not here yet it is not answered: it comes again, when it is
			if (everything && channels.Acks.Receive(sequence)) channels.AckPending = true;
		}

		// The states of this tick to the other side, and what arrived of its own
		void SendStates(Channels& channels, uint32_t transport, double time, const std::vector<StateItem>& items) {
			Session& s = S();
			const size_t budget = s.Config.MaxKBs > 0.0f ? static_cast<size_t>(s.Config.MaxKBs * 1024.0f / std::max(1.0f, s.Config.TickRate)) : size_t(1) << 30;
			const int resend = static_cast<int>(std::ceil(s.Net.RoundTrip(transport) * 0.001f * 1.25f * s.Config.TickRate)) + 1;
			bool sent = false;
			const auto packet = [&](uint32_t sequence, const Blob& data) {
				Writer w;
				w.U8(StateMsg);
				w.U8(static_cast<uint8_t>(s.SceneSerial));
				w.U32(sequence);
				w.U32(static_cast<uint32_t>(std::max(0.0, time) * 10000.0));
				const bool answer = !sent && channels.Acks.Any();
				w.U8(answer ? 1 : 0);
				if (answer) { w.U32(channels.Acks.Latest()); w.U64(channels.Acks.Before()); }
				w.Raw(data.data(), data.size());
				SendTo(transport, Channel::Unreliable, w);
				sent = true;
			};
			channels.Sender.Write(items, budget, kSnapshotBytes, resend, packet);
			for (const auto& [index, slot] : channels.Sender.TakeTooLong()) {
				if (!s.Link.Warned.insert((1ull << 63) | (static_cast<uint64_t>(index) << 8) | slot).second) continue;
				const auto number = s.Link.ByIndex.find(index);
				Entity e = number == s.Link.ByIndex.end() ? Entity{} : EntityOf(number->second);
				LNX_LOG_WARN("Network: {0} of '{1}' takes more than {2} bytes and is not sent: the other players don't see it",
					slot == NetReplication::kMontage ? "the montage (its clip, slot and sections: use shorter names)" : "a value", e ? e.GetName() : std::string("?"), StateSender::kMostSlotBytes);
			}
			if (!sent && channels.AckPending) packet(0, {});
			channels.AckPending = false;
		}

		// ---- Server ----

		void SendFullState(Peer& peer) {
			SceneLink& link = S().Link;
			Writer w;
			peer.States.Reset();
			for (uint64_t id : link.DespawnedSceneObjects) {
				w.Clear(); w.U8(DespawnMsg); w.U64(id);
				SendTo(peer.Transport, Channel::Reliable, w);
			}
			for (auto& [id, shared] : link.Objects) {
				Entity e = EntityOf(id);
				if (!e) continue;
				const auto& c = e.GetComponent<NetworkObjectComponent>();
				w.Clear();
				if (!c.Prefab.empty()) WriteSpawn(w, id, e);
				else if (c.Owner) { w.U8(OwnerMsg); w.U64(id); w.U32(c.Owner); }
				if (w.Size()) SendTo(peer.Transport, Channel::Reliable, w);
				for (const auto& [name, value] : shared.Vars) {
					w.Clear();
					WriteVar(w, id, name, value);
					SendTo(peer.Transport, Channel::Reliable, w);
				}
				SendGround(id, e, 0, [&](const Writer& ground) { SendTo(peer.Transport, Channel::Reliable, ground); });
			}
			// The numbers of the objects of the scene file (the spawned ones came with theirs)
			w.Clear();
			w.U8(NumbersMsg);
			for (const auto& [id, shared] : link.Objects) if ((id >> 63) == 0) { w.U64(id); w.U16(shared.Index); }
			SendTo(peer.Transport, Channel::Reliable, w);
			w.Clear();
			w.U8(Synced);
			SendTo(peer.Transport, Channel::Reliable, w);
			peer.InScene = true;
			if (Player* player = FindPlayerMutable(peer.PlayerId)) player->InScene = true;
		}

		void ServerDropPlayer(uint32_t playerId) {
			Session& s = S();
			const Player* player = FindPlayerMutable(playerId);
			const std::string name = player ? player->Name : std::string();
			s.Players.erase(std::remove_if(s.Players.begin(), s.Players.end(), [&](const Player& p) { return p.Id == playerId; }), s.Players.end());
			Writer w;
			w.U8(PlayerLeft);
			w.U32(playerId);
			SendToPlayers(w, playerId, false);
			PlayerEvent(GameEvent::Kind::PlayerLeft, playerId, name);
			LNX_LOG_INFO("Network: {0} (player {1}) left", name, playerId);
			// What they owned: destroyed with them, or back to the server
			if (!s.Link.Active) return;
			std::vector<uint64_t> destroy;
			for (auto& [id, shared] : s.Link.Objects) {
				Entity e = EntityOf(id);
				if (!e) continue;
				auto& c = e.GetComponent<NetworkObjectComponent>();
				if (c.Owner != playerId) continue;
				if (c.DestroyWithOwner && !c.Prefab.empty()) destroy.push_back(id);
				else {
					c.Owner = 0;
					w.Clear(); w.U8(OwnerMsg); w.U64(id); w.U32(0);
					SendToPlayers(w);
				}
			}
			for (uint64_t id : destroy) {
				DestroyShared(id);
				w.Clear(); w.U8(DespawnMsg); w.U64(id);
				SendToPlayers(w);
			}
		}

		void ServerEvent(uint32_t sender, int target, uint64_t entity, const std::string& name, float value, const std::string& text) {
			Pending local;
			local.Event.What = GameEvent::Kind::NetworkMessage;
			local.Event.Name = name;
			local.Event.Text = text;
			local.Event.Value = glm::vec4(value, static_cast<float>(sender), 0.0f, 0.0f);
			local.Target = entity;
			Writer w;
			w.U8(EventMsg);
			w.U32(sender);
			w.U64(entity);
			w.Str(name);
			w.F32(value);
			w.Str(text);
			if (target == ToServer) { S().Events.push_back(local); return; }
			if (target > 0) {
				if (static_cast<uint32_t>(target) == S().Local) S().Events.push_back(local);
				else if (Peer* p = PeerOfPlayer(static_cast<uint32_t>(target))) SendTo(p->Transport, Channel::Reliable, w);
				return;
			}
			// All, or the others than the sender
			if (target == ToAll || sender != S().Local) S().Events.push_back(local);
			SendToPlayers(w, target == ToOthers ? sender : 0);
		}

		Entity ServerSpawn(const std::string& prefab, const glm::vec3& position, const glm::vec3& rotationDegrees, uint32_t owner) {
			SceneLink& link = S().Link;
			if (!link.Active) return {};
			Entity e = Instantiate(*link.Active, prefab, position);
			if (!e) return {};
			auto& c = e.GetComponent<NetworkObjectComponent>();
			c.Prefab = prefab;
			c.Owner = owner;
			e.GetComponent<TransformComponent>().Rotation += glm::radians(rotationDegrees);
			const uint64_t id = static_cast<uint64_t>(UUID()) | (1ull << 63);
			Track(e, id);
			GiveIndex(id);
			Writer w;
			WriteSpawn(w, id, e);
			SendToPlayers(w);
			return e;
		}

		void HandleServer(const TransportEvent& event) {
			Session& s = S();
			if (event.What == TransportEvent::Type::Connected) {
				Peer added;
				added.Transport = event.Peer;
				s.Peers.push_back(std::move(added));
				return;
			}
			Peer* peer = PeerOfTransport(event.Peer);
			if (event.What == TransportEvent::Type::Disconnected) {
				if (!peer) return;
				const uint32_t player = peer->PlayerId;
				s.Peers.erase(std::remove_if(s.Peers.begin(), s.Peers.end(), [&](const Peer& p) { return p.Transport == event.Peer; }), s.Peers.end());
				if (player) ServerDropPlayer(player);
				return;
			}
			if (!peer) return;
			Reader r(event.Data);
			const uint8_t type = r.U8();
			Writer w;
			if (type == Hello) {
				const uint32_t protocol = r.U32();
				const std::string game = r.Str();
				const std::string name = r.Str();
				if (!r.Ok() || peer->PlayerId) return;
				Ref<Project> project = Project::GetActive();
				const std::string ours = project ? project->GetConfig().Name : std::string();
				std::string refuse;
				if (protocol != kProtocol) refuse = "another version of the engine";
				else if (game != ours) refuse = "another game (" + game + ")";
				else if (s.Players.size() >= s.Config.MaxPlayers) refuse = "the game is full";
				if (!refuse.empty()) {
					w.U8(Reject); w.Str(refuse);
					SendTo(peer->Transport, Channel::Reliable, w);
					s.Net.Disconnect(peer->Transport);
					LNX_LOG_WARN("Network: refused a player: {0}", refuse);
					return;
				}
				peer->PlayerId = s.NextPlayer++;
				peer->Name = name.empty() ? "Player " + std::to_string(peer->PlayerId) : name;
				s.Players.push_back({ peer->PlayerId, peer->Name, 0.0f, false });
				w.U8(Welcome);
				w.U32(peer->PlayerId);
				w.F32(s.Config.TickRate);
				w.F32(s.Config.InterpolationDelay);
				w.Str(s.Link.Path);
				w.U32(s.SceneSerial);
				w.U16(static_cast<uint16_t>(s.Players.size()));
				for (const Player& p : s.Players) { w.U32(p.Id); w.Str(p.Name); w.U8(p.Ready ? 1 : 0); WriteProps(w, p.Properties); }
				WriteProps(w, s.SessionProps);
				SendTo(peer->Transport, Channel::Reliable, w);
				w.Clear();
				w.U8(PlayerJoined); w.U32(peer->PlayerId); w.Str(peer->Name);
				SendToPlayers(w, peer->PlayerId, false);
				PlayerEvent(GameEvent::Kind::PlayerJoined, peer->PlayerId, peer->Name);
				LNX_LOG_INFO("Network: {0} joined as player {1}", peer->Name, peer->PlayerId);
				return;
			}
			if (!peer->PlayerId) return;   // nothing else before Hello
			const uint32_t sender = peer->PlayerId;
			switch (type) {
				case SceneReady: {
					const uint32_t serial = r.U32();
					if (r.Ok() && serial == s.SceneSerial && s.Link.Active) SendFullState(*peer);
					break;
				}
				case StateMsg: ReceiveStates(peer->States, sender, r, event.Data); break;
				case GroundMsg: {   // (it goes to the others in the next tick)
					const uint64_t id = r.U64();
					Entity e = EntityOf(id);
					const NetworkObjectComponent* c = ObjectOf(e);
					if (r.Ok() && c && c->ClientAuthority && c->Owner == sender && e.HasComponent<TerrainComponent>())
						NetReplication::ApplyGround(e.GetComponent<TerrainComponent>(), r);
					break;
				}
				case NumbersMsg: break;
				case PlayerProp: {
					const std::string key = r.Str(), value = r.Str();
					Player* p = FindPlayerMutable(sender);
					if (!r.Ok() || !p || key.empty()) break;
					p->Properties[key] = value;
					w.Clear(); w.U8(PlayerProp); w.U32(sender); w.Str(key); w.Str(value);
					SendToPlayers(w, sender, false);
					LobbyEvent(sender);
					break;
				}
				case ReadyMsg: {
					const bool ready = r.U8() != 0;
					Player* p = FindPlayerMutable(sender);
					if (!r.Ok() || !p) break;
					p->Ready = ready;
					w.Clear(); w.U8(ReadyMsg); w.U32(sender); w.U8(ready ? 1 : 0);
					SendToPlayers(w, sender, false);
					LobbyEvent(sender);
					break;
				}
				case SpawnRequest: {
					const std::string prefab = r.Str();
					const glm::vec3 position = r.Vec3(), rotation = r.Vec3();
					if (r.Ok()) ServerSpawn(prefab, position, rotation, sender);
					break;
				}
				case DespawnMsg: {
					const uint64_t id = r.U64();
					Entity e = EntityOf(id);
					NetworkObjectComponent* c = ObjectOf(e);
					if (r.Ok() && c && c->Owner == sender) Despawn(e);
					break;
				}
				case VarMsg: {
					const uint64_t id = r.U64();
					const std::string name = r.Str();
					const Value value = ReadValue(r);
					NetworkObjectComponent* c = ObjectOf(EntityOf(id));
					if (!r.Ok() || !c || c->Owner != sender) break;
					s.Link.Objects[id].Vars[name] = value;
					w.Clear();
					WriteVar(w, id, name, value);
					SendToPlayers(w, sender);
					break;
				}
				case EventMsg: {
					const int target = static_cast<int>(r.U32());
					const uint64_t entity = r.U64();
					const std::string name = r.Str();
					const float value = r.F32();
					const std::string text = r.Str();
					if (r.Ok()) ServerEvent(sender, target, entity, name, value, text);
					break;
				}
				default: break;
			}
		}

		// ---- Client ----

		void SendReadyIfInScene() {
			Session& s = S();
			if (s.ReadySent || s.CurrentState != State::Connected || !s.Link.Active) return;
			if (NetworkScenePath(s.Link.Path) != NetworkScenePath(s.SceneOfServer)) return;
			s.States.Reset();
			Writer w;
			w.U8(SceneReady);
			w.U32(s.SceneSerial);
			SendTo(1, Channel::Reliable, w);
			s.ReadySent = true;
		}

		void ClientGoTo(const std::string& scene, uint32_t serial) {
			Session& s = S();
			s.SceneOfServer = scene;
			s.SceneSerial = serial;
			s.ReadySent = false;
			s.States.Reset();
			// Always loaded again: a fresh copy of the server's level, whatever this machine did in it
			ScriptingEngine::RequestSceneLoad(scene);
		}

		void HandleClient(const TransportEvent& event) {
			Session& s = S();
			if (event.What == TransportEvent::Type::Connected) {
				Writer w;
				w.U8(Hello);
				w.U32(kProtocol);
				Ref<Project> project = Project::GetActive();
				w.Str(project ? project->GetConfig().Name : std::string());
				w.Str(s.Config.PlayerName);
				SendTo(1, Channel::Reliable, w);
				return;
			}
			if (event.What == TransportEvent::Type::Disconnected) {
				const bool wasConnected = s.CurrentState == State::Connected;
				s.WaitingGo = false;
				s.Net.Close();
				s.CurrentRole = Role::Offline;
				s.CurrentState = State::Offline;
				s.Players.clear();
				s.Local = 0;
				if (s.Error.empty()) s.Error = wasConnected ? "the server closed the game" : "the server did not answer";
				if (!s.Rejected) Status(wasConnected ? "Disconnected" : "Failed", s.Error);
				return;
			}
			Reader r(event.Data);
			const uint8_t type = r.U8();
			switch (type) {
				case Welcome: {
					s.Local = r.U32();
					s.Config.TickRate = std::max(1.0f, r.F32());
					s.Config.InterpolationDelay = std::max(0.0f, r.F32());
					const std::string scene = r.Str();
					const uint32_t serial = r.U32();
					const uint16_t n = r.U16();
					s.Players.clear();
					for (uint16_t i = 0; i < n && r.Ok(); ++i) {
						Player p;
						p.Id = r.U32();
						p.Name = r.Str();
						p.Ready = r.U8() != 0;
						ReadProps(r, p.Properties);
						p.InScene = true;
						s.Players.push_back(p);
					}
					ReadProps(r, s.SessionProps);
					if (!r.Ok()) break;
					s.CurrentState = State::Connected;
					s.Error.clear();
					Status("Connected", "player " + std::to_string(s.Local));
					ClientGoTo(scene, serial);
					break;
				}
				case Reject: {
					s.Error = r.Str();
					s.Rejected = true;
					Status("Rejected", s.Error);
					break;
				}
				case PlayerJoined: {
					Player p;
					p.Id = r.U32();
					p.Name = r.Str();
					if (!r.Ok() || FindPlayerMutable(p.Id)) break;
					s.Players.push_back(p);
					PlayerEvent(GameEvent::Kind::PlayerJoined, p.Id, p.Name);
					break;
				}
				case PlayerLeft: {
					const uint32_t id = r.U32();
					const Player* p = FindPlayerMutable(id);
					const std::string name = p ? p->Name : std::string();
					s.Players.erase(std::remove_if(s.Players.begin(), s.Players.end(), [&](const Player& x) { return x.Id == id; }), s.Players.end());
					PlayerEvent(GameEvent::Kind::PlayerLeft, id, name);
					break;
				}
				case LoadSceneMsg: {
					const std::string scene = r.Str();
					const uint32_t serial = r.U32();
					if (r.Ok()) ClientGoTo(scene, serial);
					break;
				}
				case Synced: Status("InScene"); break;
				case PlayerProp: {
					const uint32_t id = r.U32();
					const std::string key = r.Str(), value = r.Str();
					if (Player* p = FindPlayerMutable(id); p && r.Ok()) { p->Properties[key] = value; LobbyEvent(id); }
					break;
				}
				case ReadyMsg: {
					const uint32_t id = r.U32();
					const bool ready = r.U8() != 0;
					if (Player* p = FindPlayerMutable(id); p && r.Ok()) { p->Ready = ready; LobbyEvent(id); }
					break;
				}
				case SessionProp: {
					const std::string key = r.Str(), value = r.Str();
					if (r.Ok()) { s.SessionProps[key] = value; LobbyEvent(0); }
					break;
				}
				case Correction: {
					// The server refused a move of ours: back to where it accepted us
					const uint64_t id = r.U64();
					const glm::vec3 p = r.Vec3();
					Entity e = EntityOf(id);
					if (!r.Ok() || !e) break;
					e.GetComponent<TransformComponent>().Translation = p;
					++s.Corrections;
					break;
				}
				case SpawnMsg: {
					const uint64_t id = r.U64();
					const uint16_t index = r.U16();
					const std::string prefab = r.Str();
					const uint32_t owner = r.U32();
					const glm::vec3 p = r.Vec3(), rot = r.Vec3(), scale = r.Vec3();
					if (!r.Ok() || !s.Link.Active || EntityOf(id)) break;
					Entity e = Instantiate(*s.Link.Active, prefab, p);
					if (!e) { s.Link.Gone.insert(index); break; }
					auto& c = e.GetComponent<NetworkObjectComponent>();
					c.Prefab = prefab;
					c.Owner = owner;
					auto& t = e.GetComponent<TransformComponent>();
					t.Rotation = rot;
					t.Scale = scale;
					Track(e, id);
					SetIndex(id, index);
					break;
				}
				case NumbersMsg: {
					while (!r.AtEnd()) {
						const uint64_t id = r.U64();
						const uint16_t index = r.U16();
						if (!r.Ok()) break;
						if (s.Link.Objects.count(id)) SetIndex(id, index);
						else s.Link.Gone.insert(index);
					}
					break;
				}
				case ExplosionMsg: {
					const glm::vec3 center = r.Vec3();
					const float radius = r.F32(), force = r.F32(), upwards = r.F32();
					if (r.Ok() && s.Link.Active) PhysicsExplosion::Push(*s.Link.Active, center, radius, force, upwards);
					break;
				}
				case DespawnMsg: {
					const uint64_t id = r.U64();
					if (r.Ok()) DestroyShared(id);
					break;
				}
				case OwnerMsg: {
					const uint64_t id = r.U64();
					const uint32_t owner = r.U32();
					if (NetworkObjectComponent* c = ObjectOf(EntityOf(id)); c && r.Ok()) {
						c->Owner = owner;
						s.States.Sender.Forget(s.Link.Objects[id].Index);   // (if it is ours now, the server has nothing of it from here)
					}
					break;
				}
				case VarMsg: {
					const uint64_t id = r.U64();
					const std::string name = r.Str();
					const Value value = ReadValue(r);
					if (r.Ok() && EntityOf(id)) s.Link.Objects[id].Vars[name] = value;
					break;
				}
				case GroundMsg: {
					const uint64_t id = r.U64();
					if (Entity e = EntityOf(id); r.Ok() && e && e.HasComponent<TerrainComponent>()) NetReplication::ApplyGround(e.GetComponent<TerrainComponent>(), r);
					break;
				}
				case EventMsg: {
					Pending p;
					p.Event.What = GameEvent::Kind::NetworkMessage;
					const uint32_t sender = r.U32();
					p.Target = r.U64();
					p.Event.Name = r.Str();
					const float value = r.F32();
					p.Event.Text = r.Str();
					p.Event.Value = glm::vec4(value, static_cast<float>(sender), 0.0f, 0.0f);
					if (r.Ok()) s.Events.push_back(p);
					break;
				}
				case StateMsg: ReceiveStates(s.States, 0, r, event.Data); break;
				default: break;
			}
		}

		// How far in the past an object is shown: more when it does not come every tick
		double ShownLate(const Shared& shared) {
			const float delay = S().Config.InterpolationDelay;
			return shared.Gap > delay * 0.8f ? std::min(1.0f, shared.Gap * 1.3f) : delay;
		}

		// Shows what the network moves a little in the past, between the two samples around that time
		void Interpolate(Scene& scene) {
			Session& s = S();
			if (s.CurrentRole == Role::Offline && s.Link.Objects.empty()) return;
			const double tick = 1.0 / std::max(1.0f, s.Config.TickRate);
			const double server = s.CurrentRole == Role::Client ? Now() + s.States.ClockOffset : Now() - s.Started;
			if (s.CurrentRole == Role::Client && s.States.ClockSet && s.Config.SyncSky) NetReplication::ApplyScene(s.Link.SkyTracks, server - s.Config.InterpolationDelay);
			for (auto& [id, shared] : s.Link.Objects) {
				Entity e = EntityOf(id);
				NetworkObjectComponent* c = ObjectOf(e);
				if (!c) continue;
				const bool follows = !HasAuthority(e);
				if (e.HasComponent<DestructibleComponent>()) e.GetComponent<DestructibleComponent>().Follows = follows;
				if (e.HasComponent<TerrainComponent>()) e.GetComponent<TerrainComponent>().Follows = follows;
				const bool driven = c->SyncTransform && follows;
				Drive(e, shared, driven);
				if (!follows) continue;
				const double at = server - ShownLate(shared);
				if (!shared.Tracks.empty()) NetReplication::Apply(e, shared.Tracks, at, tick);
				if (!driven || shared.Samples.empty()) continue;
				auto& samples = shared.Samples;
				while (samples.size() >= 2 && samples[1].Time <= at) samples.pop_front();
				auto& t = e.GetComponent<TransformComponent>();
				const Sample& a = samples.front();
				// (still, and already there as far as a packet can tell: what the scene file says is more exact)
				if (a.Rest && samples.size() == 1 && t.Scale == a.S && Net::PackPosition(t.Translation) == Net::PackPosition(a.P)
					&& Net::PackRotation(glm::quat(t.Rotation)) == Net::PackRotation(a.R)) continue;
				if (samples.size() == 1 || at <= a.Time) {
					// States late: on its last speed for a moment, then it waits
					const float ahead = samples.size() == 1 && at > a.Time && !a.Rest ? static_cast<float>(std::min(at - a.Time, 0.25)) : 0.0f;
					t.Translation = a.P + shared.Velocity * ahead;
					t.Rotation = glm::eulerAngles(a.R);
					t.Scale = a.S;
					continue;
				}
				const Sample& b = samples[1];
				const float k = static_cast<float>(std::clamp((at - a.Time) / std::max(1e-6, b.Time - a.Time), 0.0, 1.0));
				t.Translation = glm::mix(a.P, b.P, k);
				t.Rotation = glm::eulerAngles(glm::slerp(a.R, b.R, k));
				t.Scale = glm::mix(a.S, b.S, k);
			}
		}

		void UpdateRates() {
			Session& s = S();
			const double now = Now();
			if (s.RateStarted == 0.0) { s.RateStarted = now; return; }
			if (now - s.RateStarted < 1.0) return;
			const TransportStats& t = s.Net.Stats();
			const double seconds = now - s.RateStarted;
			s.SentKBs = static_cast<float>((t.BytesSent - s.RateSent) / 1024.0 / seconds);
			s.ReceivedKBs = static_cast<float>((t.BytesReceived - s.RateReceived) / 1024.0 / seconds);
			s.RateSent = t.BytesSent;
			s.RateReceived = t.BytesReceived;
			s.RateStarted = now;
			for (auto& [id, shared] : s.Link.Objects) {
				uint64_t bits = s.States.Sender.BitsOf(shared.Index);
				for (const Peer& p : s.Peers) bits += p.States.Sender.BitsOf(shared.Index);
				shared.KBs = bits >= shared.LastBits ? static_cast<float>((bits - shared.LastBits) / 8.0 / 1024.0 / seconds) : 0.0f;
				shared.LastBits = bits;
			}
			for (Player& p : s.Players) {
				if (s.CurrentRole == Role::Server) {
					if (const Peer* peer = PeerOfPlayer(p.Id)) { p.PingMs = s.Net.RoundTrip(peer->Transport); p.LossPercent = peer->States.Sender.Loss() * 100.0f; }
				}
				else if (p.Id == 1) p.PingMs = s.Net.RoundTrip(1);
			}
		}
	}

	namespace {
		// Finding games, the master server and hole punching (NetRawProtocol.h)
		void HandleRaw(const TransportEvent& event) {
			Session& s = S();
			Reader r(event.Data);
			const Raw::Type type = Raw::Open(r);
			std::string master;
			uint16_t masterPort = 0;
			const bool fromMaster = Master(master, masterPort) && event.Address == master && event.Port == masterPort;
			switch (type) {
				case Raw::GameInfo: {
					if (Now() > s.SearchUntil + 1.0) break;   // not looking
					const Raw::GameInfoData g = Raw::ReadInfo(r);
					if (!r.Ok() || g.Game != GameName() || g.Version != kProtocol) break;
					Listing l;
					l.Session = g.Session;
					l.Scene = g.Scene;
					l.Port = g.Port;
					l.Players = g.Players;
					l.MaxPlayers = g.MaxPlayers;
					l.MasterId = fromMaster ? g.Id : 0;
					l.Address = fromMaster ? g.Address : event.Address;
					// The same game twice (on the LAN and on the master): the first one
					const bool known = std::any_of(s.Found.begin(), s.Found.end(), [&](const Listing& f) { return f.Address == l.Address && f.Port == l.Port; });
					if (!known) {
						s.Found.push_back(l);
						LNX_LOG_INFO("Network: found '{0}' at {1}:{2} ({3}/{4} players{5})", l.Session, l.Address, l.Port, l.Players, l.MaxPlayers, l.Online() ? ", master server" : ", LAN");
					}
					break;
				}
				case Raw::Registered: {
					if (!fromMaster) break;
					const uint64_t id = r.U64();
					const std::string address = r.Str();
					const uint16_t port = r.U16();
					if (!r.Ok()) break;
					if (s.MasterIdValue != id) LNX_LOG_INFO("Network: listed on the master server (game {0}, seen as {1}:{2})", id, address, port);
					s.MasterIdValue = id;
					break;
				}
				case Raw::Punch: {
					// A client joins through the master: datagrams towards it open this side's router
					if (!fromMaster || s.CurrentRole != Role::Server) break;
					const std::string address = r.Str();
					const uint16_t port = r.U16();
					if (!r.Ok()) break;
					const Writer hole = Raw::Begin(Raw::Hole);
					for (int i = 0; i < 3; ++i) s.Net.SendRaw(address, port, hole.Data());
					LNX_LOG_INFO("Network: opening the way to {0}:{1} (master server)", address, port);
					break;
				}
				case Raw::Go: {
					if (!fromMaster || !s.WaitingGo) break;
					const std::string address = r.Str();
					const uint16_t port = r.U16();
					if (!r.Ok()) break;
					s.WaitingGo = false;
					std::string error;
					if (!s.Net.Connect(address, port, error)) { s.Error = error; break; }
					s.Port = port;
					LNX_LOG_INFO("Network: joining {0}:{1} through the master server", address, port);
					break;
				}
				default: break;
			}
		}

		// Server: answers who looks for games on the LAN, and tells the master it is there
		void Advertise() {
			Session& s = S();
			if (!s.Config.Public) return;
			std::vector<uint8_t> data;
			std::string from;
			uint16_t port = 0;
			for (int budget = 32; budget > 0 && s.Discovery.Receive(data, from, port); --budget) {
				if (!Raw::IsRaw(data.data(), data.size())) continue;
				Reader r(data);
				if (Raw::Open(r) != Raw::LanQuery) continue;
				const std::string game = r.Str();
				if (!r.Ok() || game != GameName()) continue;
				Writer w = Raw::Begin(Raw::GameInfo);
				Raw::WriteInfo(w, OurInfo());
				s.Discovery.SendTo(from, port, w.Data());
			}
			std::string master;
			uint16_t masterPort = 0;
			if (!Master(master, masterPort) || Now() < s.NextRegister) return;
			s.NextRegister = Now() + 3.0;
			Writer w = Raw::Begin(Raw::Register);
			Raw::WriteInfo(w, OurInfo());
			s.Net.SendRaw(master, masterPort, w.Data());   // from the game's socket: the master sees the address players need
		}

		void BeginJoin(uint16_t port) {
			Session& s = S();
			s.Net.Simulated = { s.Config.SimulatedLatencyMs, s.Config.SimulatedJitterMs, s.Config.SimulatedLossPercent };
			s.CurrentRole = Role::Client;
			s.CurrentState = State::Connecting;
			s.Port = port;
			s.Local = 0;
			s.ReadySent = false;
			s.States.Reset();
			s.Rejected = false;
			s.ConnectStarted = Now();
			s.Error.clear();
			s.SessionProps.clear();
		}
	}

	// ========================================================================
	// Session
	// ========================================================================

	Settings& GetSettings() { return S().Config; }

	bool Host(uint16_t port, std::string* error) {
		Session& s = S();
		Leave();
		std::string why;
		if (!s.Net.Host(port, s.Config.MaxPlayers, why, s.Config.BindAddress)) {
			s.Error = why;
			if (error) *error = why;
			Status("Failed", why);
			return false;
		}
		s.Net.Simulated = { s.Config.SimulatedLatencyMs, s.Config.SimulatedJitterMs, s.Config.SimulatedLossPercent };
		s.CurrentRole = Role::Server;
		s.CurrentState = State::Connected;
		s.Local = 1;
		s.Port = port;
		s.NextPlayer = 2;
		s.Started = Now();
		s.SceneSerial = 1;
		s.Error.clear();
		Player host;
		host.Id = 1;
		host.Name = s.Config.PlayerName;
		host.InScene = true;
		s.Players = { host };
		s.SessionProps.clear();
		s.Corrections = 0;
		s.Link.DespawnedSceneObjects.clear();
		// Found by LAN searches (a second host on this machine shares the port: it is not found)
		s.NextRegister = 0.0;
		s.MasterIdValue = 0;
		if (s.Config.Public) {
			std::string why2;
			if (!s.Discovery.Open(s.Config.DiscoveryPort, s.Config.BindAddress, why2)) LNX_LOG_WARN("Network: LAN searches will not find this game ({0})", why2);
		}
		Status("Hosting", "port " + std::to_string(port));
		return true;
	}

	bool Join(const std::string& address, uint16_t port, std::string* error) {
		Session& s = S();
		Leave();
		std::string why;
		if (!s.Net.Connect(address, port, why)) {
			s.Error = why;
			if (error) *error = why;
			Status("Failed", why);
			return false;
		}
		BeginJoin(port);
		LNX_LOG_INFO("Network: joining {0}:{1}", address, port);
		return true;
	}

	void Leave() {
		Session& s = S();
		if (s.CurrentRole == Role::Offline) return;
		std::string master;
		uint16_t masterPort = 0;
		if (s.CurrentRole == Role::Server && s.MasterIdValue && Master(master, masterPort)) s.Net.SendRaw(master, masterPort, Raw::Begin(Raw::Unregister).Data());
		s.Discovery.Close();
		s.MasterIdValue = 0;
		s.WaitingGo = false;
		s.Net.Close();
		s.CurrentRole = Role::Offline;
		s.CurrentState = State::Offline;
		s.Players.clear();
		s.Peers.clear();
		s.Local = 0;
		s.SceneOfServer.clear();
		for (auto& [id, shared] : s.Link.Objects) { shared.Samples.clear(); }
		Status("Disconnected", "left");
	}

	void Shutdown() {
		Leave();
		S().Net.Close();   // a search's socket
		S().Found.clear();
		S().SearchUntil = 0.0;
		S().Events.clear();
		S().Link = {};
	}

	Role GetRole() { return S().CurrentRole; }
	State GetState() { return S().CurrentState; }
	bool IsServer() { return S().CurrentRole == Role::Server; }
	bool IsClient() { return S().CurrentRole == Role::Client; }
	bool IsConnected() { return S().CurrentState == State::Connected; }
	uint32_t LocalPlayer() { return S().Local; }
	const std::vector<Player>& GetPlayers() { return S().Players; }
	const Player* FindPlayer(uint32_t id) { return FindPlayerMutable(id); }
	std::string LastError() { return S().Error; }
	uint16_t GetPort() { return S().Port; }

	Stats GetStats() {
		Session& s = S();
		Stats out;
		const TransportStats& t = s.Net.Stats();
		out.BytesSent = t.BytesSent;
		out.BytesReceived = t.BytesReceived;
		out.PacketsDropped = t.PacketsDropped;
		out.SentKBs = s.SentKBs;
		out.ReceivedKBs = s.ReceivedKBs;
		out.Objects = static_cast<uint32_t>(s.Link.Objects.size());
		out.PingMs = s.CurrentRole == Role::Client ? s.Net.RoundTrip(1) : 0.0f;
		out.Corrections = s.Corrections;
		const auto add = [&](const StateSender& sender) { out.Sent += sender.Written(); out.Waiting += sender.Waiting(); out.LossPercent = std::max(out.LossPercent, sender.Loss() * 100.0f); };
		if (s.CurrentRole == Role::Client) add(s.States.Sender);
		for (const Peer& p : s.Peers) add(p.States.Sender);
		return out;
	}

	// ========================================================================
	// Objects
	// ========================================================================

	Entity Spawn(const std::string& prefab, const glm::vec3& position, const glm::vec3& rotationDegrees, uint32_t owner) {
		Session& s = S();
		if (s.CurrentRole == Role::Client) {
			if (s.CurrentState != State::Connected) return {};
			Writer w;
			w.U8(SpawnRequest);
			w.Str(prefab);
			w.Vec3(position);
			w.Vec3(rotationDegrees);
			SendTo(1, Channel::Reliable, w);
			return {};
		}
		if (s.CurrentRole == Role::Offline) {
			// Offline the game still works: a plain spawn
			if (!s.Link.Active) return {};
			Entity e = Instantiate(*s.Link.Active, prefab, position);
			if (e) e.GetComponent<TransformComponent>().Rotation += glm::radians(rotationDegrees);
			return e;
		}
		return ServerSpawn(prefab, position, rotationDegrees, owner);
	}

	std::vector<ObjectInfo> GetObjects() {
		std::vector<ObjectInfo> out;
		for (const auto& [id, shared] : S().Link.Objects) {
			Entity e = EntityOf(id);
			const NetworkObjectComponent* c = ObjectOf(e);
			if (c) out.push_back({ e, c->Owner, shared.KBs, shared.KBs <= 0.0f });
		}
		return out;
	}

	void Explode(const glm::vec3& center, float radius, float force, float upwards) {
		Session& s = S();
		if (!s.Link.Active || s.CurrentRole == Role::Client) return;
		PhysicsExplosion::Push(*s.Link.Active, center, radius, force, upwards);
		if (s.CurrentRole != Role::Server) return;
		Writer w;
		w.U8(ExplosionMsg);
		w.Vec3(center);
		w.F32(radius);
		w.F32(force);
		w.F32(upwards);
		SendToPlayers(w);
	}

	float BeginRewind(uint32_t player) {
		Session& s = S();
		EndRewind();
		const Peer* peer = s.CurrentRole == Role::Server ? PeerOfPlayer(player) : nullptr;
		PhysicsWorld* physics = PhysicsCore::Get().GetWorld();
		if (!peer || !s.Link.Active || !physics || !physics->GetDynamicsWorld()) return 0.0f;
		const double now = Now() - s.Started;
		const double trip = s.Net.RoundTrip(peer->Transport) * 0.001;
		// From where they are to where they were
		std::unordered_map<entt::entity, btTransform> moves;
		for (auto& [id, shared] : s.Link.Objects) {
			Entity e = EntityOf(id);
			const NetworkObjectComponent* c = ObjectOf(e);
			if (!c || c->Owner == player || shared.History.empty()) continue;
			const double at = now - std::min(1.0, trip + ShownLate(shared));
			const auto& history = shared.History;
			size_t i = 0;
			while (i + 1 < history.size() && history[i + 1].Time <= at) ++i;
			const Sample& a = history[i];
			const Sample& b = history[std::min(i + 1, history.size() - 1)];
			const float k = static_cast<float>(std::clamp((at - a.Time) / std::max(1e-6, b.Time - a.Time), 0.0, 1.0));
			const glm::vec3 p = glm::mix(a.P, b.P, k);
			const glm::quat r = glm::slerp(a.R, b.R, k);
			const auto& t = e.GetComponent<TransformComponent>();
			const glm::quat turn = r * glm::inverse(glm::quat(t.Rotation));
			const glm::vec3 shift = p - turn * t.Translation;
			moves[static_cast<entt::entity>(e)] = btTransform(btQuaternion(turn.x, turn.y, turn.z, turn.w), btVector3(shift.x, shift.y, shift.z));
		}
		btDiscreteDynamicsWorld* world = physics->GetDynamicsWorld();
		btCollisionObjectArray& bodies = world->getCollisionObjectArray();
		for (int i = 0; i < bodies.size(); ++i) {
			auto move = moves.find(BodyOwner::Of(bodies[i]));
			if (move == moves.end()) continue;
			s.Rewound.push_back({ bodies[i], bodies[i]->getWorldTransform() });
			bodies[i]->setWorldTransform(move->second * bodies[i]->getWorldTransform());
			world->updateSingleAabb(bodies[i]);
		}
		return static_cast<float>(std::min(1.0, trip + s.Config.InterpolationDelay));
	}

	void EndRewind() {
		Session& s = S();
		if (s.Rewound.empty()) return;
		PhysicsWorld* physics = PhysicsCore::Get().GetWorld();
		btDiscreteDynamicsWorld* world = physics ? physics->GetDynamicsWorld() : nullptr;
		if (world) {
			// A body that was taken away meanwhile is not in the world any more
			const btCollisionObjectArray& bodies = world->getCollisionObjectArray();
			for (const Session::Moved& m : s.Rewound) {
				if (bodies.findLinearSearch(m.Body) >= bodies.size()) continue;
				m.Body->setWorldTransform(m.Was);
				world->updateSingleAabb(m.Body);
			}
		}
		s.Rewound.clear();
	}

	bool Despawn(Entity entity) {
		Session& s = S();
		NetworkObjectComponent* c = ObjectOf(entity);
		if (!c) {
			if (entity && s.CurrentRole == Role::Offline && s.Link.Active) { s.Link.Active->DestroyEntity(entity); return true; }
			return false;
		}
		const uint64_t id = c->NetID;
		Writer w;
		w.U8(DespawnMsg);
		w.U64(id);
		if (s.CurrentRole == Role::Client) {
			if (c->Owner != s.Local) return false;
			SendTo(1, Channel::Reliable, w);
			return true;
		}
		if (c->Prefab.empty()) s.Link.DespawnedSceneObjects.insert(id);
		DestroyShared(id);
		if (s.CurrentRole == Role::Server) SendToPlayers(w);
		return true;
	}

	uint32_t GetOwner(Entity entity) {
		const NetworkObjectComponent* c = ObjectOf(entity);
		return c ? c->Owner : 0;
	}

	bool SetOwner(Entity entity, uint32_t owner) {
		NetworkObjectComponent* c = ObjectOf(entity);
		if (!c || S().CurrentRole == Role::Client) return false;
		c->Owner = owner;
		// It comes from another machine now: what the one before sent does not count, and everybody gets it whole
		Shared& shared = S().Link.Objects[c->NetID];
		shared.Samples.clear();
		shared.Tracks.clear();
		shared.SeqP = shared.SeqR = shared.SeqS = shared.SeqAny = 0;
		shared.HasP = false;
		shared.LastClientTime = -1.0;
		for (Peer& p : S().Peers) p.States.Sender.Forget(shared.Index);
		Writer w;
		w.U8(OwnerMsg);
		w.U64(c->NetID);
		w.U32(owner);
		if (S().CurrentRole == Role::Server) SendToPlayers(w);
		return true;
	}

	bool HasAuthority(Entity entity) {
		Session& s = S();
		if (s.CurrentRole == Role::Offline) return true;
		const NetworkObjectComponent* c = ObjectOf(entity);
		if (!c) return s.CurrentRole == Role::Server;
		if (s.CurrentRole == Role::Server) return !OwnedRemotely(*c);
		return c->ClientAuthority && c->Owner == s.Local;
	}

	bool IsOwner(Entity entity) {
		Session& s = S();
		if (s.CurrentRole == Role::Offline) return true;
		const NetworkObjectComponent* c = ObjectOf(entity);
		if (!c) return s.CurrentRole == Role::Server;
		return c->Owner == s.Local || (c->Owner == 0 && s.CurrentRole == Role::Server);
	}

	Entity FindPlayerObject(uint32_t player) {
		// Their character: what they move themselves (Client Authority) before the rest, the oldest first
		SceneLink& link = S().Link;
		Entity best;
		bool bestMoves = false;
		uint64_t bestOrder = 0;
		for (auto& [id, shared] : link.Objects) {
			Entity e = EntityOf(id);
			const NetworkObjectComponent* c = ObjectOf(e);
			if (!c || c->Owner != player) continue;
			const bool moves = c->ClientAuthority;
			if (!best || (moves && !bestMoves) || (moves == bestMoves && shared.Order < bestOrder)) { best = e; bestMoves = moves; bestOrder = shared.Order; }
		}
		return best;
	}

	bool SetVar(Entity entity, const std::string& name, const Value& value) {
		Session& s = S();
		NetworkObjectComponent* c = ObjectOf(entity);
		if (!c || name.empty()) return false;
		const bool mine = s.CurrentRole == Role::Offline || s.CurrentRole == Role::Server || c->Owner == s.Local;
		if (!mine) return false;
		s.Link.Objects[c->NetID].Vars[name] = value;
		if (s.CurrentRole == Role::Offline) return true;
		Writer w;
		WriteVar(w, c->NetID, name, value);
		if (s.CurrentRole == Role::Server) SendToPlayers(w);
		else SendTo(1, Channel::Reliable, w);
		return true;
	}

	bool GetVar(Entity entity, const std::string& name, Value& out) {
		const NetworkObjectComponent* c = ObjectOf(entity);
		if (!c) return false;
		auto it = S().Link.Objects.find(c->NetID);
		if (it == S().Link.Objects.end()) return false;
		auto var = it->second.Vars.find(name);
		if (var == it->second.Vars.end()) return false;
		out = var->second;
		return true;
	}

	void SendEvent(Entity entity, const std::string& name, float value, const std::string& text, int target) {
		Session& s = S();
		const NetworkObjectComponent* c = ObjectOf(entity);
		const uint64_t id = c ? c->NetID : 0;
		if (s.CurrentRole == Role::Server) { ServerEvent(s.Local, target, id, name, value, text); return; }
		if (s.CurrentRole == Role::Client && s.CurrentState == State::Connected) {
			Writer w;
			w.U8(EventMsg);
			w.U32(static_cast<uint32_t>(target));
			w.U64(id);
			w.Str(name);
			w.F32(value);
			w.Str(text);
			SendTo(1, Channel::Reliable, w);
			return;
		}
		// Offline: to this machine
		if (s.CurrentRole == Role::Offline && target != ToOthers) {
			Pending p;
			p.Event.What = GameEvent::Kind::NetworkMessage;
			p.Event.Name = name;
			p.Event.Text = text;
			p.Event.Value = glm::vec4(value, 0.0f, 0.0f, 0.0f);
			p.Target = id;
			s.Events.push_back(p);
		}
	}

	bool LoadScene(const std::string& scene) {
		if (S().CurrentRole == Role::Client) return false;
		ScriptingEngine::RequestSceneLoad(scene);   // the next scene attached is sent to the players
		return true;
	}

	// ========================================================================
	// NetworkSystem
	// ========================================================================

	void AttachScene(Scene& scene) {
		Session& s = S();
		const std::string path = NetworkScenePath(SaveGame::GetCurrentScene());
		s.Link.Active = &scene;
		s.Link.Path = path;
		s.Link.Objects.clear();
		s.Link.ByIndex.clear();
		s.Link.Gone.clear();
		s.Link.NextIndex = 1;
		s.Link.Sky.clear();
		s.Link.SkyTracks.clear();
		s.Rewound.clear();
		s.Link.Warned.clear();
		s.Link.DespawnedSceneObjects.clear();   // a scene loaded again is whole again
		// The entities of the scene file: shared by their ID
		auto view = Reg(scene).view<IDComponent, NetworkObjectComponent>();
		for (auto handle : view) {
			Entity e{ handle, &scene };
			auto& c = view.get<NetworkObjectComponent>(handle);
			c.Prefab.clear();
			c.Owner = 0;
			const uint64_t id = static_cast<uint64_t>(view.get<IDComponent>(handle).ID);
			Track(e, id);
			if (s.CurrentRole != Role::Client) GiveIndex(id);   // (offline too: it can become a server)
		}
		if (s.CurrentRole == Role::Server) {
			// A new scene on the server: every player goes there
			++s.SceneSerial;
			s.Link.DespawnedSceneObjects.clear();
			Writer w;
			w.U8(LoadSceneMsg);
			w.Str(path);
			w.U32(s.SceneSerial);
			for (Peer& p : s.Peers) p.InScene = false;
			for (Player& p : s.Players) p.InScene = p.Id == s.Local;
			SendToPlayers(w, 0, false);
		}
		if (s.CurrentRole == Role::Client) SendReadyIfInScene();
	}

	void DetachScene(Scene& scene) {
		SceneLink& link = S().Link;
		if (link.Active != &scene) return;
		link.Active = nullptr;
		link.Objects.clear();
		link.ByIndex.clear();
		S().Rewound.clear();
	}

	void Receive(Scene& scene) {
		Session& s = S();
		if (s.Link.Active != &scene) return;
		if (s.CurrentRole != Role::Offline || s.Net.IsOpen()) {
			std::vector<TransportEvent> events;
			s.Net.Simulated = { s.Config.SimulatedLatencyMs, s.Config.SimulatedJitterMs, s.Config.SimulatedLossPercent };   // (they change while it runs)
			s.Net.Poll(events);
			for (const TransportEvent& event : events) {
				if (event.What == TransportEvent::Type::Raw) HandleRaw(event);
				else if (s.CurrentRole == Role::Server) HandleServer(event);
				else if (s.CurrentRole == Role::Client) HandleClient(event);
			}
			if (s.CurrentRole == Role::Server) Advertise();
			if (s.CurrentRole == Role::Client && s.CurrentState == State::Connecting && Now() - s.ConnectStarted > s.Config.TimeoutSeconds) {
				s.Error = "the server did not answer";
				s.Net.Close();
				s.CurrentRole = Role::Offline;
				s.CurrentState = State::Offline;
				Status("Failed", s.Error);
			}
			if (s.CurrentRole != Role::Offline) UpdateRates();
		}
		Interpolate(scene);
		Deliver(scene);
	}

	void Send(Scene& scene) {
		Session& s = S();
		if (s.Link.Active != &scene || s.CurrentRole == Role::Offline) return;
		EndRewind();
		auto& registry = Reg(scene);

		if (s.CurrentRole == Role::Server) {
			// Destroyed on the server by anything (scripts, blueprints, lifetime): gone for everyone
			std::vector<uint64_t> gone;
			for (auto& [id, shared] : s.Link.Objects)
				if (!StillThere(registry, shared.Handle, id)) gone.push_back(id);
			for (uint64_t id : gone) {
				const bool fromScene = (id >> 63) == 0;
				ForgetIndex(s.Link.Objects[id].Index);
				s.Link.Objects.erase(id);
				if (fromScene) s.Link.DespawnedSceneObjects.insert(id);
				Writer w;
				w.U8(DespawnMsg);
				w.U64(id);
				SendToPlayers(w);
			}
		}
		if (s.CurrentRole == Role::Server) {
			// Network objects made another way than net.Spawn: only this machine has them
			for (auto handle : registry.view<NetworkObjectComponent>()) {
				const auto& c = registry.get<NetworkObjectComponent>(handle);
				if (c.NetID || !s.Link.Warned.insert(static_cast<uint64_t>(handle)).second) continue;
				LNX_LOG_WARN("Network: '{0}' has a Network Object but was not spawned with net.Spawn: the other players don't see it",
					Entity(handle, &scene).GetName());
			}
		}

		const double now = Now();
		if (now < s.NextTick) { s.Net.Flush(); return; }
		s.NextTick = std::max(s.NextTick + 1.0 / s.Config.TickRate, now - 0.5 / s.Config.TickRate);

		++s.Link.Tick;
		const double time = now - s.Started;
		if (s.CurrentRole == Role::Server) {
			// The state of everything once; then to each player what it lacks
			struct Out { StateItem Item; const NetworkObjectComponent* Object; };
			std::vector<Out> all;
			all.reserve(s.Link.Objects.size() + 1);
			for (auto& [id, shared] : s.Link.Objects) {
				Entity e = EntityOf(id);
				const NetworkObjectComponent* c = ObjectOf(e);
				if (!c || !shared.Index) continue;
				SendNewGround(id, e, shared, [](const Writer& ground) { SendToPlayers(ground); });
				const auto& t = e.GetComponent<TransformComponent>();
				StateItem item;
				item.Index = shared.Index;
				item.HasTransform = c->SyncTransform;
				item.P = t.Translation;
				item.R = glm::quat(t.Rotation);
				item.S = t.Scale;
				if (OwnedRemotely(*c)) {
					// Decided by a client: the newest it sent, not the delayed view of the server
					if (shared.HasP) { item.P = shared.Latest.P; item.R = shared.Latest.R; item.S = shared.Latest.S; }
					for (const auto& [slot, track] : shared.Tracks) if (!track.Keys.empty()) shared.Slots[slot] = track.Keys.back().Value;
				}
				else NetReplication::Gather(e, shared.Slots);
				item.Slots = &shared.Slots;
				if (c->SyncTransform) {
					shared.History.push_back({ time, item.P, item.R, item.S });
					while (shared.History.size() > 2 && shared.History[1].Time < time - 1.1) shared.History.pop_front();
				}
				all.push_back({ item, c });
			}
			if (s.Config.SyncSky) {
				NetReplication::GatherScene(time, s.Link.Sky);
				StateItem sky;
				sky.HasTransform = false;
				sky.Slots = &s.Link.Sky;
				all.push_back({ sky, nullptr });
			}
			constexpr uint32_t kFarEach = 6;   // ticks between two states of something beyond its detail distance
			std::vector<StateItem> items;
			for (Peer& peer : s.Peers) {
				if (!peer.InScene) continue;
				Entity body = FindPlayerObject(peer.PlayerId);
				const bool sees = static_cast<bool>(body);
				const glm::vec3 eye = sees ? body.GetComponent<TransformComponent>().Translation : glm::vec3(0.0f);
				items.clear();
				for (const Out& out : all) {
					StateItem item = out.Item;
					if (const NetworkObjectComponent* c = out.Object) {
						if (c->ClientAuthority && c->Owner == peer.PlayerId) continue;   // they move it
						const float distance = sees ? glm::length(item.P - eye) : 0.0f;
						if (c->DetailDistance > 0.0f && distance > c->DetailDistance && (s.Link.Tick + item.Index) % kFarEach != 0) continue;
						item.Importance = std::max(0.01f, c->Priority) / (1.0f + distance / 20.0f) * (c->Owner == peer.PlayerId ? 4.0f : 1.0f);
					}
					items.push_back(item);
				}
				SendStates(peer.States, peer.Transport, time, items);
			}
		}
		else if (s.CurrentState == State::Connected && s.ReadySent) {
			std::vector<StateItem> mine;
			for (auto& [id, shared] : s.Link.Objects) {
				Entity e = EntityOf(id);
				const NetworkObjectComponent* c = ObjectOf(e);
				if (!c || !shared.Index || !c->ClientAuthority || c->Owner != s.Local) continue;
				SendNewGround(id, e, shared, [](const Writer& ground) { SendTo(1, Channel::Reliable, ground); });
				NetReplication::Gather(e, shared.Slots);
				const auto& t = e.GetComponent<TransformComponent>();
				StateItem item;
				item.Index = shared.Index;
				item.HasTransform = c->SyncTransform;
				item.P = t.Translation;
				item.R = glm::quat(t.Rotation);
				item.S = t.Scale;
				item.Slots = &shared.Slots;
				mine.push_back(item);
			}
			SendStates(s.States, 1, now - s.ConnectStarted, mine);
		}
		s.Net.Flush();
	}

	// ========================================================================
	// Lobby
	// ========================================================================

	void SetReady(bool ready) {
		Session& s = S();
		Player* me = FindPlayerMutable(s.Local);
		if (s.CurrentRole == Role::Offline || !me || me->Ready == ready) return;
		me->Ready = ready;
		LobbyEvent(s.Local);
		Writer w;
		w.U8(ReadyMsg);
		if (s.CurrentRole == Role::Server) { w.U32(s.Local); w.U8(ready ? 1 : 0); SendToPlayers(w, 0, false); }
		else { w.U8(ready ? 1 : 0); SendTo(1, Channel::Reliable, w); }
	}

	bool IsReady(uint32_t player) { const Player* p = FindPlayerMutable(player); return p && p->Ready; }

	bool AllReady() {
		const auto& players = S().Players;
		return !players.empty() && std::all_of(players.begin(), players.end(), [](const Player& p) { return p.Ready; });
	}

	bool SetPlayerProperty(uint32_t player, const std::string& key, const std::string& value) {
		Session& s = S();
		Player* p = FindPlayerMutable(player);
		if (s.CurrentRole == Role::Offline || !p || key.empty()) return false;
		if (player != s.Local && s.CurrentRole != Role::Server) return false;   // only the server changes the others
		p->Properties[key] = value;
		LobbyEvent(player);
		Writer w;
		w.U8(PlayerProp);
		if (s.CurrentRole == Role::Server) { w.U32(player); w.Str(key); w.Str(value); SendToPlayers(w, 0, false); }
		else { w.Str(key); w.Str(value); SendTo(1, Channel::Reliable, w); }
		return true;
	}

	std::string GetPlayerProperty(uint32_t player, const std::string& key) {
		const Player* p = FindPlayerMutable(player);
		if (!p) return {};
		auto it = p->Properties.find(key);
		return it != p->Properties.end() ? it->second : std::string();
	}

	bool SetSessionProperty(const std::string& key, const std::string& value) {
		Session& s = S();
		if (s.CurrentRole != Role::Server || key.empty()) return false;
		s.SessionProps[key] = value;
		LobbyEvent(0);
		Writer w;
		w.U8(SessionProp);
		w.Str(key);
		w.Str(value);
		SendToPlayers(w, 0, false);
		return true;
	}

	std::string GetSessionProperty(const std::string& key) {
		auto it = S().SessionProps.find(key);
		return it != S().SessionProps.end() ? it->second : std::string();
	}

	// ========================================================================
	// Finding games
	// ========================================================================

	bool FindGames(float seconds) {
		Session& s = S();
		if (s.CurrentRole != Role::Offline) return false;   // in a game already
		std::string error;
		if (!s.Net.Open(error)) { s.Error = error; return false; }
		s.Found.clear();
		s.SearchUntil = Now() + std::max(0.1f, seconds);
		Writer q = Raw::Begin(Raw::LanQuery);
		q.Str(GameName());
		s.Net.SendRaw("255.255.255.255", s.Config.DiscoveryPort, q.Data());
		s.Net.SendRaw("127.0.0.1", s.Config.DiscoveryPort, q.Data());   // (broadcasts do not reach this machine's loopback)
		std::string master;
		uint16_t masterPort = 0;
		if (Master(master, masterPort)) {
			Writer l = Raw::Begin(Raw::List);
			l.Str(GameName());
			s.Net.SendRaw(master, masterPort, l.Data());
		}
		LNX_LOG_INFO("Network: looking for games ({0:.1f} s{1})", seconds, s.Config.MasterServer.empty() ? "" : ", LAN and master server");
		return true;
	}

	bool IsSearching() { return Now() < S().SearchUntil; }
	const std::vector<Listing>& FoundGames() { return S().Found; }
	uint64_t MasterId() { return S().MasterIdValue; }

	bool JoinListing(const Listing& game) {
		if (!game.Online()) return Join(game.Address, game.Port);
		Session& s = S();
		std::string master;
		uint16_t masterPort = 0;
		if (!Master(master, masterPort)) { s.Error = "no master server"; return false; }
		Leave();
		std::string error;
		if (!s.Net.Open(error)) { s.Error = error; Status("Failed", error); return false; }
		// The master tells the host to open its way to this socket, then tells us to Go
		Writer w = Raw::Begin(Raw::ConnectRequest);
		w.U64(game.MasterId);
		s.Net.SendRaw(master, masterPort, w.Data());
		BeginJoin(game.Port);
		s.WaitingGo = true;
		LNX_LOG_INFO("Network: joining '{0}' through the master server", game.Session);
		return true;
	}

}
