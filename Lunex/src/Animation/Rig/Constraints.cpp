#include "stpch.h"
#include "Constraints.h"
#include "IKSolver.h"

#include <algorithm>
#include <cfloat>
#include <cmath>

namespace Lunex::Anim {

	namespace {
		constexpr float kPi = 3.14159265358979323846f;

		RotationMode EulerOrderOf(RotationMode mode) {
			return int(mode) > 0 ? mode : RotationMode::XYZ;
		}

		// Blender's mat4_to_loc_rot_size
		void ToLocRotSize(const glm::mat4& m, glm::vec3& loc, glm::mat3& rot, glm::vec3& size) {
			RigMath::Decompose(m, loc, rot, size);
		}

		glm::mat4 FromLocRotSize(const glm::vec3& loc, const glm::mat3& rot, const glm::vec3& size) {
			return RigMath::Compose(loc, rot, size);
		}

		glm::vec3 MatToEuler(const glm::mat4& m, RotationMode order) {
			return RigMath::Mat3ToEuler(glm::mat3(m), EulerOrderOf(order));
		}

		glm::mat4 FromLocEulerSize(const glm::vec3& loc, const glm::vec3& eul, const glm::vec3& size, RotationMode order) {
			return RigMath::Compose(loc, RigMath::EulerToMat3(eul, EulerOrderOf(order)), size);
		}

		// Rotation of `m`'s 3x3 by `r` keeping the translation (Blender's mul_m4_m3m4 into itself)
		void RotateInPlace(glm::mat4& m, const glm::mat3& r) {
			const glm::mat3 res = r * glm::mat3(m);
			for (int i = 0; i < 3; i++) m[i] = glm::vec4(res[i], m[i][3]);
		}

		void RotateEuler(glm::vec3& beul, RotationMode order, int axis, float angle) {
			glm::vec3 e(0.0f);
			e[axis] = angle;
			const glm::mat3 m1 = RigMath::EulerToMat3(e, order);
			const glm::mat3 m2 = RigMath::EulerToMat3(beul, order);
			beul = RigMath::Mat3ToEuler(m2 * m1, order);
		}

		void CompatibleEuler(glm::vec3& eul, const glm::vec3& old) {
			// Same as RigMath's compatible step, applied to an existing euler
			const glm::mat3 m = RigMath::EulerToMat3(eul, RotationMode::XYZ);
			(void)m;
			const float piThresh = 5.1f, pi2 = 2.0f * kPi;
			glm::vec3 deul;
			for (int i = 0; i < 3; i++) {
				deul[i] = eul[i] - old[i];
				if (deul[i] > piThresh) { eul[i] -= std::floor((deul[i] / pi2) + 0.5f) * pi2; deul[i] = eul[i] - old[i]; }
				else if (deul[i] < -piThresh) { eul[i] += std::floor((-deul[i] / pi2) + 0.5f) * pi2; deul[i] = eul[i] - old[i]; }
			}
			if (std::fabs(deul[0]) > 3.2f && std::fabs(deul[1]) < 1.6f && std::fabs(deul[2]) < 1.6f) eul[0] += deul[0] > 0.0f ? -pi2 : pi2;
			if (std::fabs(deul[1]) > 3.2f && std::fabs(deul[2]) < 1.6f && std::fabs(deul[0]) < 1.6f) eul[1] += deul[1] > 0.0f ? -pi2 : pi2;
			if (std::fabs(deul[2]) > 3.2f && std::fabs(deul[0]) < 1.6f && std::fabs(deul[1]) < 1.6f) eul[2] += deul[2] > 0.0f ? -pi2 : pi2;
		}

		float WrapAngle(float a) {
			const float b = a + kPi;
			return b - std::floor(b / (2.0f * kPi)) * (2.0f * kPi) - kPi;
		}

		float ClampAngle(float angle, float mn, float mx) {
			if ((mx - mn) >= 2.0f * kPi) return angle;
			if (mx <= mn) return mn;
			const float minW = WrapAngle(mn - angle);
			const float maxW = WrapAngle(mx - angle);
			if (minW < maxW) return angle + std::clamp(0.0f, minW, maxW);
			if (maxW >= 0.0f || minW <= 0.0f) return angle;
			if (std::fabs(maxW) < std::fabs(minW)) return angle + maxW;
			return angle + minW;
		}

		glm::vec3 AxisVector(TrackAxis a) {
			switch (a) {
			case TrackAxis::X: return { 1, 0, 0 };
			case TrackAxis::Y: return { 0, 1, 0 };
			case TrackAxis::Z: return { 0, 0, 1 };
			case TrackAxis::NegX: return { -1, 0, 0 };
			case TrackAxis::NegY: return { 0, -1, 0 };
			default: return { 0, 0, -1 };
			}
		}

		glm::vec3 Project(const glm::vec3& v, const glm::vec3& onto) {
			const float d = glm::dot(onto, onto);
			if (d == 0.0f) return glm::vec3(0.0f);
			return onto * (glm::dot(v, onto) / d);
		}

		glm::vec3 SafeNormalize(const glm::vec3& v, float* len = nullptr) {
			const float l2 = glm::dot(v, v);
			if (l2 > 1.0e-35f) {
				const float l = std::sqrt(l2);
				if (len) *len = l;
				return v / l;
			}
			if (len) *len = 0.0f;
			return glm::vec3(0.0f);
		}

