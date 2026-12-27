#include "stpch.h"
#include "MeshOperations.h"
#include "Geometry/Data/GeoMath.h"

#include <algorithm>
#include <map>
#include <numeric>
#include <type_traits>
#include <unordered_map>

namespace Lunex::Geo::MeshOperations {

	namespace {
		// A new element as a weighted sum of existing ones (integers / booleans: the heaviest)
		using Weights = std::vector<std::pair<int, float>>;

		Array Weighted(const Array& array, const std::vector<Weights>& weights) {
			return std::visit([&](const auto& v) -> Array {
				using Vector = std::decay_t<decltype(v)>;
				using T = typename Vector::value_type;
				Vector out(weights.size());
				for (size_t i = 0; i < weights.size(); i++) {
					if constexpr (std::is_same_v<T, int32_t> || std::is_same_v<T, uint8_t>) {
						float best = -1.0f;
						for (const auto& [k, w] : weights[i]) if (w > best) { best = w; out[i] = v[k]; }
					}
					else {
						T sum = T(0);
						for (const auto& [k, w] : weights[i]) sum += v[k] * w;
						out[i] = sum;
					}
				}
				return out;
			}, array);
		}

		AttributeSet Weighted(const AttributeSet& set, const std::vector<Weights>& weights) {
			AttributeSet out;
			for (const auto& [name, array] : set.All()) out.Set(name, Weighted(array, weights));
			return out;
		}

		std::vector<glm::vec3> WeightedPositions(const std::vector<glm::vec3>& positions, const std::vector<Weights>& weights) {
			std::vector<glm::vec3> out(weights.size(), glm::vec3(0.0f));
			for (size_t i = 0; i < weights.size(); i++)
				for (const auto& [k, w] : weights[i]) out[i] += positions[k] * w;
			return out;
		}

		Mask UsedPoints(const GeoMesh& mesh) {
			Mask used(mesh.PointCount(), 0);
			for (int p : mesh.CornerPoints) used[p] = 1;
			return used;
		}

		// Keeps the faces in `keepFaces` whose points are all in `keepPoints`, and those points
		GeoMesh Compact(const GeoMesh& mesh, const Mask& keepFaces, const Mask& keepPoints) {
			GeoMesh out;
			out.Materials = mesh.Materials;
			std::vector<int> pointMap(mesh.PointCount(), -1), pointOrder;
			for (size_t p = 0; p < mesh.PointCount(); p++)
				if (keepPoints[p]) { pointMap[p] = static_cast<int>(pointOrder.size()); pointOrder.push_back(static_cast<int>(p)); }
			for (int p : pointOrder) out.Positions.push_back(mesh.Positions[p]);
			out.PointAttributes = mesh.PointAttributes.Gather(pointOrder);
			std::vector<int> faceOrder, cornerOrder;
			for (size_t f = 0; f < mesh.FaceCount(); f++) {
				if (!keepFaces[f]) continue;
				const int start = mesh.FaceStart(f), size = mesh.FaceSize(f);
				bool complete = true;
				for (int i = 0; i < size; i++) complete &= pointMap[mesh.CornerPoints[start + i]] >= 0;
				if (!complete) continue;
				for (int i = 0; i < size; i++) {
					cornerOrder.push_back(start + i);
					out.CornerPoints.push_back(pointMap[mesh.CornerPoints[start + i]]);
				}
				out.FaceOffsets.push_back(static_cast<int>(out.CornerPoints.size()));
				faceOrder.push_back(static_cast<int>(f));
			}
			out.FaceAttributes = mesh.FaceAttributes.Gather(faceOrder);
			out.CornerAttributes = mesh.CornerAttributes.Gather(cornerOrder);
			return out;
		}

		// A face of the result: the face it comes from and its corners (old corner indices)
		struct NewFace {
			int Source;
			std::vector<int> Corners;
		};
		// Same points, these faces
		GeoMesh RebuildFaces(const GeoMesh& mesh, const std::vector<NewFace>& faces) {
			GeoMesh out;
			out.Materials = mesh.Materials;
			out.Positions = mesh.Positions;
			out.PointAttributes = mesh.PointAttributes;
			std::vector<int> faceOrder, cornerOrder;
			for (const NewFace& f : faces) {
				for (int c : f.Corners) { cornerOrder.push_back(c); out.CornerPoints.push_back(mesh.CornerPoints[c]); }
				out.FaceOffsets.push_back(static_cast<int>(out.CornerPoints.size()));
				faceOrder.push_back(f.Source);
			}
			out.FaceAttributes = mesh.FaceAttributes.Gather(faceOrder);
			out.CornerAttributes = mesh.CornerAttributes.Gather(cornerOrder);
			return out;
		}

