#pragma once

/**
 * @file RigMath.h
 * @brief The rotation and matrix helpers rigging needs, written to give the same numbers as
 * Blender: bone orientation from a direction and a roll, every Euler order, axis-angle,
 * quaternions (w first, like Blender), the "stable" orthogonalisation used by the scale
 * inheritance modes, and swing/twist splitting.
 *
 * Matrices are glm column-major, which is also Blender's layout: m[0] is the X axis.
 */

#include <glm/glm.hpp>

namespace Lunex::Anim {

	// Blender's rotation modes; values match Blender's (AxisAngle -1, Quaternion 0, eulers 1..6)
	enum class RotationMode : int8_t {
		AxisAngle = -1, Quaternion = 0,
		XYZ = 1, XZY = 2, YXZ = 3, YZX = 4, ZXY = 5, ZYX = 6
	};

	// Quaternion stored like Blender: (w, x, y, z)
	using Quat = glm::vec4;

	namespace RigMath {
		// Orientation of a bone pointing along `dir` (Y axis) rotated by `roll` around it
		glm::mat3 VecRollToMat3(const glm::vec3& dir, float roll);
		glm::mat3 VecRollToMat3Normalized(const glm::vec3& nor, float roll);
		// Roll of an orientation around a bone direction (inverse of the above)
		float Mat3VecToRoll(const glm::mat3& m, const glm::vec3& dir);

		glm::mat3 EulerToMat3(const glm::vec3& e, RotationMode order);
		glm::vec3 Mat3ToEuler(const glm::mat3& m, RotationMode order);
		// Euler for `m` closest to `previous` (avoids flips when keying)
		glm::vec3 Mat3ToCompatibleEuler(const glm::mat3& m, const glm::vec3& previous, RotationMode order);
		// Blender's compatible_eul: moves `eul` by whole turns to be closest to `previous`
		void MakeEulerCompatible(glm::vec3& eul, const glm::vec3& previous);

		glm::mat3 AxisAngleToMat3(const glm::vec3& axis, float angle);
		glm::mat3 AxisAngleNormalizedToMat3(const glm::vec3& axis, float angle);

		glm::mat3 QuatToMat3(const Quat& q);         // q must be normalized
		Quat Mat3ToQuat(const glm::mat3& m);         // normalizes the matrix first
		Quat Mat3NormalizedToQuat(const glm::mat3& m);
		Quat QuatNormalized(const Quat& q);
		Quat QuatMul(const Quat& a, const Quat& b);
		Quat QuatInterpolate(const Quat& a, const Quat& b, float t);   // shortest-path slerp
		Quat AxisAngleToQuat(const glm::vec3& axis, float angle);
		void QuatToAxisAngle(const Quat& q, glm::vec3& axis, float& angle);
		// Twist angle of q around `axis` (0..2); swing/twist outputs are optional
		float QuatSplitSwingTwist(const Quat& q, int axis, Quat* swing, Quat* twist);

		// Rotation of a 4x4 transform made orthogonal around one axis, keeping that axis
		void OrthogonalizeStable(glm::mat4& m, int axis, bool normalize);
		glm::vec3 MatToSize(const glm::mat4& m);
		glm::vec3 MatToSizeFixShear(const glm::mat4& m);
		float MatToVolumeScale(const glm::mat4& m);
		glm::vec3 NormalizeAxes(glm::mat4& m);   // returns the lengths it divided by
		void RescaleAxes(glm::mat4& m, const glm::vec3& scale);

		// Location, rotation and scale of a matrix (rotation as a normalized 3x3)
		void Decompose(const glm::mat4& m, glm::vec3& loc, glm::mat3& rot, glm::vec3& size);
		glm::mat4 Compose(const glm::vec3& loc, const glm::mat3& rot, const glm::vec3& size);

		// Blender's interpolation of two transforms (used by constraint influence)
		glm::mat4 BlendMatrices(const glm::mat4& a, const glm::mat4& b, float t);
	}
}