		glm::vec3 OrthoVector(const glm::vec3& v) {
			const glm::vec3 a = std::fabs(v.x) < 0.9f ? glm::vec3(1, 0, 0) : glm::vec3(0, 1, 0);
			return glm::cross(v, a);
		}

		void DampTrack(glm::mat4& matrix, const glm::vec3& tarvecIn, TrackAxis axis) {
			float tlen;
			const glm::vec3 tarvec = SafeNormalize(tarvecIn, &tlen);
			if (tlen == 0.0f) return;
			glm::vec3 obvec = glm::mat3(matrix) * AxisVector(axis);
			float olen;
			obvec = SafeNormalize(obvec, &olen);
			if (olen == 0.0f) obvec = AxisVector(axis);
			const glm::vec3 obloc(matrix[3]);
			glm::vec3 raxis = glm::cross(obvec, tarvec);
			const float rcos = glm::dot(obvec, tarvec);
			float rsin;
			raxis = SafeNormalize(raxis, &rsin);
			glm::mat3 rmat(1.0f);
			if (rsin > FLT_EPSILON) {
				const float ang = std::atan2(rsin, rcos);
				rmat = RigMath::AxisAngleNormalizedToMat3(raxis, ang);
			}
			else if (rcos < 0.0f) {
				raxis = SafeNormalize(OrthoVector(obvec));
				rmat = RigMath::AxisAngleNormalizedToMat3(raxis, kPi);
			}
			RotateInPlace(matrix, rmat);
			matrix[3] = glm::vec4(obloc, 1.0f);
		}

		int BasisCross(int n, int m) {
			switch (n - m) {
			case 1: case -2: return 1;
			case -1: case 2: return -1;
			default: return 0;
			}
		}

		glm::mat3 VecToMat(const glm::vec3& vec, const glm::vec3& targetUp, int axis, int upflag, bool targetZ) {
			float len;
			glm::vec3 n = SafeNormalize(vec, &len);
			if (len == 0.0f) n = { 0.0f, 0.0f, 1.0f };
			if (axis > 2) axis -= 3;
			else n = -n;
			const glm::vec3 u = targetZ ? targetUp : glm::vec3(0.0f, 0.0f, 1.0f);
			glm::vec3 proj = u - Project(u, n);
			float plen;
			proj = SafeNormalize(proj, &plen);
			if (plen == 0.0f) proj = { 0.0f, 1.0f, 0.0f };
			const glm::vec3 right = SafeNormalize(glm::cross(proj, n));
			glm::mat3 m(1.0f);
			if (axis != upflag) {
				const int rightIndex = 3 - axis - upflag;
				const float neg = float(BasisCross(axis, upflag));
				m[rightIndex] = neg * right;
				m[upflag] = proj;
				m[axis] = n;
			}
			return m;
		}

		// Polar decomposition M = U P (U orthogonal) by Higham's iteration
		void PolarDecompose(const glm::mat3& m, glm::mat3& U, glm::mat3& P) {
			U = m;
			if (std::fabs(glm::determinant(m)) < 1e-12f) {
				// Singular: fall back to normalized columns
				for (int i = 0; i < 3; i++) U[i] = SafeNormalize(m[i]);
			}
			else {
				for (int it = 0; it < 30; it++) {
					const glm::mat3 next = 0.5f * (U + glm::transpose(glm::inverse(U)));
					float d = 0.0f;
					for (int c = 0; c < 3; c++) for (int r = 0; r < 3; r++) d = std::max(d, std::fabs(next[c][r] - U[c][r]));
					U = next;
					if (d < 1e-7f) break;
				}
			}
			P = glm::transpose(U) * m;
		}

		// Blender's BKE_driver_target_matrix_to_rot_channels with pseudo-angles for quaternions
		glm::vec3 RotationChannels(const glm::mat4& m, RotationMode autoOrder, uint8_t mode) {
			if (mode == 0) return MatToEuler(m, autoOrder);
			if (mode <= 6) return MatToEuler(m, RotationMode(mode));
			auto pseudo = [](float v) { return 2.0f * std::asin(std::clamp(v, -1.0f, 1.0f)); };
			const Quat raw = RigMath::Mat3ToQuat(glm::mat3(m));
			if (mode == 7) return { pseudo(raw[1]), pseudo(raw[2]), pseudo(raw[3]) };
			const int axis = mode - 8;
			Quat swing;
			const float twist = RigMath::QuatSplitSwingTwist(raw, axis, &swing, nullptr);
			glm::vec3 out(pseudo(swing[1]), pseudo(swing[2]), pseudo(swing[3]));
			out[axis] = twist;
			return out;
		}

		RotationMode BoneOrder(const Pose& pose, int bone) {
			return bone >= 0 ? EulerOrderOf(pose.Channels[bone].Mode) : RotationMode::XYZ;
		}
	}

	namespace ConstraintMath {

