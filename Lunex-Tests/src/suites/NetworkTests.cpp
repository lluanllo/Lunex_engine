// Network: the message buffers, the raw datagrams (finding games, the master server) and the ENet
// transport on this machine (a server and a client in one process).

#include "../Suite.h"
#include "Network/NetBuffer.h"
#include "Network/NetRawProtocol.h"
#include "Network/NetTransport.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <functional>
#include <string>
#include <thread>
#include <vector>

namespace Suite_Network {

	using namespace Lunex::Net;

	int g_Fail = 0, g_Pass = 0;
#define CHECK(c, what) do { if (c) ++g_Pass; else { ++g_Fail; std::printf("FAIL line %d: %s\n", __LINE__, what); } } while (0)

	// Polls both until the condition holds (or about two seconds pass)
	bool Pump(Transport& a, Transport& b, std::vector<TransportEvent>& ea, std::vector<TransportEvent>& eb, const std::function<bool()>& done) {
		for (int i = 0; i < 400; ++i) {
			a.Poll(ea);
			b.Poll(eb);
			if (done()) return true;
			std::this_thread::sleep_for(std::chrono::milliseconds(5));
		}
		return false;
	}

	template<typename F>
	bool Has(const std::vector<TransportEvent>& events, F&& match) {
		for (const TransportEvent& e : events) if (match(e)) return true;
		return false;
	}

	void Buffers() {
		Writer w;
		w.U8(7); w.U16(65535); w.U32(123456789u); w.U64(0x0123456789ABCDEFull);
		w.F32(1.5f); w.F64(-2.25); w.Vec3({ 1.0f, 2.0f, 3.0f }); w.Str("hola"); w.Str("");
		Reader r(w.Data());
		CHECK(r.U8() == 7, "u8");
		CHECK(r.U16() == 65535, "u16");
		CHECK(r.U32() == 123456789u, "u32");
		CHECK(r.U64() == 0x0123456789ABCDEFull, "u64");
		CHECK(r.F32() == 1.5f, "f32");
		CHECK(r.F64() == -2.25, "f64");
		const glm::vec3 v = r.Vec3();
		CHECK(v == glm::vec3(1.0f, 2.0f, 3.0f), "vec3");
		CHECK(r.Str() == "hola", "text");
		CHECK(r.Str().empty(), "empty text");
		CHECK(r.Ok(), "read everything");
		r.U32();
		CHECK(!r.Ok(), "reading past the end is noticed");

		// A text longer than the length field: cut, not broken
		Writer big;
		big.Str(std::string(70000, 'x'));
		big.U8(9);
		Writer bad;
		bad.F32(NAN); bad.F32(INFINITY); bad.F64(NAN); bad.F32(2.5f);
		Reader rn(bad.Data());
		CHECK(rn.F32() == 0.0f && rn.F32() == 0.0f && rn.F64() == 0.0 && rn.F32() == 2.5f && rn.Ok(), "what is not a number does not come in");
		Reader rb(big.Data());
		CHECK(rb.Str().size() == 0xFFFF && rb.U8() == 9 && rb.Ok(), "long text is cut to 65535");
	}

	void RawProtocol() {
		Raw::GameInfoData g;
		g.Id = 42; g.Game = "Zombies"; g.Session = "Night"; g.Scene = "Scenes/Map.lunex";
		g.Address = "10.0.0.5"; g.Port = 7777; g.Players = 3; g.MaxPlayers = 4; g.Version = 2;
		Writer w = Raw::Begin(Raw::GameInfo);
		Raw::WriteInfo(w, g);
		CHECK(Raw::IsRaw(w.Data().data(), w.Data().size()), "a raw datagram is recognized");
		Reader r(w.Data());
		CHECK(Raw::Open(r) == Raw::GameInfo, "its type");
		const Raw::GameInfoData back = Raw::ReadInfo(r);
		CHECK(r.Ok() && back.Id == 42 && back.Game == "Zombies" && back.Session == "Night" && back.Scene == g.Scene
			&& back.Address == g.Address && back.Port == 7777 && back.Players == 3 && back.MaxPlayers == 4 && back.Version == 2, "game info round trip");
		const uint8_t enetLike[] = { 0x80, 0x01, 0x02, 0x03, 0x04 };
		CHECK(!Raw::IsRaw(enetLike, sizeof(enetLike)), "ENet's packets are not raw");
		CHECK(!Raw::IsRaw(w.Data().data(), 3), "too short is not raw");
	}

