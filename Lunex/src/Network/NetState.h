#pragma once

/**
 * @file NetState.h
 * @brief What the snapshots of a session are made of: the state of the shared objects in as few bits
 * as it takes, sent until the other side has it.
 *
 * A state is where the object is (a millimetre, a tenth of a degree) and its slots: small blobs of
 * bytes with a number (a synchronized property, a parameter of its animator).
 *
 * Packets are lost and arrive in any order, and nothing waits for them. Each one has a number and the
 * other side answers which ones it got. A field goes in every packet from the moment it changes until a
 * packet that had its last value is confirmed; then it costs nothing. An object at rest is not sent.
 *
 * When everything does not fit in the budget of a tick, what waits gains priority, so the important
 * things go often and the rest less often, and none of them is forgotten.
 *
 * It knows nothing of entities or sockets (NetSession does).
 */

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <unordered_map>
#include <set>
#include <utility>
#include <vector>

namespace Lunex::Net {

	using Blob = std::vector<uint8_t>;

	// ---- Bits ----

	class BitWriter {
	public:
		void Bits(uint32_t value, int count);        // the lowest `count` of value (0 to 32)
		void Bool(bool v) { Bits(v ? 1u : 0u, 1); }
		void Count(uint32_t v);                      // small numbers in few bits: groups of 4
		void Signed(int32_t v, int count) { Bits(static_cast<uint32_t>(v), count); }
		size_t BitSize() const { return m_Bits; }
		size_t ByteSize() const { return (m_Bits + 7) / 8; }
		const Blob& Data() const { return m_Data; }
		void Clear() { m_Data.clear(); m_Bits = 0; }

	private:
		Blob m_Data;
		size_t m_Bits = 0;
	};

	// Past the end it gives zeros and Ok() is false
	class BitReader {
	public:
		BitReader(const uint8_t* data, size_t size) : m_Data(data), m_Size(size * 8) {}
		uint32_t Bits(int count);
		bool Bool() { return Bits(1) != 0; }
		uint32_t Count();
		int32_t Signed(int count);
		bool Ok() const { return m_Ok; }

	private:
		const uint8_t* m_Data;
		size_t m_Size;
		size_t m_At = 0;
		bool m_Ok = true;
	};

	// ---- States ----

	inline constexpr float kPositionUnits = 1000.0f;   // in a meter
	inline constexpr int kRotationBits = 11;           // of each of the three components sent

	glm::ivec3 PackPosition(const glm::vec3& p);
	glm::vec3 UnpackPosition(const glm::ivec3& p);
	uint64_t PackRotation(const glm::quat& q);         // the three smallest components
	glm::quat UnpackRotation(uint64_t packed);

	// An object to send
	struct StateItem {
		uint16_t Index = 0;
		bool HasTransform = true;
		glm::vec3 P{ 0.0f };
		glm::quat R{ 1.0f, 0.0f, 0.0f, 0.0f };
		glm::vec3 S{ 1.0f };
		float Importance = 1.0f;                       // how much priority it gains each tick
		const std::map<uint8_t, Blob>* Slots = nullptr;
	};

	// An object as it arrives: only what the packet had
	struct StateUpdate {
		uint16_t Index = 0;
		bool HasP = false, HasR = false, HasS = false;
		bool Rest = false;                             // it does not move: nothing more comes until it does
		glm::vec3 P{ 0.0f };
		glm::quat R{ 1.0f, 0.0f, 0.0f, 0.0f };
		glm::vec3 S{ 1.0f };
		std::vector<std::pair<uint8_t, Blob>> Slots;
	};

	// False: the packet is damaged (what `each` got until then was read well)
	bool ReadStates(const uint8_t* data, size_t size, const std::function<void(const StateUpdate&)>& each);

	// What one side sends to another
	class StateSender {
	public:
		static constexpr size_t kMostSlotBytes = 255;

		// The states of this tick, in packets of up to `packetBytes`, `budgetBytes` at most between all of them.
		// What was sent and is not confirmed goes again after `resendTicks`
		void Write(const std::vector<StateItem>& items, size_t budgetBytes, size_t packetBytes, int resendTicks,
			const std::function<void(uint32_t sequence, const Blob& data)>& emit);
		// Packet `latest` arrived, and latest - 1 - i for every bit i of `before`
		void Acked(uint32_t latest, uint64_t before);
		// The object is gone: its number can be of another one
		void Forget(uint16_t index);
		void Reset();

		uint32_t Waiting() const { return m_Waiting; }      // objects that did not fit in the last tick
		uint32_t Written() const { return m_Written; }      // objects of the last tick
		uint64_t BitsOf(uint16_t index) const;              // sent of it since the beginning
		float Loss() const { return m_Loss; }               // of the packets, 0 to 1 (smoothed)
		// Objects and slots with a value over kMostSlotBytes, which is not sent. Each one comes out once
		std::vector<std::pair<uint16_t, uint8_t>> TakeTooLong() { return std::exchange(m_TooLong, {}); }

	private:
		enum : uint16_t { Position = 0, Rotation, Scale, Resting, FirstSlot = 16 };

		struct Field { uint32_t Generation = 0; bool Confirmed = false; };
		struct Slot { Blob Value; Field State; };
		struct Tracked {
			bool Known = false;
			glm::ivec3 P{ 0 };
			uint64_t R = 0;
			glm::vec3 S{ 1.0f };
			bool Rest = false;
			Field Fields[4];
			std::map<uint8_t, Slot> Slots;
			std::set<uint8_t> TooLong;                  // slots already told
			float Priority = 0.0f;
			uint32_t LastTick = 0;
			uint32_t Repeats = 0;                       // times sent since the last change
			uint64_t Bits = 0;
		};
		struct Entry { uint16_t Index; uint16_t Field; uint32_t Generation; };
		struct Record { uint32_t Sequence; bool Done; std::vector<Entry> Entries; };

		void Change(Field& f) { f.Generation = ++m_Generation; f.Confirmed = false; }
		void Confirm(uint32_t sequence);

		std::unordered_map<uint16_t, Tracked> m_Objects;
		std::vector<std::pair<uint16_t, uint8_t>> m_TooLong;
		std::deque<Record> m_Records;
		uint32_t m_Sequence = 0;
		uint32_t m_Generation = 0;
		uint32_t m_Tick = 0;
		uint32_t m_Waiting = 0, m_Written = 0;
		float m_Loss = 0.0f;
	};

	// The packets that arrived, to answer with
	class AckTracker {
	public:
		bool Receive(uint32_t sequence);                    // false: it was here already, or it is too old to tell
		bool Any() const { return m_Any; }
		uint32_t Latest() const { return m_Latest; }
		uint64_t Before() const { return m_Before; }
		void Reset() { *this = {}; }

	private:
		bool m_Any = false;
		uint32_t m_Latest = 0;
		uint64_t m_Before = 0;
	};

}