		glm::mat4 Interpolate(const glm::mat4& A, const glm::mat4& B, float t) {
			glm::mat3 UA, PA, UB, PB;
			PolarDecompose(glm::mat3(A), UA, PA);
			PolarDecompose(glm::mat3(B), UB, PB);
			if (glm::determinant(UA) < 0.0f) { UA = -UA; PA = -PA; }
			if (glm::determinant(UB) < 0.0f) { UB = -UB; PB = -PB; }
			Quat qa = RigMath::Mat3ToQuat(UA), qb = RigMath::Mat3ToQuat(UB);
			float cosom = glm::dot(qa, qb);
			if (cosom < 0.0f) { cosom = -cosom; qa = -qa; }
			float sc1, sc2;
			if ((1.0f - cosom) > 0.0001f) {
				const float omega = std::acos(cosom), sinom = std::sin(omega);
				sc1 = std::sin((1.0f - t) * omega) / sinom;
				sc2 = std::sin(t * omega) / sinom;
			}
			else { sc1 = 1.0f - t; sc2 = t; }
			const Quat q = qa * sc1 + qb * sc2;
			const glm::mat3 U = RigMath::QuatToMat3(q);
			glm::mat3 P;
			for (int i = 0; i < 3; i++) P[i] = glm::mix(PA[i], PB[i], t);
			glm::mat4 R(U * P);
			R[3] = glm::vec4(glm::mix(glm::vec3(A[3]), glm::vec3(B[3]), t), 1.0f);
			return R;
		}

		void ConvertSpace(const Armature& arm, const Pose& pose, const RigContext& ctx, int bone, int ownerBone,
			glm::mat4& mat, ConstraintSpace from, ConstraintSpace to) {
			if (from == to) return;
			if (bone < 0) {
				// Objects: world is the only meaningful space here
				return;
			}
			switch (from) {
			case ConstraintSpace::World:
				mat = glm::inverse(ctx.ObjectMatrix) * mat;
				if (to == ConstraintSpace::Local || to == ConstraintSpace::LocalWithParent || to == ConstraintSpace::LocalOwnerOrient)
					ConvertSpace(arm, pose, ctx, bone, ownerBone, mat, ConstraintSpace::Pose, to);
				break;
			case ConstraintSpace::Pose:
				if (to == ConstraintSpace::Local) mat = pose.PoseToChannel(arm, bone, mat);
				else if (to == ConstraintSpace::LocalOwnerOrient) {
					mat = pose.PoseToChannel(arm, bone, mat);
					ConvertSpace(arm, pose, ctx, bone, ownerBone, mat, ConstraintSpace::Local, to);
				}
				else if (to == ConstraintSpace::LocalWithParent) mat = arm.Bones[bone].InverseRest * mat;
				else {
					mat = ctx.ObjectMatrix * mat;
					if (to != ConstraintSpace::World) ConvertSpace(arm, pose, ctx, bone, ownerBone, mat, ConstraintSpace::World, to);
				}
				break;
			case ConstraintSpace::Local:
				if (to == ConstraintSpace::LocalOwnerOrient) {
					glm::mat4 diff = arm.Bones[bone].RestMatrix;
					if (ownerBone >= 0) diff = arm.Bones[ownerBone].InverseRest * diff;
					diff[3] = glm::vec4(0.0f, 0.0f, 0.0f, 1.0f);
					mat = diff * mat * glm::inverse(diff);
				}
				else {
					mat = pose.ChannelToPose(arm, bone, mat);
					if (to == ConstraintSpace::World || to == ConstraintSpace::LocalWithParent || to == ConstraintSpace::Custom)
						ConvertSpace(arm, pose, ctx, bone, ownerBone, mat, ConstraintSpace::Pose, to);
				}
				break;
			case ConstraintSpace::LocalOwnerOrient: {
				glm::mat4 diff = arm.Bones[bone].RestMatrix;
				if (ownerBone >= 0) diff = arm.Bones[ownerBone].InverseRest * diff;
				diff[3] = glm::vec4(0.0f, 0.0f, 0.0f, 1.0f);
				mat = glm::inverse(diff) * mat * diff;
				if (to != ConstraintSpace::Local) ConvertSpace(arm, pose, ctx, bone, ownerBone, mat, ConstraintSpace::Local, to);
				break;
			}
			case ConstraintSpace::LocalWithParent:
				mat = arm.Bones[bone].RestMatrix * mat;
				if (to == ConstraintSpace::World || to == ConstraintSpace::Local || to == ConstraintSpace::LocalOwnerOrient || to == ConstraintSpace::Custom)
					ConvertSpace(arm, pose, ctx, bone, ownerBone, mat, ConstraintSpace::Pose, to);
				break;
			case ConstraintSpace::Custom:
				break;
			}
		}