		// Each selected point mapped to the first selected point within `distance` (itself if none)
		std::vector<int> Representatives(const std::vector<glm::vec3>& positions, float distance, const Mask& selected) {
			std::vector<int> rep(positions.size());
			std::iota(rep.begin(), rep.end(), 0);
			const float cell = std::max(distance, 1e-6f);
			const float d2 = distance * distance;
			std::unordered_map<int64_t, std::vector<int>> grid;
			auto key = [](int x, int y, int z) { return (static_cast<int64_t>(x) * 73856093) ^ (static_cast<int64_t>(y) * 19349663) ^ (static_cast<int64_t>(z) * 83492791); };
			for (size_t i = 0; i < positions.size(); i++) {
				if (!selected[i]) continue;
				const glm::vec3& p = positions[i];
				const glm::ivec3 c(glm::floor(p / cell));
				int found = -1;
				for (int dz = -1; dz <= 1 && found < 0; dz++)
					for (int dy = -1; dy <= 1 && found < 0; dy++)
						for (int dx = -1; dx <= 1 && found < 0; dx++) {
							auto it = grid.find(key(c.x + dx, c.y + dy, c.z + dz));
							if (it == grid.end()) continue;
							for (int j : it->second) {
								const glm::vec3 d = positions[j] - p;
								if (glm::dot(d, d) <= d2) { found = j; break; }
							}
						}
				if (found >= 0) rep[i] = found;
				else grid[key(c.x, c.y, c.z)].push_back(static_cast<int>(i));
			}
			return rep;
		}

		// Undirected edges of a mesh and which faces use them
		struct Topology {
			std::vector<std::pair<int, int>> Edges;
			std::vector<std::vector<int>> EdgeFaces;
			std::vector<int> CornerEdge;   // edge from each corner to the next corner of its face

			explicit Topology(const GeoMesh& mesh) {
				std::map<std::pair<int, int>, int> index;
				CornerEdge.resize(mesh.CornerCount());
				for (size_t f = 0; f < mesh.FaceCount(); f++) {
					const int start = mesh.FaceStart(f), size = mesh.FaceSize(f);
					for (int i = 0; i < size; i++) {
						const int a = mesh.CornerPoints[start + i], b = mesh.CornerPoints[start + (i + 1) % size];
						const auto key = std::minmax(a, b);
						auto [it, added] = index.try_emplace({ key.first, key.second }, static_cast<int>(Edges.size()));
						if (added) { Edges.push_back({ key.first, key.second }); EdgeFaces.emplace_back(); }
						CornerEdge[start + i] = it->second;
						EdgeFaces[it->second].push_back(static_cast<int>(f));
					}
				}
			}
		};

