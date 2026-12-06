#include "stpch.h"
#include "CurveOperations.h"
#include "Geometry/Data/GeoMath.h"

#include <glm/gtc/constants.hpp>

#include <algorithm>

namespace Lunex::Geo::CurveOperations {

	namespace {
		Curves Single(const std::vector<glm::vec3>& points, bool cyclic) {
			Curves c;
			c.AddCurve(points, cyclic);
			return c;
		}

		// Distance from the start to each point of curve k; one more entry when cyclic (back to
		// the first point). Segment j runs from point j to point (j + 1) % n
		std::vector<float> Cumulative(const Curves& curves, size_t k) {
			const int start = curves.CurveStart(k), n = curves.CurveSize(k);
			const bool cyclic = curves.Cyclic(k) && n > 1;
			std::vector<float> cum(1, 0.0f);
			const int segments = cyclic ? n : n - 1;
			for (int j = 0; j < segments; j++)
				cum.push_back(cum.back() + glm::distance(curves.Positions[start + j], curves.Positions[start + (j + 1) % n]));
			return cum;
		}

		// The point of curve k at `length` along it, as two global point indices and a factor
		Lerp At(const Curves& curves, size_t k, const std::vector<float>& cum, float length) {
			const int start = curves.CurveStart(k), n = curves.CurveSize(k);
			const int segments = static_cast<int>(cum.size()) - 1;
			if (segments <= 0) return { start, start, 0.0f };
			length = std::clamp(length, 0.0f, cum.back());
			const int j = std::clamp(static_cast<int>(std::upper_bound(cum.begin(), cum.end(), length) - cum.begin()) - 1, 0, segments - 1);
			const float segment = cum[j + 1] - cum[j];
			return { start + j, start + (j + 1) % n, segment > 0.0f ? (length - cum[j]) / segment : 0.0f };
		}

		// Builds curves from samples of `source`: positions and point attributes interpolated,
		// curve attributes kept per curve (or set from `cyclic`)
		Curves FromSamples(const Curves& source, const std::vector<std::vector<Lerp>>& perCurve, const std::vector<uint8_t>* cyclic = nullptr) {
			Curves out;
			std::vector<Lerp> all;
			for (const auto& samples : perCurve) {
				for (const Lerp& s : samples) {
					all.push_back(s);
					out.Positions.push_back(source.Positions[s.A] + (source.Positions[s.B] - source.Positions[s.A]) * s.T);
				}
				out.CurveOffsets.push_back(static_cast<int>(out.Positions.size()));
			}
			out.PointAttributes = source.PointAttributes.Interpolate(all);
			out.CurveAttributes = source.CurveAttributes;
			if (cyclic) out.CurveAttributes.Set("cyclic", *cyclic);
			return out;
		}

		std::vector<float> PointRadii(const Curves& curves) {
			if (const Array* radius = curves.PointAttributes.Find("radius")) return Values<DataType::Float>(Convert(*radius, DataType::Float));
			return std::vector<float>(curves.PointCount(), 1.0f);
		}

		// Largest turn between segments of a profile curve: smooth shading below ~40 degrees
		bool IsRound(const Curves& profile, size_t q) {
			const int start = profile.CurveStart(q), m = profile.CurveSize(q);
			if (m < 3) return false;
			const bool cyclic = profile.Cyclic(q);
			for (int j = cyclic ? 0 : 1; j < (cyclic ? m : m - 1); j++) {
				const glm::vec3 a = profile.Positions[start + j] - profile.Positions[start + (j + m - 1) % m];
				const glm::vec3 b = profile.Positions[start + (j + 1) % m] - profile.Positions[start + j];
				const float la = glm::length(a), lb = glm::length(b);
				if (la > 0.0f && lb > 0.0f && glm::dot(a, b) / (la * lb) < 0.766f) return false;
			}
			return true;
		}
	}

	// ============================================================================
	// PRIMITIVES
	// ============================================================================

	Curves Line(const glm::vec3& start, const glm::vec3& end) { return Single({ start, end }, false); }

