#pragma once

/**
 * @file DualQuat.h
 * @brief Dual quaternion skinning (Blender's "Preserve Volume"): twisted joints keep their
 * thickness instead of collapsing like a candy wrapper.
 *
 * A bone matrix M = T R S travels to the GPU in the same 16 floats as before: the rotation and
 * the translation as a dual quaternion (columns 0 and 1), the symmetric scale in columns 2 and
 * 3, and 2 in the last element as the mark (an ordinary matrix has 1 there). The skin functions
 * of the shaders see the mark and blend dual quaternions (dualquat.glsl is this code in GLSL).
 */

#include <glm/glm.hpp>

#include <vector>

namespace Lunex::Anim {

	glm::mat4 PackDualQuat(const glm::mat4& bone);
	std::vector<glm::mat4> PackDualQuats(const std::vector<glm::mat4>& bones);
	inline bool IsDualQuat(const glm::mat4& packed) { return packed[3][3] > 1.5f; }

	// Sums influences of packed bones; Matrix() is the skinning matrix of the vertex
	class DualQuatBlend {
	public:
		void Add(const glm::mat4& packed, float weight);
		glm::mat4 Matrix() const;

	private:
		glm::vec4 m_Real{ 0.0f }, m_Dual{ 0.0f }, m_Pivot{ 0.0f };   // x y z w
		glm::mat3 m_Scale{ 0.0f };
	};
}
