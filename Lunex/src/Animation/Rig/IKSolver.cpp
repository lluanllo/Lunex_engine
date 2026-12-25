#include "stpch.h"
#include "IKSolver.h"

#include <algorithm>
#include <cmath>

namespace Lunex::Anim {

	namespace {
		glm::vec3 Normalized(const glm::vec3& v) {
			const float l = glm::length(v);
			return l > 1e-12f ? v / l : glm::vec3(0.0f);
		}

		glm::mat3 Orthonormal(const glm::mat3& m) {
			glm::mat3 r;
			for (int i = 0; i < 3; i++) r[i] = Normalized(m[i]);
			return r;
		}

		// "Look-at" frame used for the pole: rows x = dir x up, y = dir, z = x x y
		glm::mat3 LookFrame(const glm::vec3& dir, const glm::vec3& up) {
			const glm::vec3 x = Normalized(glm::cross(dir, up));
			const glm::vec3 z = glm::cross(x, dir);
			// Columns are the frame axes in world space
			return glm::mat3(x, dir, z);
		}

		struct ChainState {
			std::vector<glm::mat4> M;      // world (armature) matrices of the chain bones
			std::vector<float> Length;
			std::vector<float> Stretch;
		};

		// Rotates bones k.. around the head of bone k by the world rotation r
		void RotateFrom(ChainState& s, int k, const glm::mat3& r) {
			const glm::vec3 pivot(s.M[k][3]);
			for (size_t j = k; j < s.M.size(); j++) {
				glm::mat4& m = s.M[j];
				const glm::mat3 rot = r * glm::mat3(m);
				const glm::vec3 pos = pivot + r * (glm::vec3(m[3]) - pivot);
				m = glm::mat4(rot);
				m[3] = glm::vec4(pos, 1.0f);
			}
		}

		glm::vec3 TipPosition(const ChainState& s, bool useTail) {
			const glm::mat4& m = s.M.back();
			if (!useTail) return glm::vec3(m[3]);
			return glm::vec3(m[3]) + Normalized(glm::vec3(m[1])) * s.Length.back() * s.Stretch.back();
		}

		void ApplyPole(ChainState& s, const IKChainInput& in, bool towardsGoal) {
			if (!in.HasPole) return;
			const glm::vec3 rootpos(s.M.front()[3]);
			const glm::vec3 endpos = TipPosition(s, in.Settings->UseTail);
			const glm::mat3 rootBasis = Orthonormal(glm::mat3(s.M.front()));
			const glm::vec3 dir = Normalized(endpos - rootpos);
			if (glm::dot(dir, dir) < 0.5f) return;
			const float a = in.Settings->PoleAngle;
			const glm::vec3 up = rootBasis[0] * std::cos(a) + rootBasis[2] * std::sin(a);
			const glm::vec3 goal(in.Goal[3]);
			const glm::vec3 poledir = towardsGoal ? Normalized(goal - rootpos) : dir;
			const glm::vec3 poleup = Normalized(in.Pole - rootpos);
			if (glm::dot(poledir, poledir) < 0.5f || glm::dot(poleup, poleup) < 0.5f) return;
			const glm::mat3 from = LookFrame(dir, up);
			const glm::mat3 to = LookFrame(poledir, poleup);
			RotateFrom(s, 0, to * glm::transpose(from));
		}

		// Local rotation limits relative to the rest orientation under the current parent
		void ApplyLimits(ChainState& s, int k, const glm::mat3& parentRot, const glm::mat3& restOffset, const IKLimits& lim) {
			bool any = false;
			for (int a = 0; a < 3; a++) any = any || lim.Limit[a] || lim.Lock[a];
			if (!any) return;
			const glm::mat3 base = Orthonormal(parentRot * restOffset);
			const glm::mat3 cur = Orthonormal(glm::mat3(s.M[k]));
			const glm::mat3 local = glm::transpose(base) * cur;
			Quat swing, twist;
			const float twistAngle = RigMath::QuatSplitSwingTwist(RigMath::Mat3ToQuat(local), 1, &swing, &twist);
			// Swing as a rotation vector in the XZ plane
			glm::vec3 axis; float angle;
			RigMath::QuatToAxisAngle(swing, axis, angle);
			if (angle > 3.14159265f) angle -= 2.0f * 3.14159265f;
			glm::vec3 sw = axis * angle;
			float tw = twistAngle;
			if (tw > 3.14159265f) tw -= 2.0f * 3.14159265f;
			glm::vec3 e(sw.x, tw, sw.z);
			for (int a = 0; a < 3; a++) {
				if (lim.Lock[a]) e[a] = 0.0f;
				else if (lim.Limit[a]) e[a] = std::clamp(e[a], lim.Min[a], lim.Max[a]);
			}
			const glm::vec3 swingVec(e.x, 0.0f, e.z);
			const float sl = glm::length(swingVec);
			const glm::mat3 sr = sl > 1e-9f ? RigMath::AxisAngleNormalizedToMat3(swingVec / sl, sl) : glm::mat3(1.0f);
			const glm::mat3 tr = RigMath::AxisAngleNormalizedToMat3(glm::vec3(0, 1, 0), e.y);
			const glm::mat3 wanted = base * sr * tr;
			RotateFrom(s, k, wanted * glm::transpose(cur));
		}
	}

