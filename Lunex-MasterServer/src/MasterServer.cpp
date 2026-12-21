// Lunex-MasterServer: the list of public games on the internet, and the go-between that lets a
// player reach a game behind a router (NetRawProtocol.h).
//
//   A server (NetSession::Host with Settings::MasterServer) sends Register every 3 s from its game
//   socket: the master keeps it, with the address and port it came from (what the players need),
//   and answers Registered. Without news for --timeout seconds it is gone; Unregister removes it.
//
//   A player's search sends List: the master answers a GameInfo per game of that project, then
//   ListEnd. To join one, the player sends ConnectRequest: the master tells the game to Punch
//   (datagrams to the player open the game's router), and the player to Go (connect to the game;
//   its own datagrams open its router). Two NATs that change ports per destination ("symmetric")
//   still do not meet: that needs a relay, which this is not.
//
//   Lunex-MasterServer [--port 7790] [--bind address] [--timeout 10] [--quiet]

#include "Network/NetRawProtocol.h"

#include <enet/enet.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

using namespace Lunex::Net;

namespace {

	double Now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

	bool g_Quiet = false;

	template<typename... A>
	void Say(const char* format, A... a) {
		if (g_Quiet) return;
		std::printf(format, a...);
		std::printf("\n");
		std::fflush(stdout);
	}

	std::string Text(const ENetAddress& a) {
		char ip[64] = {};
		enet_address_get_host_ip(&a, ip, sizeof(ip));
		return ip;
	}

	std::string Key(const ENetAddress& a) { return Text(a) + ":" + std::to_string(a.port); }

	struct Listed {
		Raw::GameInfoData Info;
		ENetAddress From{};
		double LastSeen = 0.0;
	};

	struct Master {
		ENetSocket Socket = ENET_SOCKET_NULL;
		std::map<std::string, Listed> Games;     // by the address and port they register from
		uint64_t NextId = 1;
		double Timeout = 10.0;

		void Send(const ENetAddress& to, const Writer& w) {
			ENetBuffer b;
			b.data = const_cast<uint8_t*>(w.Data().data());
			b.dataLength = w.Data().size();
			enet_socket_send(Socket, &to, &b, 1);
		}

		Listed* Find(uint64_t id) {
			for (auto& [key, g] : Games) if (g.Info.Id == id) return &g;
			return nullptr;
		}

		void Handle(const ENetAddress& from, const uint8_t* data, size_t size) {
			if (!Raw::IsRaw(data, size)) return;
			Reader r(data, size);
			switch (Raw::Open(r)) {
				case Raw::Register: {
					Raw::GameInfoData info = Raw::ReadInfo(r);
					if (!r.Ok() || info.Game.empty()) return;
					auto [it, isNew] = Games.try_emplace(Key(from));
					Listed& g = it->second;
					info.Id = isNew ? NextId++ : g.Info.Id;
					info.Address = Text(from);
					info.Port = from.port;
					g.Info = info;
					g.From = from;
					g.LastSeen = Now();
					if (isNew) Say("+ game %llu '%s' (%s) at %s, %u/%u players", static_cast<unsigned long long>(info.Id), info.Session.c_str(), info.Game.c_str(), Key(from).c_str(), info.Players, info.MaxPlayers);
					Writer w = Raw::Begin(Raw::Registered);
					w.U64(info.Id);
					w.Str(info.Address);
					w.U16(info.Port);
					Send(from, w);
					break;
				}
				case Raw::Unregister: {
					auto it = Games.find(Key(from));
					if (it == Games.end()) return;
					Say("- game %llu '%s' closed", static_cast<unsigned long long>(it->second.Info.Id), it->second.Info.Session.c_str());
					Games.erase(it);
					break;
				}
				case Raw::List: {
					const std::string game = r.Str();
					if (!r.Ok()) return;
					int count = 0;
					for (const auto& [key, g] : Games) {
						if (g.Info.Game != game) continue;
						Writer w = Raw::Begin(Raw::GameInfo);
						Raw::WriteInfo(w, g.Info);
						Send(from, w);
						++count;
					}
					Writer end = Raw::Begin(Raw::ListEnd);
					end.U16(static_cast<uint16_t>(count));
					Send(from, end);
					Say("? %s asked for '%s': %d game(s)", Key(from).c_str(), game.c_str(), count);
					break;
				}
				case Raw::ConnectRequest: {
					const uint64_t id = r.U64();
					Listed* g = r.Ok() ? Find(id) : nullptr;
					if (!g) { Say("! %s asked to join game %llu, which is not listed", Key(from).c_str(), static_cast<unsigned long long>(id)); return; }
					// The game opens its way to the player, the player connects
					Writer punch = Raw::Begin(Raw::Punch);
					punch.Str(Text(from));
					punch.U16(from.port);
					Send(g->From, punch);
					Writer go = Raw::Begin(Raw::Go);
					go.Str(g->Info.Address);
					go.U16(g->Info.Port);
					Send(from, go);
					Say("> %s joins game %llu '%s' at %s", Key(from).c_str(), static_cast<unsigned long long>(id), g->Info.Session.c_str(), Key(g->From).c_str());
					break;
				}
				default: break;
			}
		}

