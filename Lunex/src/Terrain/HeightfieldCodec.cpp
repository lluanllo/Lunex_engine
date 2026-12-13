#include "stpch.h"
#include "HeightfieldCodec.h"

#include <cmath>
#include <cstdint>

namespace Lunex::Terrain::HeightfieldCodec {

	namespace {
		constexpr float kStep = 1.0f / 1024.0f;
		constexpr char kAlphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

		std::string ToBase64(const std::vector<uint8_t>& bytes) {
			std::string text;
			text.reserve((bytes.size() + 2) / 3 * 4);
			for (size_t i = 0; i < bytes.size(); i += 3) {
				const uint32_t a = bytes[i], b = i + 1 < bytes.size() ? bytes[i + 1] : 0u, c = i + 2 < bytes.size() ? bytes[i + 2] : 0u;
				const uint32_t triple = (a << 16) | (b << 8) | c;
				text += kAlphabet[(triple >> 18) & 63];
				text += kAlphabet[(triple >> 12) & 63];
				text += i + 1 < bytes.size() ? kAlphabet[(triple >> 6) & 63] : '=';
				text += i + 2 < bytes.size() ? kAlphabet[triple & 63] : '=';
			}
			return text;
		}

		bool FromBase64(const std::string& text, std::vector<uint8_t>& bytes) {
			int table[256];
			for (int& v : table) v = -1;
			for (int i = 0; i < 64; i++) table[static_cast<uint8_t>(kAlphabet[i])] = i;
			uint32_t buffer = 0;
			int bits = 0;
			for (const char ch : text) {
				if (ch == '=' || ch == '\n' || ch == '\r' || ch == ' ') continue;
				const int v = table[static_cast<uint8_t>(ch)];
				if (v < 0) return false;
				buffer = (buffer << 6) | static_cast<uint32_t>(v);
				bits += 6;
				if (bits >= 8) {
					bits -= 8;
					bytes.push_back(static_cast<uint8_t>((buffer >> bits) & 0xFF));
				}
			}
			return true;
		}
	}

	std::string Encode(const std::vector<float>& heights) {
		std::vector<uint8_t> bytes;
		bytes.reserve(heights.size() * 2);
		int64_t previous = 0;
		for (const float h : heights) {
			const int64_t q = std::llround(static_cast<double>(h) / kStep);
			const int64_t delta = q - previous;
			previous = q;
			uint64_t zigzag = static_cast<uint64_t>((delta << 1) ^ (delta >> 63));
			do {
				const uint8_t low = static_cast<uint8_t>(zigzag & 0x7F);
				zigzag >>= 7;
				bytes.push_back(zigzag ? static_cast<uint8_t>(low | 0x80) : low);
			} while (zigzag);
		}
		return ToBase64(bytes);
	}

	bool Decode(const std::string& text, size_t count, std::vector<float>& heights) {
		std::vector<uint8_t> bytes;
		if (!FromBase64(text, bytes)) return false;
		heights.clear();
		heights.reserve(count);
		int64_t previous = 0;
		size_t at = 0;
		while (heights.size() < count && at < bytes.size()) {
			uint64_t zigzag = 0;
			int shift = 0;
			while (at < bytes.size()) {
				const uint8_t byte = bytes[at++];
				zigzag |= static_cast<uint64_t>(byte & 0x7F) << shift;
				shift += 7;
				if (!(byte & 0x80)) break;
				if (shift > 63) return false;
			}
			const int64_t delta = static_cast<int64_t>(zigzag >> 1) ^ -static_cast<int64_t>(zigzag & 1);
			previous += delta;
			heights.push_back(static_cast<float>(previous) * kStep);
		}
		return heights.size() == count;
	}

}
