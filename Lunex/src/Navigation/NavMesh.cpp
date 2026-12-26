#include "stpch.h"
#include "NavMesh.h"

#include "Core/JobSystem/JobSystem.h"

#include <Recast.h>
#include <DetourCommon.h>
#include <DetourNavMesh.h>
#include <DetourNavMeshBuilder.h>
#include <DetourNavMeshQuery.h>

#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <fstream>
#include <random>

namespace Lunex::Navigation {

	namespace {
		constexpr int kMaxPathPolys = 512;
		constexpr float kExtents[3] = { 2.0f, 4.0f, 2.0f };
		constexpr uint16_t kFlagWalk = 1, kFlagLink = 2;

		struct HeightfieldDeleter { void operator()(rcHeightfield* p) const { rcFreeHeightField(p); } };
		struct CompactDeleter { void operator()(rcCompactHeightfield* p) const { rcFreeCompactHeightfield(p); } };
		struct ContoursDeleter { void operator()(rcContourSet* p) const { rcFreeContourSet(p); } };
		struct PolyMeshDeleter { void operator()(rcPolyMesh* p) const { rcFreePolyMesh(p); } };
		struct DetailDeleter { void operator()(rcPolyMeshDetail* p) const { rcFreePolyMeshDetail(p); } };

		float RandomUnit() {
			static std::mt19937 s_Random{ 0x4c4e4156u };
			return std::uniform_real_distribution<float>(0.0f, 1.0f)(s_Random);
		}

		// The outline on the ground of a box: the hull of its corners seen from above
		std::vector<float> Footprint(const NavBox& box, float grow) {
			std::vector<glm::vec2> points;
			for (int i = 0; i < 8; i++) {
				const glm::vec3 corner((i & 1) ? box.Half.x : -box.Half.x, (i & 2) ? box.Half.y : -box.Half.y, (i & 4) ? box.Half.z : -box.Half.z);
				const glm::vec3 p = box.Center + box.Rotation * corner;
				points.emplace_back(p.x, p.z);
			}
			std::sort(points.begin(), points.end(), [](const glm::vec2& a, const glm::vec2& b) { return a.x < b.x || (a.x == b.x && a.y < b.y); });
			auto cross = [](const glm::vec2& o, const glm::vec2& a, const glm::vec2& b) { return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x); };
			std::vector<glm::vec2> hull(16);
			int k = 0;
			for (int i = 0; i < 8; i++) { while (k >= 2 && cross(hull[k - 2], hull[k - 1], points[i]) <= 0.0f) k--; hull[k++] = points[i]; }
			for (int i = 6, t = k + 1; i >= 0; i--) { while (k >= t && cross(hull[k - 2], hull[k - 1], points[i]) <= 0.0f) k--; hull[k++] = points[i]; }
			hull.resize(static_cast<size_t>(std::max(k - 1, 0)));
			// Grown from its middle (the agent cannot stand closer than its radius)
			glm::vec2 middle(0.0f);
			for (const glm::vec2& p : hull) middle += p;
			if (!hull.empty()) middle /= static_cast<float>(hull.size());
			std::vector<float> out;
			for (const glm::vec2& p : hull) {
				glm::vec2 d = p - middle;
				const float length = glm::length(d);
				const glm::vec2 q = length > 1e-5f ? p + d / length * (grow * 1.4142f) : p;
				out.insert(out.end(), { q.x, 0.0f, q.y });
			}
			return out;
		}

