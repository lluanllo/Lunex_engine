#include "stpch.h"
#include "MeshClusters.h"

#include "meshoptimizer.h"
#define CLUSTERLOD_IMPLEMENTATION
#include "clusterlod.h"

#include <algorithm>
#include <bit>
#include <cfloat>
#include <cmath>
#include <fstream>

namespace Lunex {

	namespace {
		constexpr float kNormalWeight = 0.5f, kUVWeight = 0.5f;
		constexpr uint32_t kMagic = 0x4C434C34u;   // "4LCL": changes with what is in the file

		glm::vec4 SphereOf(const clodBounds& b) { return { b.center[0], b.center[1], b.center[2], b.radius }; }

		// Pixels that an error covers, seen from its sphere's nearest point
		bool Seen(const glm::vec4& sphere, float error, const glm::vec3& eye, float pixelsPerUnit, float maxPixels, bool orthographic) {
			if (error <= 0.0f) return false;
			if (error >= FLT_MAX) return true;
			const float distance = orthographic ? 1.0f : std::max(glm::length(glm::vec3(sphere) - eye) - sphere.w, 1e-4f);
			return error * pixelsPerUnit > maxPixels * distance;
		}
	}

	MeshClusters BuildMeshClusters(const LodSource& source, size_t least) {
		MeshClusters out;
		const size_t vertices = source.Positions.size(), indices = source.Indices.size() / 3 * 3;
		if (indices / 3 < least || vertices == 0) return out;
		for (uint32_t i : source.Indices) if (i >= vertices) return out;

		constexpr size_t kAttributes = 5;
		std::vector<float> attributes(vertices * kAttributes, 0.0f);
		const bool normals = source.Normals.size() == vertices, uvs = source.UVs.size() == vertices;
		glm::vec2 uvMin(0.0f), uvMax(0.0f);
		if (uvs) uvMin = uvMax = source.UVs[0];
		for (size_t v = 0; v < vertices; v++) {
			float* a = &attributes[v * kAttributes];
			if (normals) { a[0] = source.Normals[v].x; a[1] = source.Normals[v].y; a[2] = source.Normals[v].z; }
			if (uvs) {
				a[3] = source.UVs[v].x; a[4] = source.UVs[v].y;
				uvMin = glm::min(uvMin, source.UVs[v]); uvMax = glm::max(uvMax, source.UVs[v]);
			}
		}
		// (as in MeshLods: tiled UVs run far past 1)
		const float uv = kUVWeight / std::max({ uvMax.x - uvMin.x, uvMax.y - uvMin.y, 1.0f });
		const float weights[kAttributes] = { kNormalWeight, kNormalWeight, kNormalWeight, uv, uv };

		clodMesh mesh{};
		mesh.indices = source.Indices.data();
		mesh.index_count = indices;
		mesh.vertex_count = vertices;
		mesh.vertex_positions = &source.Positions[0].x;
		mesh.vertex_positions_stride = sizeof(glm::vec3);
		mesh.vertex_attributes = attributes.data();
		mesh.vertex_attributes_stride = kAttributes * sizeof(float);
		mesh.attribute_weights = weights;
		mesh.attribute_count = kAttributes;
		mesh.attribute_protect_mask = uvs ? (1u << 3) | (1u << 4) : 0u;   // (the seams of the image stay where they are)

		clodConfig config = clodDefaultConfig(kClusterTriangles);
		config.optimize_bounds = true;

		std::vector<clodBounds> groups;
		out.Indices.reserve(indices * 2);
		clodBuild(config, mesh, [&](clodGroup group, const clodCluster* clusters, size_t count) -> int {
			out.Levels = std::max(out.Levels, group.depth + 1);
			for (size_t i = 0; i < count; i++) {
				const clodCluster& from = clusters[i];
				MeshCluster c;
				c.Bounds = SphereOf(from.bounds);
				c.Coarser = SphereOf(group.simplified);
				c.CoarserError = group.simplified.error;
				if (from.refined >= 0) { c.Own = SphereOf(groups[from.refined]); c.OwnError = groups[from.refined].error; }
				else { c.Own = c.Bounds; out.FinestCount++; }
				c.FirstIndex = static_cast<uint32_t>(out.Indices.size());
				c.IndexCount = static_cast<uint32_t>(from.index_count);
				out.Indices.insert(out.Indices.end(), from.indices, from.indices + from.index_count);
				out.Clusters.push_back(c);
			}
			groups.push_back(group.simplified);
			return static_cast<int>(groups.size()) - 1;
		});
		return out;
	}

