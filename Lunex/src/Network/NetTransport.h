#pragma once

/**
 * @file NetTransport.h
 * @brief The connection under the multiplayer: ENet (UDP) with two channels.
 *
 *   Reliable     arrives once and in order (spawns, variables, events, players)
 *   Unreliable   the newest wins, the lost ones are not sent again (snapshots of transforms)
 *
 * A server accepts peers; a client has one, the server. Peers are numbers from 1 (0 is "nobody").
 * For testing, the transport can pretend the network is worse than it is: latency, jitter and
 * lost unreliable packets, on what arrives.
 *
 * Besides its peers, the socket sends and receives raw datagrams (NetRawProtocol.h: finding games,
 * the master server, hole punching): they arrive as Raw events with the address they came from.
 */

#include <cstdint>
#include <deque>
#include <string>
#include <vector>

typedef struct _ENetHost ENetHost;
typedef struct _ENetPeer ENetPeer;
typedef struct _ENetEvent ENetEvent;
#ifdef _WIN32
typedef unsigned long long ENetSocketHandle;
#else
typedef int ENetSocketHandle;
#endif

namespace Lunex::Net {

	enum class Channel : uint8_t { Reliable = 0, Unreliable = 1 };

	struct TransportEvent {
		enum class Type { Connected, Disconnected, Received, Raw } What = Type::Received;
		uint32_t Peer = 0;
		std::vector<uint8_t> Data;
		std::string Address;     // Raw: where it came from
		uint16_t Port = 0;
	};

	struct TransportStats {
		uint64_t BytesSent = 0, BytesReceived = 0;
		uint64_t PacketsSent = 0, PacketsReceived = 0, PacketsDropped = 0;   // dropped: by the simulated loss
	};

	struct SimulatedConditions {
		float LatencyMs = 0.0f;      // added to what arrives
		float JitterMs = 0.0f;       // +- random
		float LossPercent = 0.0f;    // unreliable packets that never arrive
	};

	class Transport {
	public:
		~Transport();

		bool Host(uint16_t port, uint32_t maxPeers, std::string& error, const std::string& bindAddress = {});
		// A client socket that is not connected yet: raw datagrams (finding games) before Connect
		bool Open(std::string& error);
		// Uses the open client socket when there is one (the master server knows its address)
		bool Connect(const std::string& address, uint16_t port, std::string& error);
		bool IsConnecting() const;
		// Tells the peers and lets the goodbye go out (a short wait)
		void Close();
		bool IsOpen() const { return m_Host != nullptr; }
		bool IsServer() const { return m_Server; }

		// peer 0 on a server: every connected peer
		void Send(uint32_t peer, Channel channel, const std::vector<uint8_t>& data);
		void Disconnect(uint32_t peer);
		// Everything that happened since the last call (connections, packets)
		void Poll(std::vector<TransportEvent>& out);
		void Flush();
		// A datagram outside the connections ("255.255.255.255": to the whole LAN)
		bool SendRaw(const std::string& address, uint16_t port, const std::vector<uint8_t>& data);
		// The port the socket has (a client's comes from the system)
		uint16_t LocalPort() const;

		// Round trip time in milliseconds (ENet's average), 0 if unknown
		float RoundTrip(uint32_t peer) const;
		const TransportStats& Stats() const { return m_Stats; }
		SimulatedConditions Simulated;

	private:
		ENetPeer* Find(uint32_t peer) const;

		struct Delayed { double At; TransportEvent Event; };
		ENetHost* m_Host = nullptr;
		bool m_Server = false;
		uint32_t m_NextPeer = 1;
		std::vector<ENetPeer*> m_Peers;      // index: peer number
		std::deque<Delayed> m_Delayed;       // simulated latency
		TransportStats m_Stats;
		uint32_t m_Random = 0x1234567u;
		std::vector<TransportEvent> m_Raw;   // raw datagrams the socket received

		friend int InterceptRaw(ENetHost* host, ENetEvent* event);
	};

	// A plain UDP socket: the LAN discovery port of a server
	class Datagram {
	public:
		~Datagram();
		bool Open(uint16_t port, const std::string& bindAddress, std::string& error);
		void Close();
		bool IsOpen() const;
		// One waiting datagram (false: none)
		bool Receive(std::vector<uint8_t>& data, std::string& address, uint16_t& port);
		bool SendTo(const std::string& address, uint16_t port, const std::vector<uint8_t>& data);

	private:
		ENetSocketHandle m_Socket = static_cast<ENetSocketHandle>(-1);
	};

	// "1.2.3.4" of an ENet address (host in network order)
	std::string AddressText(uint32_t host);
	// A name or an address as "1.2.3.4"
	bool ResolveAddress(const std::string& name, std::string& out);

	// ENet is set up once per process
	bool InitializeTransport();

}
