#include "stpch.h"
#include "NetSession.h"

#include "NetBuffer.h"
#include "NetRawProtocol.h"
#include "NetTransport.h"

#include "Asset/Prefab.h"
#include "Core/UUID.h"
#include "Gameplay/GameEvents.h"
#include "Log/Log.h"
#include "Physics/Components/RigidBodyComponent.h"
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
		constexpr uint32_t kProtocol = 2;
		constexpr size_t kSnapshotBytes = 1100;   // under the usual UDP payload

		enum Msg : uint8_t {
			Hello = 1, Welcome, Reject, PlayerJoined, PlayerLeft, LoadSceneMsg, SceneReady, Synced,
			SpawnMsg, DespawnMsg, OwnerMsg, VarMsg, EventMsg, Snapshot, ClientMove, SpawnRequest,
			PlayerProp, ReadyMsg, SessionProp, Correction
		};

		entt::registry& Reg(Scene& scene) { return *scene.GetContext().Registry; }

		double Now() {
			return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
		}

		struct Sample { double Time; glm::vec3 P; glm::quat R; glm::vec3 S; };

		struct Shared {
			entt::entity Handle = entt::null;
			std::map<std::string, Value> Vars;
			std::deque<Sample> Samples;     // what arrived, to show between two of them
			bool Driven = false;            // moved by the network here (kinematic body, character left alone)
			uint64_t Order = 0;             // when it became shared here (FindPlayerObject: the first one)
			glm::vec3 Velocity{ 0.0f };     // of the last two samples: late snapshots keep it moving
			glm::vec3 LastAccepted{ 0.0f }; // server: the last move of its client that passed Max Speed
			double LastClientTime = -1.0;
		};

		struct SceneLink {
			Scene* Active = nullptr;
			std::string Path;
			std::unordered_map<uint64_t, Shared> Objects;
			std::set<uint64_t> DespawnedSceneObjects;   // server: entities of the scene file it destroyed
			std::set<uint64_t> Warned;
		};

		struct Peer {
			uint32_t Transport = 0;
			uint32_t PlayerId = 0;       // 0 until it said Hello
			bool InScene = false;
			std::string Name;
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
			double ClockOffset = 0.0;          // client: server time - local time
			bool ClockSet = false;
			double NextTick = 0.0;
			double ConnectStarted = 0.0;
			std::deque<Pending> Events;        // for the scripts, once a scene is there
			std::map<std::string, std::string> SessionProps;
			uint32_t Corrections = 0;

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
			if (!samples.empty()) {
				const double dt = sample.Time - samples.back().Time;
				if (dt > 1e-4) shared.Velocity = (sample.P - samples.back().P) / static_cast<float>(dt);
			}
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

		// ---- Objects ----

		void Track(Entity e, uint64_t id) {
			auto& c = e.GetComponent<NetworkObjectComponent>();
			c.NetID = id;
			static uint64_t s_Order = 0;
			Shared& shared = S().Link.Objects[id];
			shared.Handle = static_cast<entt::entity>(e);
			shared.Order = ++s_Order;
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
			static std::unordered_map<std::string, Ref<Prefab>> cache;
			const std::string path = Project::ResolveAssetPath(prefabPath).string();
			Ref<Prefab>& prefab = cache[path];
			if (!prefab) prefab = Prefab::LoadFromFile(path);
			if (!prefab) { cache.erase(path); LNX_LOG_WARN("Network: prefab not found: {0}", prefabPath); return {}; }
			Ref<Scene> ref(&scene, [](Scene*) {});   // not owned
			Entity e = prefab->Instantiate(ref, position);
			if (e && !e.HasComponent<NetworkObjectComponent>()) e.AddComponent<NetworkObjectComponent>();
			return e;
		}

		void DestroyShared(uint64_t id) {
			SceneLink& link = S().Link;
			Entity e = EntityOf(id);
			link.Objects.erase(id);
			if (e) link.Active->DestroyEntity(e);
		}

		// ---- Server ----

		void SendFullState(Peer& peer) {
			SceneLink& link = S().Link;
			Writer w;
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
			}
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
			Writer w;
			WriteSpawn(w, id, e);
			SendToPlayers(w);
			return e;
		}

		void HandleServer(const TransportEvent& event) {
			Session& s = S();
			if (event.What == TransportEvent::Type::Connected) {
				s.Peers.push_back({ event.Peer, 0, false, {} });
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
				case ClientMove: {
					const double clientTime = r.F64();
					const uint16_t n = r.U16();
					const double now = Now();
					for (uint16_t i = 0; i < n && r.Ok(); ++i) {
						const uint64_t id = r.U64();
						Sample sample{ now, r.Vec3(), r.Quat(), r.Vec3() };
						if (!r.Ok()) break;
						Entity e = EntityOf(id);
						NetworkObjectComponent* c = ObjectOf(e);
						if (!c || !c->ClientAuthority || c->Owner != sender) continue;
						// Max Speed: a move faster than it can be goes back where it was (a cheat or a glitch)
						Shared& shared = s.Link.Objects[id];
						if (c->MaxSpeed > 0.0f && shared.LastClientTime >= 0.0) {
							const double dt = std::max(0.0, clientTime - shared.LastClientTime);
							const float allowed = c->MaxSpeed * static_cast<float>(dt) * 1.25f + 0.25f;
							if (glm::length(sample.P - shared.LastAccepted) > allowed) {
								++s.Corrections;
								w.Clear();
								w.U8(Correction);
								w.U64(id);
								w.Vec3(shared.LastAccepted);
								SendTo(peer->Transport, Channel::Reliable, w);
								continue;
							}
						}
						shared.LastAccepted = sample.P;
						shared.LastClientTime = clientTime;
						PushSample(shared, sample);
					}
					break;
				}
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
					const std::string prefab = r.Str();
					const uint32_t owner = r.U32();
					const glm::vec3 p = r.Vec3(), rot = r.Vec3(), scale = r.Vec3();
					if (!r.Ok() || !s.Link.Active || EntityOf(id)) break;
					Entity e = Instantiate(*s.Link.Active, prefab, p);
					if (!e) break;
					auto& c = e.GetComponent<NetworkObjectComponent>();
					c.Prefab = prefab;
					c.Owner = owner;
					auto& t = e.GetComponent<TransformComponent>();
					t.Rotation = rot;
					t.Scale = scale;
					Track(e, id);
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
					if (NetworkObjectComponent* c = ObjectOf(EntityOf(id)); c && r.Ok()) c->Owner = owner;
					break;
				}
				case VarMsg: {
					const uint64_t id = r.U64();
					const std::string name = r.Str();
					const Value value = ReadValue(r);
					if (r.Ok() && EntityOf(id)) s.Link.Objects[id].Vars[name] = value;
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
				case Snapshot: {
					const double serverTime = r.F64();
					const uint16_t n = r.U16();
					if (!r.Ok()) break;
					// The clock of the server as seen here: the fastest packet tells it best
					const double offset = serverTime - Now();
					if (!s.ClockSet || offset > s.ClockOffset) s.ClockOffset = offset;
					else s.ClockOffset += (offset - s.ClockOffset) * 0.02;
					s.ClockSet = true;
					for (uint16_t i = 0; i < n && r.Ok(); ++i) {
						const uint64_t id = r.U64();
						Sample sample{ serverTime, r.Vec3(), r.Quat(), r.Vec3() };
						if (!r.Ok()) break;
						Entity e = EntityOf(id);
						NetworkObjectComponent* c = ObjectOf(e);
						if (!c || (c->ClientAuthority && c->Owner == s.Local)) continue;
						auto& samples = s.Link.Objects[id].Samples;
						if (!samples.empty() && samples.back().Time >= serverTime) continue;   // late, or the same
						PushSample(s.Link.Objects[id], sample);
					}
					break;
				}
				default: break;
			}
		}

		// Shows what the network moves a little in the past, between the two samples around that time
		void Interpolate(Scene& scene) {
			Session& s = S();
			const double now = Now();
			for (auto& [id, shared] : s.Link.Objects) {
				Entity e = EntityOf(id);
				NetworkObjectComponent* c = ObjectOf(e);
				if (!c) continue;
				const bool driven = c->SyncTransform && !HasAuthority(e);
				Drive(e, shared, driven);
				if (!driven || shared.Samples.empty()) continue;
				const double at = (s.CurrentRole == Role::Client ? now + s.ClockOffset : now) - s.Config.InterpolationDelay;
				auto& samples = shared.Samples;
				while (samples.size() >= 2 && samples[1].Time <= at) samples.pop_front();
				auto& t = e.GetComponent<TransformComponent>();
				const Sample& a = samples.front();
				if (samples.size() == 1 || at <= a.Time) {
					// Snapshots late: on its last speed for a moment, then it waits
					const float ahead = samples.size() == 1 && at > a.Time ? static_cast<float>(std::min(at - a.Time, 0.25)) : 0.0f;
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

		void WriteTransform(Writer& w, uint64_t id, const glm::vec3& p, const glm::quat& r, const glm::vec3& scale) {
			w.U64(id);
			w.Vec3(p);
			w.Quat(r);
			w.Vec3(scale);
		}

		// Snapshots in packets that fit a datagram
		void SendSnapshots(uint32_t transport, uint8_t type, double time, const std::vector<std::pair<uint64_t, Sample>>& objects) {
			size_t at = 0;
			while (at < objects.size()) {
				Writer w;
				w.U8(type);
				w.F64(time);
				const size_t count = std::min<size_t>(objects.size() - at, (kSnapshotBytes - 11) / 48);
				w.U16(static_cast<uint16_t>(count));
				for (size_t i = 0; i < count; ++i) {
					const auto& [id, sample] = objects[at + i];
					WriteTransform(w, id, sample.P, sample.R, sample.S);
				}
				SendTo(transport, Channel::Unreliable, w);
				at += count;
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
			for (Player& p : s.Players) {
				if (s.CurrentRole == Role::Server) { if (const Peer* peer = PeerOfPlayer(p.Id)) p.PingMs = s.Net.RoundTrip(peer->Transport); }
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
			s.ClockSet = false;
			s.ReadySent = false;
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
		S().Link.Objects[c->NetID].Samples.clear();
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
		s.Link.Warned.clear();
		s.Link.DespawnedSceneObjects.clear();   // a scene loaded again is whole again
		// The entities of the scene file: shared by their ID
		auto view = Reg(scene).view<IDComponent, NetworkObjectComponent>();
		for (auto handle : view) {
			Entity e{ handle, &scene };
			auto& c = view.get<NetworkObjectComponent>(handle);
			c.Prefab.clear();
			c.Owner = 0;
			Track(e, static_cast<uint64_t>(view.get<IDComponent>(handle).ID));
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
	}

	void Receive(Scene& scene) {
		Session& s = S();
		if (s.Link.Active != &scene) return;
		if (s.CurrentRole != Role::Offline || s.Net.IsOpen()) {
			std::vector<TransportEvent> events;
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
		auto& registry = Reg(scene);

		if (s.CurrentRole == Role::Server) {
			// Destroyed on the server by anything (scripts, blueprints, lifetime): gone for everyone
			std::vector<uint64_t> gone;
			for (auto& [id, shared] : s.Link.Objects)
				if (!StillThere(registry, shared.Handle, id)) gone.push_back(id);
			for (uint64_t id : gone) {
				const bool fromScene = (id >> 63) == 0;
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

		if (s.CurrentRole == Role::Server) {
			const double time = now - s.Started;
			for (const Peer& peer : s.Peers) {
				if (!peer.InScene) continue;
				std::vector<std::pair<uint64_t, Sample>> objects;
				for (auto& [id, shared] : s.Link.Objects) {
					Entity e = EntityOf(id);
					const NetworkObjectComponent* c = ObjectOf(e);
					if (!c || !c->SyncTransform) continue;
					if (c->ClientAuthority && c->Owner == peer.PlayerId) continue;   // they move it
					// Moved by a client: the newest it sent, not the delayed view of the server
					if (OwnedRemotely(*c) && !shared.Samples.empty()) {
						objects.push_back({ id, shared.Samples.back() });
						continue;
					}
					const auto& t = e.GetComponent<TransformComponent>();
					objects.push_back({ id, { 0.0, t.Translation, glm::quat(t.Rotation), t.Scale } });
				}
				SendSnapshots(peer.Transport, Snapshot, time, objects);
			}
		}
		else if (s.CurrentState == State::Connected && s.ReadySent) {
			std::vector<std::pair<uint64_t, Sample>> mine;
			for (auto& [id, shared] : s.Link.Objects) {
				Entity e = EntityOf(id);
				const NetworkObjectComponent* c = ObjectOf(e);
				if (!c || !c->SyncTransform || !c->ClientAuthority || c->Owner != s.Local) continue;
				const auto& t = e.GetComponent<TransformComponent>();
				mine.push_back({ id, { 0.0, t.Translation, glm::quat(t.Rotation), t.Scale } });
			}
			if (!mine.empty()) SendSnapshots(1, ClientMove, now, mine);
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
