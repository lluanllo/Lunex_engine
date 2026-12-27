#pragma once

/**
 * @file NetBuffer.h
 * @brief Messages as bytes: what NetSession writes and reads (little endian, the same on every
 * machine the engine runs on).
 */

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace Lunex::Net {

	class Writer {
	public:
		void U8(uint8_t v) { m_Data.push_back(v); }
		void U16(uint16_t v) { Raw(&v, 2); }
		void U32(uint32_t v) { Raw(&v, 4); }
		void U64(uint64_t v) { Raw(&v, 8); }
		void F32(float v) { Raw(&v, 4); }
		void F64(double v) { Raw(&v, 8); }
		void Vec3(const glm::vec3& v) { F32(v.x); F32(v.y); F32(v.z); }
		void Quat(const glm::quat& q) { F32(q.x); F32(q.y); F32(q.z); F32(q.w); }
		void Str(const std::string& s) {
			const uint16_t n = static_cast<uint16_t>(std::min<size_t>(s.size(), 0xFFFF));
			U16(n);
			Raw(s.data(), n);
		}
		void Raw(const void* data, size_t size) {
			const auto* bytes = static_cast<const uint8_t*>(data);
			m_Data.insert(m_Data.end(), bytes, bytes + size);
		}

		const std::vector<uint8_t>& Data() const { return m_Data; }
		size_t Size() const { return m_Data.size(); }
		void Clear() { m_Data.clear(); }

	private:
		std::vector<uint8_t> m_Data;
	};

	// Reading past the end gives zeros and marks the message as bad (Ok() false): a damaged or
	// hostile packet never reads outside its bytes
	class Reader {
	public:
		Reader(const uint8_t* data, size_t size) : m_Data(data), m_Size(size) {}
		explicit Reader(const std::vector<uint8_t>& data) : Reader(data.data(), data.size()) {}

		uint8_t U8() { uint8_t v = 0; Raw(&v, 1); return v; }
		uint16_t U16() { uint16_t v = 0; Raw(&v, 2); return v; }
		uint32_t U32() { uint32_t v = 0; Raw(&v, 4); return v; }
		uint64_t U64() { uint64_t v = 0; Raw(&v, 8); return v; }
		// (what is not a number does not come in: one would spoil the position, the body or the clock it reached)
		float F32() { float v = 0.0f; Raw(&v, 4); return std::isfinite(v) ? v : 0.0f; }
		double F64() { double v = 0.0; Raw(&v, 8); return std::isfinite(v) ? v : 0.0; }
		glm::vec3 Vec3() { const float x = F32(), y = F32(), z = F32(); return { x, y, z }; }
		glm::quat Quat() { const float x = F32(), y = F32(), z = F32(), w = F32(); return glm::quat(w, x, y, z); }
		std::string Str() {
			const uint16_t n = U16();
			if (!m_Ok || m_At + n > m_Size) { m_Ok = false; return {}; }
			std::string s(reinterpret_cast<const char*>(m_Data + m_At), n);
			m_At += n;
			return s;
		}

		bool Ok() const { return m_Ok; }
		bool AtEnd() const { return m_At >= m_Size; }

	private:
		void Raw(void* out, size_t size) {
			if (!m_Ok || m_At + size > m_Size) { m_Ok = false; std::memset(out, 0, size); return; }
			std::memcpy(out, m_Data + m_At, size);
			m_At += size;
		}

		const uint8_t* m_Data;
		size_t m_Size;
		size_t m_At = 0;
		bool m_Ok = true;
	};

}