		GeoMesh SubdivideOnce(const GeoMesh& mesh, bool smooth) {
			const Topology topo(mesh);
			const int P = static_cast<int>(mesh.PointCount()), E = static_cast<int>(topo.Edges.size()), F = static_cast<int>(mesh.FaceCount());

			// New points: the old ones, one per edge, one per face
			std::vector<Weights> pointWeights(P + E + F);
			for (int p = 0; p < P; p++) pointWeights[p] = { { p, 1.0f } };
			for (int e = 0; e < E; e++) pointWeights[P + e] = { { topo.Edges[e].first, 0.5f }, { topo.Edges[e].second, 0.5f } };
			for (int f = 0; f < F; f++) {
				const int start = mesh.FaceStart(f), size = mesh.FaceSize(f);
				for (int i = 0; i < size; i++) pointWeights[P + E + f].push_back({ mesh.CornerPoints[start + i], 1.0f / size });
			}

			GeoMesh out;
			out.Materials = mesh.Materials;
			out.Positions = WeightedPositions(mesh.Positions, pointWeights);
			out.PointAttributes = Weighted(mesh.PointAttributes, pointWeights);

			if (smooth) {   // Catmull-Clark
				const std::vector<glm::vec3>& old = mesh.Positions;
				std::vector<glm::vec3> facePoint(F);
				for (int f = 0; f < F; f++) facePoint[f] = out.Positions[P + E + f];
				for (int e = 0; e < E; e++) {
					const auto [a, b] = topo.Edges[e];
					const auto& faces = topo.EdgeFaces[e];
					out.Positions[P + e] = faces.size() == 2 ? (old[a] + old[b] + facePoint[faces[0]] + facePoint[faces[1]]) * 0.25f : (old[a] + old[b]) * 0.5f;
				}
				std::vector<glm::vec3> faceSum(P, glm::vec3(0.0f)), edgeSum(P, glm::vec3(0.0f)), boundarySum(P, glm::vec3(0.0f));
				std::vector<int> faceCount(P, 0), edgeCount(P, 0), boundaryCount(P, 0);
				for (int f = 0; f < F; f++) {
					const int start = mesh.FaceStart(f), size = mesh.FaceSize(f);
					for (int i = 0; i < size; i++) { faceSum[mesh.CornerPoints[start + i]] += facePoint[f]; faceCount[mesh.CornerPoints[start + i]]++; }
				}
				for (int e = 0; e < E; e++) {
					const auto [a, b] = topo.Edges[e];
					const glm::vec3 mid = (old[a] + old[b]) * 0.5f;
					edgeSum[a] += mid; edgeSum[b] += mid; edgeCount[a]++; edgeCount[b]++;
					if (topo.EdgeFaces[e].size() == 1) { boundarySum[a] += mid; boundarySum[b] += mid; boundaryCount[a]++; boundaryCount[b]++; }
				}
				for (int p = 0; p < P; p++) {
					if (boundaryCount[p] >= 2) out.Positions[p] = old[p] * 0.5f + boundarySum[p] * (0.5f / boundaryCount[p]);
					else if (faceCount[p] > 0 && edgeCount[p] >= 3) {
						const float n = static_cast<float>(edgeCount[p]);
						const glm::vec3 Q = faceSum[p] / static_cast<float>(faceCount[p]), R = edgeSum[p] / n;
						out.Positions[p] = (Q + 2.0f * R + (n - 3.0f) * old[p]) / n;
					}
				}
			}

			// Each face of n corners becomes n quads: corner, next edge, center, previous edge
			std::vector<Weights> cornerWeights;
			std::vector<int> faceOrder;
			for (int f = 0; f < F; f++) {
				const int start = mesh.FaceStart(f), size = mesh.FaceSize(f);
				Weights center;
				for (int i = 0; i < size; i++) center.push_back({ start + i, 1.0f / size });
				for (int i = 0; i < size; i++) {
					const int c = start + i, next = start + (i + 1) % size, prev = start + (i + size - 1) % size;
					const int quad[4] = { mesh.CornerPoints[c], P + topo.CornerEdge[c], P + E + f, P + topo.CornerEdge[prev] };
					out.AddFace(quad, 4);
					cornerWeights.push_back({ { c, 1.0f } });
					cornerWeights.push_back({ { c, 0.5f }, { next, 0.5f } });
					cornerWeights.push_back(center);
					cornerWeights.push_back({ { prev, 0.5f }, { c, 0.5f } });
					faceOrder.push_back(f);
				}
			}
			out.CornerAttributes = Weighted(mesh.CornerAttributes, cornerWeights);
			out.FaceAttributes = mesh.FaceAttributes.Gather(faceOrder);
			return out;
		}

		uint32_t U(int v) { return static_cast<uint32_t>(v); }
	}

	// ============================================================================
	// DELETE
	// ============================================================================

	GeoMesh DeletePoints(const GeoMesh& mesh, const Mask& points) {
		Mask keepPoints(mesh.PointCount());
		for (size_t p = 0; p < keepPoints.size(); p++) keepPoints[p] = points[p] ? 0 : 1;
		return Compact(mesh, Mask(mesh.FaceCount(), 1), keepPoints);
	}

