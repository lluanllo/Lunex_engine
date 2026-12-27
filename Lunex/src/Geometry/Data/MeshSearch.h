#pragma once

/**
 * @file MeshSearch.h
 * @brief Finds the place of a mesh that a ray hits or that is closest to a point, through a tree of boxes. It keeps
 * what it needs of the mesh, so it can be shared between threads and outlive it.
 */

#include "GeoMesh.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <vector>

namespace Lunex::Geo {

	class MeshSearch {
	public:
		struct Hit {
			bool Found = false;
			glm::vec3 Position{ 0.0f };
			glm::vec3 Normal{ 0.0f, 1.0f, 0.0f };   // of the face
			float Distance = 0.0f;
			int Face = -1;
			int Points[3] = { 0, 0, 0 };            // of the mesh, and how much of each one there is here
			glm::vec3 Weights{ 0.0f };
		};

		explicit MeshSearch(const GeoMesh& mesh);

		bool Empty() const { return m_Triangles.empty(); }
		// `direction` of any length; nothing further than `most`
		Hit Raycast(const glm::vec3& origin, const glm::vec3& direction, float most) const;
		Hit Closest(const glm::vec3& point) const;

	private:
		struct Triangle { int A, B, C, Face; };
		// A leaf has Count triangles from First; the others, their two halves at First and First + 1
		struct Box { glm::vec3 Min, Max; uint32_t First = 0, Count = 0; };

		void Split(uint32_t box, uint32_t first, uint32_t count, const std::vector<glm::vec3>& centers);
		Hit At(const Triangle& triangle, const glm::vec3& weights, float distance) const;

		std::vector<glm::vec3> m_Points;
		std::vector<Triangle> m_Triangles;
		std::vector<Box> m_Boxes;
	};

}
