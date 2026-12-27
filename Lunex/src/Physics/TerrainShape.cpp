#include "stpch.h"
#include "TerrainShape.h"

#include <BulletCollision/CollisionShapes/btHeightfieldTerrainShape.h>

#include <algorithm>

namespace Lunex {

	std::shared_ptr<TerrainShape> TerrainShape::Make(const Terrain::Heightfield& heights, const glm::vec3& scale) {
		if (scale.x <= 0.0f || scale.y <= 0.0f || scale.z <= 0.0f) return nullptr;
		std::shared_ptr<TerrainShape> made(new TerrainShape());
		made->m_Heights = heights.GetHeights();
		made->m_Scale = scale;
		made->m_Resolution = heights.GetResolution();
		made->m_Size = heights.GetSize();
		made->m_Revision = heights.GetRevision();
		// (room for holes and hills: its box cannot grow)
		const glm::vec2 range = heights.GetHeightRange();
		const float room = 4.0f + 0.15f * (range.y - range.x);
		made->m_Low = range.x - room;
		made->m_High = range.y + room;
		const int side = static_cast<int>(made->m_Resolution);
		made->m_Shape = std::make_unique<btHeightfieldTerrainShape>(side, side, made->m_Heights.data(), made->m_Low, made->m_High, 1, false);
		const float spacing = heights.GetSpacing();
		made->m_Shape->setLocalScaling({ spacing * scale.x, scale.y, spacing * scale.z });
		made->m_Shape->setMargin(0.04f);
		return made;
	}

	TerrainShape::~TerrainShape() = default;

	btCollisionShape* TerrainShape::GetShape() const { return m_Shape.get(); }

	bool TerrainShape::Update(const Terrain::Heightfield& heights, Terrain::SampleRect& changed) {
		changed = {};
		if (heights.GetResolution() != m_Resolution || heights.GetSize() != m_Size) return false;
		const std::vector<float>& now = heights.GetHeights();
		const int side = static_cast<int>(m_Resolution);
		glm::ivec2 lo(side), hi(-1);
		for (int z = 0; z < side; z++) {
			const size_t row = static_cast<size_t>(z) * side;
			for (int x = 0; x < side; x++) {
				const float h = now[row + x];
				if (h == m_Heights[row + x]) continue;
				if (h < m_Low || h > m_High) return false;
				m_Heights[row + x] = h;
				lo = glm::min(lo, glm::ivec2(x, z));
				hi = glm::max(hi, glm::ivec2(x, z));
			}
		}
		if (hi.x >= 0) { changed.Min = lo; changed.Max = hi; }
		m_Revision = heights.GetRevision();
		return true;
	}

}
