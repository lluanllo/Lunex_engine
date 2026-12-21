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
 */

#include <cstdint>
#include <deque>
#include <string>
#include <vector>

typedef struct _ENetHost ENetHost;
typedef struct _ENetPeer ENetPeer;

namespace Lunex::Net {

	enum class Channel : uint8_t { Reliable = 0, Unreliable = 1 };

	struct TransportEvent {
		enum class Type { Connected, Disconnected, Received } What = Type::Received;
		uint32_t Peer = 0;
		std::vector<uint8_t> Data;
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
		bool Connect(const std::string& address, uint16_t port, std::string& error);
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
	};

	// ENet is set up once per process
	bool InitializeTransport();

}