		void Solve(const Constraint& c, glm::mat4& m, const glm::mat4* tp, RotationMode ownerOrder, RotationMode targetOrder) {
			const bool needsTarget = !(c.Type == ConstraintType::LimitLocation || c.Type == ConstraintType::LimitRotation ||
				c.Type == ConstraintType::LimitScale || c.Type == ConstraintType::MaintainVolume);
			if (needsTarget && !tp) return;
			const glm::mat4 t = tp ? *tp : glm::mat4(1.0f);

			switch (c.Type) {
			case ConstraintType::CopyLocation: {
				const glm::vec3 offset = c.UseOffset ? glm::vec3(m[3]) : glm::vec3(0.0f);
				const bool use[3] = { c.UseX, c.UseY, c.UseZ };
				const bool inv[3] = { c.InvertX, c.InvertY, c.InvertZ };
				for (int i = 0; i < 3; i++) {
					if (!use[i]) continue;
					m[3][i] = t[3][i];
					if (inv[i]) m[3][i] *= -1.0f;
					m[3][i] += offset[i];
				}
				break;
			}
			case ConstraintType::CopyRotation: {
				glm::vec3 loc, size;
				glm::mat3 oldrot;
				ToLocRotSize(m, loc, oldrot, size);
				const RotationMode order = c.EulerOrder != RotationMode::Quaternion && c.EulerOrder != RotationMode::AxisAngle ? c.EulerOrder : EulerOrderOf(ownerOrder);
				const glm::vec3 obeul = MatToEuler(m, order);
				glm::mat4 tm = t;
				RigMath::OrthogonalizeStable(tm, 1, true);
				glm::vec3 eul = RigMath::Mat3ToCompatibleEuler(glm::mat3(tm), obeul, order);
				bool legacyOffset = false;
				glm::vec3 defeul(0.0f);
				if (c.MixMode == Constraint::Mix::Offset) { legacyOffset = true; defeul = obeul; }
				else if (c.MixMode == Constraint::Mix::Replace) defeul = obeul;
				const bool use[3] = { c.UseX, c.UseY, c.UseZ };
				const bool inv[3] = { c.InvertX, c.InvertY, c.InvertZ };
				for (int i = 0; i < 3; i++) {
					if (!use[i]) eul[i] = defeul[i];
					else {
						if (legacyOffset) RotateEuler(eul, order, i, obeul[i]);
						if (inv[i]) eul[i] *= -1.0f;
					}
				}
				if (c.MixMode == Constraint::Mix::Add) eul += obeul;
				CompatibleEuler(eul, obeul);
				glm::mat3 newrot = RigMath::EulerToMat3(eul, order);
				if (c.MixMode == Constraint::Mix::Before) newrot = newrot * oldrot;
				else if (c.MixMode == Constraint::Mix::After) newrot = oldrot * newrot;
				m = FromLocRotSize(loc, newrot, size);
				break;
			}
			case ConstraintType::CopyScale: {
				const glm::vec3 obsize = RigMath::MatToSize(m);
				glm::vec3 size;
				if (c.MakeUniform) {
					float total = 1.0f;
					if (c.UseX && c.UseY && c.UseZ) total = std::fabs(RigMath::MatToVolumeScale(t));
					else {
						const glm::vec3 ts = RigMath::MatToSize(t);
						if (c.UseX) total *= ts.x;
						if (c.UseY) total *= ts.y;
						if (c.UseZ) total *= ts.z;
					}
					size = glm::vec3(std::cbrt(total));
				}
				else size = RigMath::MatToSize(t);
				for (int i = 0; i < 3; i++) size[i] = std::pow(size[i], c.Power);
				if (c.UseOffset) {
					if (!c.AddScale) size *= obsize;
					else size = size + obsize - 1.0f;
				}
				const bool use[3] = { c.UseX || c.MakeUniform, c.UseY || c.MakeUniform, c.UseZ || c.MakeUniform };
				for (int i = 0; i < 3; i++)
					if (use[i] && obsize[i] != 0.0f) { const float f = size[i] / obsize[i]; m[i][0] *= f; m[i][1] *= f; m[i][2] *= f; }
				break;
			}
			case ConstraintType::CopyTransforms: {
				glm::mat4 tm = t;
				if (c.RemoveTargetShear) RigMath::OrthogonalizeStable(tm, 1, false);
				auto aligned = [](const glm::mat4& A, const glm::mat4& B) {
					glm::vec3 la, lb, sa, sb; glm::mat3 ra, rb;
					ToLocRotSize(A, la, ra, sa); ToLocRotSize(B, lb, rb, sb);
					return FromLocRotSize(glm::vec3(A * glm::vec4(lb, 1.0f)), ra * rb, sa * sb);
				};
				auto split = [](const glm::mat4& A, const glm::mat4& B) {
					glm::vec3 la, lb, sa, sb; glm::mat3 ra, rb;
					ToLocRotSize(A, la, ra, sa); ToLocRotSize(B, lb, rb, sb);
					return FromLocRotSize(la + lb, ra * rb, sa * sb);
				};
				switch (c.MixMode) {
				case Constraint::Mix::Replace: m = tm; break;
				case Constraint::Mix::BeforeFull: m = tm * m; break;
				case Constraint::Mix::AfterFull: m = m * tm; break;
				case Constraint::Mix::Before: m = aligned(tm, m); break;
				case Constraint::Mix::After: m = aligned(m, tm); break;
				case Constraint::Mix::BeforeSplit: m = split(tm, m); break;
				case Constraint::Mix::AfterSplit: m = split(m, tm); break;
				default: m = tm; break;
				}
				break;
			}
			case ConstraintType::LimitLocation:
				for (int i = 0; i < 3; i++) {
					if (c.UseMin[i] && m[3][i] < c.Min[i]) m[3][i] = c.Min[i];
					if (c.UseMax[i] && m[3][i] > c.Max[i]) m[3][i] = c.Max[i];
				}
				break;
			case ConstraintType::LimitRotation: {
				// Euler math can't hold shear: remove it around Y keeping the volume
				glm::mat4 mat = m;
				RigMath::OrthogonalizeStable(mat, 1, false);
				const glm::vec3 loc(m[3]);
				const glm::vec3 size = RigMath::MatToSize(mat);
				const RotationMode order = c.EulerOrder != RotationMode::Quaternion && c.EulerOrder != RotationMode::AxisAngle ? c.EulerOrder : EulerOrderOf(ownerOrder);
				glm::vec3 eul = MatToEuler(mat, order);
				for (int i = 0; i < 3; i++) {
					if (!(c.UseMin[i] || c.UseMax[i])) continue;
					if (c.LegacyRotationLimit) eul[i] = std::clamp(eul[i], c.Min[i], c.Max[i]);
					else eul[i] = ClampAngle(eul[i], c.Min[i], c.Max[i]);
				}
				m = FromLocEulerSize(loc, eul, size, order);
				break;
			}
			case ConstraintType::LimitScale: {
				const glm::vec3 obsize = RigMath::MatToSize(m);
				glm::vec3 size = obsize;
				for (int i = 0; i < 3; i++) {
					if (c.UseMin[i] && size[i] < c.Min[i]) size[i] = c.Min[i];
					if (c.UseMax[i] && size[i] > c.Max[i]) size[i] = c.Max[i];
				}
				for (int i = 0; i < 3; i++)
					if (obsize[i] != 0.0f) { const float f = size[i] / obsize[i]; m[i][0] *= f; m[i][1] *= f; m[i][2] *= f; }
				break;
			}
			case ConstraintType::LimitDistance: {
				const glm::vec3 own(m[3]), tar(t[3]);
				const float dist = glm::length(own - tar);
				const float target = c.Distance;
				float sfac = 1.0f;
				bool clampSurf = false;
				if (c.DistMode == Constraint::DistanceMode::Outside) {
					if (dist <= target) { clampSurf = true; if (dist != 0.0f) sfac = target / dist; }
				}
				else if (c.DistMode == Constraint::DistanceMode::Inside) {
					if (dist >= target) { clampSurf = true; if (dist != 0.0f) sfac = target / dist; }
					else if (c.UseSoft && dist >= (target - c.Soft)) {
						sfac = c.Soft * (1.0f - std::exp(-(dist - target) / c.Soft)) + target;
						if (dist != 0.0f) sfac /= dist;
						clampSurf = true;
					}
				}
				else if (std::fabs(dist - target) > FLT_EPSILON) { clampSurf = true; if (dist != 0.0f) sfac = target / dist; }
				if (clampSurf) m[3] = glm::vec4(glm::mix(tar, own, sfac), 1.0f);
				break;
			}
			case ConstraintType::DampedTrack:
				DampTrack(m, glm::vec3(t[3]) - glm::vec3(m[3]), c.Track);
				break;
			case ConstraintType::LockedTrack: {
				const glm::vec3 vec = glm::vec3(t[3]) - glm::vec3(m[3]);
				glm::mat3 tot(1.0f);
				const int lock = int(c.Lock) % 3;
				const int track = int(c.Track) % 3;
				const bool neg = int(c.Track) >= 3;
				if (lock != track) {
					const glm::vec3 lockAxis(m[lock]);
					glm::vec3 tr = SafeNormalize(vec - Project(vec, lockAxis));
					if (neg) tr = -tr;
					tot[track] = tr;
					tot[lock] = SafeNormalize(lockAxis);
					const int other = 3 - lock - track;
					// Right-handed completion of the third axis
					if (other == 0) tot[0] = glm::cross(tot[1], tot[2]);
					else if (other == 1) tot[1] = glm::cross(tot[2], tot[0]);
					else tot[2] = glm::cross(tot[0], tot[1]);
					glm::mat3 cur(m);
					for (int i = 0; i < 3; i++) cur[i] = SafeNormalize(cur[i]);
					tot = tot * glm::inverse(cur);
					if (glm::determinant(tot) == 0.0f) tot = glm::mat3(1.0f);
					RotateInPlace(m, tot);
				}
				break;
			}
			case ConstraintType::TrackTo: {
				if (int(c.Track) % 3 == int(c.Up) % 3) break;   // invalid in Blender (also -X with up X): no effect
				const glm::vec3 size = RigMath::MatToSize(m);
				m[0] = glm::vec4(size.x, 0, 0, m[0][3]);
				m[1] = glm::vec4(0, size.y, 0, m[1][3]);
				m[2] = glm::vec4(0, 0, size.z, m[2][3]);
				const glm::vec3 vec = glm::vec3(m[3]) - glm::vec3(t[3]);
				const glm::mat3 tot = VecToMat(vec, glm::vec3(t[2]), int(c.Track), int(c.Up) % 3, c.TargetZ);
				RotateInPlace(m, tot);
				break;
			}
			case ConstraintType::StretchTo: {
				glm::vec3 size;
				if (c.Keep == Constraint::KeepAxis::SwingY) {
					// Swing keeps the orientation, so shear is removed first (volume kept)
					RigMath::OrthogonalizeStable(m, 1, false);
				}
				size = RigMath::NormalizeAxes(m);
				const glm::vec3 xx(m[0]), zz(m[2]);
				glm::vec3 vec = glm::vec3(t[3]) - glm::vec3(m[3]);
				float dist;
				vec = SafeNormalize(vec, &dist);
				dist /= size[1];
				const float orglength = c.RestLength != 0.0f ? c.RestLength : dist;
				glm::vec3 scale;
				scale[1] = dist / orglength;
				float bulge = std::pow(orglength / dist, c.Bulge);
				if (bulge > 1.0f && c.UseBulgeMax) {
					const float bmax = std::max(c.BulgeMax, 1.0f);
					const float hard = std::min(bulge, bmax);
					const float range = bmax - 1.0f;
					const float sf = range > 0.0f ? 1.0f / range : 0.0f;
					const float soft = 1.0f + range * std::atan((bulge - 1.0f) * sf) / (kPi / 2);
					bulge = c.BulgeSmooth * soft + (1.0f - c.BulgeSmooth) * hard;
				}
				if (bulge < 1.0f && c.UseBulgeMin) {
					const float bmin = std::clamp(c.BulgeMin, 0.0f, 1.0f);
					const float hard = std::max(bulge, bmin);
					const float range = 1.0f - bmin;
					const float sf = range > 0.0f ? 1.0f / range : 0.0f;
					const float soft = 1.0f - range * std::atan((1.0f - bulge) * sf) / (kPi / 2);
					bulge = c.BulgeSmooth * soft + (1.0f - c.BulgeSmooth) * hard;
				}
				switch (c.VolumeMode) {
				case Constraint::Volume::XZ: scale[0] = scale[2] = std::sqrt(bulge); break;
				case Constraint::Volume::X: scale[0] = bulge; scale[2] = 1.0f; break;
				case Constraint::Volume::Z: scale[0] = 1.0f; scale[2] = bulge; break;
				case Constraint::Volume::None: scale[0] = scale[2] = 1.0f; break;
				}
				glm::mat3 tot(1.0f);
				if (c.Keep == Constraint::KeepAxis::SwingY) {
					// Rotate the current orientation the shortest way onto the target
					glm::mat4 r = m;
					DampTrack(r, vec, TrackAxis::Y);
					tot = glm::mat3(r);
				}
				else if (c.Keep == Constraint::KeepAxis::PlaneX) {
					tot[1] = vec;
					const glm::vec3 orth = SafeNormalize(glm::cross(xx, vec));
					tot[2] = orth;
					tot[0] = SafeNormalize(glm::cross(vec, orth));
				}
				else {
					tot[1] = vec;
					const glm::vec3 orth = SafeNormalize(glm::cross(zz, vec));
					tot[0] = -orth;
					tot[2] = SafeNormalize(glm::cross(vec, orth));
				}
				m[0] = glm::vec4(size[0] * scale[0], 0, 0, m[0][3]);
				m[1] = glm::vec4(0, size[1] * scale[1], 0, m[1][3]);
				m[2] = glm::vec4(0, 0, size[2] * scale[2], m[2][3]);
				RotateInPlace(m, tot);
				break;
			}
			case ConstraintType::ChildOf: {
				glm::mat4 parmat, inv;
				const bool all = c.ChildLoc[0] && c.ChildLoc[1] && c.ChildLoc[2] && c.ChildRot[0] && c.ChildRot[1] && c.ChildRot[2] &&
					c.ChildScale[0] && c.ChildScale[1] && c.ChildScale[2];
				if (all) { parmat = t; inv = c.InverseMatrix; }
				else {
					glm::vec3 loc(t[3]), eul = MatToEuler(t, targetOrder), size = RigMath::MatToSize(t);
					glm::vec3 loco(c.InverseMatrix[3]), eulo = MatToEuler(c.InverseMatrix, ownerOrder), sizeo = RigMath::MatToSize(c.InverseMatrix);
					for (int i = 0; i < 3; i++) {
						if (!c.ChildLoc[i]) loc[i] = loco[i] = 0.0f;
						if (!c.ChildRot[i]) eul[i] = eulo[i] = 0.0f;
						if (!c.ChildScale[i]) size[i] = sizeo[i] = 1.0f;
					}
					parmat = FromLocEulerSize(loc, eul, size, targetOrder);
					inv = FromLocEulerSize(loco, eulo, sizeo, ownerOrder);
				}
				const glm::mat4 orig = m;
				m = parmat * inv * orig;
				for (int i = 0; i < 3; i++)
					if (!c.ChildLoc[i]) m[3][i] = orig[3][i];
				break;
			}
			case ConstraintType::Transformation: {
				glm::vec4 dbuf(0.0f);
				glm::vec3 dvec;
				switch (c.MapFrom) {
				case Constraint::Channel::Scale:
					dvec = RigMath::MatToSize(t);
					if (glm::determinant(glm::mat3(t)) < 0.0f) dvec = -dvec;
					break;
				case Constraint::Channel::Rotation:
					dvec = RotationChannels(t, EulerOrderOf(ownerOrder), c.FromRotationMode);
					break;
				default: dvec = glm::vec3(t[3]); break;
				}
				const RotationMode order = (c.MapTo == Constraint::Channel::Rotation && c.EulerOrder != RotationMode::Quaternion && c.EulerOrder != RotationMode::AxisAngle) ? c.EulerOrder : EulerOrderOf(ownerOrder);
				glm::vec3 loc, size;
				glm::mat3 rot;
				ToLocRotSize(m, loc, rot, size);
				glm::vec3 sval(0.0f);
				for (int i = 0; i < 3; i++) {
					if (!c.Extrapolate) {
						if (dvec[i] < c.FromMin[i]) dvec[i] = c.FromMin[i];
						else if (dvec[i] > c.FromMax[i]) dvec[i] = c.FromMax[i];
					}
					const float range = c.FromMax[i] - c.FromMin[i];
					sval[i] = range != 0.0f ? (dvec[i] - c.FromMin[i]) / range : 0.0f;
				}
				glm::vec3 nv;
				for (int i = 0; i < 3; i++) nv[i] = c.ToMin[i] + sval[c.MapAxis[i]] * (c.ToMax[i] - c.ToMin[i]);
				switch (c.MapTo) {
				case Constraint::Channel::Scale:
					if (c.MixScale == Constraint::Mix::Multiply) size *= nv;
					else size = nv;
					break;
				case Constraint::Channel::Rotation:
					switch (c.MixRotation) {
					case Constraint::Mix::Replace: rot = RigMath::EulerToMat3(nv, order); break;
					case Constraint::Mix::Before: rot = RigMath::EulerToMat3(nv, order) * rot; break;
					case Constraint::Mix::After: rot = rot * RigMath::EulerToMat3(nv, order); break;
					default: {
						const glm::vec3 old = RigMath::Mat3ToEuler(rot, order);
						rot = RigMath::EulerToMat3(nv + old, order);
						break;
					}
					}
					break;
				default:
					if (c.MixLocation == Constraint::Mix::Replace) loc = nv;
					else loc += nv;
					break;
				}
				m = FromLocRotSize(loc, rot, size);
				break;
			}
			case ConstraintType::MaintainVolume: {
				const glm::vec3 obsize = RigMath::MatToSize(m);
				float total = 1.0f;
				switch (c.VolumeType) {
				case Constraint::VolumeKind::Strict: total = obsize.x * obsize.y * obsize.z; break;
				case Constraint::VolumeKind::Uniform: total = obsize[c.FreeAxis] * obsize[c.FreeAxis] * obsize[c.FreeAxis]; break;
				case Constraint::VolumeKind::SingleAxis: total = obsize[c.FreeAxis]; break;
				}
				const float fac = total != 0.0f ? std::sqrt(c.VolumeValue / total) : 1.0f;
				for (int i = 0; i < 3; i++)
					if (i != c.FreeAxis) { m[i][0] *= fac; m[i][1] *= fac; m[i][2] *= fac; }
				break;
			}
			case ConstraintType::Floor: {
				glm::mat4 obmat = m, tarmat = t;
				if (c.UseRotation) {
					obmat = glm::inverse(tarmat) * obmat;
					tarmat = glm::mat4(1.0f);
				}
				const int idx = int(c.Track) % 3;
				const bool negative = int(c.Track) >= 3;
				float v1, v2;
				if (!negative) { v1 = tarmat[3][idx]; v2 = obmat[3][idx] - c.Offset; }
				else { v2 = tarmat[3][idx]; v1 = obmat[3][idx] - c.Offset; }
				if (v1 > v2) {
					obmat[3][idx] = tarmat[3][idx] + c.Offset;
					if (c.UseRotation) m = t * obmat;
					else m[3] = obmat[3];
				}
				break;
			}
			case ConstraintType::IK:
				break;   // solved as a chain by the evaluator
			}
		}
	}

