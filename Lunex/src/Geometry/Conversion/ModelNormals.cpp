#include "stpch.h"
#include "ModelNormals.h"

#include "Geometry/Data/GeoMath.h"

#include <span>

namespace Lunex::Geo::ModelNormals {

	namespace {
		// Groups are told apart by a number between 1 and 2 (GeoMesh.h): halfway between two of them there is another
		constexpr float kSameGroup = 1e-3f;

		// Average of the smooth faces around the point of each corner that are in its group. Zero in the flat ones
		std::vector<glm::vec3> SmoothNormals(const GeoMesh& mesh, const std::vector<uint8_t>& smooth) {
			const size_t corners = mesh.CornerCount();
			const Array* stored = mesh.CornerAttributes.Find("normal_group");
			const Array groupArray = stored ? Convert(*stored, DataType::Float) : MakeArray(DataType::Float, corners);
			const auto& group = Values<DataType::Float>(groupArray);

			std::vector<glm::vec3> weighted(corners, glm::vec3(0.0f));   // of the corner's face, by area
			std::vector<uint8_t> used(corners, 0);
			std::vector<int> first(mesh.PointCount() + 1, 0);
			std::vector<glm::vec3> polygon;
			for (size_t f = 0; f < mesh.FaceCount(); f++) {
				if (!smooth[f]) continue;
				const int start = mesh.FaceStart(f), size = mesh.FaceSize(f);
				polygon.clear();
				for (int i = 0; i < size; i++) polygon.push_back(mesh.Positions[mesh.CornerPoints[start + i]]);
				const glm::vec3 normal = GeoMath::PolygonNormal(polygon.data(), polygon.size());
				for (int i = 0; i < size; i++) { weighted[start + i] = normal; used[start + i] = 1; first[mesh.CornerPoints[start + i] + 1]++; }
			}
			for (size_t p = 1; p < first.size(); p++) first[p] += first[p - 1];
			std::vector<int> around(first.back()), next(first.begin(), first.end() - 1);
			for (size_t c = 0; c < corners; c++) if (used[c]) around[next[mesh.CornerPoints[c]]++] = static_cast<int>(c);

			std::vector<glm::vec3> normals(corners, glm::vec3(0.0f));
			struct Sum { float Group; glm::vec3 Normal; };
			std::vector<Sum> sums;
			for (size_t p = 0; p + 1 < first.size(); p++) {
				const std::span<const int> here(around.data() + first[p], static_cast<size_t>(first[p + 1] - first[p]));
				auto sumOf = [&](int c) { return std::find_if(sums.begin(), sums.end(), [&](const Sum& s) { return std::abs(s.Group - group[c]) < kSameGroup; }); };
				sums.clear();
				for (int c : here) {
					if (auto s = sumOf(c); s != sums.end()) s->Normal += weighted[c];
					else sums.push_back({ group[c], weighted[c] });
				}
				for (Sum& s : sums) { const float l = glm::length(s.Normal); s.Normal = l > 1e-20f ? s.Normal / l : glm::vec3(0.0f, 1.0f, 0.0f); }
				for (int c : here) normals[c] = sumOf(c)->Normal;
			}
			return normals;
		}

		// Axes of a corner, to keep a normal as what it differs from the smooth one: it follows the face when it moves
		glm::mat3 CornerAxes(const GeoMesh& mesh, const glm::vec3& normal, int start, int size, int i) {
			const glm::vec3 edge = mesh.Positions[mesh.CornerPoints[start + (i + 1) % size]] - mesh.Positions[mesh.CornerPoints[start + i]];
			glm::vec3 x = edge - normal * glm::dot(normal, edge);
			if (glm::dot(x, x) < 1e-20f) x = glm::cross(normal, std::abs(normal.y) < 0.99f ? glm::vec3(0, 1, 0) : glm::vec3(1, 0, 0));
			x = glm::normalize(x);
			return glm::mat3(x, glm::cross(normal, x), normal);
		}
	}

	std::vector<glm::vec3> Corners(const GeoMesh& mesh, const std::vector<uint8_t>& smooth) {
		std::vector<glm::vec3> normals = SmoothNormals(mesh, smooth);
		const std::vector<glm::vec3> faceNormals = mesh.FaceNormals();
		const Array* stored = mesh.CornerAttributes.Find("normal_offset");
		const Array offsetArray = stored ? Convert(*stored, DataType::Vector) : MakeArray(DataType::Vector, 0);
		const auto& offsets = Values<DataType::Vector>(offsetArray);
		for (size_t f = 0; f < mesh.FaceCount(); f++) {
			const int start = mesh.FaceStart(f), size = mesh.FaceSize(f);
			for (int i = 0; i < size; i++) {
				glm::vec3& normal = normals[start + i];
				if (!smooth[f]) { normal = faceNormals[f]; continue; }
				if (offsets.empty() || offsets[start + i] == glm::vec3(0.0f)) continue;
				const glm::vec3 own = CornerAxes(mesh, normal, start, size, i) * (offsets[start + i] + glm::vec3(0, 0, 1));
				if (glm::dot(own, own) > 1e-8f) normal = glm::normalize(own);
			}
		}
		return normals;
	}

	void Keep(GeoMesh& mesh, const std::vector<glm::vec3>& imported, const std::vector<uint8_t>& smooth) {
		std::vector<std::vector<glm::vec3>> kinds(mesh.PointCount());
		std::vector<int> kind(mesh.CornerCount(), 0);
		bool sharp = false;
		for (size_t f = 0; f < mesh.FaceCount(); f++) {
			if (!smooth[f]) continue;
			for (int c = mesh.FaceStart(f); c < mesh.FaceStart(f) + mesh.FaceSize(f); c++) {
				auto& here = kinds[mesh.CornerPoints[c]];
				const auto it = std::find_if(here.begin(), here.end(), [&](const glm::vec3& n) { return glm::dot(n, imported[c]) > 0.9995f; });
				kind[c] = static_cast<int>(it - here.begin());
				if (it == here.end()) here.push_back(imported[c]);
				sharp = sharp || here.size() > 1;
			}
		}
		if (sharp) {
			std::vector<float> groups(mesh.CornerCount(), 0.0f);
			for (size_t f = 0; f < mesh.FaceCount(); f++) {
				if (!smooth[f]) continue;
				for (int c = mesh.FaceStart(f); c < mesh.FaceStart(f) + mesh.FaceSize(f); c++)
					if (const int p = mesh.CornerPoints[c]; kinds[p].size() > 1) groups[c] = 1.0f + GeoMath::HashFloat(static_cast<uint32_t>(p), static_cast<uint32_t>(kind[c]));
			}
			mesh.CornerAttributes.Set("normal_group", std::move(groups));
		}

		const std::vector<glm::vec3> normals = SmoothNormals(mesh, smooth);
		std::vector<glm::vec3> offsets(mesh.CornerCount(), glm::vec3(0.0f));
		bool differs = false;
		for (size_t f = 0; f < mesh.FaceCount(); f++) {
			if (!smooth[f]) continue;
			const int start = mesh.FaceStart(f), size = mesh.FaceSize(f);
			for (int i = 0; i < size; i++) {
				const int c = start + i;
				if (glm::dot(normals[c], imported[c]) > 0.99999f) continue;
				offsets[c] = glm::transpose(CornerAxes(mesh, normals[c], start, size, i)) * imported[c] - glm::vec3(0, 0, 1);
				differs = true;
			}
		}
		if (differs) mesh.CornerAttributes.Set("normal_offset", std::move(offsets));
	}

}
