#pragma once

/**
 * @file NavMesh.h
 * @brief A navigation mesh made with Recast and searched with Detour: where an agent can stand and
 * walk, split in tiles so that a part can be made again (holes of obstacles) without the rest.
 *
 * Built from a NavInput (NavGeometry.h), or loaded from a .lunav made by the editor (Bake).
 */

#include <glm/glm.hpp>

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <set>
#include <utility>
#include <vector>

class dtNavMesh;
class dtNavMeshQuery;
class dtQueryFilter;

namespace Lunex::Navigation {

	// How the mesh is made (the fields of NavMeshVolumeComponent)
	struct NavSettings {
		float AgentRadius = 0.4f, AgentHeight = 1.8f, MaxClimb = 0.4f, MaxSlope = 45.0f;
		float CellSize = 0.2f, CellHeight = 0.1f;
		int TileSize = 48;
		float MinRegionArea = 1.0f;
	};

	// Areas of the polygons (their cost is in the filter of the mesh)
	namespace Areas {
		constexpr uint8_t kNone = 0;          // not walkable
		constexpr uint8_t kLink = 62;         // the off-mesh links
		constexpr uint8_t kWalkable = 63;     // ground
		constexpr uint8_t kFirstCost = 1;     // 1..61: modifiers with a cost
	}

	// A box that changes the mesh: a modifier, or the hole of an obstacle (Area kNone)
	struct NavBox {
		glm::vec3 Center{ 0.0f }, Half{ 0.5f };
		glm::mat3 Rotation{ 1.0f };
		uint8_t Area = Areas::kNone;
		bool Overlaps(const glm::vec3& min, const glm::vec3& max) const;
		void Bounds(glm::vec3& min, glm::vec3& max) const;
	};

	struct NavLinkInput {
		glm::vec3 A{ 0.0f }, B{ 0.0f };
		float Radius = 0.5f;
		bool BothWays = true;
		uint32_t ID = 0;
	};

	// What the mesh is made from, in world space
	struct NavInput {
		std::vector<float> Vertices;              // x y z
		std::vector<int> Triangles;               // three indices each
		std::vector<NavBox> Modifiers;
		std::vector<float> AreaCosts;             // by area (64)
		std::vector<NavLinkInput> Links;
		std::vector<std::pair<glm::vec3, glm::vec3>> Volumes;   // min, max
		glm::vec3 Min{ 0.0f }, Max{ 0.0f };       // of all the volumes
		size_t TriangleCount() const { return Triangles.size() / 3; }
	};

	struct BuildStats {
		int Tiles = 0, Polygons = 0;
		float Milliseconds = 0.0f;
		std::string Error;
	};

	// What the tiles are made from. It never changes once made: the workers read it
	struct NavSource {
		NavSettings Settings;
		NavInput Input;
		glm::vec3 Origin{ 0.0f };
		int TilesX = 0, TilesY = 0;
		std::vector<std::vector<int>> TileTriangles;   // by tile: the triangles that touch it

		void BucketTriangles();
		void TileBounds(int tx, int ty, glm::vec3& min, glm::vec3& max) const;
		bool TileInVolumes(int tx, int ty) const;
	};

	class NavMesh {
	public:
		NavMesh();
		~NavMesh();
		NavMesh(const NavMesh&) = delete;
		NavMesh& operator=(const NavMesh&) = delete;

		// Makes all the tiles. The input stays, to make tiles again later
		bool Build(NavInput input, const NavSettings& settings, BuildStats* stats = nullptr);
		// Makes again the tiles that touch a box, with these holes. On a worker: the mesh changes in the Update after it
		// ends. Asked for again meanwhile: those come next, with the holes of the last call
		using Area = std::pair<glm::vec3, glm::vec3>;    // its lowest and its highest corner
		// Returns how many tiles are asked for
		size_t RebuildTiles(const std::vector<Area>& areas, std::vector<NavBox> holes);
		size_t RebuildTiles(const glm::vec3& min, const glm::vec3& max, std::vector<NavBox> holes) { return RebuildTiles(std::vector<Area>{ { min, max } }, std::move(holes)); }
		// Main thread, every frame. True when tiles changed
		bool Update();
		bool IsRebuilding() const { return m_Job != nullptr || !m_Next.empty(); }
		void FinishRebuild();            // waits for all of it
		bool HasInput() const { return m_Source != nullptr || m_MakeInput != nullptr; }
		// For a loaded mesh, to make tiles again: called on a worker, the first time
		void SetInput(std::function<NavInput()> make) { m_MakeInput = std::move(make); }

		bool Save(const std::string& path) const;
		bool Load(const std::string& path);

		bool IsValid() const { return m_Mesh != nullptr; }
		const NavSettings& GetSettings() const { return m_Settings; }
		uint64_t GetRevision() const { return m_Revision; }   // changes when a tile changes
		int GetTileCount() const;
		int GetPolygonCount() const;

		// ---- Queries ----
		// The corners of the way from `from` to `to`. Returns false without a way; `complete` false
		// when it only gets as close as it can
		bool FindPath(const glm::vec3& from, const glm::vec3& to, std::vector<glm::vec3>& corners, bool* complete = nullptr) const;
		// The closest point of the mesh, at most `range` away (horizontally; twice that up and down)
		bool ClosestPoint(const glm::vec3& at, float range, glm::vec3& out) const;
		// A point it can walk to from the center, at most `radius` away along the mesh
		bool RandomPoint(const glm::vec3& center, float radius, glm::vec3& out) const;
		// Walks a straight line on the mesh. Returns true when something stops it (`hit` is there)
		bool Raycast(const glm::vec3& from, const glm::vec3& to, glm::vec3& hit) const;
		float PathLength(const std::vector<glm::vec3>& corners) const;

		dtNavMesh* GetMesh() const { return m_Mesh; }
		dtNavMeshQuery* GetQuery() const { return m_Query; }
		const dtQueryFilter& GetFilter() const { return *m_Filter; }

		// ---- To see it ----
		struct DebugTriangle { glm::vec3 A, B, C; uint8_t Area; };
		void GetDebugGeometry(std::vector<DebugTriangle>& triangles, std::vector<glm::vec3>& edges, std::vector<glm::vec3>& links) const;

	private:
		bool Init(const glm::vec3& origin, int maxTiles, int maxPolys);
		struct Tile { int X = 0, Y = 0, Size = 0, Polygons = 0; std::unique_ptr<unsigned char, void(*)(unsigned char*)> Data; Tile(); };
		struct Job;
		// Any thread. No data: there is nowhere to stand in it
		static Tile MakeTile(const NavSource& source, int tx, int ty, const std::vector<NavBox>& holes);
		void PutTile(Tile& tile);        // instead of the one there
		void StartNext();
		void ApplyCosts();

		dtNavMesh* m_Mesh = nullptr;
		dtNavMeshQuery* m_Query = nullptr;
		std::unique_ptr<dtQueryFilter> m_Filter;
		NavSettings m_Settings;
		std::shared_ptr<const NavSource> m_Source;       // null: a loaded mesh nobody changed yet
		std::function<NavInput()> m_MakeInput;
		std::shared_ptr<Job> m_Job;                      // the tiles being made
		std::set<int> m_Next;                            // the ones after them (row * tiles across + column)
		std::vector<NavBox> m_NextHoles;
		float m_MinY = 0.0f, m_MaxY = 0.0f;
		int m_TilesX = 0, m_TilesY = 0;
		glm::vec3 m_Origin{ 0.0f };
		std::vector<float> m_AreaCosts;
		uint64_t m_Revision = 1;
	};

}
