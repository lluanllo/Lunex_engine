#pragma once

/**
 * @file NetRawProtocol.h
 * @brief Datagrams outside the ENet connections: finding games and getting through routers.
 *
 * LAN: a client sends LanQuery to the discovery port (broadcast); each server answers GameInfo.
 * Internet: a master server (Lunex-MasterServer) lists the games. A host registers with it from its
 * game socket every few seconds (Register; the master answers Registered with the address it sees).
 * A client asks it for the List (GameInfo for each game, then ListEnd) and to join one
 * (ConnectRequest): the master tells the host to Punch towards the client and the client to Go.
 * The host's Hole datagrams open its router to the client, and the client connects to the
 * address the master saw: the usual UDP hole punching.
 *
 * Every datagram starts with "LNX" and its type; ENet's own packets never do.
 */

#include "NetBuffer.h"

#include <cstdint>
#include <string>

namespace Lunex::Net::Raw {

	constexpr uint32_t kProtocol = 1;
	constexpr uint16_t kDefaultDiscoveryPort = 7778;
	constexpr uint16_t kDefaultMasterPort = 7790;

	enum Type : uint8_t {
		LanQuery = 'Q', GameInfo = 'A', ListEnd = 'E',
		Register = 'R', Registered = 'K', Unregister = 'U',
		List = 'L', ConnectRequest = 'C', Punch = 'P', Go = 'G', Hole = 'H'
	};

	inline bool IsRaw(const uint8_t* data, size_t size) {
		return size >= 4 && data[0] == 'L' && data[1] == 'N' && data[2] == 'X';
	}

	inline Writer Begin(Type type) {
		Writer w;
		w.Raw("LNX", 3);
		w.U8(type);
		return w;
	}

	// After IsRaw: the reader past the header, and the type
	inline Type Open(Reader& r) {
		r.U8(); r.U8(); r.U8();
		return static_cast<Type>(r.U8());
	}

	// A game someone can join
	struct GameInfoData {
		uint64_t Id = 0;                 // the master's number for it (0 on a LAN)
		std::string Game;                // the project's name: only the same game joins
		std::string Session;             // the name the host gave it
		std::string Scene;
		std::string Address;             // where to connect (what the master or the LAN answer came from)
		uint16_t Port = 0;
		uint16_t Players = 0, MaxPlayers = 0;
		uint32_t Version = 0;            // NetSession's protocol
	};

	inline void WriteInfo(Writer& w, const GameInfoData& g) {
		w.U64(g.Id);
		w.Str(g.Game);
		w.Str(g.Session);
		w.Str(g.Scene);
		w.Str(g.Address);
		w.U16(g.Port);
		w.U16(g.Players);
		w.U16(g.MaxPlayers);
		w.U32(g.Version);
	}

	inline GameInfoData ReadInfo(Reader& r) {
		GameInfoData g;
		g.Id = r.U64();
		g.Game = r.Str();
		g.Session = r.Str();
		g.Scene = r.Str();
		g.Address = r.Str();
		g.Port = r.U16();
		g.Players = r.U16();
		g.MaxPlayers = r.U16();
		g.Version = r.U32();
		return g;
	}

}