		struct FileHeader {
			char Magic[4] = { 'L', 'N', 'A', 'V' };
			int Version = 1;
			NavSettings Settings;
			float Origin[3] = {};
			float MinY = 0.0f, MaxY = 0.0f;
			int TilesX = 0, TilesY = 0, MaxTiles = 0, MaxPolys = 0, TileCount = 0;
			float Costs[64] = {};
		};
	}

	bool NavBox::Overlaps(const glm::vec3& min, const glm::vec3& max) const {
		glm::vec3 a, b;
		Bounds(a, b);
		return a.x <= max.x && b.x >= min.x && a.y <= max.y && b.y >= min.y && a.z <= max.z && b.z >= min.z;
	}

	void NavBox::Bounds(glm::vec3& min, glm::vec3& max) const {
		const glm::mat3 r = Rotation;
		const glm::vec3 extent = glm::abs(r[0]) * Half.x + glm::abs(r[1]) * Half.y + glm::abs(r[2]) * Half.z;
		min = Center - extent;
		max = Center + extent;
	}

	NavMesh::NavMesh() : m_Filter(std::make_unique<dtQueryFilter>()), m_AreaCosts(64, 1.0f) {}

	NavMesh::Tile::Tile() : Data(nullptr, [](unsigned char* data) { dtFree(data); }) {}

	// (the worker has its own copy of everything: a mesh may go while its tiles are made)
	struct NavMesh::Job {
		std::shared_ptr<const NavSource> Source;
		std::function<NavInput()> MakeInput;             // when there is no source yet: made from here and `Frame`
		std::shared_ptr<NavSource> Frame;
		std::vector<int> Tiles;
		std::vector<NavBox> Holes;
		std::vector<Tile> Done;
		Ref<JobCounter> Pending;

		void Run() {
			if (!Source) {
				Frame->Input = MakeInput();
				Frame->BucketTriangles();
				Source = std::move(Frame);
			}
			std::erase_if(Tiles, [&](int t) { return !Source->TileInVolumes(t % Source->TilesX, t / Source->TilesX); });
			Done.resize(Tiles.size());
			auto make = [this](uint32_t i) { Done[i] = MakeTile(*Source, Tiles[i] % Source->TilesX, Tiles[i] / Source->TilesX, Holes); };
			const uint32_t count = static_cast<uint32_t>(Tiles.size());
			if (count > 1 && JobSystem::IsInitialized()) JobSystem::Get().Wait(JobSystem::Get().ParallelFor(0, count, make, 1));
			else for (uint32_t i = 0; i < count; i++) make(i);
		}
	};

	NavMesh::~NavMesh() {
		dtFreeNavMeshQuery(m_Query);
		dtFreeNavMesh(m_Mesh);
	}

	bool NavMesh::Init(const glm::vec3& origin, int maxTiles, int maxPolys) {
		dtFreeNavMeshQuery(m_Query);
		dtFreeNavMesh(m_Mesh);
		m_Query = nullptr;
		m_Mesh = dtAllocNavMesh();
		dtNavMeshParams params{};
		params.orig[0] = origin.x; params.orig[1] = origin.y; params.orig[2] = origin.z;
		params.tileWidth = params.tileHeight = static_cast<float>(m_Settings.TileSize) * m_Settings.CellSize;
		params.maxTiles = maxTiles;
		params.maxPolys = maxPolys;
		if (!m_Mesh || dtStatusFailed(m_Mesh->init(&params))) { dtFreeNavMesh(m_Mesh); m_Mesh = nullptr; return false; }
		m_Query = dtAllocNavMeshQuery();
		if (!m_Query || dtStatusFailed(m_Query->init(m_Mesh, 4096))) { dtFreeNavMesh(m_Mesh); m_Mesh = nullptr; return false; }
		m_Origin = origin;
		m_Revision++;
		return true;
	}

	void NavMesh::ApplyCosts() {
		for (int i = 0; i < 64; i++) m_Filter->setAreaCost(i, i < static_cast<int>(m_AreaCosts.size()) ? std::max(m_AreaCosts[static_cast<size_t>(i)], 0.01f) : 1.0f);
		m_Filter->setIncludeFlags(kFlagWalk | kFlagLink);
		m_Filter->setExcludeFlags(0);
	}

	void NavSource::TileBounds(int tx, int ty, glm::vec3& min, glm::vec3& max) const {
		const float size = static_cast<float>(Settings.TileSize) * Settings.CellSize;
		min = { Origin.x + tx * size, Input.Min.y, Origin.z + ty * size };
		max = { min.x + size, Input.Max.y, min.z + size };
	}

	bool NavSource::TileInVolumes(int tx, int ty) const {
		glm::vec3 min, max;
		TileBounds(tx, ty, min, max);
		for (const auto& [a, b] : Input.Volumes)
			if (a.x <= max.x && b.x >= min.x && a.z <= max.z && b.z >= min.z) return true;
		return false;
	}

	void NavSource::BucketTriangles() {
		TileTriangles.assign(static_cast<size_t>(TilesX * TilesY), {});
		const float size = static_cast<float>(Settings.TileSize) * Settings.CellSize;
		// (with the border of the tiles: a triangle just outside still counts)
		const float border = (std::ceil(Settings.AgentRadius / Settings.CellSize) + 3.0f) * Settings.CellSize;
		const auto& v = Input.Vertices;
		const auto& t = Input.Triangles;
		for (size_t i = 0; i + 2 < t.size(); i += 3) {
			glm::vec3 lo(1e30f), hi(-1e30f);
			for (int k = 0; k < 3; k++) {
				const glm::vec3 p(v[t[i + k] * 3], v[t[i + k] * 3 + 1], v[t[i + k] * 3 + 2]);
				lo = glm::min(lo, p); hi = glm::max(hi, p);
			}
			const int x0 = std::max(0, static_cast<int>(std::floor((lo.x - border - Origin.x) / size)));
			const int x1 = std::min(TilesX - 1, static_cast<int>(std::floor((hi.x + border - Origin.x) / size)));
			const int z0 = std::max(0, static_cast<int>(std::floor((lo.z - border - Origin.z) / size)));
			const int z1 = std::min(TilesY - 1, static_cast<int>(std::floor((hi.z + border - Origin.z) / size)));
			for (int z = z0; z <= z1; z++)
				for (int x = x0; x <= x1; x++) TileTriangles[static_cast<size_t>(z * TilesX + x)].push_back(static_cast<int>(i / 3));
		}
	}

	bool NavMesh::Build(NavInput input, const NavSettings& settings, BuildStats* stats) {
		const auto start = std::chrono::steady_clock::now();
		m_Settings = settings;
		m_Settings.CellSize = std::max(m_Settings.CellSize, 0.02f);
		m_Settings.CellHeight = std::max(m_Settings.CellHeight, 0.01f);
		m_Settings.TileSize = std::clamp(m_Settings.TileSize, 16, 256);
		m_Job = nullptr;
		m_Next.clear();
		auto source = std::make_shared<NavSource>();
		source->Settings = m_Settings;
		source->Input = std::move(input);
		const NavInput& in = source->Input;
		m_AreaCosts = in.AreaCosts;
		m_AreaCosts.resize(64, 1.0f);
		ApplyCosts();
		BuildStats local;
		BuildStats& out = stats ? *stats : local;
		out = {};
		if (in.Volumes.empty()) { out.Error = "there is no Nav Mesh Volume"; return false; }

		const float size = static_cast<float>(m_Settings.TileSize) * m_Settings.CellSize;
		m_TilesX = std::max(1, static_cast<int>(std::ceil((in.Max.x - in.Min.x) / size)));
		m_TilesY = std::max(1, static_cast<int>(std::ceil((in.Max.z - in.Min.z) / size)));
		m_MinY = in.Min.y;
		m_MaxY = in.Max.y;
		const int tileBits = std::min(static_cast<int>(dtIlog2(dtNextPow2(static_cast<unsigned int>(m_TilesX * m_TilesY)))), 14);
		if (m_TilesX * m_TilesY > (1 << 14)) { out.Error = "the volumes are too big for the cell size (more than 16384 tiles)"; return false; }
		if (!Init(in.Min, 1 << tileBits, 1 << (22 - tileBits))) { out.Error = "Detour could not make the mesh"; return false; }
		source->Origin = m_Origin;
		source->TilesX = m_TilesX;
		source->TilesY = m_TilesY;
		source->BucketTriangles();
		m_Source = source;

		std::vector<Tile> tiles(static_cast<size_t>(m_TilesX * m_TilesY));
		auto make = [&](uint32_t i) {
			const int x = static_cast<int>(i) % m_TilesX, y = static_cast<int>(i) / m_TilesX;
			if (source->TileInVolumes(x, y)) tiles[i] = MakeTile(*source, x, y, {});
		};
		const uint32_t count = static_cast<uint32_t>(tiles.size());
		if (JobSystem::IsInitialized()) JobSystem::Get().Wait(JobSystem::Get().ParallelFor(0, count, make, 1));
		else for (uint32_t i = 0; i < count; i++) make(i);
		for (Tile& tile : tiles) {
			if (!tile.Data) continue;
			PutTile(tile);
			out.Tiles++;
			out.Polygons += tile.Polygons;
		}
		out.Milliseconds = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - start).count();
		m_Revision++;
		return true;
	}

	void NavMesh::PutTile(Tile& tile) {
		m_Mesh->removeTile(m_Mesh->getTileRefAt(tile.X, tile.Y, 0), nullptr, nullptr);
		if (tile.Data && dtStatusSucceed(m_Mesh->addTile(tile.Data.get(), tile.Size, DT_TILE_FREE_DATA, 0, nullptr))) tile.Data.release();
	}

	size_t NavMesh::RebuildTiles(const std::vector<Area>& areas, std::vector<NavBox> holes) {
		if (!m_Mesh || !HasInput()) return 0;
		const float size = static_cast<float>(m_Settings.TileSize) * m_Settings.CellSize;
		// (only the tiles of each area: two doors at the ends of a map do not remake what is between them)
		for (const auto& [min, max] : areas) {
			const int x0 = std::max(0, static_cast<int>(std::floor((min.x - m_Origin.x) / size)));
			const int x1 = std::min(m_TilesX - 1, static_cast<int>(std::floor((max.x - m_Origin.x) / size)));
			const int z0 = std::max(0, static_cast<int>(std::floor((min.z - m_Origin.z) / size)));
			const int z1 = std::min(m_TilesY - 1, static_cast<int>(std::floor((max.z - m_Origin.z) / size)));
			for (int z = z0; z <= z1; z++)
				for (int x = x0; x <= x1; x++) m_Next.insert(z * m_TilesX + x);
		}
		m_NextHoles = std::move(holes);
		const size_t count = m_Next.size();
		if (!m_Job && count) StartNext();
		return count;
	}

	void NavMesh::StartNext() {
		m_Job = std::make_shared<Job>();
		m_Job->Source = m_Source;
		m_Job->Tiles.assign(m_Next.begin(), m_Next.end());
		m_Next.clear();
		m_Job->Holes = std::move(m_NextHoles);
		if (!m_Source) {
			m_Job->MakeInput = m_MakeInput;
			m_Job->Frame = std::make_shared<NavSource>();
			m_Job->Frame->Settings = m_Settings;
			m_Job->Frame->Origin = m_Origin;
			m_Job->Frame->TilesX = m_TilesX;
			m_Job->Frame->TilesY = m_TilesY;
		}
		if (!JobSystem::IsInitialized()) { m_Job->Run(); return; }
		m_Job->Pending = JobSystem::Get().CreateCounter(1);
		JobSystem::Get().ScheduleIO([job = m_Job] { job->Run(); }, m_Job->Pending);
	}

	bool NavMesh::Update() {
		if (!m_Job || (m_Job->Pending && !JobSystem::Get().Poll(m_Job->Pending))) return false;
		if (!m_Source && m_Job->Source) {
			m_Source = m_Job->Source;
			m_MakeInput = nullptr;
		}
		for (Tile& tile : m_Job->Done) PutTile(tile);
		const bool changed = !m_Job->Done.empty();
		if (changed) m_Revision++;
		m_Job = nullptr;
		if (!m_Next.empty()) StartNext();
		return changed;
	}

	void NavMesh::FinishRebuild() {
		while (m_Job) {
			if (m_Job->Pending) JobSystem::Get().Wait(m_Job->Pending);
			Update();
		}
	}

	NavMesh::Tile NavMesh::MakeTile(const NavSource& source, int tx, int ty, const std::vector<NavBox>& holes) {
		const NavSettings& settings = source.Settings;
		const NavInput& input = source.Input;
		Tile tile;
		tile.X = tx;
		tile.Y = ty;

		rcConfig cfg{};
		cfg.cs = settings.CellSize;
		cfg.ch = settings.CellHeight;
		cfg.walkableSlopeAngle = std::clamp(settings.MaxSlope, 0.0f, 89.0f);
		cfg.walkableHeight = static_cast<int>(std::ceil(settings.AgentHeight / cfg.ch));
		cfg.walkableClimb = static_cast<int>(std::floor(settings.MaxClimb / cfg.ch));
		cfg.walkableRadius = static_cast<int>(std::ceil(settings.AgentRadius / cfg.cs));
		cfg.maxEdgeLen = static_cast<int>(12.0f / cfg.cs);
		cfg.maxSimplificationError = 1.3f;
		cfg.minRegionArea = static_cast<int>(settings.MinRegionArea / (cfg.cs * cfg.cs));
		cfg.mergeRegionArea = static_cast<int>(20.0f / (cfg.cs * cfg.cs));
		cfg.maxVertsPerPoly = 6;
		cfg.tileSize = settings.TileSize;
		cfg.borderSize = cfg.walkableRadius + 3;
		cfg.width = cfg.height = cfg.tileSize + cfg.borderSize * 2;
		cfg.detailSampleDist = cfg.cs * 6.0f;
		cfg.detailSampleMaxError = cfg.ch;

		glm::vec3 min, max;
		source.TileBounds(tx, ty, min, max);
		min.y -= 1.0f; max.y += settings.AgentHeight + 1.0f;
		min.x -= cfg.borderSize * cfg.cs; min.z -= cfg.borderSize * cfg.cs;
		max.x += cfg.borderSize * cfg.cs; max.z += cfg.borderSize * cfg.cs;
		rcVcopy(cfg.bmin, glm::value_ptr(min));
		rcVcopy(cfg.bmax, glm::value_ptr(max));

		rcContext ctx(false);
		std::unique_ptr<rcHeightfield, HeightfieldDeleter> solid(rcAllocHeightfield());
		if (!solid || !rcCreateHeightfield(&ctx, *solid, cfg.width, cfg.height, cfg.bmin, cfg.bmax, cfg.cs, cfg.ch)) return tile;

		const auto& bucket = source.TileTriangles[static_cast<size_t>(ty * source.TilesX + tx)];
		if (bucket.empty()) return tile;
		std::vector<int> triangles;
		triangles.reserve(bucket.size() * 3);
		for (int t : bucket) triangles.insert(triangles.end(), { input.Triangles[t * 3], input.Triangles[t * 3 + 1], input.Triangles[t * 3 + 2] });
		std::vector<unsigned char> areas(bucket.size(), 0);
		const int vertexCount = static_cast<int>(input.Vertices.size() / 3), triangleCount = static_cast<int>(bucket.size());
		rcMarkWalkableTriangles(&ctx, cfg.walkableSlopeAngle, input.Vertices.data(), vertexCount, triangles.data(), triangleCount, areas.data());
		if (!rcRasterizeTriangles(&ctx, input.Vertices.data(), vertexCount, triangles.data(), areas.data(), triangleCount, *solid, cfg.walkableClimb)) return tile;

		rcFilterLowHangingWalkableObstacles(&ctx, cfg.walkableClimb, *solid);
		rcFilterLedgeSpans(&ctx, cfg.walkableHeight, cfg.walkableClimb, *solid);
		rcFilterWalkableLowHeightSpans(&ctx, cfg.walkableHeight, *solid);

		std::unique_ptr<rcCompactHeightfield, CompactDeleter> chf(rcAllocCompactHeightfield());
		if (!chf || !rcBuildCompactHeightfield(&ctx, cfg.walkableHeight, cfg.walkableClimb, *solid, *chf)) return tile;
		solid.reset();
		if (!rcErodeWalkableArea(&ctx, cfg.walkableRadius, *chf)) return tile;

		// Only inside the volumes
		for (int z = 0; z < chf->height; z++)
			for (int x = 0; x < chf->width; x++) {
				const rcCompactCell& cell = chf->cells[x + z * chf->width];
				const float wx = chf->bmin[0] + (x + 0.5f) * cfg.cs, wz = chf->bmin[2] + (z + 0.5f) * cfg.cs;
				for (unsigned int i = cell.index, n = cell.index + cell.count; i < n; i++) {
					const float wy = chf->bmin[1] + chf->spans[i].y * cfg.ch;
					bool inside = false;
					for (const auto& [a, b] : input.Volumes)
						if (wx >= a.x && wx <= b.x && wz >= a.z && wz <= b.z && wy >= a.y - cfg.ch && wy <= b.y) { inside = true; break; }
					if (!inside) chf->areas[i] = RC_NULL_AREA;
				}
			}

		auto mark = [&](const NavBox& box) {
			glm::vec3 a, b;
			box.Bounds(a, b);
			if (a.x > max.x || b.x < min.x || a.z > max.z || b.z < min.z) return;
			const std::vector<float> outline = Footprint(box, box.Area == Areas::kNone ? settings.AgentRadius : 0.0f);
			if (outline.size() >= 9)
				rcMarkConvexPolyArea(&ctx, outline.data(), static_cast<int>(outline.size() / 3), a.y - settings.MaxClimb, b.y, box.Area, *chf);
		};
		for (const NavBox& box : input.Modifiers) mark(box);
		for (const NavBox& box : holes) mark(box);

		if (!rcBuildDistanceField(&ctx, *chf)) return tile;
		if (!rcBuildRegions(&ctx, *chf, cfg.borderSize, cfg.minRegionArea, cfg.mergeRegionArea)) return tile;
		std::unique_ptr<rcContourSet, ContoursDeleter> contours(rcAllocContourSet());
		if (!contours || !rcBuildContours(&ctx, *chf, cfg.maxSimplificationError, cfg.maxEdgeLen, *contours)) return tile;
		if (contours->nconts == 0) return tile;
		std::unique_ptr<rcPolyMesh, PolyMeshDeleter> mesh(rcAllocPolyMesh());
		if (!mesh || !rcBuildPolyMesh(&ctx, *contours, cfg.maxVertsPerPoly, *mesh)) return tile;
		std::unique_ptr<rcPolyMeshDetail, DetailDeleter> detail(rcAllocPolyMeshDetail());
		if (!detail || !rcBuildPolyMeshDetail(&ctx, *mesh, *chf, cfg.detailSampleDist, cfg.detailSampleMaxError, *detail)) return tile;
		if (mesh->npolys == 0) return tile;
		if (mesh->nverts >= 0xffff) { LNX_LOG_WARN("Navigation: a tile has too many vertices; use a smaller Tile Size"); return tile; }
		for (int i = 0; i < mesh->npolys; i++) mesh->flags[i] = mesh->areas[i] != RC_NULL_AREA ? kFlagWalk : 0;

		// The links (Detour keeps those that start in this tile)
		std::vector<float> linkVerts, linkRadius;
		std::vector<unsigned char> linkDirs, linkAreas;
		std::vector<unsigned short> linkFlags;
		std::vector<unsigned int> linkIDs;
		for (const NavLinkInput& link : input.Links) {
			linkVerts.insert(linkVerts.end(), { link.A.x, link.A.y, link.A.z, link.B.x, link.B.y, link.B.z });
			linkRadius.push_back(link.Radius);
			linkDirs.push_back(link.BothWays ? DT_OFFMESH_CON_BIDIR : 0);
			linkAreas.push_back(Areas::kLink);
			linkFlags.push_back(kFlagLink);
			linkIDs.push_back(link.ID);
		}

		dtNavMeshCreateParams params{};
		params.verts = mesh->verts;
		params.vertCount = mesh->nverts;
		params.polys = mesh->polys;
		params.polyAreas = mesh->areas;
		params.polyFlags = mesh->flags;
		params.polyCount = mesh->npolys;
		params.nvp = mesh->nvp;
		params.detailMeshes = detail->meshes;
		params.detailVerts = detail->verts;
		params.detailVertsCount = detail->nverts;
		params.detailTris = detail->tris;
		params.detailTriCount = detail->ntris;
		params.offMeshConVerts = linkVerts.data();
		params.offMeshConRad = linkRadius.data();
		params.offMeshConDir = linkDirs.data();
		params.offMeshConAreas = linkAreas.data();
		params.offMeshConFlags = linkFlags.data();
		params.offMeshConUserID = linkIDs.data();
		params.offMeshConCount = static_cast<int>(input.Links.size());
		params.walkableHeight = settings.AgentHeight;
		params.walkableRadius = settings.AgentRadius;
		params.walkableClimb = settings.MaxClimb;
		params.tileX = tx;
		params.tileY = ty;
		params.tileLayer = 0;
		rcVcopy(params.bmin, mesh->bmin);
		rcVcopy(params.bmax, mesh->bmax);
		params.cs = cfg.cs;
		params.ch = cfg.ch;
		params.buildBvTree = true;

		unsigned char* data = nullptr;
		int dataSize = 0;
		if (!dtCreateNavMeshData(&params, &data, &dataSize)) return tile;
		tile.Data.reset(data);
		tile.Size = dataSize;
		tile.Polygons = mesh->npolys;
		return tile;
	}

	bool NavMesh::Save(const std::string& path) const {
		if (!m_Mesh) return false;
		std::ofstream file(path, std::ios::binary);
		if (!file) return false;
		const dtNavMesh& mesh = *m_Mesh;
		FileHeader header;
		header.Settings = m_Settings;
		header.Origin[0] = m_Origin.x; header.Origin[1] = m_Origin.y; header.Origin[2] = m_Origin.z;
		header.MinY = m_MinY; header.MaxY = m_MaxY;
		header.TilesX = m_TilesX; header.TilesY = m_TilesY;
		header.MaxTiles = mesh.getParams()->maxTiles; header.MaxPolys = mesh.getParams()->maxPolys;
		for (int i = 0; i < 64; i++) header.Costs[i] = m_AreaCosts[static_cast<size_t>(i)];
		for (int i = 0; i < mesh.getMaxTiles(); i++) if (const dtMeshTile* t = mesh.getTile(i); t && t->header && t->dataSize) header.TileCount++;
		file.write(reinterpret_cast<const char*>(&header), sizeof(header));
		for (int i = 0; i < mesh.getMaxTiles(); i++) {
			const dtMeshTile* t = mesh.getTile(i);
			if (!t || !t->header || !t->dataSize) continue;
			const int info[3] = { t->header->x, t->header->y, t->dataSize };
			file.write(reinterpret_cast<const char*>(info), sizeof(info));
			file.write(reinterpret_cast<const char*>(t->data), t->dataSize);
		}
		return static_cast<bool>(file);
	}

	bool NavMesh::Load(const std::string& path) {
		std::ifstream file(path, std::ios::binary);
		if (!file) return false;
		FileHeader header;
		file.read(reinterpret_cast<char*>(&header), sizeof(header));
		if (!file || std::memcmp(header.Magic, "LNAV", 4) != 0 || header.Version != 1) return false;
		m_Settings = header.Settings;
		m_TilesX = header.TilesX; m_TilesY = header.TilesY;
		m_Source = nullptr;
		m_MakeInput = nullptr;
		m_Job = nullptr;
		m_Next.clear();
		m_MinY = header.MinY; m_MaxY = header.MaxY;
		m_AreaCosts.assign(header.Costs, header.Costs + 64);
		ApplyCosts();
		if (!Init({ header.Origin[0], header.Origin[1], header.Origin[2] }, header.MaxTiles, header.MaxPolys)) return false;
		for (int i = 0; i < header.TileCount; i++) {
			int info[3] = {};
			file.read(reinterpret_cast<char*>(info), sizeof(info));
			if (!file || info[2] <= 0) return false;
			unsigned char* data = static_cast<unsigned char*>(dtAlloc(static_cast<size_t>(info[2]), DT_ALLOC_PERM));
			file.read(reinterpret_cast<char*>(data), info[2]);
			if (!file || dtStatusFailed(m_Mesh->addTile(data, info[2], DT_TILE_FREE_DATA, 0, nullptr))) { dtFree(data); return false; }
		}
		m_Revision++;
		return true;
	}

	int NavMesh::GetTileCount() const {
		if (!m_Mesh) return 0;
		const dtNavMesh& mesh = *m_Mesh;
		int count = 0;
		for (int i = 0; i < mesh.getMaxTiles(); i++) if (const dtMeshTile* t = mesh.getTile(i); t && t->header) count++;
		return count;
	}

	int NavMesh::GetPolygonCount() const {
		if (!m_Mesh) return 0;
		const dtNavMesh& mesh = *m_Mesh;
		int count = 0;
		for (int i = 0; i < mesh.getMaxTiles(); i++) if (const dtMeshTile* t = mesh.getTile(i); t && t->header) count += t->header->polyCount - t->header->offMeshConCount;
		return count;
	}

	bool NavMesh::FindPath(const glm::vec3& from, const glm::vec3& to, std::vector<glm::vec3>& corners, bool* complete) const {
		corners.clear();
		if (complete) *complete = false;
		if (!m_Query) return false;
		dtPolyRef startRef = 0, endRef = 0;
		float start[3], end[3];
		m_Query->findNearestPoly(glm::value_ptr(from), kExtents, m_Filter.get(), &startRef, start);
		m_Query->findNearestPoly(glm::value_ptr(to), kExtents, m_Filter.get(), &endRef, end);
		if (!startRef || !endRef) return false;
		dtPolyRef path[kMaxPathPolys];
		int count = 0;
		m_Query->findPath(startRef, endRef, start, end, m_Filter.get(), path, &count, kMaxPathPolys);
		if (count <= 0) return false;
		float target[3];
		dtVcopy(target, end);
		const bool reached = path[count - 1] == endRef;
		if (!reached) m_Query->closestPointOnPoly(path[count - 1], end, target, nullptr);
		float straight[kMaxPathPolys * 3];
		int straightCount = 0;
		m_Query->findStraightPath(start, target, path, count, straight, nullptr, nullptr, &straightCount, kMaxPathPolys, 0);
		for (int i = 0; i < straightCount; i++) corners.emplace_back(straight[i * 3], straight[i * 3 + 1], straight[i * 3 + 2]);
		if (complete) *complete = reached;
		return !corners.empty();
	}

	bool NavMesh::ClosestPoint(const glm::vec3& at, float range, glm::vec3& out) const {
		if (!m_Query) return false;
		const float extents[3] = { std::max(range, 0.01f), std::max(range * 2.0f, 0.5f), std::max(range, 0.01f) };
		dtPolyRef ref = 0;
		float p[3];
		m_Query->findNearestPoly(glm::value_ptr(at), extents, m_Filter.get(), &ref, p);
		if (!ref) return false;
		out = { p[0], p[1], p[2] };
		// (Detour returns the nearest of the polygons whose box touches the query, which can be further)
		return glm::length(glm::vec2(out.x - at.x, out.z - at.z)) <= std::max(range, 0.01f) + 1e-3f;
	}

	bool NavMesh::RandomPoint(const glm::vec3& center, float radius, glm::vec3& out) const {
		if (!m_Query) return false;
		dtPolyRef startRef = 0, ref = 0;
		float start[3], p[3];
		m_Query->findNearestPoly(glm::value_ptr(center), kExtents, m_Filter.get(), &startRef, start);
		if (!startRef) return false;
		// (the polygons near the edge of the circle may go past it: a few tries)
		for (int attempt = 0; attempt < 8; attempt++) {
			if (dtStatusFailed(m_Query->findRandomPointAroundCircle(startRef, start, std::max(radius, 0.01f), m_Filter.get(), RandomUnit, &ref, p)) || !ref) return false;
			out = { p[0], p[1], p[2] };
			const glm::vec2 d(out.x - center.x, out.z - center.z);
			if (glm::length(d) <= radius || attempt == 7) return true;
		}
		return true;
	}

	bool NavMesh::Raycast(const glm::vec3& from, const glm::vec3& to, glm::vec3& hit) const {
		hit = to;
		if (!m_Query) return true;
		dtPolyRef startRef = 0;
		float start[3];
		m_Query->findNearestPoly(glm::value_ptr(from), kExtents, m_Filter.get(), &startRef, start);
		if (!startRef) { hit = from; return true; }
		float t = 0.0f, normal[3];
		dtPolyRef path[kMaxPathPolys];
		int count = 0;
		m_Query->raycast(startRef, start, glm::value_ptr(to), m_Filter.get(), &t, normal, path, &count, kMaxPathPolys);
		if (t > 1.0f) return false;
		const glm::vec3 s(start[0], start[1], start[2]);
		hit = s + (to - s) * t;
		return true;
	}

	float NavMesh::PathLength(const std::vector<glm::vec3>& corners) const {
		float length = 0.0f;
		for (size_t i = 1; i < corners.size(); i++) length += glm::length(corners[i] - corners[i - 1]);
		return length;
	}

	void NavMesh::GetDebugGeometry(std::vector<DebugTriangle>& triangles, std::vector<glm::vec3>& edges, std::vector<glm::vec3>& links) const {
		triangles.clear(); edges.clear(); links.clear();
		if (!m_Mesh) return;
		const dtNavMesh& mesh = *m_Mesh;
		for (int i = 0; i < mesh.getMaxTiles(); i++) {
			const dtMeshTile* tile = mesh.getTile(i);
			if (!tile || !tile->header) continue;
			for (int p = 0; p < tile->header->polyCount; p++) {
				const dtPoly& poly = tile->polys[p];
				auto vertex = [&](int index) { const float* v = &tile->verts[poly.verts[index] * 3]; return glm::vec3(v[0], v[1], v[2]); };
				if (poly.getType() == DT_POLYTYPE_OFFMESH_CONNECTION) { links.push_back(vertex(0)); links.push_back(vertex(1)); continue; }
				const dtPolyDetail& detail = tile->detailMeshes[p];
				for (int j = 0; j < detail.triCount; j++) {
					const unsigned char* t = &tile->detailTris[(detail.triBase + j) * 4];
					glm::vec3 c[3];
					for (int k = 0; k < 3; k++) {
						const float* v = t[k] < poly.vertCount ? &tile->verts[poly.verts[t[k]] * 3] : &tile->detailVerts[(detail.vertBase + t[k] - poly.vertCount) * 3];
						c[k] = { v[0], v[1], v[2] };
					}
					triangles.push_back({ c[0], c[1], c[2], poly.getArea() });
				}
				// The outline (edges with nothing on the other side)
				for (int j = 0; j < poly.vertCount; j++)
					if (poly.neis[j] == 0) { edges.push_back(vertex(j)); edges.push_back(vertex((j + 1) % poly.vertCount)); }
			}
		}
	}

}
