#pragma once

/**
 * @file TerrainShape.h
 * @brief The collision shape of a sculpted terrain: its heights as they are, not a mesh of triangles. It is made at
 * once, whatever its resolution, and the ground can change while the game runs.
 */

#include "Terrain/Heightfield.h"

#include <glm/glm.hpp>

#include <memory>
#include <vector>

class btCollisionShape;
class btHeightfieldTerrainShape;

namespace Lunex {

	class TerrainShape {
	public:
		// Null: the scale turns it over, or leaves it without size
		static std::shared_ptr<TerrainShape> Make(const Terrain::Heightfield& heights, const glm::vec3& scale);
		~TerrainShape();

		// Takes the heights as they are now; `changed`: which ones were different. False: they no longer fit in this
		// shape (another size, or much higher or deeper than before), make another one
		bool Update(const Terrain::Heightfield& heights, Terrain::SampleRect& changed);
		uint64_t GetRevision() const { return m_Revision; }
		// Height of the middle of the shape over the origin of the terrain, already scaled
		float GetMiddle() const { return 0.5f * (m_Low + m_High) * m_Scale.y; }
		btCollisionShape* GetShape() const;

	private:
		TerrainShape() = default;

		std::vector<float> m_Heights;   // Bullet reads them from here
		std::unique_ptr<btHeightfieldTerrainShape> m_Shape;
		glm::vec3 m_Scale{ 1.0f };
		uint32_t m_Resolution = 0;
		float m_Size = 0.0f, m_Low = 0.0f, m_High = 0.0f;
		uint64_t m_Revision = 0;
	};

}