	void Loopback() {
		CHECK(InitializeTransport(), "ENet starts");
		std::string error;
		Transport server, client;
		CHECK(server.Host(0, 4, error, "127.0.0.1"), ("server opens: " + error).c_str());
		const uint16_t port = server.LocalPort();
		CHECK(port != 0, "the server has a port");
		CHECK(client.Connect("127.0.0.1", port, error), ("client connects: " + error).c_str());

		std::vector<TransportEvent> es, ec;
		const auto connected = [&](const TransportEvent& e) { return e.What == TransportEvent::Type::Connected; };
		CHECK(Pump(server, client, es, ec, [&] { return Has(es, connected) && Has(ec, connected); }), "both sides see the connection");
		uint32_t peer = 0;
		for (const TransportEvent& e : es) if (e.What == TransportEvent::Type::Connected) peer = e.Peer;
		CHECK(peer == 1, "the first peer is number 1");

		// Reliable both ways, unreliable to the client
		Writer hello; hello.Str("hello server");
		client.Send(1, Channel::Reliable, hello.Data());
		Writer back; back.Str("hello client");
		server.Send(peer, Channel::Reliable, back.Data());
		Writer snap; snap.F32(3.5f);
		server.Send(0, Channel::Unreliable, snap.Data());
		const auto text = [](const TransportEvent& e, const std::string& s) {
			if (e.What != TransportEvent::Type::Received) return false;
			Reader r(e.Data);
			return r.Str() == s;
		};
		es.clear(); ec.clear();
		CHECK(Pump(server, client, es, ec, [&] {
			return Has(es, [&](const TransportEvent& e) { return text(e, "hello server") && e.Peer == peer; })
				&& Has(ec, [&](const TransportEvent& e) { return text(e, "hello client"); });
		}), "reliable messages arrive both ways");
		CHECK(Has(ec, [](const TransportEvent& e) { if (e.What != TransportEvent::Type::Received || e.Data.size() != 4) return false; Reader r(e.Data); return r.F32() == 3.5f; }),
			"the unreliable one to every peer arrives (on this machine)");

		// Raw datagrams on the game sockets: the server sees where the client's came from
		Writer query = Raw::Begin(Raw::LanQuery);
		query.Str("Zombies");
		CHECK(client.SendRaw("127.0.0.1", port, query.Data()), "the client sends a raw datagram");
		es.clear(); ec.clear();
		CHECK(Pump(server, client, es, ec, [&] { return Has(es, [](const TransportEvent& e) { return e.What == TransportEvent::Type::Raw; }); }), "the server gets it as a raw event");
		for (const TransportEvent& e : es) {
			if (e.What != TransportEvent::Type::Raw) continue;
			Reader r(e.Data);
			CHECK(Raw::Open(r) == Raw::LanQuery && r.Str() == "Zombies", "with its content");
			CHECK(e.Address == "127.0.0.1" && e.Port == client.LocalPort(), "and the client's address");
		}
		CHECK(!Has(es, [](const TransportEvent& e) { return e.What == TransportEvent::Type::Received; }), "a raw datagram is not a message of the connection");

		// The client leaves: the server hears it
		client.Close();
		es.clear();
		CHECK(Pump(server, client, es, ec, [&] { return Has(es, [](const TransportEvent& e) { return e.What == TransportEvent::Type::Disconnected; }); }), "the server hears the client leave");
		server.Close();
	}

	void SimulatedLoss() {
		std::string error;
		Transport server, client;
		server.Host(0, 2, error, "127.0.0.1");
		client.Simulated.LossPercent = 50.0f;
		client.Connect("127.0.0.1", server.LocalPort(), error);
		std::vector<TransportEvent> es, ec;
		const auto connected = [](const TransportEvent& e) { return e.What == TransportEvent::Type::Connected; };
		CHECK(Pump(server, client, es, ec, [&] { return Has(es, connected) && Has(ec, connected); }), "connects with simulated loss");
		uint32_t peer = 0;
		for (const TransportEvent& e : es) if (e.What == TransportEvent::Type::Connected) peer = e.Peer;
		for (int i = 0; i < 200; ++i) { Writer w; w.U32(static_cast<uint32_t>(i)); server.Send(peer, Channel::Unreliable, w.Data()); }
		Writer last; last.Str("reliable");
		server.Send(peer, Channel::Reliable, last.Data());
		ec.clear();
		Pump(server, client, es, ec, [&] { return Has(ec, [](const TransportEvent& e) { if (e.What != TransportEvent::Type::Received) return false; Reader r(e.Data); return r.Str() == "reliable"; }); });
		int got = 0;
		for (const TransportEvent& e : ec) if (e.What == TransportEvent::Type::Received && e.Data.size() == 4) ++got;
		CHECK(got > 40 && got < 160, ("about half the unreliable packets are lost (" + std::to_string(got) + "/200)").c_str());
		CHECK(Has(ec, [](const TransportEvent& e) { if (e.What != TransportEvent::Type::Received) return false; Reader r(e.Data); return r.Str() == "reliable"; }), "reliable ones are never lost");
		CHECK(client.Stats().PacketsDropped > 0, "the dropped packets are counted");
		client.Close();
		server.Close();
	}

	void Datagrams() {
		std::string error;
		Datagram listener, sender;
		CHECK(listener.Open(47781, "127.0.0.1", error), ("a datagram socket opens: " + error).c_str());
		CHECK(sender.Open(0, "127.0.0.1", error), "a second one on any port");
		Writer w = Raw::Begin(Raw::LanQuery);
		w.Str("X");
		CHECK(sender.SendTo("127.0.0.1", 47781, w.Data()), "sends");
		std::vector<uint8_t> data;
		std::string from;
		uint16_t fromPort = 0;
		bool got = false;
		for (int i = 0; i < 200 && !got; ++i) {
			got = listener.Receive(data, from, fromPort);
			if (!got) std::this_thread::sleep_for(std::chrono::milliseconds(5));
		}
		CHECK(got && data == w.Data() && from == "127.0.0.1" && fromPort != 0, "the datagram arrives with its sender");
		CHECK(!listener.Receive(data, from, fromPort), "nothing more waiting");
		std::string ip;
		CHECK(ResolveAddress("localhost", ip) && ip == "127.0.0.1", ("localhost resolves (" + ip + ")").c_str());
	}

	int Run() {
		Buffers();
		RawProtocol();
		Loopback();
		SimulatedLoss();
		Datagrams();
		std::printf("%d ok, %d failed\n", g_Pass, g_Fail);
		return g_Fail;
	}

#undef CHECK
}

static LunexTests::Registrar s_Register("Network", &Suite_Network::Run);
