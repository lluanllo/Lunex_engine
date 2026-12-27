// What the snapshots of a session are made of: bits, packed positions and rotations, and states that are
// sent until the other side has them, over a network that loses and shuffles packets.

#include "../Suite.h"
#include "Network/NetState.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <random>
#include <set>
#include <vector>

namespace Suite_NetState {

	using namespace Lunex::Net;

	int g_Fail = 0, g_Pass = 0;
#define CHECK(c, what) do { if (c) ++g_Pass; else { ++g_Fail; std::printf("FAIL line %d: %s\n", __LINE__, what); } } while (0)

	void Bits() {
		BitWriter w;
		w.Bits(5, 3); w.Bool(true); w.Bits(0xFFFFFFFFu, 32); w.Signed(-7, 12); w.Count(0); w.Count(15); w.Count(16); w.Count(0xFFFFFFFFu); w.Signed(-2147483647 - 1, 32);
		BitReader r(w.Data().data(), w.Data().size());
		CHECK(r.Bits(3) == 5 && r.Bool() && r.Bits(32) == 0xFFFFFFFFu, "bits");
		CHECK(r.Signed(12) == -7, "a negative number in 12 bits");
		CHECK(r.Count() == 0 && r.Count() == 15 && r.Count() == 16 && r.Count() == 0xFFFFFFFFu, "counts");
		CHECK(r.Signed(32) == -2147483647 - 1 && r.Ok(), "the lowest number");
		r.Bits(32);
		CHECK(!r.Ok(), "past the end it is noticed");
	}

	void Numbers() {
		std::mt19937 random(7);
		std::uniform_real_distribution<float> meters(-900.0f, 900.0f), unit(-1.0f, 1.0f);
		float worstP = 0.0f, worstR = 0.0f;
		for (int i = 0; i < 5000; ++i) {
			const glm::vec3 p(meters(random), meters(random), meters(random));
			worstP = std::max(worstP, glm::length(UnpackPosition(PackPosition(p)) - p));
			const glm::quat q = glm::normalize(glm::quat(unit(random), unit(random), unit(random), unit(random) + 1e-3f));
			const float dot = std::min(1.0f, std::abs(glm::dot(UnpackRotation(PackRotation(q)), q)));
			worstR = std::max(worstR, 2.0f * std::acos(dot));
		}
		CHECK(worstP < 0.001f, "a position within a millimetre");
		CHECK(glm::degrees(worstR) < 0.15f, "a rotation within 0.15 degrees");
		CHECK(UnpackRotation(PackRotation(glm::quat(1.0f, 0.0f, 0.0f, 0.0f))) == glm::quat(1.0f, 0.0f, 0.0f, 0.0f), "what is not turned stays exactly so");
		CHECK(PackPosition(glm::vec3(NAN, 0.0f, 0.0f)) == glm::ivec3(0), "not a number is zero");
	}

	// The two ends and a bad network between them
	struct Pair {
		StateSender Sender;
		AckTracker Acks;
		struct Held { int At; uint32_t Sequence; Blob Data; };
		std::vector<Held> Wire;
		struct AckHeld { int At; uint32_t Latest; uint64_t Before; };
		std::vector<AckHeld> Back;
		struct Seen { StateUpdate Last; uint32_t P = 0, R = 0, Any = 0; std::map<uint8_t, std::pair<uint32_t, Blob>> Slots; };
		std::map<uint16_t, Seen> Objects;
		std::mt19937 Random{ 99 };
		float Loss = 0.0f;
		int Latency = 2, Jitter = 0, Tick = 0;
		size_t Bytes = 0, Packets = 0, Largest = 0;
		bool Damaged = false;