	// ------------------------------------------------------------------------ evaluator

	void RigEvaluator::Prepare(const Armature& arm, std::vector<BoneConstraints>& cons) {
		const int n = int(arm.Bones.size());
		cons.resize(n);
		std::vector<std::vector<int>> deps(n);
		for (int i = 0; i < n; i++) {
			if (arm.Bones[i].Parent >= 0) deps[i].push_back(arm.Bones[i].Parent);
			for (Constraint& c : cons[i].List) {
				for (ConstraintTarget* tgt : { &c.Target, &c.PoleTarget }) {
					tgt->Bone = (!tgt->External && !tgt->BoneName.empty()) ? arm.Find(tgt->BoneName) : -1;
					if (tgt->Bone == i) tgt->Bone = -1;
				}
				if (c.Type == ConstraintType::IK) {
					// The chain root waits for the targets
					int root = i;
					for (int k = 1; (c.ChainLength == 0 || k < c.ChainLength + (c.UseTail ? 0 : 1)) && arm.Bones[root].Parent >= 0; k++) root = arm.Bones[root].Parent;
					for (const ConstraintTarget* tgt : { &c.Target, &c.PoleTarget })
						if (tgt->Bone >= 0 && !arm.IsAncestor(root, tgt->Bone) && tgt->Bone != root) deps[root].push_back(tgt->Bone);
				}
				else if (c.Target.Bone >= 0 && !arm.IsAncestor(i, c.Target.Bone)) deps[i].push_back(c.Target.Bone);
			}
		}
		m_Order.clear();
		std::vector<char> state(n, 0);
		std::function<void(int)> visit = [&](int i) {
			if (state[i]) return;
			state[i] = 1;
			for (int d : deps[i]) if (state[d] != 1) visit(d);
			state[i] = 2;
			m_Order.push_back(i);
		};
		for (int i = 0; i < n; i++) visit(i);
	}