	void SolveIKChain(const Armature& arm, Pose& pose, const std::vector<BoneConstraints>& cons, const IKChainInput& in) {
		const Constraint& c = *in.Settings;
		const int n = int(in.Bones.size());
		if (n == 0) return;

		ChainState s;
		s.M.resize(n);
		s.Length.resize(n);
		s.Stretch.assign(n, 1.0f);
		for (int k = 0; k < n; k++) {
			s.M[k] = pose.Channels[in.Bones[k]].PoseMatrix;
			s.Length[k] = arm.Bones[in.Bones[k]].Length * glm::length(glm::vec3(s.M[k][1]));
		}
		glm::vec3 goal(in.Goal[3]);
		const glm::mat3 goalRot = Orthonormal(glm::mat3(in.Goal));
		const bool useRot = c.UseRotationTarget && c.OrientWeight > 0.0f;

		ApplyPole(s, in, true);

		// Degrees of freedom: 3 rotations per bone (+1 stretch)
		struct Dof { int Bone; int Axis; float Weight; };   // Axis 3 = stretch
		std::vector<Dof> dofs;
		for (int k = 0; k < n; k++) {
			const IKLimits& lim = cons[in.Bones[k]].IK;
			for (int a = 0; a < 3; a++) {
				if (lim.Lock[a]) continue;
				dofs.push_back({ k, a, std::max(0.0f, 1.0f - lim.Stiffness[a]) });
			}
			if (c.UseStretch && lim.Stretch > 0.0f) dofs.push_back({ k, 3, lim.Stretch });
		}
		const int nd = int(dofs.size());
		if (nd == 0) return;

		// Out of reach and nothing stretches: to the point it can get to, straight. (Asked for more, every step
		// overshoots and the chain folds)
		if (std::none_of(dofs.begin(), dofs.end(), [](const Dof& d) { return d.Axis == 3; })) {
			const glm::vec3 root(s.M.front()[3]);
			float reach = 0.0f;
			for (int k = 0; k + 1 < n; k++) reach += glm::distance(glm::vec3(s.M[k][3]), glm::vec3(s.M[k + 1][3]));
			reach += glm::distance(glm::vec3(s.M.back()[3]), TipPosition(s, c.UseTail));
			const float away = glm::distance(goal, root);
			if (away > reach * 0.9995f && away > 1e-6f) goal = root + (goal - root) * (reach * 0.9995f / away);
		}

		const int rows = useRot ? 6 : 3;
		const int iterations = std::clamp(c.Iterations, 1, 500);
		std::vector<float> J(rows * nd), JJt(rows * rows);
		const float tol = std::max(c.Tolerance, 1e-7f);

		for (int it = 0; it < iterations; it++) {
			const glm::vec3 tip = TipPosition(s, c.UseTail);
			glm::vec3 epos = (goal - tip) * c.Weight;
			glm::vec3 erot(0.0f);
			if (useRot) {
				const glm::mat3 cur = Orthonormal(glm::mat3(s.M.back()));
				glm::vec3 axis; float angle;
				RigMath::QuatToAxisAngle(RigMath::Mat3ToQuat(goalRot * glm::transpose(cur)), axis, angle);
				if (angle > 3.14159265f) angle -= 2.0f * 3.14159265f;
				erot = axis * angle * c.OrientWeight;
			}
			const float err = glm::length(epos) + glm::length(erot);
			if (err < tol) break;

			// Limit the step so linearisation holds
			const float maxStep = 0.5f * std::max(1e-3f, s.Length[0]);
			const float el = glm::length(epos);
			if (el > maxStep) epos *= maxStep / el;

			for (int d = 0; d < nd; d++) {
				const Dof& f = dofs[d];
				const glm::mat4& m = s.M[f.Bone];
				const glm::vec3 head(m[3]);
				glm::vec3 lin, ang(0.0f);
				if (f.Axis < 3) {
					const glm::vec3 axis = Normalized(glm::vec3(m[f.Axis]));
					lin = glm::cross(axis, tip - head);
					ang = axis;
				}
				else lin = Normalized(glm::vec3(m[1])) * s.Length[f.Bone];
				lin *= f.Weight; ang *= f.Weight;      // (the weights of the constraint are in epos and erot)
				for (int r = 0; r < 3; r++) J[r * nd + d] = lin[r];
				if (useRot) for (int r = 0; r < 3; r++) J[(3 + r) * nd + d] = ang[r];
			}
			// (J J^T + lambda^2 I) y = e ; dq = J^T y
			const float lambda = 0.05f * std::max(1e-3f, s.Length[0]);
			for (int a = 0; a < rows; a++)
				for (int b = 0; b < rows; b++) {
					float sum = 0.0f;
					for (int d = 0; d < nd; d++) sum += J[a * nd + d] * J[b * nd + d];
					JJt[a * rows + b] = sum + (a == b ? lambda * lambda : 0.0f);
				}
			float e[6] = { epos.x, epos.y, epos.z, erot.x, erot.y, erot.z };
			// Gaussian elimination on the small system
			float A[6][7];
			for (int a = 0; a < rows; a++) { for (int b = 0; b < rows; b++) A[a][b] = JJt[a * rows + b]; A[a][rows] = e[a]; }
			for (int p = 0; p < rows; p++) {
				int best = p;
				for (int r = p + 1; r < rows; r++) if (std::fabs(A[r][p]) > std::fabs(A[best][p])) best = r;
				if (best != p) for (int col = 0; col <= rows; col++) std::swap(A[p][col], A[best][col]);
				const float piv = A[p][p];
				if (std::fabs(piv) < 1e-20f) continue;
				for (int r = 0; r < rows; r++) {
					if (r == p) continue;
					const float f = A[r][p] / piv;
					for (int col = p; col <= rows; col++) A[r][col] -= f * A[p][col];
				}
			}
			float y[6];
			for (int a = 0; a < rows; a++) y[a] = std::fabs(A[a][a]) > 1e-20f ? A[a][rows] / A[a][a] : 0.0f;

			for (int d = 0; d < nd; d++) {
				float dq = 0.0f;
				for (int r = 0; r < rows; r++) dq += J[r * nd + d] * y[r];
				const Dof& f = dofs[d];
				dq *= f.Weight;      // J has it once and the step needs it twice: else a light joint overshoots
				if (f.Axis < 3) {
					const glm::vec3 axis = Normalized(glm::vec3(s.M[f.Bone][f.Axis]));
					RotateFrom(s, f.Bone, RigMath::AxisAngleNormalizedToMat3(axis, dq));
				}
				else {
					const float old = s.Stretch[f.Bone];
					const float ns = std::clamp(old + dq, 0.01f, 100.0f);
					const glm::vec3 ydir = Normalized(glm::vec3(s.M[f.Bone][1]));
					const glm::vec3 shift = ydir * s.Length[f.Bone] * (ns - old);
					s.Stretch[f.Bone] = ns;
					for (int j = f.Bone + 1; j < n; j++) s.M[j][3] += glm::vec4(shift, 0.0f);
				}
			}

			// Joint limits, root to tip
			for (int k = 0; k < n; k++) {
				const int b = in.Bones[k];
				const int parent = arm.Bones[b].Parent;
				glm::mat3 parentRot(1.0f);
				if (k > 0) parentRot = glm::mat3(s.M[k - 1]);
				else if (parent >= 0) parentRot = glm::mat3(pose.Channels[parent].PoseMatrix);
				ApplyLimits(s, k, parentRot, glm::mat3(arm.Bones[b].RestOffset), cons[b].IK);
			}
		}

		ApplyPole(s, in, false);

		for (int k = 0; k < n; k++) {
			PoseChannel& ch = pose.Channels[in.Bones[k]];
			glm::mat4 m = s.M[k];
			if (s.Stretch[k] != 1.0f) m[1] *= s.Stretch[k];
			ch.PoseMatrix = m;
			ch.PoseHead = glm::vec3(m[3]);
			ch.PoseTail = ch.PoseHead + glm::vec3(m[1]) * arm.Bones[in.Bones[k]].Length;
		}
	}
}