	GeoMesh DeleteFaces(const GeoMesh& mesh, const Mask& faces) {
		Mask keepFaces(mesh.FaceCount());
		for (size_t f = 0; f < keepFaces.size(); f++) keepFaces[f] = faces[f] ? 0 : 1;
		// Points stay when a kept face uses them, or when no face did (loose points)
		Mask keepPoints = UsedPoints(mesh);
		for (uint8_t& k : keepPoints) k = k ? 0 : 1;
		for (size_t f = 0; f < mesh.FaceCount(); f++) {
			if (!keepFaces[f]) continue;
			const int start = mesh.FaceStart(f), size = mesh.FaceSize(f);
			for (int i = 0; i < size; i++) keepPoints[mesh.CornerPoints[start + i]] = 1;
		}
		return Compact(mesh, keepFaces, keepPoints);
	}

	PointCloud DeletePoints(const PointCloud& cloud, const Mask& points) {
		std::vector<int> keep;
		for (size_t i = 0; i < cloud.Count(); i++) if (!points[i]) keep.push_back(static_cast<int>(i));
		PointCloud out;
		for (int i : keep) out.Positions.push_back(cloud.Positions[i]);
		out.Attributes = cloud.Attributes.Gather(keep);
		return out;
	}

	Curves DeletePoints(const Curves& curves, const Mask& points) {
		Curves out;
		std::vector<int> keepPoints, keepCurves;
		for (size_t k = 0; k < curves.CurveCount(); k++) {
			const int start = curves.CurveStart(k), n = curves.CurveSize(k);
			const size_t before = keepPoints.size();
			for (int i = 0; i < n; i++) if (!points[start + i]) keepPoints.push_back(start + i);
			if (keepPoints.size() == before) continue;
			keepCurves.push_back(static_cast<int>(k));
			out.CurveOffsets.push_back(static_cast<int>(keepPoints.size()));
		}
		for (int p : keepPoints) out.Positions.push_back(curves.Positions[p]);
		out.PointAttributes = curves.PointAttributes.Gather(keepPoints);
		out.CurveAttributes = curves.CurveAttributes.Gather(keepCurves);
		return out;
	}

	Curves DeleteCurves(const Curves& curves, const Mask& curvesMask) {
		Curves out;
		std::vector<int> keepPoints, keepCurves;
		for (size_t k = 0; k < curves.CurveCount(); k++) {
			if (curvesMask[k]) continue;
			const int start = curves.CurveStart(k), n = curves.CurveSize(k);
			for (int i = 0; i < n; i++) keepPoints.push_back(start + i);
			keepCurves.push_back(static_cast<int>(k));
			out.CurveOffsets.push_back(static_cast<int>(keepPoints.size()));
		}
		for (int p : keepPoints) out.Positions.push_back(curves.Positions[p]);
		out.PointAttributes = curves.PointAttributes.Gather(keepPoints);
		out.CurveAttributes = curves.CurveAttributes.Gather(keepCurves);
		return out;
	}

	Instances DeleteInstances(const Instances& instances, const Mask& selected) {
		Instances out;
		out.Sources = instances.Sources;
		std::vector<int> keep;
		for (size_t i = 0; i < instances.Count(); i++) {
			if (selected[i]) continue;
			keep.push_back(static_cast<int>(i));
			out.Transforms.push_back(instances.Transforms[i]);
			out.References.push_back(instances.References[i]);
		}
		out.Attributes = instances.Attributes.Gather(keep);
		return out;
	}

	// ============================================================================
	// MERGE
	// ============================================================================

	GeoMesh MergeByDistance(const GeoMesh& mesh, float distance, const Mask& points) {
		const std::vector<int> rep = Representatives(mesh.Positions, distance, points);
		GeoMesh out;
		out.Materials = mesh.Materials;
		std::vector<int> newIndex(mesh.PointCount(), -1), pointOrder;
		for (size_t p = 0; p < mesh.PointCount(); p++)
			if (rep[p] == static_cast<int>(p)) { newIndex[p] = static_cast<int>(pointOrder.size()); pointOrder.push_back(static_cast<int>(p)); }
		for (int p : pointOrder) out.Positions.push_back(mesh.Positions[p]);
		out.PointAttributes = mesh.PointAttributes.Gather(pointOrder);
		std::vector<int> faceOrder, cornerOrder;
		for (size_t f = 0; f < mesh.FaceCount(); f++) {
			const int start = mesh.FaceStart(f), size = mesh.FaceSize(f);
			std::vector<int> corners, pts;
			for (int i = 0; i < size; i++) {
				const int p = newIndex[rep[mesh.CornerPoints[start + i]]];
				if (!pts.empty() && pts.back() == p) continue;
				corners.push_back(start + i);
				pts.push_back(p);
			}
			while (pts.size() > 1 && pts.front() == pts.back()) { pts.pop_back(); corners.pop_back(); }
			if (pts.size() < 3) continue;
			out.CornerPoints.insert(out.CornerPoints.end(), pts.begin(), pts.end());
			cornerOrder.insert(cornerOrder.end(), corners.begin(), corners.end());
			out.FaceOffsets.push_back(static_cast<int>(out.CornerPoints.size()));
			faceOrder.push_back(static_cast<int>(f));
		}
		out.FaceAttributes = mesh.FaceAttributes.Gather(faceOrder);
		out.CornerAttributes = mesh.CornerAttributes.Gather(cornerOrder);
		return out;
	}

