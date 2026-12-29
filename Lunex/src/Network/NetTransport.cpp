#include "stpch.h"
#include "NetTransport.h"

#include "NetRawProtocol.h"

#include "Log/Log.h"

#include <enet/enet.h>

#include <chrono>
#include <cstdlib>
#include <unordered_map>

namespace Lunex::Net {

	namespace {
		constexpr uint8_t kChannels = 2;

		double Now() {
			return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
		}

		uint32_t PeerNumber(const ENetPeer* peer) {
			return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(peer->data));
		}

		// The transport of each ENet host (the intercept callback only gets the host)
		std::unordered_map<ENetHost*, Transport*>& Owners() { static std::unordered_map<ENetHost*, Transport*> owners; return owners; }

		bool Resolve(const std::string& address, uint16_t port, ENetAddress& out) {
			out = {};
			out.port = port;
			if (address == "255.255.255.255") { out.host = ENET_HOST_BROADCAST; return true; }
			return enet_address_set_host(&out, address.c_str()) == 0;
		}
	}

	std::string AddressText(uint32_t host) {
		ENetAddress a{};
		a.host = host;
		char text[64] = {};
		if (enet_address_get_host_ip(&a, text, sizeof(text)) != 0) return {};
		return text;
	}

	bool ResolveAddress(const std::string& name, std::string& out) {
		if (!InitializeTransport()) return false;
		ENetAddress a{};
		if (enet_address_set_host(&a, name.c_str()) != 0) return false;
		out = AddressText(a.host);
		return !out.empty();
	}

	// Raw datagrams ("LNX...") are not ENet's: they are kept for Poll
	int InterceptRaw(ENetHost* host, ENetEvent*) {
		if (!Raw::IsRaw(host->receivedData, host->receivedDataLength)) return 0;
		auto it = Owners().find(host);
		if (it == Owners().end()) return 1;
		TransportEvent e;
		e.What = TransportEvent::Type::Raw;
		e.Data.assign(host->receivedData, host->receivedData + host->receivedDataLength);
		e.Address = AddressText(host->receivedAddress.host);
		e.Port = host->receivedAddress.port;
		it->second->m_Raw.push_back(std::move(e));
		return 1;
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
		m_Host->intercept = InterceptRaw;
		Owners()[m_Host] = this;
		m_Server = true;
		m_NextPeer = 1;
		m_Peers.assign(1, nullptr);
		m_Stats = {};
		return true;
	}

	bool Transport::Open(std::string& error) {
		if (m_Host && !m_Server) return true;
		Close();
		if (!InitializeTransport()) { error = "the network library could not start"; return false; }
		m_Host = enet_host_create(nullptr, 1, kChannels, 0, 0);
		if (!m_Host) { error = "could not open a socket"; return false; }
		m_Host->intercept = InterceptRaw;
		Owners()[m_Host] = this;
		enet_socket_set_option(m_Host->socket, ENET_SOCKOPT_BROADCAST, 1);
		m_Server = false;
		m_Peers.assign(2, nullptr);
		m_Stats = {};
		return true;
	}

	bool Transport::IsConnecting() const {
		const ENetPeer* server = Find(1);
		return !m_Server && server && server->state != ENET_PEER_STATE_CONNECTED && server->state != ENET_PEER_STATE_DISCONNECTED;
	}

	uint16_t Transport::LocalPort() const {
		if (!m_Host) return 0;
		ENetAddress a{};
		return enet_socket_get_address(m_Host->socket, &a) == 0 ? a.port : 0;
	}

	bool Transport::SendRaw(const std::string& address, uint16_t port, const std::vector<uint8_t>& data) {
		if (!m_Host || data.empty()) return false;
		ENetAddress to;
		if (!Resolve(address, port, to)) return false;
		ENetBuffer buffer;
		buffer.data = const_cast<uint8_t*>(data.data());
		buffer.dataLength = data.size();
		const int sent = enet_socket_send(m_Host->socket, &to, &buffer, 1);
		if (sent > 0) { m_Stats.BytesSent += static_cast<uint64_t>(sent); ++m_Stats.PacketsSent; }
		return sent > 0;
	}

	bool Transport::Connect(const std::string& address, uint16_t port, std::string& error) {
		// A socket opened before (finding games) keeps its address: the master server told the host about it
		if (!Open(error)) return false;
		if (Find(1)) { enet_peer_reset(m_Peers[1]); m_Peers[1] = nullptr; }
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
		m_Peers[1] = server;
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
		Owners().erase(m_Host);
		enet_host_destroy(m_Host);
		m_Host = nullptr;
		m_Peers.clear();
		m_Delayed.clear();
		m_Raw.clear();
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
					enet_peer_ping_interval(event.peer, 100);   // (it starts from a guess of half a second: soon the real one)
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
		// Raw datagrams (not delayed: they are not the game's)
		for (TransportEvent& e : m_Raw) { m_Stats.BytesReceived += e.Data.size(); out.push_back(std::move(e)); }
		m_Raw.clear();
		// What the simulated latency held back and is due now (in order of arrival)
		for (auto it = m_Delayed.begin(); it != m_Delayed.end();) {
			if (it->At <= now) { out.push_back(std::move(it->Event)); it = m_Delayed.erase(it); }
			else ++it;
		}
	}

	// ------------------------------------------------------------------------
	// Datagram
	// ------------------------------------------------------------------------

	Datagram::~Datagram() { Close(); }

	bool Datagram::IsOpen() const { return m_Socket != static_cast<ENetSocketHandle>(ENET_SOCKET_NULL); }

	bool Datagram::Open(uint16_t port, const std::string& bindAddress, std::string& error) {
		Close();
		if (!InitializeTransport()) { error = "the network library could not start"; return false; }
		const ENetSocket socket = enet_socket_create(ENET_SOCKET_TYPE_DATAGRAM);
		if (socket == ENET_SOCKET_NULL) { error = "could not open a socket"; return false; }
		enet_socket_set_option(socket, ENET_SOCKOPT_NONBLOCK, 1);
		enet_socket_set_option(socket, ENET_SOCKOPT_REUSEADDR, 1);
		enet_socket_set_option(socket, ENET_SOCKOPT_BROADCAST, 1);
		ENetAddress address{};
		address.host = ENET_HOST_ANY;
		address.port = port;
		if (!bindAddress.empty() && enet_address_set_host(&address, bindAddress.c_str()) != 0) { enet_socket_destroy(socket); error = "unknown address " + bindAddress; return false; }
		if (enet_socket_bind(socket, &address) != 0) { enet_socket_destroy(socket); error = "port " + std::to_string(port) + " is in use"; return false; }
		m_Socket = static_cast<ENetSocketHandle>(socket);
		return true;
	}

	void Datagram::Close() {
		if (!IsOpen()) return;
		enet_socket_destroy(static_cast<ENetSocket>(m_Socket));
		m_Socket = static_cast<ENetSocketHandle>(ENET_SOCKET_NULL);
	}

	bool Datagram::Receive(std::vector<uint8_t>& data, std::string& address, uint16_t& port) {
		if (!IsOpen()) return false;
		uint8_t bytes[1500];
		ENetBuffer buffer;
		buffer.data = bytes;
		buffer.dataLength = sizeof(bytes);
		ENetAddress from{};
		const int n = enet_socket_receive(static_cast<ENetSocket>(m_Socket), &from, &buffer, 1);
		if (n <= 0) return false;
		data.assign(bytes, bytes + n);
		address = AddressText(from.host);
		port = from.port;
		return true;
	}

	bool Datagram::SendTo(const std::string& address, uint16_t port, const std::vector<uint8_t>& data) {
		if (!IsOpen() || data.empty()) return false;
		ENetAddress to;
		if (!Resolve(address, port, to)) return false;
		ENetBuffer buffer;
		buffer.data = const_cast<uint8_t*>(data.data());
		buffer.dataLength = data.size();
		return enet_socket_send(static_cast<ENetSocket>(m_Socket), &to, &buffer, 1) > 0;
	}

}