	bool DrawsCluster(const MeshCluster& c, const glm::vec3& eye, float pixelsPerUnit, float maxPixels, bool orthographic) {
		return !Seen(c.Own, c.OwnError, eye, pixelsPerUnit, maxPixels, orthographic) && Seen(c.Coarser, c.CoarserError, eye, pixelsPerUnit, maxPixels, orthographic);
	}

	std::vector<uint32_t> ClusterTriangles(const MeshClusters& clusters, float error) {
		std::vector<uint32_t> out;
		for (const MeshCluster& c : clusters.Clusters)
			if (c.OwnError <= error && c.CoarserError > error) out.insert(out.end(), clusters.Indices.begin() + c.FirstIndex, clusters.Indices.begin() + c.FirstIndex + c.IndexCount);
		return out;
	}

	MeshLods LodsOfClusters(const MeshClusters& clusters, size_t triangles) {
		MeshLods lods;
		// The errors where the cut changes, and how many triangles are left after each
		std::vector<std::pair<float, int64_t>> changes;
		for (const MeshCluster& c : clusters.Clusters) {
			if (c.OwnError > 0.0f) changes.push_back({ c.OwnError, c.IndexCount / 3 });
			if (c.CoarserError < FLT_MAX) changes.push_back({ c.CoarserError, -static_cast<int64_t>(c.IndexCount / 3) });
		}
		std::sort(changes.begin(), changes.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
		int64_t left = static_cast<int64_t>(triangles);
		size_t i = 0;
		for (int level = 0; level < kMaxMeshLods; level++) {
			const int64_t want = static_cast<int64_t>(triangles >> (2 * (level + 1)));   // a quarter each
			float error = 0.0f;
			while (i < changes.size() && left > want) {
				error = changes[i].first;
				while (i < changes.size() && changes[i].first == error) left += changes[i++].second;
			}
			if (error == 0.0f) break;
			const std::vector<uint32_t> cut = ClusterTriangles(clusters, error);
			if (cut.empty()) break;
			lods.Levels.push_back({ static_cast<uint32_t>(lods.Indices.size()), static_cast<uint32_t>(cut.size()), error });
			lods.Indices.insert(lods.Indices.end(), cut.begin(), cut.end());
		}
		return lods;
	}

	namespace {
		glm::vec4 Around(const glm::vec4& a, const glm::vec4& b) {
			const glm::vec3 to = glm::vec3(b) - glm::vec3(a);
			const float away = glm::length(to);
			if (away + b.w <= a.w) return a;
			if (away + a.w <= b.w) return b;
			const float radius = (away + a.w + b.w) * 0.5f;
			return { glm::vec3(a) + to * ((radius - a.w) / away), radius };
		}
	}

	ClusterRuns RunsOfClusters(const MeshClusters& m) {
		ClusterRuns out;
		std::vector<std::pair<float, int>> changes;
		float largest = 0.0f, least = FLT_MAX;
		const size_t triangles = m.Bricks.empty() ? m.Clusters.size() : m.TriangleClusters;
		for (size_t first = 0; first < m.Clusters.size(); first += out.Runs.back().Count) {
			if (first == triangles) out.VoxelRuns = out.Runs.size();
			ClusterRun run;
			run.First = static_cast<uint32_t>(first);
			run.Count = static_cast<uint32_t>(std::min<size_t>(kClusterRun, (first < triangles ? triangles : m.Clusters.size()) - first));   // (none has both)
			run.MinError = FLT_MAX;
			run.Bounds = m.Clusters[first].Bounds;
			for (uint32_t i = 0; i < run.Count; i++) {
				const MeshCluster& c = m.Clusters[first + i];
				run.MinError = std::min(run.MinError, c.OwnError);
				run.MaxError = std::max(run.MaxError, c.CoarserError);
				run.Bounds = Around(Around(Around(run.Bounds, c.Bounds), c.Own), c.Coarser);
				if (c.OwnError > 0.0f) { changes.push_back({ c.OwnError, 1 }); largest = std::max(largest, c.OwnError); least = std::min(least, c.OwnError); }
				if (c.CoarserError < FLT_MAX) changes.push_back({ c.CoarserError, -1 });
			}
			run.Bounds.w *= 1.0001f;   // (rounding)
			out.Bounds = first == 0 ? run.Bounds : Around(out.Bounds, run.Bounds);
			out.Runs.push_back(run);
		}
		if (triangles == m.Clusters.size()) out.VoxelRuns = out.Runs.size();
		std::sort(changes.begin(), changes.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
		// Clusters of the cut at each step of the error, then the most from there on
		int count = static_cast<int>(m.FinestCount);
		size_t next = 0;
		uint32_t peak[kClusterCounts]{};
		for (int i = 0; i < kClusterCounts; i++) {
			out.Errors[i] = i == 0 || largest <= 0.0f ? 0.0f : least * std::pow(largest / least, static_cast<float>(i - 1) / (kClusterCounts - 2));
			// (all those of one error change at once)
			const auto step = [&] { const float error = changes[next].first; while (next < changes.size() && changes[next].first == error) count += changes[next++].second; };
			while (next < changes.size() && changes[next].first <= out.Errors[i]) step();
			peak[i] = static_cast<uint32_t>(std::max(count, 0));
			const float end = i + 1 < kClusterCounts && largest > 0.0f ? least * std::pow(largest / least, static_cast<float>(i) / (kClusterCounts - 2)) : FLT_MAX;
			while (next < changes.size() && changes[next].first < end) { step(); peak[i] = std::max(peak[i], static_cast<uint32_t>(std::max(count, 0))); }
		}
		for (int i = kClusterCounts - 1; i >= 0; i--) out.Counts[i] = std::max(peak[i], i + 1 < kClusterCounts ? out.Counts[i + 1] : 0u);
		return out;
	}

	uint32_t ClusterRuns::MostAt(float error) const {
		const auto it = std::upper_bound(Errors + 1, Errors + kClusterCounts, error);
		const uint32_t count = Counts[it - Errors - 1];
		return count * 2 + 32;   // (parts at different levels meet along more edges: up to 1.4 times seen)
	}

	uint32_t RunsInView(const ClusterRuns& runs, const glm::mat4& model, float scale, const ClusterView& v, std::vector<uint32_t>& out) {
		const glm::vec3 middle = glm::vec3(model * glm::vec4(glm::vec3(runs.Bounds), 1.0f));
		const float reach = runs.Bounds.w * scale, k = v.PixelsPerUnit * scale;
		int planes = 0;   // that cut the mesh: those its parts are looked at against
		int cut[ClusterView::kMostPlanes];
		for (int i = 0; i < v.PlaneCount; i++) {
			const float side = glm::dot(glm::vec3(v.Planes[i]), middle) + v.Planes[i].w;
			if (side < -reach) return 0;
			if (side < reach) cut[planes++] = i;
		}
		// The errors nobody could see anywhere in it, and those that are seen everywhere (with a margin for the
		// rounding: the GPU decides)
		constexpr float kMargin = 1.001f;
		const auto unseen = [&](float distance) { return v.MaxPixels * distance / std::max(k, 1e-20f); };
		const float away = v.Orthographic ? 1.0f : glm::length(middle - v.Eye);
		const float least = unseen(v.Orthographic ? 1.0f : std::max(away - reach, 0.0f)) / kMargin;
		const float most = unseen(v.Orthographic ? 1.0f : away + reach) * kMargin + 1e-4f;
		float nearest = FLT_MAX;
		uint32_t tested = 0;
		for (uint32_t i = 0; i < runs.Runs.size(); i++) {
			const ClusterRun& run = runs.Runs[i];
			if (run.MaxError < least || run.MinError > most) continue;
			float error = least;
			if (planes || !v.Orthographic) {
				const glm::vec3 center = glm::vec3(model * glm::vec4(glm::vec3(run.Bounds), 1.0f));
				const float radius = run.Bounds.w * scale;
				bool out_ = false;
				for (int p = 0; p < planes && !out_; p++) out_ = glm::dot(glm::vec3(v.Planes[cut[p]]), center) + v.Planes[cut[p]].w < -radius;
				if (out_) continue;
				if (!v.Orthographic) {
					const float distance = glm::length(center - v.Eye);
					error = unseen(std::max(distance - radius, 0.0f)) / kMargin;
					if (run.MaxError < error || run.MinError > unseen(distance + radius) * kMargin + 1e-4f) continue;
				}
			}
			out.push_back(i);
			tested += run.Count;
			nearest = std::min(nearest, error);
		}
		return tested ? std::min(tested, runs.MostAt(nearest)) : 0;
	}

	namespace {
		struct Header { uint32_t Magic = kMagic, Clusters = 0, Finest = 0, Levels = 0; uint64_t Indices = 0, Bricks = 0, Voxels = 0; uint32_t Triangles = 0, Pad = 0; };
	}

	bool SaveMeshClusters(const std::filesystem::path& path, const MeshClusters& clusters) {
		std::error_code ec;
		std::filesystem::create_directories(path.parent_path(), ec);
		// Whole or not at all: another one may read it, or this may be cut short
		const std::filesystem::path part = path.string() + ".part";
		{
			std::ofstream file(part, std::ios::binary);
			const Header h{ kMagic, static_cast<uint32_t>(clusters.Clusters.size()), clusters.FinestCount, static_cast<uint32_t>(clusters.Levels), clusters.Indices.size(),
				clusters.Bricks.size(), clusters.Voxels.size(), clusters.TriangleClusters, 0 };
			file.write(reinterpret_cast<const char*>(&h), sizeof(h));
			file.write(reinterpret_cast<const char*>(clusters.Clusters.data()), static_cast<std::streamsize>(clusters.Clusters.size() * sizeof(MeshCluster)));
			file.write(reinterpret_cast<const char*>(clusters.Indices.data()), static_cast<std::streamsize>(clusters.Indices.size() * sizeof(uint32_t)));
			file.write(reinterpret_cast<const char*>(clusters.Bricks.data()), static_cast<std::streamsize>(clusters.Bricks.size() * sizeof(VoxelBrick)));
			file.write(reinterpret_cast<const char*>(clusters.Voxels.data()), static_cast<std::streamsize>(clusters.Voxels.size() * sizeof(MeshVoxel)));
			if (!file) { file.close(); std::filesystem::remove(part, ec); return false; }
		}
		std::filesystem::rename(part, path, ec);
		if (ec) std::filesystem::remove(part, ec);
		return std::filesystem::exists(path, ec);
	}

	size_t TrimMeshClusters(const std::filesystem::path& folder, uint64_t most) {
		struct Kept { std::filesystem::path Path; std::filesystem::file_time_type Used; uint64_t Size; };
		std::vector<Kept> files;
		uint64_t all = 0;
		std::error_code ec;
		for (std::filesystem::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
			if (it->path().extension() != ".lcl") continue;
			std::error_code one;
			Kept k{ it->path(), it->last_write_time(one), 0 };
			k.Size = one ? 0 : it->file_size(one);
			if (one) continue;
			all += k.Size;
			files.push_back(std::move(k));
		}
		std::sort(files.begin(), files.end(), [](const Kept& a, const Kept& b) { return a.Used < b.Used; });
		size_t gone = 0;
		for (size_t i = 0; i < files.size() && all > most; i++)
			if (std::filesystem::remove(files[i].Path, ec)) { all -= files[i].Size; gone++; }
		return gone;
	}

	bool LoadMeshClusters(const std::filesystem::path& path, MeshClusters& clusters) {
		clusters = {};
		std::error_code ec;
		const uint64_t size = std::filesystem::file_size(path, ec);
		if (ec || size < sizeof(Header)) return false;
		std::ifstream file(path, std::ios::binary);
		Header h{};
		file.read(reinterpret_cast<char*>(&h), sizeof(h));
		if (!file || h.Magic != kMagic || size != sizeof(Header) + uint64_t{ h.Clusters } * sizeof(MeshCluster) + h.Indices * sizeof(uint32_t)
			+ h.Bricks * sizeof(VoxelBrick) + h.Voxels * sizeof(MeshVoxel)) return false;
		clusters.Clusters.resize(h.Clusters);
		clusters.Indices.resize(static_cast<size_t>(h.Indices));
		file.read(reinterpret_cast<char*>(clusters.Clusters.data()), static_cast<std::streamsize>(clusters.Clusters.size() * sizeof(MeshCluster)));
		file.read(reinterpret_cast<char*>(clusters.Indices.data()), static_cast<std::streamsize>(clusters.Indices.size() * sizeof(uint32_t)));
		clusters.Bricks.resize(static_cast<size_t>(h.Bricks));
		clusters.Voxels.resize(static_cast<size_t>(h.Voxels));
		file.read(reinterpret_cast<char*>(clusters.Bricks.data()), static_cast<std::streamsize>(clusters.Bricks.size() * sizeof(VoxelBrick)));
		file.read(reinterpret_cast<char*>(clusters.Voxels.data()), static_cast<std::streamsize>(clusters.Voxels.size() * sizeof(MeshVoxel)));
		clusters.TriangleClusters = h.Triangles;
		clusters.FinestCount = h.Finest;
		clusters.Levels = static_cast<int>(h.Levels);
		bool good = static_cast<bool>(file) && h.Triangles <= h.Clusters && h.Finest <= h.Clusters;
		for (const VoxelBrick& b : clusters.Bricks) good &= uint64_t{ b.First } + std::popcount(b.Mask[0]) + std::popcount(b.Mask[1]) <= h.Voxels;
		for (const MeshCluster& c : clusters.Clusters) good &= uint64_t{ c.FirstIndex } + c.IndexCount <= h.Indices;
		if (!good) clusters = {};
		return good;
	}

}
