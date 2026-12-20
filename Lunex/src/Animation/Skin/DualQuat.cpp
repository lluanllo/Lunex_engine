#include "stpch.h"
#include "DualQuat.h"

#include <glm/gtc/quaternion.hpp>

#include <cmath>

namespace Lunex::Anim {

	glm::mat4 PackDualQuat(const glm::mat4& bone) {
		const glm::mat3 m(bone);
		// Polar decomposition M = R S (S symmetric), in double: FBX bones carry scales of 0.01 - 100.
		// A mirrored bone keeps a proper rotation and the mirroring goes into S
		glm::dmat3 r(m);
		const double det = glm::determinant(r);
		if (std::abs(det) < 1e-30) r = glm::dmat3(1.0);
		else {
			r *= (det < 0.0 ? -1.0 : 1.0) / std::cbrt(std::abs(det));
			for (int i = 0; i < 32; i++) {
				const glm::dmat3 next = 0.5 * (r + glm::transpose(glm::inverse(r)));
				double change = 0.0;
				for (int c = 0; c < 3; c++) change += glm::dot(next[c] - r[c], next[c] - r[c]);
				r = next;
				if (change < 1e-24) break;
			}
		}
		const glm::dmat3 s = glm::transpose(r) * glm::dmat3(m);
		const glm::dquat q = glm::normalize(glm::quat_cast(r));
		const glm::dvec3 t(bone[3]), v(q.x, q.y, q.z);
		const glm::dvec3 dual = 0.5 * (t * q.w + glm::cross(t, v));   // 1/2 (0, t) q

		glm::mat4 out;
		out[0] = glm::vec4(q.x, q.y, q.z, q.w);
		out[1] = glm::vec4(dual, -0.5 * glm::dot(t, v));
		out[2] = glm::vec4(s[0][0], s[1][1], s[2][2], 0.5 * (s[1][0] + s[0][1]));
		out[3] = glm::vec4(0.5 * (s[2][0] + s[0][2]), 0.5 * (s[2][1] + s[1][2]), 0.0f, 2.0f);
		return out;
	}

	std::vector<glm::mat4> PackDualQuats(const std::vector<glm::mat4>& bones) {
		std::vector<glm::mat4> out;
		out.reserve(bones.size());
		for (const glm::mat4& b : bones) out.push_back(PackDualQuat(b));
		return out;
	}

	void DualQuatBlend::Add(const glm::mat4& b, float w) {
		if (w <= 0.0f) return;
		if (m_Pivot == glm::vec4(0.0f)) m_Pivot = b[0];
		// q and -q are the same rotation: all on the side of the first influence
		const float k = glm::dot(m_Pivot, b[0]) < 0.0f ? -w : w;
		m_Real += b[0] * k;
		m_Dual += b[1] * k;
		m_Scale += glm::mat3(b[2].x, b[2].w, b[3].x, b[2].w, b[2].y, b[3].y, b[3].x, b[3].y, b[2].z) * w;
	}

	glm::mat4 DualQuatBlend::Matrix() const {
		const float n = glm::length(m_Real);
		if (n < 1e-12f) return glm::mat4(1.0f);
		const glm::vec4 r = m_Real / n, d = m_Dual / n;
		const glm::vec3 rv(r), dv(d);
		glm::mat4 out(glm::mat3_cast(glm::quat(r.w, r.x, r.y, r.z)) * m_Scale);
		out[3] = glm::vec4(2.0f * (r.w * dv - d.w * rv + glm::cross(rv, dv)), 1.0f);
		return out;
	}
}
