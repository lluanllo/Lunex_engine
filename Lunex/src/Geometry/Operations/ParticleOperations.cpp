#include "stpch.h"
#include "ParticleOperations.h"

#include "CurveOperations.h"
#include "MeshOperations.h"

#include <algorithm>
#include <cmath>

namespace Lunex::Geo::ParticleOperations {

	GeometrySet BirthPoints(const GeometrySet& given, bool surface, size_t count, uint32_t seed, float& jitter) {
		jitter = 0.0f;
		const GeometrySet source = Realize(given);
		PointCloud points;
		auto add = [&](PointCloud&& more) {
			const size_t n = points.Count(), m = more.Count();
			if (n == 0) { points = std::move(more); return; }
			points.Positions.insert(points.Positions.end(), more.Positions.begin(), more.Positions.end());
			points.Attributes.Append(more.Attributes, n, m);
		};
		if (source.HasMesh()) {
			const GeoMesh& mesh = *source.Mesh();
			float area = 0.0f;
			if (surface)
				for (size_t f = 0; f < mesh.FaceCount(); f++) {
					glm::vec3 sum(0.0f);
					const int start = mesh.FaceStart(f), size = mesh.FaceSize(f);
					const glm::vec3 first = mesh.Positions[mesh.CornerPoints[start]];
					for (int i = 1; i + 1 < size; i++)
						sum += glm::cross(mesh.Positions[mesh.CornerPoints[start + i]] - first, mesh.Positions[mesh.CornerPoints[start + i + 1]] - first);
					area += 0.5f * glm::length(sum);
				}
			if (area > 1e-8f) {
				MeshOperations::DistributeSettings settings;
				settings.Seed = seed;
				const float density = static_cast<float>(count) / area;
				add(MeshOperations::DistributeOnFaces(mesh, MeshOperations::Mask(mesh.FaceCount(), 1), std::vector<float>(mesh.PointCount(), density), settings));
				jitter = std::sqrt(1.0f / (density * 3.14159265f));
			}
			else {
				PointCloud vertices;
				vertices.Positions = mesh.Positions;
				vertices.Attributes = mesh.PointAttributes;
				vertices.Attributes.Set("normal", mesh.PointNormals());
				add(std::move(vertices));
			}
		}
		if (source.HasCurves()) {
			// Evenly along each one, by its share of the whole length
			const Curves& curves = *source.CurvesData();
			const std::vector<float> lengths = curves.Lengths();
			float total = 0.0f;
			for (float l : lengths) total += l;
			std::vector<int> counts;
			for (float l : lengths) counts.push_back(std::max(static_cast<int>(static_cast<float>(count) * l / std::max(total, 1e-8f)), 2));
			if (total > 1e-8f) add(CurveOperations::ToPoints(CurveOperations::Resample(curves, counts)));
		}
		if (source.HasPoints()) add(PointCloud(*source.Points()));
		if (points.Count() == 0) {
			points.Positions = { glm::vec3(0.0f) };
			points.Attributes = {};
		}
		if (!points.Attributes.Has("id")) {
			std::vector<int32_t> ids(points.Count());
			for (size_t i = 0; i < ids.size(); i++) ids[i] = static_cast<int32_t>(i);
			points.Attributes.Set("id", std::move(ids));
		}
		GeometrySet out;
		out.SetPoints(std::move(points));
		return out;
	}

}
