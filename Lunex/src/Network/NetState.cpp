#include "stpch.h"
#include "NetState.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace Lunex::Net {

	// ========================================================================
	// Bits
	// ========================================================================

	void BitWriter::Bits(uint32_t value, int count) {
		for (int done = 0; done < count;) {
			const size_t byte = m_Bits / 8;
			const int at = static_cast<int>(m_Bits % 8);
			if (byte >= m_Data.size()) m_Data.push_back(0);
			const int n = std::min(8 - at, count - done);
			m_Data[byte] |= static_cast<uint8_t>(((value >> done) & ((1u << n) - 1u)) << at);
			m_Bits += n;
			done += n;
		}
	}

	void BitWriter::Count(uint32_t v) {
		do {
			Bits(v & 15u, 4);
			v >>= 4;
			Bool(v != 0);
		} while (v);
	}

	uint32_t BitReader::Bits(int count) {
		if (!m_Ok || m_At + static_cast<size_t>(count) > m_Size) { m_Ok = false; return 0; }
		uint32_t value = 0;
		for (int done = 0; done < count;) {
			const int at = static_cast<int>(m_At % 8);
			const int n = std::min(8 - at, count - done);
			value |= ((static_cast<uint32_t>(m_Data[m_At / 8]) >> at) & ((1u << n) - 1u)) << done;
			m_At += n;
			done += n;
		}
		return value;
	}

	uint32_t BitReader::Count() {
		uint32_t v = 0;
		for (int shift = 0; shift < 32; shift += 4) {
			v |= Bits(4) << shift;
			if (!Bool()) return v;
		}
		m_Ok = false;   // longer than any number
		return 0;
	}

	int32_t BitReader::Signed(int count) {
		const uint32_t v = Bits(count);
		if (count >= 32) return static_cast<int32_t>(v);
		const uint32_t sign = 1u << (count - 1);
		return static_cast<int32_t>((v ^ sign) - sign);
	}

	// ========================================================================
	// Numbers
	// ========================================================================

	namespace {
		constexpr float kHalfRoot2 = 0.70710678f;
		constexpr int kPositionClasses[4] = { 12, 16, 20, 32 };   // bits of each axis, from the first position of the packet

		bool Finite(const glm::vec3& v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }

		int ClassOf(const glm::ivec3& d) {
			for (int c = 0; c < 3; ++c) {
				const int32_t most = 1 << (kPositionClasses[c] - 1);
				if (d.x >= -most && d.x < most && d.y >= -most && d.y < most && d.z >= -most && d.z < most) return c;
			}
			return 3;
		}

		int32_t Difference(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) - static_cast<uint32_t>(b)); }
		int32_t Sum(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) + static_cast<uint32_t>(b)); }

		// The physics of something at rest still trembles below what is sent: that is not moving
		bool Near(const glm::ivec3& a, const glm::ivec3& b) {
			return std::abs(Difference(a.x, b.x)) <= 1 && std::abs(Difference(a.y, b.y)) <= 1 && std::abs(Difference(a.z, b.z)) <= 1;
		}

		bool NearRotation(uint64_t a, uint64_t b) {
			if (a == b) return true;
			if ((a >> (3 * kRotationBits)) != (b >> (3 * kRotationBits))) return false;
			const int mask = (1 << kRotationBits) - 1;
			for (int i = 0; i < 3; ++i)
				if (std::abs(static_cast<int>((a >> (i * kRotationBits)) & mask) - static_cast<int>((b >> (i * kRotationBits)) & mask)) > 1) return false;
			return true;
		}
	}

	glm::ivec3 PackPosition(const glm::vec3& p) {
		if (!Finite(p)) return glm::ivec3(0);
		glm::ivec3 out;
		for (int i = 0; i < 3; ++i) out[i] = static_cast<int32_t>(std::llround(std::clamp(static_cast<double>(p[i]) * kPositionUnits, -2.147e9, 2.147e9)));
		return out;
	}

	glm::vec3 UnpackPosition(const glm::ivec3& p) {
		return { static_cast<float>(p.x / static_cast<double>(kPositionUnits)), static_cast<float>(p.y / static_cast<double>(kPositionUnits)),
			static_cast<float>(p.z / static_cast<double>(kPositionUnits)) };
	}

	// (even: what is not turned stays exactly so)
	static constexpr int kRotationSteps = (1 << kRotationBits) - 2;

	uint64_t PackRotation(const glm::quat& in) {
		const float length = glm::length(in);
		const glm::quat q = std::isfinite(length) && length > 1e-6f ? in / length : glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
		const float v[4] = { q.x, q.y, q.z, q.w };
		int largest = 0;
		for (int i = 1; i < 4; ++i) if (std::abs(v[i]) > std::abs(v[largest])) largest = i;
		const float sign = v[largest] < 0.0f ? -1.0f : 1.0f;
		const float most = static_cast<float>(kRotationSteps);
		uint64_t packed = static_cast<uint64_t>(largest) << (3 * kRotationBits);
		for (int i = 0, at = 0; i < 4; ++i) {
			if (i == largest) continue;
			const float unit = std::clamp(v[i] * sign / kHalfRoot2 * 0.5f + 0.5f, 0.0f, 1.0f);
			packed |= static_cast<uint64_t>(std::lround(unit * most)) << (at++ * kRotationBits);
		}
		return packed;
	}

	glm::quat UnpackRotation(uint64_t packed) {
		const int largest = static_cast<int>((packed >> (3 * kRotationBits)) & 3u);
		const uint64_t mask = (1ull << kRotationBits) - 1ull;
		float v[4]{};
		float sum = 0.0f;
		for (int i = 0, at = 0; i < 4; ++i) {
			if (i == largest) continue;
			const float unit = static_cast<float>((packed >> (at++ * kRotationBits)) & mask) / static_cast<float>(kRotationSteps);
			v[i] = (unit * 2.0f - 1.0f) * kHalfRoot2;
			sum += v[i] * v[i];
		}
		v[largest] = std::sqrt(std::max(0.0f, 1.0f - sum));
		return glm::normalize(glm::quat(v[3], v[0], v[1], v[2]));
	}

	// ========================================================================
	// Reading
	// ========================================================================

	namespace {
		void WriteFloat(BitWriter& w, float v) { uint32_t bits; std::memcpy(&bits, &v, 4); w.Bits(bits, 32); }
		float ReadFloat(BitReader& r) { const uint32_t bits = r.Bits(32); float v; std::memcpy(&v, &bits, 4); return v; }
	}

	bool ReadStates(const uint8_t* data, size_t size, const std::function<void(const StateUpdate&)>& each) {
		BitReader r(data, size);
		const uint32_t count = r.Bits(10);
		uint32_t index = 0;
		bool haveOrigin = false;
		glm::ivec3 origin(0);
		for (uint32_t i = 0; i < count; ++i) {
			StateUpdate u;
			index += r.Count();
			u.HasP = r.Bool();
			u.HasR = r.Bool();
			u.HasS = r.Bool();
			const bool slots = r.Bool();
			u.Rest = r.Bool();
			if (u.HasP) {
				glm::ivec3 p;
				if (!haveOrigin) {
					for (int a = 0; a < 3; ++a) p[a] = r.Signed(32);
					origin = p;
					haveOrigin = true;
				}
				else {
					const int bits = kPositionClasses[r.Bits(2)];
					for (int a = 0; a < 3; ++a) p[a] = Sum(origin[a], r.Signed(bits));
				}
				u.P = UnpackPosition(p);
			}
			if (u.HasR) {
				uint64_t packed = r.Bits(kRotationBits * 2);
				packed |= static_cast<uint64_t>(r.Bits(kRotationBits + 2)) << (kRotationBits * 2);
				u.R = UnpackRotation(packed);
			}
			if (u.HasS) {
				const bool uniform = r.Bool();
				u.S.x = ReadFloat(r);
				u.S.y = uniform ? u.S.x : ReadFloat(r);
				u.S.z = uniform ? u.S.x : ReadFloat(r);
				if (!Finite(u.S)) return false;
			}
			if (slots) {
				const uint32_t n = r.Count();
				for (uint32_t s = 0; s < n && r.Ok(); ++s) {
					const uint8_t slot = static_cast<uint8_t>(r.Bits(8));
					const uint32_t bytes = r.Count();
					if (bytes > StateSender::kMostSlotBytes) return false;
					Blob blob;
					blob.reserve(bytes);
					for (uint32_t b = 0; b < bytes && r.Ok(); ++b) blob.push_back(static_cast<uint8_t>(r.Bits(8)));
					u.Slots.emplace_back(slot, std::move(blob));
				}
			}
			if (!r.Ok() || index > 0xFFFF) return false;
			u.Index = static_cast<uint16_t>(index);
			each(u);
		}
		return r.Ok();
	}

	// ========================================================================
	// Sending
	// ========================================================================

	void StateSender::Write(const std::vector<StateItem>& items, size_t budgetBytes, size_t packetBytes, int resendTicks,
		const std::function<void(uint32_t, const Blob&)>& emit) {
		++m_Tick;
		m_Waiting = m_Written = 0;

		struct Chosen { const StateItem* Item; Tracked* Object; float Priority; };
		std::vector<Chosen> chosen;
		for (const StateItem& item : items) {
			Tracked& t = m_Objects[item.Index];
			bool changed = false;
			auto change = [&](int field) { Change(t.Fields[field]); changed = true; };
			if (item.HasTransform) {
				const glm::ivec3 p = PackPosition(item.P);
				const uint64_t r = PackRotation(item.R);
				const bool first = !t.Known;
				const bool moved = first || !Near(p, t.P), turned = first || !NearRotation(r, t.R);
				const bool scaled = first || item.S != t.S;
				if (moved) { t.P = p; change(Position); }
				if (turned) { t.R = r; change(Rotation); }
				if (scaled) { t.S = item.S; change(Scale); }
				const bool rest = !moved && !turned && !scaled;
				if (first || rest != t.Rest) { t.Rest = rest; change(Resting); }
				t.Known = true;
			}
			else for (Field& f : t.Fields) f.Confirmed = true;
			if (item.Slots) for (const auto& [number, value] : *item.Slots) {
				if (value.size() > kMostSlotBytes) {
					if (t.TooLong.insert(number).second) m_TooLong.push_back({ item.Index, number });
					continue;
				}
				auto [it, added] = t.Slots.try_emplace(number);
				if (!added && it->second.Value == value) continue;
				it->second.Value = value;
				Change(it->second.State);
				changed = true;
			}
			if (changed) t.Repeats = 0;

			bool pending = std::any_of(std::begin(t.Fields), std::end(t.Fields), [](const Field& f) { return !f.Confirmed; });
			for (const auto& [number, slot] : t.Slots) pending |= !slot.State.Confirmed;
			if (!pending) { t.Priority = 0.0f; continue; }
			// Twice in a row, in case one is lost; then it waits for the answer
			if (t.Repeats >= 2 && m_Tick - t.LastTick < static_cast<uint32_t>(std::max(1, resendTicks))) continue;
			t.Priority += std::max(0.0f, item.Importance);
			chosen.push_back({ &item, &t, t.Priority });
		}
		if (chosen.empty()) return;

		// The first of them until the budget ends
		std::sort(chosen.begin(), chosen.end(), [](const Chosen& a, const Chosen& b) {
			return a.Priority != b.Priority ? a.Priority > b.Priority : a.Item->Index < b.Item->Index;
		});
		auto bitsFor = [&](const Tracked& t) {
			size_t bits = 14;
			if (!t.Fields[Position].Confirmed) bits += 50;
			if (!t.Fields[Rotation].Confirmed) bits += 3 * kRotationBits + 2;
			if (!t.Fields[Scale].Confirmed) bits += 33;
			for (const auto& [number, slot] : t.Slots) if (!slot.State.Confirmed) bits += 18 + slot.Value.size() * 8;
			return bits;
		};
		size_t total = 0, take = 0;
		while (take < chosen.size()) {
			total += bitsFor(*chosen[take].Object);
			if (take > 0 && total > budgetBytes * 8) break;
			++take;
		}
		m_Waiting = static_cast<uint32_t>(chosen.size() - take);
		m_Written = static_cast<uint32_t>(take);
		chosen.resize(take);
		std::sort(chosen.begin(), chosen.end(), [](const Chosen& a, const Chosen& b) { return a.Item->Index < b.Item->Index; });

		// Packets. The count goes first: the objects are written apart
		BitWriter body;
		Record record{ 0, false, {} };
		uint32_t count = 0, lastIndex = 0;
		bool haveOrigin = false;
		glm::ivec3 origin(0);
		auto flush = [&] {
			if (!count) return;
			BitWriter packet;
			packet.Bits(count, 10);
			size_t left = body.BitSize();
			for (uint8_t byte : body.Data()) { const int n = static_cast<int>(std::min<size_t>(8, left)); packet.Bits(byte, n); left -= n; }
			record.Sequence = ++m_Sequence;
			m_Records.push_back(std::move(record));
			if (m_Records.size() > 512) m_Records.pop_front();
			emit(m_Sequence, packet.Data());
			record = Record{ 0, false, {} };
			body.Clear();
			count = 0;
			lastIndex = 0;
			haveOrigin = false;
		};
		for (const Chosen& c : chosen) {
			Tracked& t = *c.Object;
			// Slots of one object go in as many packets as they take
			std::vector<std::pair<uint8_t, Slot*>> slots;
			for (auto& [number, slot] : t.Slots) if (!slot.State.Confirmed) slots.emplace_back(number, &slot);
			bool transform = true;
			size_t nextSlot = 0;
			do {
				if (count && body.ByteSize() + (bitsFor(t) + 7) / 8 + 4 > packetBytes) flush();
				const size_t before = body.BitSize();
				const uint16_t index = c.Item->Index;
				const bool p = transform && !t.Fields[Position].Confirmed, r = transform && !t.Fields[Rotation].Confirmed,
					s = transform && !t.Fields[Scale].Confirmed;
				size_t bytes = body.ByteSize() + 32, last = nextSlot;
				while (last < slots.size() && (last == nextSlot || bytes + slots[last].second->Value.size() + 3 <= packetBytes)) bytes += slots[last++].second->Value.size() + 3;
				body.Count(index - lastIndex);
				lastIndex = index;
				body.Bool(p); body.Bool(r); body.Bool(s);
				body.Bool(last > nextSlot);
				body.Bool(t.Rest);
				auto note = [&](uint16_t field, const Field& f) { record.Entries.push_back({ index, field, f.Generation }); };
				if (transform && !t.Fields[Resting].Confirmed) note(Resting, t.Fields[Resting]);
				if (p) {
					if (!haveOrigin) {
						for (int a = 0; a < 3; ++a) body.Signed(t.P[a], 32);
						origin = t.P;
						haveOrigin = true;
					}
					else {
						const glm::ivec3 d(Difference(t.P.x, origin.x), Difference(t.P.y, origin.y), Difference(t.P.z, origin.z));
						const int size = ClassOf(d);
						body.Bits(static_cast<uint32_t>(size), 2);
						for (int a = 0; a < 3; ++a) body.Signed(d[a], kPositionClasses[size]);
					}
					note(Position, t.Fields[Position]);
				}
				if (r) {
					body.Bits(static_cast<uint32_t>(t.R & ((1ull << (kRotationBits * 2)) - 1)), kRotationBits * 2);
					body.Bits(static_cast<uint32_t>(t.R >> (kRotationBits * 2)), kRotationBits + 2);
					note(Rotation, t.Fields[Rotation]);
				}
				if (s) {
					const bool uniform = t.S.x == t.S.y && t.S.x == t.S.z;
					body.Bool(uniform);
					for (int a = 0; a < (uniform ? 1 : 3); ++a) WriteFloat(body, t.S[a]);
					note(Scale, t.Fields[Scale]);
				}
				if (last > nextSlot) {
					body.Count(static_cast<uint32_t>(last - nextSlot));
					for (size_t i = nextSlot; i < last; ++i) {
						const auto& [number, slot] = slots[i];
						body.Bits(number, 8);
						body.Count(static_cast<uint32_t>(slot->Value.size()));
						for (uint8_t byte : slot->Value) body.Bits(byte, 8);
						note(static_cast<uint16_t>(FirstSlot + number), slot->State);
					}
					nextSlot = last;
				}
				t.Bits += body.BitSize() - before;
				transform = false;
				if (++count == 1023 || body.ByteSize() >= packetBytes || nextSlot < slots.size()) flush();
			} while (nextSlot < slots.size());
			t.Priority = 0.0f;
			t.LastTick = m_Tick;
			++t.Repeats;
		}
		flush();
	}

	void StateSender::Confirm(uint32_t sequence) {
		if (m_Records.empty() || sequence < m_Records.front().Sequence || sequence > m_Records.back().Sequence) return;
		Record& record = m_Records[sequence - m_Records.front().Sequence];
		if (record.Done) return;
		record.Done = true;
		for (const Entry& e : record.Entries) {
			auto it = m_Objects.find(e.Index);
			if (it == m_Objects.end()) continue;
			Field* field = nullptr;
			if (e.Field < FirstSlot) field = &it->second.Fields[e.Field];
			else if (auto slot = it->second.Slots.find(static_cast<uint8_t>(e.Field - FirstSlot)); slot != it->second.Slots.end()) field = &slot->second.State;
			if (field && field->Generation == e.Generation) field->Confirmed = true;
		}
		record.Entries.clear();
		record.Entries.shrink_to_fit();
	}

	void StateSender::Acked(uint32_t latest, uint64_t before) {
		Confirm(latest);
		for (uint32_t i = 0; i < 64; ++i) if (((before >> i) & 1ull) && latest > i + 1) Confirm(latest - 1 - i);
		// The ones too old for the answer to tell about: they arrived or they never will
		while (!m_Records.empty() && m_Records.front().Sequence + 64 < latest) {
			m_Loss += ((m_Records.front().Done ? 0.0f : 1.0f) - m_Loss) * 0.02f;
			m_Records.pop_front();
		}
	}

	void StateSender::Forget(uint16_t index) { m_Objects.erase(index); }

	void StateSender::Reset() { *this = StateSender(); }

	uint64_t StateSender::BitsOf(uint16_t index) const {
		auto it = m_Objects.find(index);
		return it == m_Objects.end() ? 0 : it->second.Bits;
	}

	// ========================================================================
	// Answers
	// ========================================================================

	bool AckTracker::Receive(uint32_t sequence) {
		if (!m_Any) { m_Any = true; m_Latest = sequence; m_Before = 0; return true; }
		if (sequence == m_Latest) return false;
		if (sequence > m_Latest) {
			const uint32_t ahead = sequence - m_Latest;
			m_Before = ahead > 64 ? 0ull : (ahead == 64 ? 0ull : m_Before << ahead) | (1ull << (ahead - 1));
			m_Latest = sequence;
			return true;
		}
		const uint32_t behind = m_Latest - sequence;
		if (behind > 64) return false;
		const uint64_t bit = 1ull << (behind - 1);
		if (m_Before & bit) return false;
		m_Before |= bit;
		return true;
	}

}