		void Step(const std::vector<StateItem>& items, size_t budget = 1 << 20) {
			++Tick;
			std::uniform_real_distribution<float> chance(0.0f, 1.0f);
			auto when = [&] { return Tick + Latency + (Jitter ? static_cast<int>(Random() % (Jitter + 1)) : 0); };
			Sender.Write(items, budget, 1100, Latency * 2 + 1, [&](uint32_t sequence, const Blob& data) {
				Bytes += data.size(); ++Packets; Largest = std::max(Largest, data.size());
				if (chance(Random) >= Loss) Wire.push_back({ when(), sequence, data });
			});
			bool any = false;
			for (size_t i = 0; i < Wire.size();) {
				if (Wire[i].At > Tick) { ++i; continue; }
				if (Acks.Receive(Wire[i].Sequence)) {
					any = true;
					const uint32_t sequence = Wire[i].Sequence;
					Damaged |= !ReadStates(Wire[i].Data.data(), Wire[i].Data.size(), [&](const StateUpdate& u) {
						Seen& o = Objects[u.Index];
						if (u.HasP && sequence > o.P) { o.P = sequence; o.Last.P = u.P; }
						if (u.HasR && sequence > o.R) { o.R = sequence; o.Last.R = u.R; }
						if (sequence > o.Any) { o.Any = sequence; o.Last.Rest = u.Rest; }
						for (const auto& [n, blob] : u.Slots) if (auto& slot = o.Slots[n]; sequence > slot.first) slot = { sequence, blob };
					});
				}
				Wire.erase(Wire.begin() + i);
			}
			if (any && chance(Random) >= Loss) Back.push_back({ when(), Acks.Latest(), Acks.Before() });
			for (size_t i = 0; i < Back.size();) {
				if (Back[i].At > Tick) { ++i; continue; }
				Sender.Acked(Back[i].Latest, Back[i].Before);
				Back.erase(Back.begin() + i);
			}
		}
	};

	std::vector<StateItem> Crowd(int count, float t) {
		std::vector<StateItem> items;
		for (int i = 0; i < count; ++i) {
			StateItem o;
			o.Index = static_cast<uint16_t>(i + 1);
			o.P = { static_cast<float>(i % 20) * 1.5f + std::sin(t + static_cast<float>(i)), 0.0f, static_cast<float>(i / 20) * 1.5f + std::cos(t * 0.7f + static_cast<float>(i)) };
			o.R = glm::angleAxis(t + static_cast<float>(i), glm::vec3(0.0f, 1.0f, 0.0f));
			items.push_back(o);
		}
		return items;
	}

	void SizeAndRest() {
		Pair net;
		std::vector<StateItem> items;
		for (int i = 0; i < 30; ++i) { items = Crowd(100, static_cast<float>(i) / 30.0f); net.Step(items); }
		const double each = static_cast<double>(net.Bytes) / (30.0 * 100.0);
		std::printf("a moving object: %.1f bytes a tick (it was 48)\n", each);
		CHECK(each < 15.0, "a moving object takes less than 15 bytes");
		CHECK(net.Largest <= 1100, "the packets fit in a datagram");
		for (int i = 0; i < 20; ++i) net.Step(items);
		const size_t before = net.Bytes;
		for (int i = 0; i < 100; ++i) net.Step(items);
		CHECK(net.Bytes == before, "at rest nothing is sent");
		bool rest = net.Objects.size() == 100;
		for (auto& [index, o] : net.Objects) rest &= o.Last.Rest && glm::length(o.Last.P - items[index - 1].P) < 0.0015f;
		CHECK(rest, "and the other side has them where they are, at rest");
		// The physics trembles
		for (int i = 0; i < 30; ++i) { for (StateItem& o : items) o.P.y = (i & 1) ? 0.0004f : -0.0004f; net.Step(items); }
		CHECK(net.Bytes == before, "trembling under a millimetre is not moving");
	}

	void BadNetwork() {
		Pair net;
		net.Loss = 0.3f; net.Latency = 3; net.Jitter = 5;
		std::map<uint8_t, Blob> slots;
		std::vector<StateItem> items;
		for (int i = 0; i < 300; ++i) {
			items = Crowd(60, static_cast<float>(i) / 30.0f);
			slots[3] = Blob{ static_cast<uint8_t>(i), static_cast<uint8_t>(i >> 8) };
			if (i % 40 == 0) slots[200] = Blob(200, static_cast<uint8_t>(i));
			items[5].Slots = &slots;
			net.Step(items);
		}
		for (int i = 0; i < 80; ++i) net.Step(items);
		bool same = net.Objects.size() == 60;
		for (auto& [index, o] : net.Objects) same &= glm::length(o.Last.P - items[index - 1].P) < 0.0015f && o.Last.Rest
			&& std::abs(glm::dot(o.Last.R, items[index - 1].R)) > 0.99999f;
		CHECK(same, "losing 30 of 100 and shuffling them, everything ends where it is");
		CHECK(net.Objects[6].Slots[3].second == slots[3] && net.Objects[6].Slots[200].second == slots[200], "and its slots have their last value");
		CHECK(!net.Damaged, "every packet was read whole");
		const size_t before = net.Bytes;
		for (int i = 0; i < 50; ++i) net.Step(items);
		CHECK(net.Bytes == before, "and then it is silent");
		CHECK(net.Sender.Loss() > 0.1f && net.Sender.Loss() < 0.5f, "it knows how much is lost");
	}