	PointCloud MergeByDistance(const PointCloud& cloud, float distance, const Mask& points) {
		const std::vector<int> rep = Representatives(cloud.Positions, distance, points);
		std::vector<int> keep;
		for (size_t i = 0; i < cloud.Count(); i++) if (rep[i] == static_cast<int>(i)) keep.push_back(static_cast<int>(i));
		PointCloud out;
		for (int i : keep) out.Positions.push_back(cloud.Positions[i]);
		out.Attributes = cloud.Attributes.Gather(keep);
		return out;
	}

	// ============================================================================
	// FACES
	// ============================================================================

	GeoMesh Triangulate(const GeoMesh& mesh, const Mask& faces) {
		std::vector<NewFace> result;
		for (size_t f = 0; f < mesh.FaceCount(); f++) {
			const int start = mesh.FaceStart(f), size = mesh.FaceSize(f);
			const int source = static_cast<int>(f);
			if (!faces[f] || size <= 3) {
				NewFace same{ source, {} };
				for (int i = 0; i < size; i++) same.Corners.push_back(start + i);
				result.push_back(std::move(same));
				continue;
			}
			auto pos = [&](int i) { return mesh.Positions[mesh.CornerPoints[start + i]]; };
			if (size == 4) {
				if (glm::distance(pos(0), pos(2)) <= glm::distance(pos(1), pos(3))) {
					result.push_back({ source, { start, start + 1, start + 2 } });
					result.push_back({ source, { start, start + 2, start + 3 } });
				}
				else {
					result.push_back({ source, { start + 1, start + 2, start + 3 } });
					result.push_back({ source, { start + 1, start + 3, start } });
				}
				continue;
			}
			std::vector<glm::vec3> polygon;
			for (int i = 0; i < size; i++) polygon.push_back(pos(i));
			for (const auto& t : GeoMath::TriangulatePolygon(polygon)) result.push_back({ source, { start + t[0], start + t[1], start + t[2] } });
		}
		return RebuildFaces(mesh, result);
	}

	void FlipFaces(GeoMesh& mesh, const Mask& faces) {
		std::vector<int> order(mesh.CornerCount());
		std::iota(order.begin(), order.end(), 0);
		for (size_t f = 0; f < mesh.FaceCount(); f++) {
			if (!faces[f]) continue;
			// Keep the first corner, reverse the others: the same polygon, the other way round
			std::reverse(order.begin() + mesh.FaceStart(f) + 1, order.begin() + mesh.FaceStart(f) + mesh.FaceSize(f));
		}
		std::vector<int> points(order.size());
		for (size_t i = 0; i < order.size(); i++) points[i] = mesh.CornerPoints[order[i]];
		mesh.CornerPoints = std::move(points);
		mesh.CornerAttributes = mesh.CornerAttributes.Gather(order);
		// The next corner is another one: the axes its normal was kept in are gone
		if (Array* stored = mesh.CornerAttributes.Find("normal_offset"); stored && TypeOf(*stored) == DataType::Vector) {
			auto& offsets = Values<DataType::Vector>(*stored);
			for (size_t f = 0; f < mesh.FaceCount(); f++)
				if (faces[f]) std::fill_n(offsets.begin() + mesh.FaceStart(f), mesh.FaceSize(f), glm::vec3(0.0f));
		}
	}

	GeoMesh Subdivide(const GeoMesh& mesh, int levels, bool smooth) {
		GeoMesh out = mesh;
		for (int i = 0; i < std::clamp(levels, 0, 6); i++) out = SubdivideOnce(out, smooth);
		return out;
	}

