#include "stpch.h"
#include "ShadowTileCache.h"

#include "Scene/Camera/CameraData.h"

#include <cstring>

namespace Lunex {

	namespace {
		constexpr uint32_t kSettleFrames = 4;    // still this long: a still caster
		constexpr uint64_t kForgetPlans = 600;   // casters not seen this long leave the history
	}

	bool ShadowTileReachesView(const ViewFrustum& view, const glm::mat4& tileViewProj, const glm::vec3& apex) {
		const glm::mat4 inv = glm::inverse(tileViewProj);
		glm::vec3 points[5] = { apex };
		int n = 1;
		for (int y = -1; y <= 1; y += 2)
			for (int x = -1; x <= 1; x += 2) {
				const glm::vec4 p = inv * glm::vec4(static_cast<float>(x), static_cast<float>(y), 1.0f, 1.0f);
				points[n++] = glm::vec3(p) / p.w;
			}
		for (const FrustumPlane& plane : view.Planes) {
			bool outside = true;
			for (const glm::vec3& p : points) outside &= plane.DistanceToPoint(p) < 0.0f;
			if (outside) return false;
		}
		return true;
	}

	uint64_t ShadowTileCache::Mix(uint64_t h, uint64_t v) {
		v *= 0x9e3779b97f4a7c15ull;
		v ^= v >> 32;
		return (h ^ v) * 0x100000001b3ull;
	}

	uint64_t ShadowTileCache::MixBytes(uint64_t h, const void* data, size_t size) {
		const uint8_t* p = static_cast<const uint8_t*>(data);
		for (size_t i = 0; i + sizeof(uint32_t) <= size; i += sizeof(uint32_t)) {
			uint32_t w;
			std::memcpy(&w, p + i, sizeof(w));
			h = Mix(h, w);
		}
		return h;
	}

	void ShadowTileCache::Invalidate() {
		m_Static.clear();
		m_Live.clear();
	}

	std::vector<uint64_t> ShadowTileCache::Classify(const std::vector<ShadowCasterKey>& casters) {
		m_Plans++;
		std::vector<uint64_t> still(casters.size());
		for (size_t i = 0; i < casters.size(); i++) {
			const ShadowCasterKey& c = casters[i];
			// The same identity twice in a frame (mesh particles): it never looks still, as it should not
			History& h = m_History[c.Identity];
			h.Still = c.Signature != 0 && c.Signature == h.Signature ? h.Still + 1 : 0;
			h.Signature = c.Signature;
			h.Seen = m_Plans;
			still[i] = h.Still >= kSettleFrames ? c.Signature : 0;
		}
		if (m_Plans % kForgetPlans == 0)
			for (auto it = m_History.begin(); it != m_History.end();)
				it = m_Plans - it->second.Seen > kForgetPlans ? m_History.erase(it) : std::next(it);
		return still;
	}

	ShadowTilePlan ShadowTileCache::Plan(const std::vector<ShadowTileKey>& tiles, const std::vector<ShadowCasterKey>& casters) {
		if (m_Static.size() < tiles.size()) {
			m_Static.resize(tiles.size(), 0);
			m_Live.resize(tiles.size(), 0);
		}
		const std::vector<uint64_t> still = Classify(casters);

		ShadowTilePlan plan;
		std::vector<uint32_t> quiet, moving;
		for (uint32_t t = 0; t < tiles.size(); t++) {
			const ShadowTileKey& tile = tiles[t];
			// Out of view: left as it is (filled when it comes into view)
			if (!tile.Visible) { m_Live[t] = 0; continue; }
			const ViewFrustum frustum = ViewFrustum::FromViewProjection(tile.ViewProj);
			quiet.clear();
			moving.clear();
			uint64_t signature = MixBytes(Mix(Mix(kSeed, tile.Place), static_cast<uint64_t>(static_cast<uint32_t>(tile.Owner))), &tile.ViewProj, sizeof(glm::mat4));
			for (uint32_t i = 0; i < casters.size(); i++) {
				const ShadowCasterKey& c = casters[i];
				if (glm::length(c.Center - tile.LightPos) - c.Radius > tile.Range) continue;
				if (c.Entity == tile.Owner) continue;
				if (!frustum.IntersectsSphere(c.Center, c.Radius)) continue;
				if (still[i]) { quiet.push_back(i); signature = Mix(signature, still[i]); }
				else moving.push_back(i);
			}
			signature |= 1;
			if (!m_TwoLayers) {
				if (!moving.empty() || m_Static[t] != signature) {
					plan.Static.push_back({ t, quiet });
					if (!moving.empty()) plan.Moving.push_back({ t, moving });
				}
				m_Static[t] = moving.empty() ? signature : 0;
				continue;
			}
			if (m_Static[t] != signature) {
				plan.Static.push_back({ t, quiet });
				m_Static[t] = signature;
				m_Live[t] = 0;
			}
			if (!moving.empty()) {
				plan.Copies.push_back(t);
				plan.Moving.push_back({ t, moving });
				m_Live[t] = 0;
			}
			else if (m_Live[t] != signature) {
				plan.Copies.push_back(t);
				m_Live[t] = signature;
			}
		}
		return plan;
	}

}
