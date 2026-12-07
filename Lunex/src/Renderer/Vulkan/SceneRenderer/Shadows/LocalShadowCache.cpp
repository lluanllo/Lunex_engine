#include "stpch.h"
#include "LocalShadowCache.h"

#include "Renderer/Vulkan/SceneRenderer/Resources/GpuMeshCache.h"
#include "Scene/Camera/CameraData.h"

#include <cstring>

namespace Lunex::VulkanScene {

	namespace {
		constexpr uint64_t kSeed = 0xcbf29ce484222325ull;
		constexpr uint32_t kSettleFrames = 4;    // still this long: into the static atlas
		constexpr uint64_t kForgetPlans = 600;   // casters not seen this long are dropped from the history

		uint64_t Mix(uint64_t h, uint64_t v) {
			v *= 0x9e3779b97f4a7c15ull;
			v ^= v >> 32;
			return (h ^ v) * 0x100000001b3ull;
		}

		template <typename T>
		uint64_t MixValue(uint64_t h, const T& value) {
			static_assert(sizeof(T) % sizeof(uint32_t) == 0, "whole 32 bit words");
			uint32_t words[sizeof(T) / sizeof(uint32_t)];
			std::memcpy(words, &value, sizeof(T));
			for (uint32_t w : words) h = Mix(h, w);
			return h;
		}

		// What a caster puts into a depth map: its triangles and where they are. 0 = it changes every
		// frame (bones, vertices rewritten on the CPU)
		uint64_t CasterSignature(const DrawItem& d) {
			if (d.Skinned || !d.Mesh || d.Mesh->IndexVersion != 0) return 0;
			uint64_t h = Mix(kSeed, d.Mesh->Key);
			h = Mix(h, reinterpret_cast<uint64_t>(d.Mesh->Vertices.Handle));
			h = Mix(h, d.Mesh->IndexCount);
			h = MixValue(h, d.Model);
			return h | 1;
		}
	}

	void LocalShadowCache::Invalidate() {
		m_Static.clear();
		m_Live.clear();
	}

	std::vector<uint64_t> LocalShadowCache::Classify(const std::vector<DrawItem>& casters) {
		m_Plans++;
		std::vector<uint64_t> signatures(casters.size());
		for (size_t i = 0; i < casters.size(); i++) {
			const DrawItem& d = casters[i];
			const uint64_t signature = CasterSignature(d);
			// Same entity and mesh twice in a frame (mesh particles): they never look still, as they should not
			History& h = m_History[Mix(Mix(kSeed, static_cast<uint64_t>(static_cast<uint32_t>(d.Entity))), reinterpret_cast<uint64_t>(d.Mesh))];
			h.Still = signature != 0 && signature == h.Signature ? h.Still + 1 : 0;
			h.Signature = signature;
			h.Seen = m_Plans;
			signatures[i] = h.Still >= kSettleFrames ? signature : 0;
		}
		if (m_Plans % kForgetPlans == 0)
			for (auto it = m_History.begin(); it != m_History.end();)
				it = m_Plans - it->second.Seen > kForgetPlans ? m_History.erase(it) : std::next(it);
		return signatures;
	}

	LocalShadowWork LocalShadowCache::Plan(const LocalShadowLayout& layout, const std::vector<DrawItem>& casters) {
		// Other tile size: the atlases are cut another way, nothing in them lines up
		if (layout.TileSize != m_TileSize) {
			m_TileSize = layout.TileSize;
			Invalidate();
		}
		if (m_Static.size() < layout.Tiles.size()) {
			m_Static.resize(layout.Tiles.size(), 0);
			m_Live.resize(layout.Tiles.size(), 0);
		}
		const std::vector<uint64_t> still = Classify(casters);   // 0 = moving

		LocalShadowWork work;
		std::vector<uint32_t> quiet, moving;
		for (uint32_t t = 0; t < layout.Tiles.size(); t++) {
			const LocalShadowLayout::Owner& owner = layout.Owners[t];
			// Out of view: left as it is (filled when it comes into view)
			if (!owner.Visible) { m_Live[t] = 0; continue; }
			const ViewFrustum frustum = ViewFrustum::FromViewProjection(layout.Tiles[t].VP);
			quiet.clear();
			moving.clear();
			uint64_t signature = MixValue(MixValue(kSeed, layout.Tiles[t]), owner.Entity);
			for (uint32_t i = 0; i < casters.size(); i++) {
				const DrawItem& d = casters[i];
				if (glm::length(d.BoundsCenter - owner.LightPos) - d.BoundsRadius > owner.Range) continue;
				// The mesh that carries the light (a bulb, an emissive cube) does not block it
				if (d.Entity == owner.Entity) continue;
				if (!frustum.IntersectsSphere(d.BoundsCenter, d.BoundsRadius)) continue;
				if (still[i]) { quiet.push_back(i); signature = Mix(signature, still[i]); }
				else moving.push_back(i);
			}
			signature |= 1;
			if (m_Static[t] != signature) {
				work.Static.push_back({ t, quiet });
				m_Static[t] = signature;
				m_Live[t] = 0;
			}
			if (!moving.empty()) {
				work.Copies.push_back(t);
				work.Moving.push_back({ t, moving });
				m_Live[t] = 0;
			}
			else if (m_Live[t] != signature) {
				work.Copies.push_back(t);
				m_Live[t] = signature;
			}
		}
		return work;
	}

}