	ExtrudeResult ExtrudeFaces(const GeoMesh& mesh, const Mask& faces, const std::vector<glm::vec3>& faceOffsets, bool individual) {
		ExtrudeResult result;
		GeoMesh& out = result.Mesh;
		out.Materials = mesh.Materials;
		out.Positions = mesh.Positions;
		std::vector<int> pointOrder(mesh.PointCount());
		std::iota(pointOrder.begin(), pointOrder.end(), 0);

		// Region: one new point per old point of the selection, moved by the average offset
		std::vector<int> regionPoint(mesh.PointCount(), -1);
		if (!individual) {
			std::vector<glm::vec3> sum(mesh.PointCount(), glm::vec3(0.0f));
			std::vector<int> count(mesh.PointCount(), 0);
			for (size_t f = 0; f < mesh.FaceCount(); f++) {
				if (!faces[f]) continue;
				for (int i = 0; i < mesh.FaceSize(f); i++) {
					const int p = mesh.CornerPoints[mesh.FaceStart(f) + i];
					sum[p] += faceOffsets[f];
					count[p]++;
				}
			}
			for (size_t p = 0; p < mesh.PointCount(); p++) {
				if (!count[p]) continue;
				regionPoint[p] = out.AddPoint(mesh.Positions[p] + sum[p] / static_cast<float>(count[p]));
				pointOrder.push_back(static_cast<int>(p));
			}
		}
		// Edges used by more than one selected face are inside the region: no wall there
		std::map<std::pair<int, int>, int> selectedUse;
		if (!individual)
			for (size_t f = 0; f < mesh.FaceCount(); f++) {
				if (!faces[f]) continue;
				const int start = mesh.FaceStart(f), size = mesh.FaceSize(f);
				for (int i = 0; i < size; i++) {
					const auto key = std::minmax(mesh.CornerPoints[start + i], mesh.CornerPoints[start + (i + 1) % size]);
					selectedUse[{ key.first, key.second }]++;
				}
			}

		std::vector<int> faceOrder, cornerOrder;
		std::vector<NewFace> sides;
		for (size_t f = 0; f < mesh.FaceCount(); f++) {
			const int start = mesh.FaceStart(f), size = mesh.FaceSize(f);
			std::vector<int> moved(size);
			for (int i = 0; i < size; i++) {
				const int p = mesh.CornerPoints[start + i];
				if (!faces[f]) moved[i] = p;
				else if (individual) {
					moved[i] = out.AddPoint(mesh.Positions[p] + faceOffsets[f]);
					pointOrder.push_back(p);
				}
				else moved[i] = regionPoint[p];
			}
			for (int i = 0; i < size; i++) { out.CornerPoints.push_back(moved[i]); cornerOrder.push_back(start + i); }
			out.FaceOffsets.push_back(static_cast<int>(out.CornerPoints.size()));
			faceOrder.push_back(static_cast<int>(f));
			result.Top.push_back(faces[f] ? 1 : 0);
			result.Side.push_back(0);
			if (!faces[f]) continue;
			for (int i = 0; i < size; i++) {
				const int next = (i + 1) % size;
				const int a = mesh.CornerPoints[start + i], b = mesh.CornerPoints[start + next];
				if (!individual) {
					const auto key = std::minmax(a, b);
					if (selectedUse[{ key.first, key.second }] > 1) continue;
				}
				// Wall a, b, b', a': faces out of the region when the face runs counter-clockwise
				const int wall[4] = { a, b, moved[next], moved[i] };
				out.AddFace(wall, 4);
				cornerOrder.insert(cornerOrder.end(), { start + i, start + next, start + next, start + i });
				faceOrder.push_back(static_cast<int>(f));
				result.Top.push_back(0);
				result.Side.push_back(1);
			}
		}
		out.PointAttributes = mesh.PointAttributes.Gather(pointOrder);
		out.FaceAttributes = mesh.FaceAttributes.Gather(faceOrder);
		out.CornerAttributes = mesh.CornerAttributes.Gather(cornerOrder);
		return result;
	}

