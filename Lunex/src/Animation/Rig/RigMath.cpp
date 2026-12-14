#include "stpch.h"
#include "RigMath.h"

#include <cfloat>
#include <cmath>

namespace Lunex::Anim::RigMath {

	namespace {
		constexpr double kSqrt2 = 1.41421356237309504880;

		struct RotOrderInfo { short Axis[3]; short Parity; };
		const RotOrderInfo kRotOrders[] = {
			{ { 0, 1, 2 }, 0 }, // XYZ
			{ { 0, 2, 1 }, 1 }, // XZY
			{ { 1, 0, 2 }, 1 }, // YXZ
			{ { 1, 2, 0 }, 0 }, // YZX
			{ { 2, 0, 1 }, 0 }, // ZXY
			{ { 2, 1, 0 }, 1 }, // ZYX
		};
		const RotOrderInfo& OrderInfo(RotationMode order) {
			const int o = int(order);
			if (o < 1) return kRotOrders[0];
			if (o < 6) return kRotOrders[o - 1];
			return kRotOrders[5];
		}

		float Normalize(glm::vec3& v) {
			const float d = glm::dot(v, v);
			if (d > 1.0e-35f) {
				const float len = std::sqrt(d);
				v *= 1.0f / len;
				return len;
			}
			v = glm::vec3(0.0f);
			return 0.0f;
		}

		float Determinant3(const glm::mat4& m) {
			return m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) -
				m[1][0] * (m[0][1] * m[2][2] - m[0][2] * m[2][1]) +
				m[2][0] * (m[0][1] * m[1][2] - m[0][2] * m[1][1]);
		}

