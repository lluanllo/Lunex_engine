#pragma once

/**
 * @file ShadowTileCache.h
 * @brief Which tiles of a point / spot light shadow atlas must be drawn this frame, and with which
 * casters (OpenGL and Vulkan). Each tile draws only the casters inside its own frustum (a cube face
 * sees a sixth of the light's reach); tiles that reach nothing in view are left alone.
 * Casters that keep still (the same signature for a few frames) are told apart from the moving
 * ones (skinned, rewritten every frame, just moved). A tile whose light, place and still casters
 * did not change keeps its depths:
 *  - two layers (a static atlas and the live one): the static tile is drawn again only when its
 *    still casters change, copied into the live atlas, and the moving casters drawn over it;
 *  - one layer: a tile is drawn again (everything in it) when anything in it changed or moves.
 */

#include <glm/glm.hpp>

#include <cstdint>
#include <unordered_map>
#include <vector>

namespace Lunex {

	struct ViewFrustum;

	// Whether the pyramid of a light's tile (apex at the light, base at the far plane of `tileViewProj`)
	// reaches into `view`: else nothing it shadows can be seen
	bool ShadowTileReachesView(const ViewFrustum& view, const glm::mat4& tileViewProj, const glm::vec3& apex);

	struct ShadowCasterKey {
		glm::vec3 Center{ 0.0f };   // world bounding sphere
		float Radius = 0.0f;
		int Entity = -1;            // the mesh that carries a light does not block it
		uint64_t Identity = 0;      // the same object from frame to frame (entity and mesh)
		uint64_t Signature = 0;     // what it puts into a depth map (0 = changes every frame)
	};

	struct ShadowTileKey {
		glm::mat4 ViewProj{ 1.0f };
		glm::vec3 LightPos{ 0.0f };
		float Range = 0.0f;
		int Owner = -1;             // entity of the light
		bool Visible = true;        // reaches into the view
		uint64_t Place = 0;         // where it is in the atlas and how large (any change: drawn again)
	};

	struct ShadowTilePlan {
		struct Tile {
			uint32_t Index = 0;              // into the tiles
			std::vector<uint32_t> Casters;   // into the casters
		};
		std::vector<Tile> Static;            // tiles to draw again (cleared first), with their still casters
		std::vector<uint32_t> Copies;        // two layers: tiles copied from the static atlas to the live one
		std::vector<Tile> Moving;            // the moving casters of a tile, drawn over it (after the above)
	};

	class ShadowTileCache {
	public:
		explicit ShadowTileCache(bool twoLayers) : m_TwoLayers(twoLayers) {}

		// Plans the frame and assumes the plan is drawn (the atlas holds its result next frame)
		ShadowTilePlan Plan(const std::vector<ShadowTileKey>& tiles, const std::vector<ShadowCasterKey>& casters);
		// The atlas lost its contents (created again, not drawn): every tile is drawn
		void Invalidate();

		// Hash helpers for signatures and places
		static uint64_t Mix(uint64_t h, uint64_t v);
		static uint64_t MixBytes(uint64_t h, const void* data, size_t size);   // size: whole 32 bit words
		static constexpr uint64_t kSeed = 0xcbf29ce484222325ull;

	private:
		struct History { uint64_t Signature = 0; uint32_t Still = 0; uint64_t Seen = 0; };
		// Signature of each caster if it keeps still, else 0
		std::vector<uint64_t> Classify(const std::vector<ShadowCasterKey>& casters);

		bool m_TwoLayers;
		std::vector<uint64_t> m_Static;   // per tile: what it holds (two layers: the static atlas) (0 = nothing valid)
		std::vector<uint64_t> m_Live;     // two layers: the static tile copied alone (0 = something else)
		std::unordered_map<uint64_t, History> m_History;
		uint64_t m_Plans = 0;
	};

}
