#include "stpch.h"
#include "BlueprintExec.h"

#include "Network/NetSession.h"

// Blueprint nodes of multiplayer (Network/NetSession.h)

namespace Lunex::Blueprint::Detail {

	namespace {
		Pin Int(const char* name, float def = 0.0f) { return P(name, PinType::Int, glm::vec4(def)); }
		uint32_t Player(Exec& x, const Node& n, const char* pin) { const int v = x.I(n, pin); return v > 0 ? static_cast<uint32_t>(v) : 0u; }
	}

	void RegisterNetworkNodes(NodeRegistry& r) {
		const Pin target = Target();

		// ---- Events ----
		Define(r, "BP.OnNetworkEvent", "On Network Event", "Events", 200.0f,
			[](Node& n) { n.Outputs = { FlowOut(), P("Name", PinType::String), P("Value", PinType::Float), P("Text", PinType::String), Int("Sender") }; n.Properties["Name"] = ""; },
			[](Exec& x, const Node& n, const std::string&) { x.Then(n); })
			.Description = "A Send Network Event (or net.SendEvent) of another machine, or of this one. Name: only that event (empty: any)";
		Define(r, "BP.OnPlayerJoined", "On Player Joined", "Events", 180.0f,
			[](Node& n) { n.Outputs = { FlowOut(), Int("Player"), P("Name", PinType::String) }; },
			[](Exec& x, const Node& n, const std::string&) { x.Then(n); })
			.Description = "A player joined the session (the server and every client hear it)";
		Define(r, "BP.OnPlayerLeft", "On Player Left", "Events", 180.0f,
			[](Node& n) { n.Outputs = { FlowOut(), Int("Player"), P("Name", PinType::String) }; },
			[](Exec& x, const Node& n, const std::string&) { x.Then(n); })
			.Description = "A player left or lost the connection";
		NodeTypeInfo& status = Define(r, "BP.OnNetworkStatus", "On Network Status", "Events", 190.0f,
			[](Node& n) { n.Outputs = { FlowOut(), P("Status", PinType::String), P("Reason", PinType::String) }; n.Properties["Status"] = "Any"; },
			[](Exec& x, const Node& n, const std::string&) { x.Then(n); });
		status.Enums = { { "Status", { "Any", "Hosting", "Connected", "InScene", "Disconnected", "Failed", "Rejected" } } };
		status.Description = "The session of this machine changed. InScene: a client has the server's scene and objects";

		// ---- Session ----
		DefineAction(r, "BP.NetHost", "Host Game", "Network", 170.0f, { Int("Port", 7777.0f) }, { P("Started", PinType::Bool) }, [](Exec& x, const Node& n) {
			x.SetB(n, "Started", NetSession::Host(static_cast<uint16_t>(x.I(n, "Port"))));
		}).Description = "This machine becomes the server, in the scene that is running; the others join it";
		DefineAction(r, "BP.NetJoin", "Join Game", "Network", 190.0f, { Str("Address", "127.0.0.1"), Int("Port", 7777.0f) }, { P("Started", PinType::Bool) }, [](Exec& x, const Node& n) {
			x.SetB(n, "Started", NetSession::Join(x.S(n, "Address"), static_cast<uint16_t>(x.I(n, "Port"))));
		}).Description = "Connects to a server; On Network Status tells when it joined (Connected, then InScene) or failed";
		DefineAction(r, "BP.NetLeave", "Leave Game", "Network", 150.0f, {}, {}, [](Exec&, const Node&) { NetSession::Leave(); });
		DefinePure(r, "BP.NetInfo", "Network Info", "Network", 170.0f, {},
			{ P("Online", PinType::Bool), P("Server", PinType::Bool), P("Client", PinType::Bool), P("Connected", PinType::Bool), Int("Local Player"), Int("Players"), P("Ping", PinType::Float) },
			[](Exec& x, const Node& n) {
				x.SetB(n, "Online", NetSession::GetRole() != NetSession::Role::Offline);
				x.SetB(n, "Server", NetSession::IsServer());
				x.SetB(n, "Client", NetSession::IsClient());
				x.SetB(n, "Connected", NetSession::IsConnected());
				x.SetF(n, "Local Player", static_cast<float>(NetSession::LocalPlayer()));
				x.SetF(n, "Players", static_cast<float>(NetSession::GetPlayers().size()));
				x.SetF(n, "Ping", NetSession::GetStats().PingMs);
			});
		DefinePure(r, "BP.NetPlayerName", "Player Name", "Network", 160.0f, { Int("Player", 1.0f) }, { P("Name", PinType::String) }, [](Exec& x, const Node& n) {
			const NetSession::Player* p = NetSession::FindPlayer(Player(x, n, "Player"));
			x.SetS(n, "Name", p ? p->Name : std::string());
		});
		DefineAction(r, "BP.NetLoadScene", "Network Load Scene", "Network", 190.0f, { Str("Scene") }, { P("Loading", PinType::Bool) }, [](Exec& x, const Node& n) {
			x.SetB(n, "Loading", NetSession::LoadScene(x.S(n, "Scene")));
		}).Description = "Server: every player goes to this scene";

		// ---- Objects ----
		DefineAction(r, "BP.NetSpawn", "Network Spawn", "Network", 200.0f,
			{ Str("Prefab"), P("Position", PinType::Vec3), P("Rotation", PinType::Vec3), Int("Owner") }, { P("Spawned", PinType::Entity) }, [](Exec& x, const Node& n) {
				x.SetE(n, "Spawned", NetSession::Spawn(x.S(n, "Prefab"), x.V3(n, "Position"), x.V3(n, "Rotation"), Player(x, n, "Owner")));
			}).Description = "Server: creates the prefab (with a Network Object) for every player. Owner: the player it belongs to (0 the server). Client: asks the server (Spawned stays empty)";
		DefineAction(r, "BP.NetDespawn", "Network Despawn", "Network", 170.0f, { target }, { P("Done", PinType::Bool) }, [](Exec& x, const Node& n) {
			x.SetB(n, "Done", NetSession::Despawn(x.E(n)));
		}).Description = "Destroys it for every player";
		DefinePure(r, "BP.NetAuthority", "Has Authority", "Network", 170.0f, { target }, { P("Authority", PinType::Bool), P("Is Owner", PinType::Bool), Int("Owner") }, [](Exec& x, const Node& n) {
			const Entity e = x.E(n);
			x.SetB(n, "Authority", NetSession::HasAuthority(e));
			x.SetB(n, "Is Owner", NetSession::IsOwner(e));
			x.SetF(n, "Owner", static_cast<float>(NetSession::GetOwner(e)));
		}).Description = "Authority: this machine decides about it (the server, or its owner with Client Authority; offline always)";
		DefineAction(r, "BP.NetSetOwner", "Set Network Owner", "Network", 180.0f, { target, Int("Owner") }, { P("Done", PinType::Bool) }, [](Exec& x, const Node& n) {
			x.SetB(n, "Done", NetSession::SetOwner(x.E(n), Player(x, n, "Owner")));
		}).Description = "Server: gives it to a player (0: the server)";
		DefinePure(r, "BP.NetPlayerObject", "Player Object", "Network", 170.0f, { Int("Player", 1.0f) }, { P("Object", PinType::Entity) }, [](Exec& x, const Node& n) {
			x.SetE(n, "Object", NetSession::FindPlayerObject(Player(x, n, "Player")));
		}).Description = "The player's character: of what they own, what they move (Client Authority) before the rest, the first spawned";

		// ---- Variables ----
		NodeTypeInfo& setVar = DefineAction(r, "BP.NetSetVar", "Set Network Variable", "Network", 200.0f,
			{ target, Str("Name", "Health"), PF("Value"), P("Vector", PinType::Vec3), Str("Text") }, { P("Done", PinType::Bool) }, [](Exec& x, const Node& n) {
				NetSession::Value v;
				const std::string kind = Prop(n, "Kind", "Number");
				if (kind == "Vector") { const glm::vec3 p = x.V3(n, "Vector"); v.Count = 3; v.Numbers[0] = p.x; v.Numbers[1] = p.y; v.Numbers[2] = p.z; }
				else if (kind == "Text") v.Text = x.S(n, "Text");
				else { v.Count = 1; v.Numbers[0] = x.F(n, "Value"); }
				x.SetB(n, "Done", NetSession::SetVar(x.E(n), x.S(n, "Name"), v));
			});
		setVar.Enums = { { "Kind", { "Number", "Vector", "Text" } } };
		setVar.Description = "A variable of the Network Object that every player reads (with authority over it; others are ignored)";
		DefinePure(r, "BP.NetGetVar", "Get Network Variable", "Network", 200.0f, { target, Str("Name", "Health") },
			{ P("Exists", PinType::Bool), P("Value", PinType::Float), P("Vector", PinType::Vec3), P("Text", PinType::String) }, [](Exec& x, const Node& n) {
				NetSession::Value v;
				const bool found = NetSession::GetVar(x.E(n), x.S(n, "Name"), v);
				x.SetB(n, "Exists", found);
				x.SetF(n, "Value", v.Numbers[0]);
				x.SetV(n, "Vector", glm::vec3(v.Numbers[0], v.Numbers[1], v.Numbers[2]));
				x.SetS(n, "Text", v.Text);
			});

		// ---- Events ----
		NodeTypeInfo& send = DefineAction(r, "BP.NetSendEvent", "Send Network Event", "Network", 210.0f,
			{ target, Str("Name", "Hello"), PF("Value"), Str("Text"), Int("Player", 1.0f) }, {}, [](Exec& x, const Node& n) {
				const std::string to = Prop(n, "To", "All");
				const int dest = to == "Server" ? NetSession::ToServer : to == "Others" ? NetSession::ToOthers : to == "Player" ? std::max(1, x.I(n, "Player")) : NetSession::ToAll;
				const Entity receiver = Prop(n, "Receiver", "Every Entity") == "Target" ? x.E(n) : Entity{};
				NetSession::SendEvent(receiver, x.S(n, "Name"), x.F(n, "Value"), x.S(n, "Text"), dest);
			});
		send.Enums = { { "To", { "All", "Server", "Others", "Player" } }, { "Receiver", { "Every Entity", "Target" } } };
		send.Description = "To On Network Event (and OnNetworkEvent of scripts) on the machines it goes to. Player: when To is Player. Receiver: every entity, or the Target one";
	}

}