	Curves Circle(int resolution, float radius) {
		resolution = std::max(resolution, 3);
		std::vector<glm::vec3> points;
		for (int i = 0; i < resolution; i++) {
			const float phi = glm::two_pi<float>() * i / resolution;
			points.push_back({ radius * std::cos(phi), 0.0f, -radius * std::sin(phi) });
		}
		return Single(points, true);
	}

	Curves Rectangle(float width, float height) {
		const float w = width * 0.5f, h = height * 0.5f;
		return Single({ { -w, 0.0f, h }, { w, 0.0f, h }, { w, 0.0f, -h }, { -w, 0.0f, -h } }, true);
	}

	Curves Star(int points, float innerRadius, float outerRadius, float twist) {
		points = std::max(points, 3);
		std::vector<glm::vec3> out;
		for (int i = 0; i < points * 2; i++) {
			const bool inner = (i % 2) == 1;
			const float phi = glm::pi<float>() * i / points + (inner ? twist : 0.0f);
			const float r = inner ? innerRadius : outerRadius;
			out.push_back({ r * std::cos(phi), 0.0f, -r * std::sin(phi) });
		}
		return Single(out, true);
	}

	Curves Spiral(int resolution, float rotations, float startRadius, float endRadius, float height, bool reverse) {
		resolution = std::max(resolution, 1);
		const int count = std::max(static_cast<int>(std::ceil(resolution * std::abs(rotations))), 1) + 1;
		std::vector<glm::vec3> points;
		for (int i = 0; i < count; i++) {
			const float t = static_cast<float>(i) / (count - 1);
			const float phi = glm::two_pi<float>() * rotations * t * (reverse ? -1.0f : 1.0f);
			const float r = startRadius + (endRadius - startRadius) * t;
			points.push_back({ r * std::cos(phi), height * t, -r * std::sin(phi) });
		}
		return Single(points, false);
	}

	Curves QuadraticBezier(int resolution, const glm::vec3& a, const glm::vec3& b, const glm::vec3& c) {
		resolution = std::max(resolution, 1);
		std::vector<glm::vec3> points;
		for (int i = 0; i <= resolution; i++) {
			const float t = static_cast<float>(i) / resolution, s = 1.0f - t;
			points.push_back(a * (s * s) + b * (2.0f * s * t) + c * (t * t));
		}
		return Single(points, false);
	}

	// ============================================================================
	// OPERATIONS
	// ============================================================================

	Curves Resample(const Curves& curves, const std::vector<int>& counts) {
		std::vector<std::vector<Lerp>> perCurve(curves.CurveCount());
		for (size_t k = 0; k < curves.CurveCount(); k++) {
			const int start = curves.CurveStart(k), n = curves.CurveSize(k);
			const int count = k < counts.size() ? counts[k] : 0;
			auto& samples = perCurve[k];
			if (count <= 0 || n == 0) {
				for (int i = 0; i < n; i++) samples.push_back({ start + i, start + i, 0.0f });
				continue;
			}
			const std::vector<float> cum = Cumulative(curves, k);
			const bool cyclic = curves.Cyclic(k) && n > 1;
			for (int i = 0; i < count; i++) {
				const float f = cyclic ? static_cast<float>(i) / count : (count > 1 ? static_cast<float>(i) / (count - 1) : 0.0f);
				samples.push_back(At(curves, k, cum, f * cum.back()));
			}
		}
		return FromSamples(curves, perCurve);
	}

	Curves Trim(const Curves& curves, const std::vector<float>& startLengths, const std::vector<float>& endLengths) {
		std::vector<std::vector<Lerp>> perCurve(curves.CurveCount());
		std::vector<uint8_t> cyclic(curves.CurveCount(), 0);
		for (size_t k = 0; k < curves.CurveCount(); k++) {
			const int start = curves.CurveStart(k), n = curves.CurveSize(k);
			if (n == 0) continue;
			const std::vector<float> cum = Cumulative(curves, k);
			const float total = cum.back();
			const float from = std::clamp(k < startLengths.size() ? startLengths[k] : 0.0f, 0.0f, total);
			const float to = std::clamp(k < endLengths.size() ? endLengths[k] : total, from, total);
			auto& samples = perCurve[k];
			samples.push_back(At(curves, k, cum, from));
			for (size_t j = 1; j < cum.size(); j++)
				if (cum[j] > from && cum[j] < to) samples.push_back({ start + static_cast<int>(j % n), start + static_cast<int>(j % n), 0.0f });
			if (to > from) samples.push_back(At(curves, k, cum, to));
		}
		return FromSamples(curves, perCurve, &cyclic);
	}