		void OrthoAxes(glm::vec3& v1, glm::vec3& v2, glm::vec3& v3, bool normalize) {
			const float lenSq1 = glm::dot(v1, v1);
			if (lenSq1 > 0.0f) {
				v2 += v1 * (-glm::dot(v2, v1) / lenSq1);
				v3 += v1 * (-glm::dot(v3, v1) / lenSq1);
				if (normalize) v1 *= 1.0f / std::sqrt(lenSq1);
			}
			glm::vec3 n2 = v2, n3 = v3;
			const float len2 = Normalize(n2);
			const float len3 = Normalize(n3);
			const float cosAngle = glm::dot(n2, n3);
			const float absCos = std::fabs(cosAngle);
			if (absCos > 1e-4f && absCos < 1.0f - FLT_EPSILON) {
				const float angle = std::acos(cosAngle);
				const float target = angle + (1.57079632679489661923f - angle) / 2;
				n2 += n3 * -cosAngle;
				n2 *= std::sin(target) / glm::length(n2);
				n2 += n3 * std::cos(target);
				const glm::vec3 tmp = glm::cross(n2, n3);
				n3 = glm::cross(tmp, n2);
				Normalize(n3);
				if (!normalize) {
					const float fac = std::sqrt(std::sin(angle));
					v2 = n2 * (len2 * fac);
					v3 = n3 * (len3 * fac);
				}
			}
			if (normalize) { v2 = n2; v3 = n3; }
		}
	}

	glm::mat3 AxisAngleNormalizedToMat3(const glm::vec3& axis, float angle) {
		const float s = std::sin(angle), c = std::cos(angle);
		const float ico = 1.0f - c;
		const glm::vec3 nsi = axis * s;
		const float n00 = (axis.x * axis.x) * ico, n01 = (axis.x * axis.y) * ico, n11 = (axis.y * axis.y) * ico;
		const float n02 = (axis.x * axis.z) * ico, n12 = (axis.y * axis.z) * ico, n22 = (axis.z * axis.z) * ico;
		glm::mat3 m;
		m[0][0] = n00 + c;  m[0][1] = n01 + nsi.z; m[0][2] = n02 - nsi.y;
		m[1][0] = n01 - nsi.z; m[1][1] = n11 + c;  m[1][2] = n12 + nsi.x;
		m[2][0] = n02 + nsi.y; m[2][1] = n12 - nsi.x; m[2][2] = n22 + c;
		return m;
	}

	glm::mat3 AxisAngleToMat3(const glm::vec3& axis, float angle) {
		glm::vec3 n = axis;
		if (Normalize(n) == 0.0f) return glm::mat3(1.0f);
		return AxisAngleNormalizedToMat3(n, angle);
	}

	glm::mat3 VecRollToMat3Normalized(const glm::vec3& nor, float roll) {
		const float SAFE = 6.1e-3f, CRITICAL = 2.5e-4f, CRIT2 = CRITICAL * CRITICAL;
		const float x = nor.x, y = nor.y, z = nor.z;
		float theta = 1.0f + y;
		const float thetaAlt = x * x + z * z;
		glm::mat3 b(0.0f);
		if (theta > SAFE || thetaAlt > CRIT2) {
			b[0][1] = -x; b[1][0] = x; b[1][1] = y; b[1][2] = z; b[2][1] = -z;
			if (theta <= SAFE) theta = thetaAlt * 0.5f + thetaAlt * thetaAlt * 0.125f;
			b[0][0] = 1 - x * x / theta;
			b[2][2] = 1 - z * z / theta;
			b[2][0] = b[0][2] = -x * z / theta;
		}
		else {
			b = glm::mat3(1.0f);
			b[0][0] = b[1][1] = -1.0f;
		}
		return AxisAngleNormalizedToMat3(nor, roll) * b;
	}

	glm::mat3 VecRollToMat3(const glm::vec3& dir, float roll) {
		glm::vec3 n = dir;
		Normalize(n);
		return VecRollToMat3Normalized(n, roll);
	}

	float Mat3VecToRoll(const glm::mat3& m, const glm::vec3& dir) {
		const glm::mat3 vecmat = VecRollToMat3(dir, 0.0f);
		const glm::mat3 rollmat = glm::inverse(vecmat) * m;
		return QuatSplitSwingTwist(Mat3ToQuat(rollmat), 1, nullptr, nullptr);
	}

	glm::mat3 EulerToMat3(const glm::vec3& e, RotationMode order) {
		const RotOrderInfo& R = OrderInfo(order);
		const short i = R.Axis[0], j = R.Axis[1], k = R.Axis[2];
		double ti, tj, th;
		if (R.Parity) { ti = -e[i]; tj = -e[j]; th = -e[k]; }
		else { ti = e[i]; tj = e[j]; th = e[k]; }
		const double ci = std::cos(ti), cj = std::cos(tj), ch = std::cos(th);
		const double si = std::sin(ti), sj = std::sin(tj), sh = std::sin(th);
		const double cc = ci * ch, cs = ci * sh, sc = si * ch, ss = si * sh;
		glm::mat3 M;
		M[i][i] = float(cj * ch);
		M[j][i] = float(sj * sc - cs);
		M[k][i] = float(sj * cc + ss);
		M[i][j] = float(cj * sh);
		M[j][j] = float(sj * ss + cc);
		M[k][j] = float(sj * cs - sc);
		M[i][k] = float(-sj);
		M[j][k] = float(cj * si);
		M[k][k] = float(cj * ci);
		return M;
	}

	namespace {
		// Blender's mat3_normalized_to_eulo2: the two Euler solutions of a rotation
		void Mat3ToEuler2(const glm::mat3& mat, glm::vec3& e1, glm::vec3& e2, RotationMode order) {
			const RotOrderInfo& R = OrderInfo(order);
			const short i = R.Axis[0], j = R.Axis[1], k = R.Axis[2];
			const float cy = std::hypot(mat[i][i], mat[i][j]);
			if (cy > 16.0f * FLT_EPSILON) {
				e1[i] = std::atan2(mat[j][k], mat[k][k]);
				e1[j] = std::atan2(-mat[i][k], cy);
				e1[k] = std::atan2(mat[i][j], mat[i][i]);
				e2[i] = std::atan2(-mat[j][k], -mat[k][k]);
				e2[j] = std::atan2(-mat[i][k], -cy);
				e2[k] = std::atan2(-mat[i][j], -mat[i][i]);
			}
			else {
				e1[i] = std::atan2(-mat[k][j], mat[j][j]);
				e1[j] = std::atan2(-mat[i][k], cy);
				e1[k] = 0.0f;
				e2 = e1;
			}
			if (R.Parity) { e1 = -e1; e2 = -e2; }
		}

		// Blender's compatible_eul (3.6+): wrap by whole turns past 180 degrees
		void CompatibleEuler(glm::vec3& eul, const glm::vec3& old) {
			const float pi = 3.14159265358979323846f, pi2 = 6.28318530717958647692f, halfPi = 1.57079632679489661923f;
			glm::vec3 deul;
			for (int i = 0; i < 3; i++) {
				deul[i] = eul[i] - old[i];
				if (deul[i] > pi) { eul[i] -= std::floor((deul[i] / pi2) + 0.5f) * pi2; deul[i] = eul[i] - old[i]; }
				else if (deul[i] < -pi) { eul[i] += std::floor((-deul[i] / pi2) + 0.5f) * pi2; deul[i] = eul[i] - old[i]; }
			}
			// One axis past 180 while the others stay under 90
			for (int i = 0, j = 1, k = 2; i < 3; j = k, k = i++) {
				if (std::fabs(deul[i]) > pi && std::fabs(deul[j]) < halfPi && std::fabs(deul[k]) < halfPi)
					eul[i] += deul[i] > 0.0f ? -pi2 : pi2;
			}
		}

		glm::mat3 Normalized3(const glm::mat3& m) {
			glm::mat3 r = m;
			for (int i = 0; i < 3; i++) { glm::vec3 c = r[i]; Normalize(c); r[i] = c; }
			return r;
		}
	}

	glm::vec3 Mat3ToEuler(const glm::mat3& m, RotationMode order) {
		glm::vec3 e1, e2;
		Mat3ToEuler2(Normalized3(m), e1, e2, order);
		const float d1 = std::fabs(e1[0]) + std::fabs(e1[1]) + std::fabs(e1[2]);
		const float d2 = std::fabs(e2[0]) + std::fabs(e2[1]) + std::fabs(e2[2]);
		return d1 > d2 ? e2 : e1;
	}

	void MakeEulerCompatible(glm::vec3& eul, const glm::vec3& previous) { CompatibleEuler(eul, previous); }

	glm::vec3 Mat3ToCompatibleEuler(const glm::mat3& m, const glm::vec3& old, RotationMode order) {
		glm::vec3 e1, e2;
		Mat3ToEuler2(Normalized3(m), e1, e2, order);
		CompatibleEuler(e1, old);
		CompatibleEuler(e2, old);
		const float d1 = std::fabs(e1[0] - old[0]) + std::fabs(e1[1] - old[1]) + std::fabs(e1[2] - old[2]);
		const float d2 = std::fabs(e2[0] - old[0]) + std::fabs(e2[1] - old[1]) + std::fabs(e2[2] - old[2]);
		return d1 > d2 ? e2 : e1;
	}

	glm::mat3 QuatToMat3(const Quat& q) {
		const double q0 = kSqrt2 * double(q[0]), q1 = kSqrt2 * double(q[1]);
		const double q2 = kSqrt2 * double(q[2]), q3 = kSqrt2 * double(q[3]);
		const double qda = q0 * q1, qdb = q0 * q2, qdc = q0 * q3;
		const double qaa = q1 * q1, qab = q1 * q2, qac = q1 * q3;
		const double qbb = q2 * q2, qbc = q2 * q3, qcc = q3 * q3;
		glm::mat3 m;
		m[0][0] = float(1.0 - qbb - qcc); m[0][1] = float(qdc + qab);  m[0][2] = float(-qdb + qac);
		m[1][0] = float(-qdc + qab);  m[1][1] = float(1.0 - qaa - qcc); m[1][2] = float(qda + qbc);
		m[2][0] = float(qdb + qac);   m[2][1] = float(-qda + qbc);  m[2][2] = float(1.0 - qaa - qbb);
		return m;
	}

	Quat QuatNormalized(const Quat& q) {
		const float len = std::sqrt(glm::dot(q, q));
		if (len != 0.0f) return q * (1.0f / len);
		return Quat(0.0f, 1.0f, 0.0f, 0.0f);   // Blender's normalize_qt for a zero quaternion
	}

	Quat Mat3NormalizedToQuat(const glm::mat3& in) {
		glm::mat3 mat = in;
		const float det = glm::determinant(mat);
		if (!std::isfinite(det)) mat = glm::mat3(1.0f);
		else if (det < 0.0f) mat = -mat;
		Quat q;
		if (mat[2][2] < 0.0f) {
			if (mat[0][0] > mat[1][1]) {
				const float trace = 1.0f + mat[0][0] - mat[1][1] - mat[2][2];
				float s = 2.0f * std::sqrt(trace);
				if (mat[1][2] < mat[2][1]) s = -s;
				q[1] = 0.25f * s; s = 1.0f / s;
				q[0] = (mat[1][2] - mat[2][1]) * s;
				q[2] = (mat[0][1] + mat[1][0]) * s;
				q[3] = (mat[2][0] + mat[0][2]) * s;
				if (trace == 1.0f && q[0] == 0.0f && q[2] == 0.0f && q[3] == 0.0f) q[1] = 1.0f;
			}
			else {
				const float trace = 1.0f - mat[0][0] + mat[1][1] - mat[2][2];
				float s = 2.0f * std::sqrt(trace);
				if (mat[2][0] < mat[0][2]) s = -s;
				q[2] = 0.25f * s; s = 1.0f / s;
				q[0] = (mat[2][0] - mat[0][2]) * s;
				q[1] = (mat[0][1] + mat[1][0]) * s;
				q[3] = (mat[1][2] + mat[2][1]) * s;
				if (trace == 1.0f && q[0] == 0.0f && q[1] == 0.0f && q[3] == 0.0f) q[2] = 1.0f;
			}
		}
		else {
			if (mat[0][0] < -mat[1][1]) {
				const float trace = 1.0f - mat[0][0] - mat[1][1] + mat[2][2];
				float s = 2.0f * std::sqrt(trace);
				if (mat[0][1] < mat[1][0]) s = -s;
				q[3] = 0.25f * s; s = 1.0f / s;
				q[0] = (mat[0][1] - mat[1][0]) * s;
				q[1] = (mat[2][0] + mat[0][2]) * s;
				q[2] = (mat[1][2] + mat[2][1]) * s;
				if (trace == 1.0f && q[0] == 0.0f && q[1] == 0.0f && q[2] == 0.0f) q[3] = 1.0f;
			}
			else {
				const float trace = 1.0f + mat[0][0] + mat[1][1] + mat[2][2];
				float s = 2.0f * std::sqrt(trace);
				q[0] = 0.25f * s; s = 1.0f / s;
				q[1] = (mat[1][2] - mat[2][1]) * s;
				q[2] = (mat[2][0] - mat[0][2]) * s;
				q[3] = (mat[0][1] - mat[1][0]) * s;
				if (trace == 1.0f && q[1] == 0.0f && q[2] == 0.0f && q[3] == 0.0f) q[0] = 1.0f;
			}
		}
		const float lenSq = glm::dot(q, q);
		if (std::fabs(lenSq - 1.0f) >= 0.0002f * 3) q = QuatNormalized(q);
		return q;
	}

	Quat Mat3ToQuat(const glm::mat3& m) { return Mat3NormalizedToQuat(Normalized3(m)); }

	Quat QuatMul(const Quat& a, const Quat& b) {
		return Quat(
			a[0] * b[0] - a[1] * b[1] - a[2] * b[2] - a[3] * b[3],
			a[0] * b[1] + a[1] * b[0] + a[2] * b[3] - a[3] * b[2],
			a[0] * b[2] + a[2] * b[0] + a[3] * b[1] - a[1] * b[3],
			a[0] * b[3] + a[3] * b[0] + a[1] * b[2] - a[2] * b[1]);
	}

	Quat QuatInterpolate(const Quat& a, const Quat& bIn, float t) {
		Quat b = bIn;
		float cosom = glm::dot(a, b);
		if (cosom < 0.0f) { cosom = -cosom; b = -b; }
		float w0, w1;
		if ((1.0f - cosom) > 0.0001f) {
			const float omega = std::acos(cosom);
			const float sinom = std::sin(omega);
			w0 = std::sin((1.0f - t) * omega) / sinom;
			w1 = std::sin(t * omega) / sinom;
		}
		else { w0 = 1.0f - t; w1 = t; }
		return a * w0 + b * w1;
	}

	Quat AxisAngleToQuat(const glm::vec3& axis, float angle) {
		glm::vec3 n = axis;
		if (Normalize(n) == 0.0f) return Quat(1.0f, 0.0f, 0.0f, 0.0f);
		const float s = std::sin(angle * 0.5f);
		return Quat(std::cos(angle * 0.5f), n.x * s, n.y * s, n.z * s);
	}

	void QuatToAxisAngle(const Quat& qIn, glm::vec3& axis, float& angle) {
		const Quat q = QuatNormalized(qIn);
		const float ha = std::acos(glm::clamp(q[0], -1.0f, 1.0f));
		const float si = std::sin(ha);
		angle = ha * 2.0f;
		if (std::fabs(si) < 0.0005f) { axis = glm::vec3(0.0f, 1.0f, 0.0f); return; }
		axis = glm::vec3(q[1], q[2], q[3]) / si;
		if (glm::dot(axis, axis) < 1e-12f) axis = glm::vec3(0.0f, 1.0f, 0.0f);
	}

	float QuatSplitSwingTwist(const Quat& qIn, int axis, Quat* swing, Quat* twist) {
		const Quat q = qIn[0] < 0 ? -qIn : qIn;
		const float t = std::atan2(q[axis + 1], q[0]);
		if (swing || twist) {
			const float s = std::sin(t), c = std::cos(t);
			if (swing) {
				Quat inv(c, 0.0f, 0.0f, 0.0f);
				inv[axis + 1] = -s;
				*swing = QuatMul(q, inv);
			}
			if (twist) {
				Quat tw(c, 0.0f, 0.0f, 0.0f);
				tw[axis + 1] = s;
				*twist = tw;
			}
		}
		return 2.0f * t;
	}

	void OrthogonalizeStable(glm::mat4& m, int axis, bool normalize) {
		glm::vec3 a(m[0]), b(m[1]), c(m[2]);
		switch (axis) {
		case 0: OrthoAxes(a, b, c, normalize); break;
		case 1: OrthoAxes(b, a, c, normalize); break;
		default: OrthoAxes(c, a, b, normalize); break;
		}
		m[0] = glm::vec4(a, m[0][3]);
		m[1] = glm::vec4(b, m[1][3]);
		m[2] = glm::vec4(c, m[2][3]);
	}

	glm::vec3 MatToSize(const glm::mat4& m) {
		return { glm::length(glm::vec3(m[0])), glm::length(glm::vec3(m[1])), glm::length(glm::vec3(m[2])) };
	}

	float MatToVolumeScale(const glm::mat4& m) { return Determinant3(m); }

	glm::vec3 MatToSizeFixShear(const glm::mat4& m) {
		glm::vec3 size = MatToSize(m);
		const float volume = size.x * size.y * size.z;
		if (volume != 0.0f) size *= std::cbrt(std::fabs(MatToVolumeScale(m) / volume));
		return size;
	}

	glm::vec3 NormalizeAxes(glm::mat4& m) {
		glm::vec3 scale;
		for (int i = 0; i < 3; i++) {
			glm::vec3 c(m[i]);
			scale[i] = Normalize(c);
			m[i] = glm::vec4(c, scale[i] != 0.0f ? m[i][3] / scale[i] : m[i][3]);
		}
		return scale;
	}

	void RescaleAxes(glm::mat4& m, const glm::vec3& s) {
		for (int i = 0; i < 3; i++) {
			m[i][0] *= s[i]; m[i][1] *= s[i]; m[i][2] *= s[i];
		}
	}

	void Decompose(const glm::mat4& m, glm::vec3& loc, glm::mat3& rot, glm::vec3& size) {
		loc = glm::vec3(m[3]);
		glm::mat3 r(m);
		for (int i = 0; i < 3; i++) { glm::vec3 c = r[i]; size[i] = Normalize(c); r[i] = c; }
		if (glm::determinant(glm::mat3(m)) < 0.0f) { r = -r; size = -size; }
		rot = r;
	}

	glm::mat4 Compose(const glm::vec3& loc, const glm::mat3& rot, const glm::vec3& size) {
		glm::mat4 m(1.0f);
		for (int i = 0; i < 3; i++) m[i] = glm::vec4(rot[i] * size[i], 0.0f);
		m[3] = glm::vec4(loc, 1.0f);
		return m;
	}

	glm::mat4 BlendMatrices(const glm::mat4& a, const glm::mat4& b, float t) {
		// Blender's interp_m4_m4m4: polar decomposition, quaternion slerp, linear scale/loc
		glm::vec3 la, lb, sa, sb;
		glm::mat3 ra, rb;
		Decompose(a, la, ra, sa);
		Decompose(b, lb, rb, sb);
		const Quat qa = Mat3NormalizedToQuat(ra), qb = Mat3NormalizedToQuat(rb);
		const Quat q = QuatInterpolate(qa, qb, t);
		return Compose(glm::mix(la, lb, t), QuatToMat3(QuatNormalized(q)), glm::mix(sa, sb, t));
	}
}
