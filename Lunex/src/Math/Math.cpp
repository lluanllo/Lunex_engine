#include "stpch.h"
#include "Math.h"

#define GLM_ENABLE_EXPERIMENTAL
#include <glm/gtx/matrix_decompose.hpp>

namespace Lunex::Math {
	bool DecomposeTransform(const glm::mat4& transform, glm::vec3& translation, glm::vec3& rotation, glm::vec3& scale) {
		// From glm::decompose in matrix_decompose.inl
		
		using namespace glm;
		using T = float;
		
		mat4 LocalMatrix(transform);
		
		// Normalize the matrix.
		if (epsilonEqual(LocalMatrix[3][3], static_cast<float>(0), epsilon<T>()))
			return false;
		
		// First, isolate perspective.  This is the messiest.
		if (
			epsilonNotEqual(LocalMatrix[0][3], static_cast<T>(0), epsilon<T>()) ||
			epsilonNotEqual(LocalMatrix[1][3], static_cast<T>(0), epsilon<T>()) ||
			epsilonNotEqual(LocalMatrix[2][3], static_cast<T>(0), epsilon<T>()))
		{
			// Clear the perspective partition
			LocalMatrix[0][3] = LocalMatrix[1][3] = LocalMatrix[2][3] = static_cast<T>(0);
			LocalMatrix[3][3] = static_cast<T>(1);
		}
		
		// Next take care of translation (easy).
		translation = vec3(LocalMatrix[3]);
		LocalMatrix[3] = vec4(0, 0, 0, LocalMatrix[3].w);
		
		vec3 Row[3], Pdum3;
		
		// Now get scale and shear.
		for (length_t i = 0; i < 3; ++i)
			for (length_t j = 0; j < 3; ++j)
				Row[i][j] = LocalMatrix[i][j];
		
		// Compute X scale factor and normalize first row.
		scale.x = length(Row[0]);
		Row[0] = detail::scale(Row[0], static_cast<T>(1));
		scale.y = length(Row[1]);
		Row[1] = detail::scale(Row[1], static_cast<T>(1));
		scale.z = length(Row[2]);
		Row[2] = detail::scale(Row[2], static_cast<T>(1));
		
		// A mirrored matrix: one axis is negative (which one cannot be told from the matrix)
		Pdum3 = cross(Row[1], Row[2]);
		if (dot(Row[0], Pdum3) < 0) {
			scale.x = -scale.x;
			Row[0] = -Row[0];
		}
		
		// X is measured after undoing Z, so that looking straight along an axis (Y at 90 degrees, where X
		// and Z turn around the same line) still gives angles that make this rotation
		rotation.y = atan2(-Row[0][2], length(vec2(Row[0][0], Row[0][1])));
		rotation.z = atan2(Row[0][1], Row[0][0]);
		const T sinZ = sin(rotation.z), cosZ = cos(rotation.z);
		rotation.x = atan2(sinZ * Row[2][0] - cosZ * Row[2][1], cosZ * Row[1][1] - sinZ * Row[1][0]);
		return true;
	}
}