	void Reverse(Curves& curves, const std::vector<int>& selected) {
		std::vector<int> order(curves.PointCount());
		for (size_t i = 0; i < order.size(); i++) order[i] = static_cast<int>(i);
		for (int k : selected) {
			const int start = curves.CurveStart(k), n = curves.CurveSize(k);
			std::reverse(order.begin() + start, order.begin() + start + n);
		}
		std::vector<glm::vec3> positions(order.size());
		for (size_t i = 0; i < order.size(); i++) positions[i] = curves.Positions[order[i]];
		curves.Positions = std::move(positions);
		curves.PointAttributes = curves.PointAttributes.Gather(order);
	}

	GeoMesh ToMesh(const Curves& curves, const Curves* profile, bool fillCaps) {
		GeoMesh mesh;
		if (!profile || profile->PointCount() == 0) {
			mesh.Positions = curves.Positions;
			mesh.PointAttributes = curves.PointAttributes;
			mesh.SyncAttributeSizes();
			return mesh;
		}
		const std::vector<glm::vec3> tangents = curves.Tangents(), normals = curves.Normals();
		const std::vector<float> radii = PointRadii(curves);
		std::vector<glm::vec3> uvs;
		std::vector<uint8_t> smooth;

		for (size_t k = 0; k < curves.CurveCount(); k++) {
			const int start = curves.CurveStart(k), n = curves.CurveSize(k);
			if (n < 1) continue;
			const bool cyclicPath = curves.Cyclic(k) && n > 2;
			const std::vector<float> pathCum = Cumulative(curves, k);
			const float pathLength = std::max(pathCum.back(), 1e-8f);

			for (size_t q = 0; q < profile->CurveCount(); q++) {
				const int pStart = profile->CurveStart(q), m = profile->CurveSize(q);
				if (m < 1) continue;
				const bool cyclicProfile = profile->Cyclic(q) && m > 2;
				const std::vector<float> profileCum = Cumulative(*profile, q);
				const float profileLength = std::max(profileCum.back(), 1e-8f);
				const uint8_t round = IsRound(*profile, q) ? 1 : 0;

				const int base = static_cast<int>(mesh.PointCount());
				for (int i = 0; i < n; i++) {
					const glm::vec3 t = tangents[start + i], nn = normals[start + i], z = glm::cross(nn, t);
					const float r = radii[start + i];
					for (int j = 0; j < m; j++) {
						const glm::vec3& pp = profile->Positions[pStart + j];
						mesh.AddPoint(curves.Positions[start + i] + r * (nn * pp.x + t * pp.y + z * pp.z));
					}
				}
				auto index = [&](int i, int j) { return base + (i % n) * m + (j % m); };
				const int rows = cyclicPath ? n : n - 1, cols = cyclicProfile ? m : m - 1;
				for (int i = 0; i < rows; i++)
					for (int j = 0; j < cols; j++) {
						const int f[4] = { index(i, j), index(i, j + 1), index(i + 1, j + 1), index(i + 1, j) };
						mesh.AddFace(f, 4);
						const float u0 = profileCum[j] / profileLength, u1 = profileCum[j + 1] / profileLength;
						const float v0 = pathCum[i] / pathLength, v1 = pathCum[i + 1] / pathLength;
						uvs.insert(uvs.end(), { { u0, v0, 0.0f }, { u1, v0, 0.0f }, { u1, v1, 0.0f }, { u0, v1, 0.0f } });
						smooth.push_back(round);
					}
				if (fillCaps && cyclicProfile && !cyclicPath && n > 1) {
					float extent = 1e-8f;
					for (int j = 0; j < m; j++) extent = std::max(extent, glm::length(profile->Positions[pStart + j]));
					for (int end = 0; end < 2; end++) {
						std::vector<int> cap;
						const int i = end == 0 ? 0 : n - 1;
						for (int j = 0; j < m; j++) cap.push_back(index(i, j));
						if (end == 0) std::reverse(cap.begin(), cap.end());
						mesh.AddFace(cap.data(), cap.size());
						for (int c : cap) {
							const glm::vec3& pp = profile->Positions[pStart + (c - base) % m];
							uvs.push_back({ 0.5f + 0.5f * pp.x / extent, 0.5f - 0.5f * pp.z / extent, 0.0f });
						}
						smooth.push_back(0);
					}
				}
			}
		}
		mesh.CornerAttributes.Set("uv_map", std::move(uvs));
		if (std::any_of(smooth.begin(), smooth.end(), [](uint8_t s) { return s != 0; })) mesh.FaceAttributes.Set("smooth", std::move(smooth));
		mesh.SyncAttributeSizes();
		return mesh;
	}