	void ScaleFaces(GeoMesh& mesh, const Mask& faces, const std::vector<float>& scales, const std::vector<glm::vec3>& centers) {
		// Groups: selected faces that share points (union-find over points)
		std::vector<int> parent(mesh.PointCount());
		std::iota(parent.begin(), parent.end(), 0);
		std::function<int(int)> find = [&](int x) { while (parent[x] != x) x = parent[x] = parent[parent[x]]; return x; };
		for (size_t f = 0; f < mesh.FaceCount(); f++) {
			if (!faces[f]) continue;
			const int start = mesh.FaceStart(f);
			for (int i = 1; i < mesh.FaceSize(f); i++) parent[find(mesh.CornerPoints[start + i])] = find(mesh.CornerPoints[start]);
		}
		std::map<int, glm::vec4> center;   // xyz sum, w count
		std::map<int, float> scale;
		for (size_t f = 0; f < mesh.FaceCount(); f++) {
			if (!faces[f]) continue;
			const int g = find(mesh.CornerPoints[mesh.FaceStart(f)]);
			center.try_emplace(g, glm::vec4(0.0f)).first->second += glm::vec4(centers[f], 1.0f);
			scale[g] += scales[f];
		}
		Mask moved(mesh.PointCount(), 0);
		for (size_t f = 0; f < mesh.FaceCount(); f++) {
			if (!faces[f]) continue;
			for (int i = 0; i < mesh.FaceSize(f); i++) {
				const int p = mesh.CornerPoints[mesh.FaceStart(f) + i];
				if (moved[p]) continue;
				moved[p] = 1;
				const int g = find(p);
				const glm::vec4 c = center[g];
				const glm::vec3 pivot = glm::vec3(c) / c.w;
				mesh.Positions[p] = pivot + (mesh.Positions[p] - pivot) * (scale[g] / c.w);
			}
		}
	}

	// ============================================================================
	// POINTS
	// ============================================================================

	PointCloud ToPoints(const GeoMesh& mesh, Domain domain, const Mask& selected) {
		PointCloud out;
		std::vector<int> keep;
		for (size_t i = 0; i < selected.size(); i++) if (selected[i]) keep.push_back(static_cast<int>(i));
		if (domain == Domain::Face) {
			const std::vector<glm::vec3> centers = mesh.FaceCenters();
			for (int f : keep) out.Positions.push_back(centers[f]);
			out.Attributes = mesh.FaceAttributes.Gather(keep);
			std::vector<glm::vec3> normals;
			const std::vector<glm::vec3> all = mesh.FaceNormals();
			for (int f : keep) normals.push_back(all[f]);
			out.Attributes.Set("normal", std::move(normals));
		}
		else if (domain == Domain::Corner) {
			for (int c : keep) out.Positions.push_back(mesh.Positions[mesh.CornerPoints[c]]);
			out.Attributes = mesh.CornerAttributes.Gather(keep);
		}
		else {
			for (int p : keep) out.Positions.push_back(mesh.Positions[p]);
			out.Attributes = mesh.PointAttributes.Gather(keep);
		}
		if (!out.Attributes.Has("radius")) out.Attributes.Set("radius", std::vector<float>(out.Count(), 0.05f));
		return out;
	}

