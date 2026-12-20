#include "stpch.h"
#include "SkinWeights.h"

#include "Animation/Rig/BoneNames.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace Lunex::Anim {

	namespace {
		constexpr char kAlphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
		constexpr float kSteps = 65535.0f;   // weights are stored as 16-bit steps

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
	}

	// ============================================================================
	// GROUPS
	// ============================================================================

	int SkinWeights::FindGroup(const std::string& name) const {
		for (size_t i = 0; i < Groups.size(); i++)
			if (Groups[i] == name) return static_cast<int>(i);
		return -1;
	}

	int SkinWeights::AddGroup(const std::string& name) {
		const int found = FindGroup(name);
		if (found >= 0) return found;
		Groups.push_back(name);
		return static_cast<int>(Groups.size()) - 1;
	}

	void SkinWeights::RemoveGroup(int group) {
		if (group < 0 || group >= static_cast<int>(Groups.size())) return;
		Groups.erase(Groups.begin() + group);
		for (auto& mesh : Meshes)
			for (auto& vertex : mesh) {
				vertex.erase(std::remove_if(vertex.begin(), vertex.end(), [&](const Influence& i) { return i.Group == group; }), vertex.end());
				for (Influence& i : vertex) if (i.Group > group) i.Group--;
			}
	}

	void SkinWeights::RenameGroup(int group, const std::string& name) {
		if (group >= 0 && group < static_cast<int>(Groups.size()) && FindGroup(name) < 0) Groups[group] = name;
	}

	// ============================================================================
	// WEIGHTS
	// ============================================================================

	float SkinWeights::Get(size_t mesh, size_t vertex, int group) const {
		if (mesh >= Meshes.size() || vertex >= Meshes[mesh].size()) return 0.0f;
		for (const Influence& i : Meshes[mesh][vertex]) if (i.Group == group) return i.Weight;
		return 0.0f;
	}

	void SkinWeights::Set(size_t mesh, size_t vertex, int group, float weight) {
		if (mesh >= Meshes.size() || vertex >= Meshes[mesh].size() || group < 0) return;
		VertexWeights& v = Meshes[mesh][vertex];
		weight = std::min(weight, 1.0f);
		for (size_t k = 0; k < v.size(); k++) {
			if (v[k].Group != group) continue;
			if (weight <= 0.0f) v.erase(v.begin() + static_cast<std::ptrdiff_t>(k));
			else v[k].Weight = weight;
			return;
		}
		if (weight > 0.0f) v.push_back({ group, weight });
	}

	size_t SkinWeights::VertexCount() const {
		size_t n = 0;
		for (const auto& mesh : Meshes) n += mesh.size();
		return n;
	}

	size_t SkinWeights::InfluenceCount() const {
		size_t n = 0;
		for (const auto& mesh : Meshes) for (const auto& v : mesh) n += v.size();
		return n;
	}

	int SkinWeights::MaxInfluences() const {
		size_t n = 0;
		for (const auto& mesh : Meshes) for (const auto& v : mesh) n = std::max(n, v.size());
		return static_cast<int>(n);
	}

	void SkinWeights::Normalize(size_t mesh, size_t vertex, const std::vector<bool>* locked, int keep) {
		if (mesh >= Meshes.size() || vertex >= Meshes[mesh].size()) return;
		VertexWeights& v = Meshes[mesh][vertex];
		if (v.empty()) return;
		auto isLocked = [&](int g) { return locked && g >= 0 && g < static_cast<int>(locked->size()) && (*locked)[g]; };

		float fixed = 0.0f, free = 0.0f, kept = 0.0f;
		for (const Influence& i : v) {
			if (isLocked(i.Group)) fixed += i.Weight;
			else if (i.Group == keep) kept += i.Weight;
			else free += i.Weight;
		}
		const float room = std::max(0.0f, 1.0f - fixed);
		if (free > 0.0f) {
			// The others share what the locked groups and the painted one leave
			const float left = std::max(0.0f, room - kept);
			if (left <= 0.0f) {
				for (Influence& i : v) if (!isLocked(i.Group) && i.Group != keep) i.Weight = 0.0f;
				if (kept > 0.0f) for (Influence& i : v) if (i.Group == keep) i.Weight = room;
			}
			else {
				const float scale = left / free;
				for (Influence& i : v) if (!isLocked(i.Group) && i.Group != keep) i.Weight *= scale;
			}
		}
		else if (kept > 0.0f) {
			// Only the painted group (and locked ones): it takes all there is
			for (Influence& i : v) if (i.Group == keep) i.Weight = room;
		}
		v.erase(std::remove_if(v.begin(), v.end(), [](const Influence& i) { return i.Weight <= 0.0f; }), v.end());
	}

	void SkinWeights::NormalizeAll(const std::vector<bool>* locked) {
		for (size_t m = 0; m < Meshes.size(); m++)
			for (size_t v = 0; v < Meshes[m].size(); v++) Normalize(m, v, locked);
	}

	size_t SkinWeights::Clean(float threshold) {
		size_t removed = 0;
		for (auto& mesh : Meshes)
			for (auto& v : mesh) {
				const size_t before = v.size();
				v.erase(std::remove_if(v.begin(), v.end(), [&](const Influence& i) { return i.Weight <= threshold; }), v.end());
				removed += before - v.size();
			}
		return removed;
	}

	size_t SkinWeights::LimitTotal(int limit) {
		size_t removed = 0;
		if (limit < 1) limit = 1;
		for (auto& mesh : Meshes)
			for (auto& v : mesh) {
				if (static_cast<int>(v.size()) <= limit) continue;
				std::sort(v.begin(), v.end(), [](const Influence& a, const Influence& b) { return a.Weight > b.Weight; });
				removed += v.size() - static_cast<size_t>(limit);
				v.resize(static_cast<size_t>(limit));
			}
		return removed;
	}

	void SkinWeights::Quantize(int steps) {
		if (steps < 1) return;
		for (auto& mesh : Meshes)
			for (auto& v : mesh) {
				for (Influence& i : v) i.Weight = std::round(i.Weight * steps) / steps;
				v.erase(std::remove_if(v.begin(), v.end(), [](const Influence& i) { return i.Weight <= 0.0f; }), v.end());
			}
	}

	void SkinWeights::Mirror(const std::vector<std::vector<int>>& partner, bool onlySelected, const std::vector<std::vector<uint8_t>>* selected) {
		// The group of the other side, made if it is missing (a left arm group gets its right one)
		std::vector<int> other(Groups.size());
		const size_t groupCount = Groups.size();
		for (size_t g = 0; g < groupCount; g++) {
			const std::string name = MirrorBoneName(Groups[g]);
			other[g] = name == Groups[g] ? static_cast<int>(g) : AddGroup(name);
		}
		other.resize(Groups.size());
		for (size_t g = groupCount; g < Groups.size(); g++) other[g] = FindGroup(MirrorBoneName(Groups[g]));

		const auto copy = Meshes;
		for (size_t m = 0; m < Meshes.size() && m < partner.size(); m++)
			for (size_t v = 0; v < Meshes[m].size() && v < partner[m].size(); v++) {
				const int from = partner[m][v];
				if (from < 0 || static_cast<size_t>(from) >= copy[m].size()) continue;
				// Only the selected side takes its partner's weights when there is a selection
				if (onlySelected && selected && !(m < selected->size() && v < (*selected)[m].size() && (*selected)[m][v])) continue;
				VertexWeights mirrored;
				for (const Influence& i : copy[m][static_cast<size_t>(from)]) {
					const int g = i.Group >= 0 && i.Group < static_cast<int>(other.size()) && other[i.Group] >= 0 ? other[i.Group] : i.Group;
					bool merged = false;
					for (Influence& o : mirrored) if (o.Group == g) { o.Weight += i.Weight; merged = true; }
					if (!merged) mirrored.push_back({ g, i.Weight });
				}
				Meshes[m][v] = std::move(mirrored);
			}
	}

	// ============================================================================
	// TEXT
	// ============================================================================

	// Per mesh: vertex count, then per vertex: influence count and (group, 16-bit weight) pairs.
	// Groups are small numbers, so a vertex usually costs 1 + 3 bytes per influence
	std::string SkinWeights::EncodeWeights() const {
		std::vector<uint8_t> bytes;
		bytes.reserve(InfluenceCount() * 3 + VertexCount() + 16);
		PutVarint(bytes, 1);   // version
		PutVarint(bytes, Meshes.size());
		for (const auto& mesh : Meshes) {
			PutVarint(bytes, mesh.size());
			for (const auto& v : mesh) {
				PutVarint(bytes, v.size());
				for (const Influence& i : v) {
					PutVarint(bytes, static_cast<uint64_t>(std::max(i.Group, 0)));
					PutVarint(bytes, static_cast<uint64_t>(std::lround(std::clamp(i.Weight, 0.0f, 1.0f) * kSteps)));
				}
			}
		}
		return ToBase64(bytes);
	}

	bool SkinWeights::DecodeWeights(const std::string& text) {
		std::vector<uint8_t> bytes;
		if (!FromBase64(text, bytes)) return false;
		size_t at = 0;
		uint64_t version = 0, meshCount = 0;
		if (!GetVarint(bytes, at, version) || version != 1 || !GetVarint(bytes, at, meshCount) || meshCount > (1u << 16)) return false;
		std::vector<std::vector<VertexWeights>> meshes(meshCount);
		for (auto& mesh : meshes) {
			uint64_t vertexCount = 0;
			if (!GetVarint(bytes, at, vertexCount) || vertexCount > bytes.size()) return false;
			mesh.resize(vertexCount);
			for (auto& v : mesh) {
				uint64_t count = 0;
				if (!GetVarint(bytes, at, count) || count > 4096) return false;
				v.resize(count);
				for (Influence& i : v) {
					uint64_t group = 0, weight = 0;
					if (!GetVarint(bytes, at, group) || !GetVarint(bytes, at, weight)) return false;
					if (group >= Groups.size()) return false;
					i.Group = static_cast<int>(group);
					i.Weight = static_cast<float>(weight) / kSteps;
				}
			}
		}
		Meshes = std::move(meshes);
		return true;
	}

	// ============================================================================
	// GPU AND MIRROR HELPERS
	// ============================================================================

	void PackInfluences(const VertexWeights& weights, const std::vector<int>& groupToBone, int ids[8], float out[8]) {
		for (int k = 0; k < 8; k++) { ids[k] = 0; out[k] = 0.0f; }
		// The 8 largest of the groups that have a bone
		std::pair<float, int> best[8];
		int count = 0;
		for (const Influence& i : weights) {
			const int bone = i.Group >= 0 && i.Group < static_cast<int>(groupToBone.size()) ? groupToBone[i.Group] : -1;
			if (bone < 0 || i.Weight <= 0.0f) continue;
			// Two groups on the same bone add up
			bool merged = false;
			for (int k = 0; k < count; k++) if (best[k].second == bone) { best[k].first += i.Weight; merged = true; break; }
			if (merged) continue;
			if (count < 8) { best[count++] = { i.Weight, bone }; continue; }
			int smallest = 0;
			for (int k = 1; k < 8; k++) if (best[k].first < best[smallest].first) smallest = k;
			if (i.Weight > best[smallest].first) best[smallest] = { i.Weight, bone };
		}
		std::sort(best, best + count, [](const auto& a, const auto& b) { return a.first > b.first; });
		float sum = 0.0f;
		for (int k = 0; k < count; k++) sum += best[k].first;
		if (sum <= 0.0f) return;
		for (int k = 0; k < count; k++) { ids[k] = best[k].second; out[k] = best[k].first / sum; }
	}

	std::vector<int> BuildMirrorMap(const std::vector<glm::vec3>& positions, int axis, float tolerance) {
		std::vector<int> partner(positions.size(), -1);
		if (positions.empty()) return partner;
		tolerance = std::max(tolerance, 1e-6f);
		// Hash grid of cells the size of the tolerance: a mirrored point is in its cell or a neighbour
		auto key = [&](const glm::vec3& p) {
			const glm::ivec3 c = glm::ivec3(glm::floor(p / tolerance));
			return (static_cast<int64_t>(c.x) * 73856093) ^ (static_cast<int64_t>(c.y) * 19349663) ^ (static_cast<int64_t>(c.z) * 83492791);
		};
		std::unordered_multimap<int64_t, int> grid;
		grid.reserve(positions.size());
		for (size_t i = 0; i < positions.size(); i++) grid.emplace(key(positions[i]), static_cast<int>(i));
		for (size_t i = 0; i < positions.size(); i++) {
			glm::vec3 m = positions[i];
			m[axis] = -m[axis];
			float bestDistance = tolerance * tolerance;
			int best = -1;
			const glm::ivec3 c = glm::ivec3(glm::floor(m / tolerance));
			for (int dx = -1; dx <= 1; dx++) for (int dy = -1; dy <= 1; dy++) for (int dz = -1; dz <= 1; dz++) {
				const glm::ivec3 n = c + glm::ivec3(dx, dy, dz);
				const int64_t k = (static_cast<int64_t>(n.x) * 73856093) ^ (static_cast<int64_t>(n.y) * 19349663) ^ (static_cast<int64_t>(n.z) * 83492791);
				auto range = grid.equal_range(k);
				for (auto it = range.first; it != range.second; ++it) {
					const glm::vec3 d = positions[static_cast<size_t>(it->second)] - m;
					const float d2 = glm::dot(d, d);
					if (d2 <= bestDistance) { bestDistance = d2; best = it->second; }
				}
			}
			partner[i] = best;
		}
		return partner;
	}
}
