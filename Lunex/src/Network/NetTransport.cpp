#include "stpch.h"
#include "NetTransport.h"

#include "Log/Log.h"

#include <enet/enet.h>

#include <chrono>
#include <cstdlib>

namespace Lunex::Net {

	namespace {
		constexpr uint8_t kChannels = 2;

		double Now() {
			return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
		}

		uint32_t PeerNumber(const ENetPeer* peer) {
			return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(peer->data));
		}
	}

	bool InitializeTransport() {
		static bool initialized = false;
		static bool ok = false;
		if (!initialized) {
			initialized = true;
			ok = enet_initialize() == 0;
			if (ok) std::atexit(enet_deinitialize);
			else LNX_LOG_ERROR("Network: ENet could not start");
		}
		return ok;
	}

	Transport::~Transport() {
		Close();
	}

	bool Transport::Host(uint16_t port, uint32_t maxPeers, std::string& error, const std::string& bindAddress) {
		Close();
		if (!InitializeTransport()) { error = "the network library could not start"; return false; }
		ENetAddress address{};
		address.host = ENET_HOST_ANY;
		if (!bindAddress.empty() && enet_address_set_host(&address, bindAddress.c_str()) != 0) { error = "unknown address " + bindAddress; return false; }
		address.port = port;
		m_Host = enet_host_create(&address, std::max<uint32_t>(1, maxPeers), kChannels, 0, 0);
		if (!m_Host) { error = "port " + std::to_string(port) + " is in use or not allowed"; return false; }
		m_Server = true;
		m_NextPeer = 1;
		m_Peers.assign(1, nullptr);
		m_Stats = {};
		return true;
	}

	bool Transport::Connect(const std::string& address, uint16_t port, std::string& error) {
		Close();
		if (!InitializeTransport()) { error = "the network library could not start"; return false; }
		m_Host = enet_host_create(nullptr, 1, kChannels, 0, 0);
		if (!m_Host) { error = "could not open a socket"; return false; }
		ENetAddress target{};
		if (enet_address_set_host(&target, address.c_str()) != 0) {
			error = "unknown address " + address;
			Close();
			return false;
		}
		target.port = port;
		ENetPeer* server = enet_host_connect(m_Host, &target, kChannels, 0);
		if (!server) { error = "could not start the connection"; Close(); return false; }
		server->data = reinterpret_cast<void*>(static_cast<uintptr_t>(1));
		m_Server = false;
		m_Peers.assign(2, nullptr);
		m_Peers[1] = server;
		m_Stats = {};
		return true;
	}

	void Transport::Close() {
		if (!m_Host) return;
		// Goodbye to every peer, and a moment for it to leave
		bool any = false;
		for (ENetPeer* peer : m_Peers)
			if (peer && peer->state == ENET_PEER_STATE_CONNECTED) { enet_peer_disconnect(peer, 0); any = true; }
		if (any) {
			ENetEvent event;
			const double until = Now() + 0.25;
			while (Now() < until && enet_host_service(m_Host, &event, 10) >= 0) {
				if (event.type == ENET_EVENT_TYPE_RECEIVE) enet_packet_destroy(event.packet);
			}
		}
		enet_host_destroy(m_Host);
		m_Host = nullptr;
		m_Peers.clear();
		m_Delayed.clear();
	}

	ENetPeer* Transport::Find(uint32_t peer) const {
		return peer < m_Peers.size() ? m_Peers[peer] : nullptr;
	}

	void Transport::Send(uint32_t peer, Channel channel, const std::vector<uint8_t>& data) {
		if (!m_Host || data.empty()) return;
		const enet_uint32 flags = channel == Channel::Reliable ? ENET_PACKET_FLAG_RELIABLE : 0;
		ENetPacket* packet = enet_packet_create(data.data(), data.size(), flags);
		if (!packet) return;
		const enet_uint8 id = static_cast<enet_uint8>(channel);
		if (peer == 0 && m_Server) {
			size_t peers = 0;
			for (ENetPeer* p : m_Peers) if (p && p->state == ENET_PEER_STATE_CONNECTED) ++peers;
			if (peers == 0) { enet_packet_destroy(packet); return; }
			enet_host_broadcast(m_Host, id, packet);
			m_Stats.BytesSent += data.size() * peers;
			m_Stats.PacketsSent += peers;
			return;
		}
		ENetPeer* target = Find(peer == 0 ? 1u : peer);
		if (!target || enet_peer_send(target, id, packet) != 0) { enet_packet_destroy(packet); return; }
		m_Stats.BytesSent += data.size();
		++m_Stats.PacketsSent;
	}

	void Transport::Disconnect(uint32_t peer) {
		if (ENetPeer* target = Find(peer)) enet_peer_disconnect_later(target, 0);
	}

	void Transport::Flush() {
		if (m_Host) enet_host_flush(m_Host);
	}

	float Transport::RoundTrip(uint32_t peer) const {
		const ENetPeer* target = Find(peer);
		// (the simulated latency holds back what arrives here: it counts in the ping)
		return target ? static_cast<float>(target->roundTripTime) + Simulated.LatencyMs : 0.0f;
	}

	void Transport::Poll(std::vector<TransportEvent>& out) {
		if (!m_Host) return;
		const double now = Now();
		ENetEvent event;
		while (m_Host && enet_host_service(m_Host, &event, 0) > 0) {
			TransportEvent e;
			switch (event.type) {
				case ENET_EVENT_TYPE_CONNECT: {
					if (m_Server) {
						const uint32_t number = m_NextPeer++;
						event.peer->data = reinterpret_cast<void*>(static_cast<uintptr_t>(number));
						if (m_Peers.size() <= number) m_Peers.resize(number + 1, nullptr);
						m_Peers[number] = event.peer;
					}
					e.What = TransportEvent::Type::Connected;
					e.Peer = PeerNumber(event.peer);
					out.push_back(std::move(e));
					break;
				}
				case ENET_EVENT_TYPE_DISCONNECT: {
					e.What = TransportEvent::Type::Disconnected;
					e.Peer = PeerNumber(event.peer);
					if (e.Peer < m_Peers.size()) m_Peers[e.Peer] = nullptr;
					event.peer->data = nullptr;
					if (e.Peer) out.push_back(std::move(e));
					break;
				}
				case ENET_EVENT_TYPE_RECEIVE: {
					m_Stats.BytesReceived += event.packet->dataLength;
					++m_Stats.PacketsReceived;
					e.What = TransportEvent::Type::Received;
					e.Peer = PeerNumber(event.peer);
					e.Data.assign(event.packet->data, event.packet->data + event.packet->dataLength);
					const bool unreliable = event.channelID == static_cast<enet_uint8>(Channel::Unreliable);
					enet_packet_destroy(event.packet);
					// The network as bad as asked
					m_Random = m_Random * 1664525u + 1013904223u;
					const float roll = static_cast<float>(m_Random >> 8) / static_cast<float>(1u << 24);
					if (unreliable && Simulated.LossPercent > 0.0f && roll * 100.0f < Simulated.LossPercent) { ++m_Stats.PacketsDropped; break; }
					if (Simulated.LatencyMs > 0.0f || Simulated.JitterMs > 0.0f) {
						m_Random = m_Random * 1664525u + 1013904223u;
						const float jitter = (static_cast<float>(m_Random >> 8) / static_cast<float>(1u << 24) * 2.0f - 1.0f) * Simulated.JitterMs;
						double at = now + std::max(0.0f, Simulated.LatencyMs + jitter) / 1000.0;
						// Reliable packets keep their order
						if (!unreliable && !m_Delayed.empty()) at = std::max(at, m_Delayed.back().At);
						m_Delayed.push_back({ at, std::move(e) });
					}
					else out.push_back(std::move(e));
					break;
				}
				default: break;
			}
		}
		// What the simulated latency held back and is due now (in order of arrival)
		for (auto it = m_Delayed.begin(); it != m_Delayed.end();) {
			if (it->At <= now) { out.push_back(std::move(it->Event)); it = m_Delayed.erase(it); }
			else ++it;
		}
	}

}