	PointCloud DistributeOnFaces(const GeoMesh& mesh, const Mask& faces, const std::vector<float>& density, const DistributeSettings& settings) {
		const bool poisson = settings.DistanceMin > 0.0f;
		const std::vector<glm::vec3> faceNormals = mesh.FaceNormals();
		std::vector<glm::vec3> positions, normals;
		std::vector<float> pointDensity;
		std::vector<int32_t> ids;
		std::vector<Weights> pointWeights, cornerWeights;
		std::vector<int> faceSource;

		for (size_t f = 0; f < mesh.FaceCount(); f++) {
			if (!faces[f]) continue;
			const int start = mesh.FaceStart(f), size = mesh.FaceSize(f);
			std::vector<glm::vec3> polygon;
			for (int i = 0; i < size; i++) polygon.push_back(mesh.Positions[mesh.CornerPoints[start + i]]);
			const auto triangles = GeoMath::TriangulatePolygon(polygon);
			for (size_t t = 0; t < triangles.size(); t++) {
				const int c[3] = { start + triangles[t][0], start + triangles[t][1], start + triangles[t][2] };
				const int p[3] = { mesh.CornerPoints[c[0]], mesh.CornerPoints[c[1]], mesh.CornerPoints[c[2]] };
				const float area = 0.5f * glm::length(glm::cross(mesh.Positions[p[1]] - mesh.Positions[p[0]], mesh.Positions[p[2]] - mesh.Positions[p[0]]));
				const float triDensity = (density[p[0]] + density[p[1]] + density[p[2]]) / 3.0f;
				const float expected = area * (poisson ? settings.DensityMax : std::max(triDensity, 0.0f));
				const uint32_t triSeed = GeoMath::Hash(settings.Seed, U(static_cast<int>(f)), U(static_cast<int>(t)));
				int count = static_cast<int>(expected);
				if (GeoMath::HashFloat(triSeed, 0xFFFFu) < expected - static_cast<float>(count)) count++;
				for (int k = 0; k < count; k++) {
					float r1 = GeoMath::HashFloat(triSeed, U(k), 1), r2 = GeoMath::HashFloat(triSeed, U(k), 2);
					if (r1 + r2 > 1.0f) { r1 = 1.0f - r1; r2 = 1.0f - r2; }
					const float w[3] = { 1.0f - r1 - r2, r1, r2 };
					positions.push_back(mesh.Positions[p[0]] * w[0] + mesh.Positions[p[1]] * w[1] + mesh.Positions[p[2]] * w[2]);
					normals.push_back(faceNormals[f]);
					pointDensity.push_back(density[p[0]] * w[0] + density[p[1]] * w[1] + density[p[2]] * w[2]);
					ids.push_back(static_cast<int32_t>(GeoMath::Hash(triSeed, U(k), 3) & 0x7FFFFFFF));
					pointWeights.push_back({ { p[0], w[0] }, { p[1], w[1] }, { p[2], w[2] } });
					cornerWeights.push_back({ { c[0], w[0] }, { c[1], w[1] }, { c[2], w[2] } });
					faceSource.push_back(static_cast<int>(f));
				}
			}
		}

		// Poisson disk: drop candidates too close to one kept before, then thin by density
		std::vector<int> keep;
		if (poisson) {
			Mask all(positions.size(), 1);
			const std::vector<int> rep = Representatives(positions, settings.DistanceMin, all);
			for (size_t i = 0; i < positions.size(); i++) {
				if (rep[i] != static_cast<int>(i)) continue;
				const float probability = settings.DensityMax > 0.0f ? pointDensity[i] / settings.DensityMax : 0.0f;
				if (GeoMath::HashFloat(U(ids[i]), settings.Seed, 7) < probability) keep.push_back(static_cast<int>(i));
			}
		}
		else {
			keep.resize(positions.size());
			std::iota(keep.begin(), keep.end(), 0);
		}

		PointCloud cloud;
		std::vector<Weights> pw, cw;
		std::vector<int> fs;
		std::vector<glm::vec3> keptNormals, rotations;
		std::vector<int32_t> keptIds;
		for (int i : keep) {
			cloud.Positions.push_back(positions[i]);
			pw.push_back(pointWeights[i]);
			cw.push_back(cornerWeights[i]);
			fs.push_back(faceSource[i]);
			keptNormals.push_back(normals[i]);
			rotations.push_back(GeoMath::AlignYTo(normals[i]));
			keptIds.push_back(ids[i]);
		}
		// The mesh attributes on the points: face values copied, point and corner values blended
		for (const auto& [name, array] : mesh.FaceAttributes.All()) cloud.Attributes.Set(name, Gather(array, fs));
		for (const auto& [name, array] : mesh.PointAttributes.All()) cloud.Attributes.Set(name, Weighted(array, pw));
		for (const auto& [name, array] : mesh.CornerAttributes.All()) cloud.Attributes.Set(name, Weighted(array, cw));
		cloud.Attributes.Set("normal", std::move(keptNormals));
		cloud.Attributes.Set("rotation", std::move(rotations));
		cloud.Attributes.Set("id", std::move(keptIds));
		if (!cloud.Attributes.Has("radius")) cloud.Attributes.Set("radius", std::vector<float>(cloud.Count(), 0.05f));
		return cloud;
	}

	GeoMesh FromPoints(const PointCloud& cloud) {
		GeoMesh mesh;
		mesh.Positions = cloud.Positions;
		mesh.PointAttributes = cloud.Attributes;
		mesh.SyncAttributeSizes();
		return mesh;
	}

}