	void Budget() {
		// 400 objects in 2 KB a tick: the important ones often, the others sometimes, all of them some time
		Pair net;
		net.Latency = 1;
		std::map<uint16_t, uint32_t> last;
		std::map<uint16_t, int> updates;
		int most = 0;
		for (int i = 0; i < 120; ++i) {
			std::vector<StateItem> items = Crowd(400, static_cast<float>(i) / 30.0f);
			for (StateItem& o : items) o.Importance = o.Index <= 20 ? 10.0f : 0.5f;
			const size_t before = net.Bytes;
			net.Step(items, 2000);
			most = std::max(most, static_cast<int>(net.Bytes - before));
			for (auto& [index, o] : net.Objects) if (o.P != last[index]) { last[index] = o.P; ++updates[index]; }
		}
		int important = 1000, ordinary = 1000;
		for (int i = 1; i <= 400; ++i) (i <= 20 ? important : ordinary) = std::min(i <= 20 ? important : ordinary, updates[static_cast<uint16_t>(i)]);
		std::printf("updates in 120 ticks: important %d at least, the others %d; %d bytes in a tick at most\n", important, ordinary, most);
		CHECK(most <= 2300, "the budget is respected");
		CHECK(important >= 100, "the important ones go every tick");
		CHECK(ordinary >= 10, "nobody is forgotten");
	}

	void Damage() {
		// Any bytes: read without leaving them
		std::mt19937 random(5);
		int objects = 0;
		for (int i = 0; i < 20000; ++i) {
			Blob bytes(random() % 64);
			for (uint8_t& b : bytes) b = static_cast<uint8_t>(random());
			ReadStates(bytes.data(), bytes.size(), [&](const StateUpdate&) { ++objects; });
		}
		CHECK(objects >= 0, "random packets do no harm");
		AckTracker acks;
		CHECK(acks.Receive(10) && acks.Receive(12) && acks.Receive(11), "in any order");
		CHECK(!acks.Receive(11) && !acks.Receive(12), "twice is noticed");
		CHECK(acks.Latest() == 12 && acks.Before() == 3ull, "the answer tells the three");
		CHECK(acks.Receive(500) && acks.Before() == 0 && !acks.Receive(12), "a long silence");
		CHECK(acks.Receive(564) && acks.Before() == (1ull << 63), "the oldest one it can tell");
		// A number that is used again for another object does not inherit what the first one confirmed
		Pair net;
		std::vector<StateItem> one(1);
		one[0].Index = 9;
		for (int i = 0; i < 12; ++i) net.Step(one);
		net.Sender.Forget(9);
		net.Objects.clear();
		for (int i = 0; i < 12; ++i) net.Step(one);
		CHECK(net.Objects.count(9) == 1, "a number used again is sent again");
	}

	void TooLong() {
		StateSender sender;
		std::map<uint8_t, Blob> slots{ { 1, Blob(10, 1) }, { 2, Blob(StateSender::kMostSlotBytes + 1, 2) } };
		std::vector<StateItem> one(1);
		one[0].Index = 4;
		one[0].Slots = &slots;
		std::set<uint8_t> arrived;
		const auto send = [&] {
			sender.Write(one, 1 << 20, 1100, 3, [&](uint32_t, const Blob& data) {
				ReadStates(data.data(), data.size(), [&](const StateUpdate& u) { for (const auto& [slot, value] : u.Slots) arrived.insert(slot); });
			});
		};
		send();
		const auto told = sender.TakeTooLong();
		CHECK(told.size() == 1 && told[0] == std::make_pair(uint16_t(4), uint8_t(2)), "a value that is too long is told");
		CHECK(arrived == std::set<uint8_t>{ 1 }, "and the others go");
		for (int i = 0; i < 5; ++i) send();
		CHECK(sender.TakeTooLong().empty(), "only once");
	}

	int Run() {
		Bits();
		Numbers();
		SizeAndRest();
		BadNetwork();
		Budget();
		Damage();
		TooLong();
		std::printf("%d ok, %d failed\n", g_Pass, g_Fail);
		return g_Fail;
	}

#undef CHECK
}

static LunexTests::Registrar s_Register("NetState", &Suite_NetState::Run);