	void RigEvaluator::Evaluate(const Armature& arm, Pose& pose, std::vector<BoneConstraints>& cons, const RigContext& ctx) {
		const int n = int(arm.Bones.size());
		if (int(pose.Channels.size()) != n) pose.Resize(arm);
		if (int(cons.size()) != n || int(m_Order.size()) != n) Prepare(arm, cons);

		auto targetWorld = [&](const ConstraintTarget& tgt, glm::mat4& out) -> bool {
			if (tgt.External) return ctx.ResolveExternal && ctx.ResolveExternal(tgt, out);
			if (tgt.Bone < 0) return false;
			const PoseChannel& tc = pose.Channels[tgt.Bone];
			glm::mat4 m = tc.PoseMatrix;
			if (tgt.HeadTail >= 0.000001f) m[3] = glm::vec4(glm::mix(tc.PoseHead, tc.PoseTail, tgt.HeadTail), 1.0f);
			out = ctx.ObjectMatrix * m;
			return true;
		};

		auto solver = [&](int bone, Pose& p, glm::mat4& poseMatrix) {
			auto& list = cons[bone].List;
			if (list.empty()) return;
			glm::mat4 world = ctx.ObjectMatrix * poseMatrix;
			const RotationMode ownerOrder = BoneOrder(p, bone);
			for (Constraint& c : list) {
				if (!c.Enabled || c.Influence == 0.0f || c.Type == ConstraintType::IK) continue;
				const glm::mat4 oldmat = world;
				ConstraintMath::ConvertSpace(arm, p, ctx, bone, bone, world, ConstraintSpace::World, c.OwnerSpace);
				glm::mat4 tm;
				const bool hasTarget = targetWorld(c.Target, tm);
				if (hasTarget && !c.Target.External)
					ConstraintMath::ConvertSpace(arm, p, ctx, c.Target.Bone, bone, tm, ConstraintSpace::World, c.TargetSpace);
				if (c.Type == ConstraintType::ChildOf && c.SetInversePending && hasTarget) {
					c.InverseMatrix = glm::inverse(tm) * ctx.ObjectMatrix;
					c.SetInversePending = false;
				}
				ConstraintMath::Solve(c, world, hasTarget ? &tm : nullptr, ownerOrder, hasTarget && !c.Target.External ? BoneOrder(p, c.Target.Bone) : RotationMode::XYZ);
				if (!c.SpaceOnce) ConstraintMath::ConvertSpace(arm, p, ctx, bone, bone, world, c.OwnerSpace, ConstraintSpace::World);
				if (c.Influence < 1.0f) world = ConstraintMath::Interpolate(oldmat, world, c.Influence);
			}
			poseMatrix = glm::inverse(ctx.ObjectMatrix) * world;
		};

		// IK chains, keyed by their root bone
		struct Chain { int Owner; const Constraint* C; std::vector<int> Bones; };
		std::vector<std::vector<Chain>> chainsAtRoot(n);
		std::vector<char> inChain(n, 0);
		for (int i = 0; i < n; i++) {
			for (const Constraint& c : cons[i].List) {
				if (c.Type != ConstraintType::IK || !c.Enabled || c.Influence == 0.0f) continue;
				Chain ch{ i, &c, {} };
				int b = c.UseTail ? i : arm.Bones[i].Parent;
				for (int k = 0; b >= 0 && (c.ChainLength == 0 || k < c.ChainLength); k++, b = arm.Bones[b].Parent) ch.Bones.push_back(b);
				if (ch.Bones.empty()) continue;
				std::reverse(ch.Bones.begin(), ch.Bones.end());
				for (int b2 : ch.Bones) inChain[b2] = 1;
				chainsAtRoot[ch.Bones.front()].push_back(std::move(ch));
			}
		}

		std::vector<char> done(n, 0);
		for (int i : m_Order) {
			if (done[i]) continue;
			if (!chainsAtRoot[i].empty()) {
				for (Chain& ch : chainsAtRoot[i]) {
					for (int b : ch.Bones) if (!done[b]) { pose.EvaluateBone(arm, b, solver); done[b] = 1; }
					if (!done[ch.Owner]) { pose.EvaluateBone(arm, ch.Owner, solver); done[ch.Owner] = 1; }
					glm::mat4 goal, pole;
					const bool hasGoal = targetWorld(ch.C->Target, goal);
					const bool hasPole = targetWorld(ch.C->PoleTarget, pole);
					if (!hasGoal) continue;
					IKChainInput in;
					in.Bones = ch.Bones;
					in.Goal = glm::inverse(ctx.ObjectMatrix) * goal;
					in.HasPole = hasPole;
					if (hasPole) in.Pole = glm::vec3(glm::inverse(ctx.ObjectMatrix) * pole[3]);
					in.Settings = ch.C;
					SolveIKChain(arm, pose, cons, in);
				}
				continue;
			}
			pose.EvaluateBone(arm, i, solver);
			done[i] = 1;
		}
	}
}
