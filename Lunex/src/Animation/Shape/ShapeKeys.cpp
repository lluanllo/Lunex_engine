#include "stpch.h"
#include "ShapeKeys.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace Lunex::Anim {

	namespace {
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
				if (bits >= 8) { bits -= 8; bytes.push_back(static_cast<uint8_t>((buffer >> bits) & 0xFF)); }
			}
			return true;
		}

		void PutVarint(std::vector<uint8_t>& bytes, uint64_t value) {
			do {
				const uint8_t low = static_cast<uint8_t>(value & 0x7F);
				value >>= 7;
				bytes.push_back(value ? static_cast<uint8_t>(low | 0x80) : low);
			} while (value);
		}

		bool GetVarint(const std::vector<uint8_t>& bytes, size_t& at, uint64_t& value) {
			value = 0;
			int shift = 0;
			while (at < bytes.size() && shift < 64) {
				const uint8_t byte = bytes[at++];
				value |= static_cast<uint64_t>(byte & 0x7F) << shift;
				shift += 7;
				if (!(byte & 0x80)) return true;
			}
			return false;
		}

		void PutFloat(std::vector<uint8_t>& bytes, float f) {
			uint32_t u;
			std::memcpy(&u, &f, 4);
			for (int k = 0; k < 4; k++) bytes.push_back(static_cast<uint8_t>(u >> (8 * k)));
		}

		bool GetFloat(const std::vector<uint8_t>& bytes, size_t& at, float& f) {
			if (at + 4 > bytes.size()) return false;
			uint32_t u = 0;
			for (int k = 0; k < 4; k++) u |= static_cast<uint32_t>(bytes[at++]) << (8 * k);
			std::memcpy(&f, &u, 4);
			return true;
		}
	}

	bool ParseShapeKeyPath(const std::string& path, std::string& name) {
		static const char kPrefix[] = "key_blocks[";
		static const char kSuffix[] = "].value";
		const size_t prefix = sizeof(kPrefix) - 1, suffix = sizeof(kSuffix) - 1;
		if (path.size() < prefix + suffix + 2 || path.compare(0, prefix, kPrefix) != 0 || path.compare(path.size() - suffix, suffix, kSuffix) != 0) return false;
		const char quote = path[prefix];
		if (quote != '"' && quote != '\'') return false;
		const size_t end = path.size() - suffix - 1;
		if (path[end] != quote) return false;
		name.clear();
		for (size_t i = prefix + 1; i < end; i++) {
			if (path[i] == '\\' && i + 1 < end) i++;
			name += path[i];
		}
		return true;
	}

	std::string ShapeKeyPath(const std::string& name) {
		std::string quoted = "\"";
		for (char c : name) { if (c == '"' || c == '\\') quoted += '\\'; quoted += c; }
		return "key_blocks[" + quoted + "\"].value";
	}

	const ShapeGeometry* KeyGeometry(const ShapeKey& key, size_t mesh, const Mesh& target, ShapeGeometry& scratch) {
		if (!key.Imported) return mesh < key.Geometry.size() && !key.Geometry[mesh].Empty() ? &key.Geometry[mesh] : nullptr;
		for (const MorphTarget& t : target.GetMorphTargets()) {
			if (t.Name != key.Name) continue;
			scratch.Vertices = t.Vertices;
			scratch.Position = t.PositionDeltas;
			scratch.Normal = t.NormalDeltas;
			return &scratch;
		}
		return nullptr;
	}

	void MixShapes(const std::vector<Vertex>& basis, size_t meshIndex, const Mesh& mesh, const std::vector<ShapeKey>& keys,
		const std::function<float(const std::string&, uint32_t)>& groupWeight, std::vector<Vertex>& out) {
		out = basis;
		std::vector<glm::vec3> dn(basis.size(), glm::vec3(0.0f));
		bool normals = false;
		auto add = [&](const ShapeGeometry& g, float value, const std::string& group) {
			for (size_t i = 0; i < g.Vertices.size(); i++) {
				const uint32_t v = g.Vertices[i];
				if (v >= out.size()) continue;
				const float w = group.empty() || !groupWeight ? value : value * groupWeight(group, v);
				if (w == 0.0f) continue;
				out[v].Position += g.Position[i] * w;
				if (i < g.Normal.size()) { dn[v] += g.Normal[i] * w; normals = true; }
			}
		};
		ShapeGeometry scratchA, scratchB;
		for (const ShapeKey& key : keys) {
			const float value = key.Effective();
			if (value == 0.0f) continue;
			const ShapeGeometry* g = KeyGeometry(key, meshIndex, mesh, scratchA);
			if (!g) continue;
			add(*g, value, key.VertexGroup);
			// Relative to another key: its shape is taken away again (key - reference)
			if (!key.RelativeTo.empty() && key.RelativeTo != key.Name)
				for (const ShapeKey& other : keys)
					if (other.Name == key.RelativeTo) {
						if (const ShapeGeometry* r = KeyGeometry(other, meshIndex, mesh, scratchB)) add(*r, -value, key.VertexGroup);
						break;
					}
		}
		if (normals)
			for (size_t v = 0; v < out.size(); v++) {
				if (dn[v] == glm::vec3(0.0f)) continue;
				const glm::vec3 n = out[v].Normal + dn[v];
				const float len = glm::length(n);
				if (len > 1e-8f) out[v].Normal = n / len;
			}
	}

	ShapeGeometry ShapeFromMix(const std::vector<Vertex>& basis, const std::vector<Vertex>& mixed) {
		ShapeGeometry g;
		for (size_t v = 0; v < basis.size() && v < mixed.size(); v++) {
			const glm::vec3 dp = mixed[v].Position - basis[v].Position;
			const glm::vec3 dn = mixed[v].Normal - basis[v].Normal;
			if (glm::dot(dp, dp) < 1e-14f && glm::dot(dn, dn) < 1e-10f) continue;
			g.Vertices.push_back(static_cast<uint32_t>(v));
			g.Position.push_back(dp);
			g.Normal.push_back(dn);
		}
		return g;
	}

	ShapeGeometry MirrorShape(const ShapeGeometry& shape, const std::vector<int>& mirror, size_t vertexCount) {
		std::vector<int> slot(vertexCount, -1);
		for (size_t i = 0; i < shape.Vertices.size(); i++) if (shape.Vertices[i] < vertexCount) slot[shape.Vertices[i]] = static_cast<int>(i);
		ShapeGeometry out;
		for (size_t v = 0; v < vertexCount && v < mirror.size(); v++) {
			const int from = mirror[v];
			if (from < 0 || slot[static_cast<size_t>(from)] < 0) continue;
			const size_t i = static_cast<size_t>(slot[static_cast<size_t>(from)]);
			out.Vertices.push_back(static_cast<uint32_t>(v));
			out.Position.push_back(shape.Position[i] * glm::vec3(-1.0f, 1.0f, 1.0f));
			out.Normal.push_back(i < shape.Normal.size() ? shape.Normal[i] * glm::vec3(-1.0f, 1.0f, 1.0f) : glm::vec3(0.0f));
		}
		return out;
	}

	std::string EncodeShape(const ShapeGeometry& shape) {
		std::vector<uint8_t> bytes;
		bytes.reserve(shape.Vertices.size() * 26 + 8);
		PutVarint(bytes, 1);
		PutVarint(bytes, shape.Vertices.size());
		// In vertex order: each index as the gap to the previous one
		std::vector<size_t> order(shape.Vertices.size());
		for (size_t i = 0; i < order.size(); i++) order[i] = i;
		std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return shape.Vertices[a] < shape.Vertices[b]; });
		uint32_t previous = 0;
		for (size_t i : order) {
			const uint32_t v = shape.Vertices[i];
			PutVarint(bytes, v - previous);
			previous = v;
			for (int k = 0; k < 3; k++) PutFloat(bytes, shape.Position[i][k]);
			const glm::vec3 n = i < shape.Normal.size() ? shape.Normal[i] : glm::vec3(0.0f);
			for (int k = 0; k < 3; k++) PutFloat(bytes, n[k]);
		}
		return ToBase64(bytes);
	}

	bool DecodeShape(const std::string& text, ShapeGeometry& shape) {
		std::vector<uint8_t> bytes;
		if (!FromBase64(text, bytes)) return false;
		size_t at = 0;
		uint64_t version = 0, count = 0;
		if (!GetVarint(bytes, at, version) || version != 1 || !GetVarint(bytes, at, count) || count > bytes.size()) return false;
		ShapeGeometry g;
		g.Vertices.resize(count);
		g.Position.resize(count);
		g.Normal.resize(count);
		uint32_t previous = 0;
		for (size_t i = 0; i < count; i++) {
			uint64_t gap = 0;
			if (!GetVarint(bytes, at, gap)) return false;
			previous += static_cast<uint32_t>(gap);
			g.Vertices[i] = previous;
			for (int k = 0; k < 3; k++) if (!GetFloat(bytes, at, g.Position[i][k])) return false;
			for (int k = 0; k < 3; k++) if (!GetFloat(bytes, at, g.Normal[i][k])) return false;
		}
		shape = std::move(g);
		return true;
	}
}