	std::vector<glm::vec3> Rotations(const Curves& curves) {
		const std::vector<glm::vec3> tangents = curves.Tangents(), normals = curves.Normals();
		std::vector<glm::vec3> rotations(curves.PointCount());
		for (size_t i = 0; i < rotations.size(); i++)
			rotations[i] = GeoMath::MatrixToEuler(glm::mat3(normals[i], tangents[i], glm::cross(normals[i], tangents[i])));
		return rotations;
	}

	PointCloud ToPoints(const Curves& curves) {
		PointCloud points;
		points.Positions = curves.Positions;
		points.Attributes = curves.PointAttributes;
		points.Attributes.Set("tangent", curves.Tangents());
		points.Attributes.Set("normal", curves.Normals());
		points.Attributes.Set("rotation", Rotations(curves));
		if (!points.Attributes.Has("radius")) points.Attributes.Set("radius", std::vector<float>(points.Count(), 0.05f));
		return points;
	}

	GeoMesh Fill(const Curves& curves, bool triangles) {
		GeoMesh mesh;
		mesh.Positions = curves.Positions;
		mesh.PointAttributes = curves.PointAttributes;
		glm::vec3 lo(1e30f), hi(-1e30f);
		for (const glm::vec3& p : curves.Positions) { lo = glm::min(lo, p); hi = glm::max(hi, p); }
		const float size = std::max({ hi.x - lo.x, hi.z - lo.z, 1e-8f });
		std::vector<glm::vec3> uvs;
		auto face = [&](std::vector<int> corners) {
			mesh.AddFace(corners.data(), corners.size());
			for (int c : corners) uvs.push_back({ (curves.Positions[c].x - lo.x) / size, (hi.z - curves.Positions[c].z) / size, 0.0f });
		};
		for (size_t k = 0; k < curves.CurveCount(); k++) {
			const int start = curves.CurveStart(k), n = curves.CurveSize(k);
			if (n < 3) continue;
			const std::vector<glm::vec3> polygon(curves.Positions.begin() + start, curves.Positions.begin() + start + n);
			const glm::vec3 normal = GeoMath::PolygonNormal(polygon.data(), polygon.size());
			if (glm::dot(normal, normal) < 1e-20f) continue;
			const bool flip = normal.y < 0.0f;   // faces turned to +Y
			if (!triangles) {
				std::vector<int> corners;
				for (int i = 0; i < n; i++) corners.push_back(start + i);
				if (flip) std::reverse(corners.begin(), corners.end());
				face(corners);
				continue;
			}
			for (const auto& t : GeoMath::TriangulatePolygon(polygon)) {
				if (flip) face({ start + t[0], start + t[2], start + t[1] });
				else face({ start + t[0], start + t[1], start + t[2] });
			}
		}
		mesh.CornerAttributes.Set("uv_map", std::move(uvs));
		mesh.SyncAttributeSizes();
		return mesh;
	}

}