		void Expire() {
			const double now = Now();
			for (auto it = Games.begin(); it != Games.end();) {
				if (now - it->second.LastSeen > Timeout) {
					Say("- game %llu '%s' timed out", static_cast<unsigned long long>(it->second.Info.Id), it->second.Info.Session.c_str());
					it = Games.erase(it);
				}
				else ++it;
			}
		}
	};

	const char* Argument(int argc, char** argv, const char* name) {
		for (int i = 1; i + 1 < argc; ++i) if (std::strcmp(argv[i], name) == 0) return argv[i + 1];
		return nullptr;
	}

	bool Flag(int argc, char** argv, const char* name) {
		for (int i = 1; i < argc; ++i) if (std::strcmp(argv[i], name) == 0) return true;
		return false;
	}
}

int main(int argc, char** argv) {
	if (Flag(argc, argv, "--help") || Flag(argc, argv, "-h")) {
		std::printf("Lunex-MasterServer [--port %u] [--bind address] [--timeout seconds] [--quiet]\n", Raw::kDefaultMasterPort);
		return 0;
	}
	g_Quiet = Flag(argc, argv, "--quiet");
	const char* portText = Argument(argc, argv, "--port");
	const int port = portText ? std::atoi(portText) : Raw::kDefaultMasterPort;
	if (port <= 0 || port > 65535) { std::fprintf(stderr, "bad port\n"); return 1; }

	if (enet_initialize() != 0) { std::fprintf(stderr, "the network library could not start\n"); return 1; }
	Master m;
	if (const char* t = Argument(argc, argv, "--timeout")) m.Timeout = (std::max)(1.0, std::atof(t));
	m.Socket = enet_socket_create(ENET_SOCKET_TYPE_DATAGRAM);
	ENetAddress address{};
	address.host = ENET_HOST_ANY;
	address.port = static_cast<enet_uint16>(port);
	if (const char* bind = Argument(argc, argv, "--bind"); bind && enet_address_set_host(&address, bind) != 0) { std::fprintf(stderr, "unknown address %s\n", bind); return 1; }
	if (m.Socket == ENET_SOCKET_NULL || enet_socket_bind(m.Socket, &address) != 0) { std::fprintf(stderr, "port %d is in use\n", port); return 1; }
	Say("Lunex master server on %s:%d", address.host == ENET_HOST_ANY ? "*" : Text(address).c_str(), port);

	uint8_t bytes[1500];
	double nextExpire = Now();
	for (;;) {
		enet_uint32 wait = ENET_SOCKET_WAIT_RECEIVE;
		if (enet_socket_wait(m.Socket, &wait, 500) == 0 && (wait & ENET_SOCKET_WAIT_RECEIVE)) {
			for (;;) {
				ENetBuffer b;
				b.data = bytes;
				b.dataLength = sizeof(bytes);
				ENetAddress from{};
				const int n = enet_socket_receive(m.Socket, &from, &b, 1);
				if (n <= 0) break;
				m.Handle(from, bytes, static_cast<size_t>(n));
				enet_uint32 more = ENET_SOCKET_WAIT_RECEIVE;
				if (enet_socket_wait(m.Socket, &more, 0) != 0 || !(more & ENET_SOCKET_WAIT_RECEIVE)) break;
			}
		}
		if (Now() >= nextExpire) { m.Expire(); nextExpire = Now() + 1.0; }
	}
}
