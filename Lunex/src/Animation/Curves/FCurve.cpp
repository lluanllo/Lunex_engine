#include "stpch.h"
#include "FCurve.h"

#include <algorithm>
#include <cfloat>
#include <cmath>

namespace Lunex::Anim {

	namespace {
		constexpr float kPi = 3.14159265358979323846f;

		// ---------------------------------------------------------------- Bezier root solving

		constexpr double kSmall = -1.0e-10;

		double CubeRoot(double d) {
			if (d == 0.0) return 0.0;
			if (d < 0.0) return -std::exp(std::log(-d) / 3.0);
			return std::exp(std::log(d) / 3.0);
		}

		bool InUnit(float t) { return t >= float(kSmall) && t <= 1.000001f; }

		// Roots in [0, 1] of c0 + c1 t + c2 t^2 + c3 t^3 (Blender's solve_cubic)
		int SolveCubic(double c0, double c1, double c2, double c3, float* o) {
			int nr = 0;
			if (c3 != 0.0) {
				double a = c2 / c3, b = c1 / c3, c = c0 / c3;
				a = a / 3.0;
				double p = b / 3.0 - a * a;
				double q = (2.0 * a * a * a - a * b + c) / 2.0;
				double d = q * q + p * p * p;
				if (d > 0.0) {
					double t = std::sqrt(d);
					o[0] = float(CubeRoot(-q + t) + CubeRoot(-q - t) - a);
					return InUnit(o[0]) ? 1 : 0;
				}
				if (d == 0.0) {
					double t = CubeRoot(-q);
					o[0] = float(2.0 * t - a);
					if (InUnit(o[0])) nr++;
					o[nr] = float(-t - a);
					return InUnit(o[nr]) ? nr + 1 : nr;
				}
				double phi = std::acos(-q / std::sqrt(-(p * p * p)));
				double t = std::sqrt(-p);
				p = std::cos(phi / 3.0);
				q = std::sqrt(3.0 - 3.0 * p * p);
				o[0] = float(2.0 * t * p - a);
				if (InUnit(o[0])) nr++;
				o[nr] = float(-t * (p + q) - a);
				if (InUnit(o[nr])) nr++;
				o[nr] = float(-t * (p - q) - a);
				return InUnit(o[nr]) ? nr + 1 : nr;
			}
			double a = c2, b = c1, c = c0;
			if (a != 0.0) {
				double p = b * b - 4.0 * a * c;
				if (p > 0.0) {
					p = std::sqrt(p);
					o[0] = float((-b - p) / (2.0 * a));
					if (InUnit(o[0])) nr++;
					o[nr] = float((-b + p) / (2.0 * a));
					return InUnit(o[nr]) ? nr + 1 : nr;
				}
				if (p == 0.0) {
					o[0] = float(-b / (2.0 * a));
					if (InUnit(o[0])) return 1;
				}
				return 0;
			}
			if (b != 0.0) {
				o[0] = float(-c / b);
				return InUnit(o[0]) ? 1 : 0;
			}
			if (c == 0.0) { o[0] = 0.0f; return 1; }
			return 0;
		}

		int FindZero(float x, float q0, float q1, float q2, float q3, float* o) {
			const double c0 = q0 - x;
			const double c1 = 3.0f * (q1 - q0);
			const double c2 = 3.0f * (q0 - 2.0f * q1 + q2);
			const double c3 = q3 - q0 + 3.0f * (q1 - q2);
			return SolveCubic(c0, c1, c2, c3, o);
		}

		float BezierY(float f1, float f2, float f3, float f4, float t) {
			const float c0 = f1;
			const float c1 = 3.0f * (f2 - f1);
			const float c2 = 3.0f * (f1 - 2.0f * f2 + f3);
			const float c3 = f4 - f1 + 3.0f * (f2 - f3);
			return c0 + t * c1 + t * t * c2 + t * t * t * c3;
		}

		bool IsAutoType(HandleType t) { return t == HandleType::Auto || t == HandleType::AutoClamped; }
		bool IsAlignedType(HandleType t) { return t == HandleType::Aligned; }

		// ---------------------------------------------------------------- local handle rule

		// Blender's calchandleNurb_intern for F-Curves (z is always 0). prev/next may be null.
		void CalcHandle(Keyframe& k, const Keyframe* prev, const Keyframe* next, bool smoothing) {
			k.AutoLocked = false;
			if (k.LeftType == HandleType::Free && k.RightType == HandleType::Free) return;

			const glm::vec2 p2 = k.Co;
			glm::vec2 p1, p3;
			if (!prev) {
				p3 = next->Co;
				p1 = 2.0f * p2 - p3;
			}
			else p1 = prev->Co;
			if (!next) p3 = 2.0f * p2 - p1;
			else p3 = next->Co;

			const glm::vec2 dvecA = p2 - p1;
			const glm::vec2 dvecB = p3 - p2;
			float lenA = dvecA.x;
			float lenB = dvecB.x;
			if (lenA == 0.0f) lenA = 1.0f;
			if (lenB == 0.0f) lenB = 1.0f;

			glm::vec2& h1 = k.HandleLeft;
			glm::vec2& h2 = k.HandleRight;

			if (IsAutoType(k.LeftType) || IsAutoType(k.RightType)) {
				const glm::vec2 tvec = dvecB / lenB + dvecA / lenA;
				float len = smoothing ? 6.0f / 2.5614f : tvec.x;
				len *= 2.5614f;

				if (len != 0.0f) {
					bool leftViolate = false, rightViolate = false;
					if (!smoothing) {
						if (lenA > 5.0f * lenB) lenA = 5.0f * lenB;
						if (lenB > 5.0f * lenA) lenB = 5.0f * lenA;
					}
					if (IsAutoType(k.LeftType)) {
						lenA /= len;
						h1 = p2 - tvec * lenA;
						if (k.LeftType == HandleType::AutoClamped && next && prev) {
							const float ydiff1 = prev->Co.y - k.Co.y;
							const float ydiff2 = next->Co.y - k.Co.y;
							if ((ydiff1 <= 0.0f && ydiff2 <= 0.0f) || (ydiff1 >= 0.0f && ydiff2 >= 0.0f)) {
								h1.y = k.Co.y;
								k.AutoLocked = true;
							}
							else if (ydiff1 <= 0.0f) {
								if (prev->Co.y > h1.y) { h1.y = prev->Co.y; leftViolate = true; }
							}
							else if (prev->Co.y < h1.y) { h1.y = prev->Co.y; leftViolate = true; }
						}
					}
					if (IsAutoType(k.RightType)) {
						lenB /= len;
						h2 = p2 + tvec * lenB;
						if (k.RightType == HandleType::AutoClamped && next && prev) {
							const float ydiff1 = prev->Co.y - k.Co.y;
							const float ydiff2 = next->Co.y - k.Co.y;
							if ((ydiff1 <= 0.0f && ydiff2 <= 0.0f) || (ydiff1 >= 0.0f && ydiff2 >= 0.0f)) {
								h2.y = k.Co.y;
								k.AutoLocked = true;
							}
							else if (ydiff1 <= 0.0f) {
								if (next->Co.y < h2.y) { h2.y = next->Co.y; rightViolate = true; }
							}
							else if (next->Co.y > h2.y) { h2.y = next->Co.y; rightViolate = true; }
						}
					}
					if (leftViolate || rightViolate) {
						const float h1x = h1.x - p2.x;
						const float h2x = p2.x - h2.x;
						if (leftViolate) h2.y = p2.y + ((p2.y - h1.y) / h1x) * h2x;
						else h1.y = p2.y + ((p2.y - h2.y) / h2x) * h1x;
					}
				}
			}

			if (k.LeftType == HandleType::Vector) h1 = p2 - dvecA * (1.0f / 3.0f);
			if (k.RightType == HandleType::Vector) h2 = p2 + dvecB * (1.0f / 3.0f);

			if (k.LeftType == HandleType::Free || k.RightType == HandleType::Free ||
				(k.LeftType == HandleType::Vector && k.RightType == HandleType::Vector))
				return;

			float la = glm::length(p2 - h1);
			float lb = glm::length(p2 - h2);
			if (la == 0.0f) la = 1.0f;
			if (lb == 0.0f) lb = 1.0f;
			const float ratio = la / lb;
			constexpr float eps = 1e-5f;

			// Keys made in code count as selected, so the left handle leads like in Blender
			if (IsAlignedType(k.RightType) && la > eps) h2 = p2 + (1.0f / ratio) * (p2 - h1);
			if (IsAlignedType(k.LeftType) && lb > eps) h1 = p2 + ratio * (p2 - h2);
		}

		// ---------------------------------------------------------------- smoothing solver

		bool SolveTridiagonal(const float* a, const float* b, const float* c, const float* d, float* x, int count) {
			if (count < 1) return false;
			std::vector<double> c1(count), d1(count);
			double cPrev = double(c[0]) / b[0];
			double dPrev = double(d[0]) / b[0];
			c1[0] = cPrev; d1[0] = dPrev;
			int i;
			for (i = 1; i < count; i++) {
				const double denom = b[i] - a[i] * cPrev;
				c1[i] = cPrev = c[i] / denom;
				d1[i] = dPrev = (d[i] - a[i] * dPrev) / denom;
			}
			double xPrev = dPrev;
			x[--i] = float(xPrev);
			while (--i >= 0) {
				xPrev = d1[i] - c1[i] * xPrev;
				x[i] = float(xPrev);
			}
			return std::isfinite(xPrev);
		}

		bool SolveTridiagonalCyclic(const float* a, const float* b, const float* c, const float* d, float* x, int count) {
			if (count < 1) return false;
			if (count == 1) {
				x[0] = d[0] / (a[0] + b[0] + c[0]);
				return std::isfinite(x[0]);
			}
			if (count == 2) {
				const float a2[2] = { 0.0f, a[1] + c[1] };
				const float c2[2] = { a[0] + c[0], 0.0f };
				return SolveTridiagonal(a2, b, c2, d, x, count);
			}
			const float a0 = a[0], cN = c[count - 1];
			if (a0 == 0.0f && cN == 0.0f) return SolveTridiagonal(a, b, c, d, x, count);

			std::vector<float> tmp(count, 0.0f), b2(b, b + count);
			b2[0] -= a0;
			b2[count - 1] -= cN;
			tmp[0] = a0;
			tmp[count - 1] = cN;
			const bool ok = SolveTridiagonal(a, b2.data(), c, tmp.data(), tmp.data(), count) &&
				SolveTridiagonal(a, b2.data(), c, d, x, count);
			if (ok) {
				const float coeff = (x[0] + x[count - 1]) / (1.0f + tmp[0] + tmp[count - 1]);
				for (int i = 0; i < count; i++) x[i] -= coeff * tmp[i];
			}
			return ok;
		}

		void LockUnknown(float* a, float* b, float* c, float* d, int i, float value) {
			a[i] = c[i] = 0.0f;
			b[i] = 1.0f;
			d[i] = value;
		}

		bool SolveWithLimits(float* a, float* b, float* c, float* d, float* h, const float* hmin, const float* hmax, int n) {
			std::vector<float> a0(a, a + n), b0(b, b + n), c0(c, c + n), d0(d, d + n);
			std::vector<char> locked(n, 0), unlocks(n, 0);
			bool overshoot, unlocked;
			do {
				if (!SolveTridiagonalCyclic(a, b, c, d, h, n)) return false;
				bool all = false, anyLocked = false;
				overshoot = unlocked = false;
				do {
					for (int i = 0; i < n; i++) {
						if (h[i] >= hmin[i] && h[i] <= hmax[i]) continue;
						overshoot = true;
						const float target = h[i] > hmax[i] ? hmax[i] : hmin[i];
						if (target != 0.0f || all) {
							locked[i] = 1;
							LockUnknown(a, b, c, d, i, target);
							anyLocked = true;
						}
					}
					all = true;
				} while (overshoot && !anyLocked);

				if (!anyLocked) {
					for (int i = 0; i < n; i++) {
						if (!locked[i] || unlocks[i] >= 2) continue;
						const float state = a0[i] * h[(i + n - 1) % n] + b0[i] * h[i] + c0[i] * h[(i + 1) % n] - d0[i];
						const float relax = -state * b0[i];
						if ((relax > 0 && h[i] < hmax[i]) || (relax < 0 && h[i] > hmin[i])) {
							a[i] = a0[i]; b[i] = b0[i]; c[i] = c0[i]; d[i] = d0[i];
							locked[i] = 0;
							unlocks[i]++;
							unlocked = true;
						}
					}
				}
			} while (overshoot || unlocked);
			return true;
		}

		void EqContinuous(float* a, float* b, float* c, float* d, const float* dy, const float* l, int i) {
			a[i] = l[i] * l[i];
			b[i] = 2.0f * (l[i] + 1.0f);
			c[i] = 1.0f / l[i + 1];
			d[i] = dy[i] * l[i] * l[i] + dy[i + 1];
		}

		void EqNoAccelRight(float* a, float* b, float* c, float* d, const float* dy, const float* l, int i) {
			a[i] = 0.0f;
			b[i] = 2.0f;
			c[i] = 1.0f / l[i + 1];
			d[i] = dy[i + 1];
		}

		void EqNoAccelLeft(float* a, float* b, float* c, float* d, const float* dy, const float* l, int i) {
			a[i] = l[i] * l[i];
			b[i] = 2.0f * l[i];
			c[i] = 0.0f;
			d[i] = dy[i] * l[i] * l[i];
		}

		void Clamp(float* hmax, float* hmin, int i, float dy, bool noReverse, bool noOvershoot) {
			if (dy > 0) {
				if (noOvershoot) hmax[i] = std::min(hmax[i], dy);
				if (noReverse) hmin[i] = 0.0f;
			}
			else if (dy < 0) {
				if (noReverse) hmax[i] = 0.0f;
				if (noOvershoot) hmin[i] = std::max(hmin[i], dy);
			}
			else if (noReverse || noOvershoot) hmax[i] = hmin[i] = 0.0f;
		}

		void OutputHandle(Keyframe& k, bool right, float dy, bool endpoint) {
			glm::vec2 v = right ? k.HandleRight : k.HandleLeft;
			v.y = k.Co.y + dy;
			const HandleType hr = right ? k.RightType : k.LeftType;
			const HandleType hm = right ? k.LeftType : k.RightType;
			if (!(IsAutoType(hr) || hr == HandleType::Vector)) return;
			glm::vec2& mine = right ? k.HandleRight : k.HandleLeft;
			glm::vec2& other = right ? k.HandleLeft : k.HandleRight;
			mine = v;
			if (IsAlignedType(hm)) {
				const float hlen = glm::length(k.Co - other);
				const float h2len = glm::length(k.Co - mine);
				other = k.Co + (k.Co - mine) * (hlen / h2len);
			}
			else if (endpoint && (IsAutoType(hm) || hm == HandleType::Vector)) {
				other = k.Co + (k.Co - mine);
			}
		}

		bool SolveEndHandle(const Keyframe& k, HandleType t, bool end) {
			return t == HandleType::Vector || (end && IsAutoType(t) && !k.AutoLocked);
		}

		float HandleAdjust(glm::vec2& hsize, float dx) {
			const float fac = dx / (hsize.x + dx / 3.0f);
			if (fac < 1.0f) hsize *= fac;
			return 1.0f - 3.0f * hsize.x / dx;
		}

		void SmoothRun(std::vector<Keyframe>& k, int start, int count, bool cycle) {
			const int total = int(k.size());
			if (count < 2) return;
			const bool fullCycle = start == 0 && count == total && cycle;

			Keyframe& first = k[start];
			Keyframe& last = k[(start + count > total) ? start + count - total : start + count - 1];

			bool solveFirst = SolveEndHandle(first, first.RightType, start == 0);
			bool solveLast = SolveEndHandle(last, last.LeftType, start + count == total);
			if (count == 2 && !fullCycle && solveFirst == solveLast) return;

			std::vector<float> dx(count), dy(count), l(count), a(count), b(count), c(count), d(count), h(count), hmax(count), hmin(count);

			for (int i = 1, j = start + 1; i < count; i++, j++) {
				dx[i] = k[j].Co.x - k[j - 1].Co.x;
				dy[i] = k[j].Co.y - k[j - 1].Co.y;
				if (cycle && j == total - 1) j = 0;
			}

			if (fullCycle) {
				dx[0] = dx[count - 1];
				dy[0] = dy[count - 1];
				l[0] = l[count - 1] = dx[1] / dx[0];
			}
			else l[0] = l[count - 1] = 1.0f;
			for (int i = 1; i < count - 1; i++) l[i] = dx[i + 1] / dx[i];

			auto clamped = [](const Keyframe& key) {
				return key.LeftType == HandleType::AutoClamped || key.RightType == HandleType::AutoClamped;
			};
			bool clampedPrev = false, clampedCur = clamped(first);
			for (int i = 0; i < count; i++) { hmax[i] = FLT_MAX; hmin[i] = -FLT_MAX; }
			for (int i = 1, j = start + 1; i < count; i++, j++) {
				clampedPrev = clampedCur;
				clampedCur = clamped(k[j]);
				if (cycle && j == total - 1) {
					j = 0;
					clampedCur = clampedCur || clamped(k[j]);
				}
				Clamp(hmax.data(), hmin.data(), i - 1, dy[i], clampedPrev, clampedPrev);
				Clamp(hmax.data(), hmin.data(), i, dy[i] * l[i], clampedCur, clampedCur);
			}

			float firstAdj = 0.0f, lastAdj = 0.0f;
			int solveCount = count;
			if (fullCycle) {
				const int i = solveCount = count - 1;
				hmin[0] = std::max(hmin[0], hmin[i]);
				hmax[0] = std::min(hmax[0], hmax[i]);
				solveFirst = solveLast = true;
				EqContinuous(a.data(), b.data(), c.data(), d.data(), dy.data(), l.data(), 0);
			}
			else {
				if (!solveFirst) {
					glm::vec2 tmp = first.HandleRight - first.Co;
					firstAdj = HandleAdjust(tmp, dx[1]);
					LockUnknown(a.data(), b.data(), c.data(), d.data(), 0, tmp.y);
				}
				else EqNoAccelRight(a.data(), b.data(), c.data(), d.data(), dy.data(), l.data(), 0);

				if (!solveLast) {
					glm::vec2 tmp = last.Co - last.HandleLeft;
					lastAdj = HandleAdjust(tmp, dx[count - 1]);
					LockUnknown(a.data(), b.data(), c.data(), d.data(), count - 1, tmp.y);
				}
				else EqNoAccelLeft(a.data(), b.data(), c.data(), d.data(), dy.data(), l.data(), count - 1);
			}

			for (int i = 1; i < count - 1; i++)
				EqContinuous(a.data(), b.data(), c.data(), d.data(), dy.data(), l.data(), i);

			if (!fullCycle) {
				if (count > 2 || solveLast) b[1] += l[1] * firstAdj;
				if (count > 2 || solveFirst) b[count - 2] += lastAdj;
			}

			if (SolveWithLimits(a.data(), b.data(), c.data(), d.data(), h.data(), hmin.data(), hmax.data(), solveCount)) {
				if (fullCycle) h[count - 1] = h[0];
				for (int i = 1, j = start + 1; i < count - 1; i++, j++) {
					const bool end = j == total - 1;
					OutputHandle(k[j], false, -h[i] / l[i], end);
					if (end) j = 0;
					OutputHandle(k[j], true, h[i], end);
				}
				if (solveFirst) OutputHandle(first, true, h[0], start == 0);
				if (solveLast) OutputHandle(last, false, -h[count - 1] / l[count - 1], start + count == total);
			}
		}

		bool IsFreeAuto(const Keyframe& k) { return k.IsAuto() && !k.AutoLocked; }

		void SmoothCurve(std::vector<Keyframe>& k, bool cyclic) {
			const int total = int(k.size());
			cyclic = cyclic && IsFreeAuto(k[0]) && IsFreeAuto(k[total - 1]);
			int searchBase = 0;
			if (cyclic) {
				for (int i = 1; i < total - 1; i++)
					if (!IsFreeAuto(k[i])) { searchBase = i; break; }
				if (searchBase == 0) {
					SmoothRun(k, 0, total, cyclic);
					return;
				}
			}
			int start = searchBase, count = 1;
			for (int i = 1, j = start + 1; i < total; i++, j++) {
				if (j == total - 1 && cyclic) j = 0;
				if (!IsFreeAuto(k[j])) {
					SmoothRun(k, start, count + 1, cyclic);
					start = j;
					count = 1;
				}
				else count++;
			}
			if (count > 1) SmoothRun(k, start, count, cyclic);
		}

		// ---------------------------------------------------------------- modifiers

		float ModifierInfluence(const FModifier& m, float t) {
			const float influence = m.UseInfluence ? m.Influence : 1.0f;
			if (m.UseRange) {
				if (t < m.FrameStart || t > m.FrameEnd) return 0.0f;
				if (m.BlendIn != 0.0f && t >= m.FrameStart && t <= m.FrameStart + m.BlendIn) {
					const float a = m.FrameStart, b = m.FrameStart + m.BlendIn;
					return influence * (t - a) / (b - a);
				}
				if (m.BlendOut != 0.0f && t <= m.FrameEnd && t >= m.FrameEnd - m.BlendOut) {
					const float a = m.FrameEnd, b = m.FrameEnd - m.BlendOut;
					return influence * (t - a) / (b - a);
				}
			}
			return influence;
		}

		bool InModifierRange(const FModifier& m, float t) {
			return !m.UseRange || (m.FrameStart <= t && m.FrameEnd >= t);
		}

		float Lerp(float a, float b, float t) { return t * a + (1.0f - t) * b; }

		// Cycles time remap; also returns the value offset of Repeat with Offset
		float CyclesTime(const FCurve& curve, const FModifier& m, float t, float& valueOffset) {
			valueOffset = 0.0f;
			if (curve.Keys.empty()) return t;
			const glm::vec2 firstKey = curve.Keys.front().Co;
			const glm::vec2 lastKey = curve.Keys.back().Co;

			int side = 0, cycles = 0;
			CycleMode mode = CycleMode::None;
			float ofs = 0.0f;
			if (t < firstKey.x) {
				if (m.Before != CycleMode::None) { side = -1; mode = m.Before; cycles = m.CyclesBefore; ofs = firstKey.x; }
			}
			else if (t > lastKey.x) {
				if (m.After != CycleMode::None) { side = 1; mode = m.After; cycles = m.CyclesAfter; ofs = lastKey.x; }
			}
			if (side == 0 || mode == CycleMode::None) return t;

			const float cycdx = lastKey.x - firstKey.x;
			const float cycdy = lastKey.y - firstKey.y;
			if (cycdx == 0.0f) return t;

			const float cycle = float(side) * (t - ofs) / cycdx;
			const float cyct = std::fmod(t - ofs, cycdx);
			if (cycles != 0 && cycle > float(cycles)) return t;

			float cycyofs = 0.0f;
			if (mode == CycleMode::RepeatOffset) {
				cycyofs = side < 0 ? std::floor((t - ofs) / cycdx) : std::ceil((t - ofs) / cycdx);
				cycyofs *= cycdy;
			}

			if (cyct == 0.0f) {
				t = side == 1 ? lastKey.x : firstKey.x;
				if (mode == CycleMode::Mirror && (int(cycle) % 2)) t = side == 1 ? firstKey.x : lastKey.x;
			}
			else if (mode == CycleMode::Mirror && (int(cycle + 1) % 2)) {
				t = side < 0 ? firstKey.x - cyct : lastKey.x - cyct;
			}
			else t = firstKey.x + cyct;
			if (t < firstKey.x) t += cycdx;

			if (mode == CycleMode::RepeatOffset) valueOffset = cycyofs;
			return t;
		}

		// ---- Blender's Perlin noise (noise.cc), used by the Noise modifier

		uint32_t Rot(uint32_t x, int k) { return (x << k) | (x >> (32 - k)); }
		uint32_t Hash2(uint32_t kx, uint32_t ky) {
			uint32_t a, b, c;
			a = b = c = 0xdeadbeefu + (2u << 2) + 13u;
			b += ky;
			a += kx;
			c ^= b; c -= Rot(b, 14);
			a ^= c; a -= Rot(c, 11);
			b ^= a; b -= Rot(a, 25);
			c ^= b; c -= Rot(b, 16);
			a ^= c; a -= Rot(c, 4);
			b ^= a; b -= Rot(a, 14);
			c ^= b; c -= Rot(b, 24);
			return c;
		}
		float Fade(float t) { return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f); }
		float NoiseGrad(uint32_t hash, float x, float y) {
			const uint32_t h = hash & 7;
			const float u = h < 4 ? x : y;
			const float v = 2.0f * (h < 4 ? y : x);
			return ((h & 1) ? -u : u) + ((h & 2) ? -v : v);
		}
		float PerlinSigned(glm::vec2 p) {
			const int X = int(std::floor(p.x)), Y = int(std::floor(p.y));
			const float fx = p.x - float(X), fy = p.y - float(Y);
			const float u = Fade(fx), v = Fade(fy);
			const float v0 = NoiseGrad(Hash2(X, Y), fx, fy);
			const float v1 = NoiseGrad(Hash2(X + 1, Y), fx - 1.0f, fy);
			const float v2 = NoiseGrad(Hash2(X, Y + 1), fx, fy - 1.0f);
			const float v3 = NoiseGrad(Hash2(X + 1, Y + 1), fx - 1.0f, fy - 1.0f);
			const float x1 = 1.0f - u;
			return ((1.0f - v) * (v0 * x1 + v1 * u) + v * (v2 * x1 + v3 * u)) * 0.6616f;
		}
		// Fractal Perlin noise normalised to [0, 1]
		float PerlinFbm(glm::vec2 p, float detail, float roughness, float lacunarity) {
			float fscale = 1.0f, amp = 1.0f, maxamp = 0.0f, sum = 0.0f;
			for (int i = 0; i <= int(detail); i++) {
				sum += PerlinSigned(fscale * p) * amp;
				maxamp += amp;
				amp *= roughness;
				fscale *= lacunarity;
			}
			const float rmd = detail - std::floor(detail);
			if (rmd != 0.0f) {
				const float sum2 = sum + PerlinSigned(fscale * p) * amp;
				const float a = 0.5f * sum / maxamp + 0.5f, b = 0.5f * sum2 / (maxamp + amp) + 0.5f;
				return a + (b - a) * rmd;
			}
			return 0.5f * sum / maxamp + 0.5f;
		}

		void ModifierValue(const FModifier& m, float& v, float t, float cyclesOffset) {
			switch (m.Type) {
			case FModifierType::Generator: {
				if (m.PolyOrder <= 0) break;
				float value;
				if (!m.Factorised) {
					value = 0.0f;
					float power = 1.0f;
					const size_t n = std::min<size_t>(m.Coefficients.size(), size_t(m.PolyOrder) + 1);
					for (size_t i = 0; i < n; i++) {
						if (i) power *= t;
						value += m.Coefficients[i] * power;
					}
				}
				else {
					value = 1.0f;
					for (int i = 0; i < m.PolyOrder && size_t(i) * 2 + 1 < m.Coefficients.size(); i++)
						value *= m.Coefficients[i * 2] * t + m.Coefficients[i * 2 + 1];
				}
				v = m.Additive ? v + value : value;
				break;
			}
			case FModifierType::Function: {
				const double arg = m.PhaseMultiplier * t + m.PhaseOffset;
				double (*fn)(double) = nullptr;
				switch (m.Function) {
				case FunctionType::Sin: fn = [](double x) { return std::sin(x); }; break;
				case FunctionType::Cos: fn = [](double x) { return std::cos(x); }; break;
				case FunctionType::Sinc: fn = [](double x) { return std::fabs(x) < 0.0001 ? 1.0 : std::sin(3.14159265358979323846 * x) / (3.14159265358979323846 * x); }; break;
				case FunctionType::Tan:
					if (std::fabs(std::fmod(arg - 1.57079632679489661923, 3.14159265358979323846)) < FLT_EPSILON) { if (!m.Additive) v = 0.0f; }
					else fn = [](double x) { return std::tan(x); };
					break;
				case FunctionType::Ln:
					if (arg > 1.0) fn = [](double x) { return std::log(x); };
					else if (!m.Additive) v = 0.0f;
					break;
				case FunctionType::Sqrt:
					if (arg > 0.0) fn = [](double x) { return std::sqrt(x); };
					else if (!m.Additive) v = 0.0f;
					break;
				}
				if (fn) {
					const float value = float(m.Amplitude * float(fn(arg)) + m.ValueOffset);
					v = m.Additive ? v + value : value;
				}
				break;
			}
			case FModifierType::Envelope: {
				if (m.Envelope.empty()) break;
				float mn = 0.0f, mx = 0.0f;
				const EnvelopePoint& f0 = m.Envelope.front();
				const EnvelopePoint& fl = m.Envelope.back();
				if (f0.Frame >= t) { mn = f0.Min; mx = f0.Max; }
				else if (fl.Frame <= t) { mn = fl.Min; mx = fl.Max; }
				else {
					for (size_t i = 0; i + 1 < m.Envelope.size(); i++) {
						const EnvelopePoint& p = m.Envelope[i];
						const EnvelopePoint& q = m.Envelope[i + 1];
						if (p.Frame <= t && q.Frame >= t) {
							const float diff = q.Frame - p.Frame;
							const float afra = (t - p.Frame) / diff;
							const float bfra = (q.Frame - t) / diff;
							mn = bfra * p.Min + afra * q.Min;
							mx = bfra * p.Max + afra * q.Max;
							break;
						}
					}
				}
				const float fac = (v - (m.Reference + m.DefaultMin)) / (m.DefaultMax - m.DefaultMin);
				v = mn + fac * (mx - mn);
				break;
			}
			case FModifierType::Cycles:
				v += cyclesOffset;
				break;
			case FModifierType::Noise: {
				// The odd x offset keeps whole frames off the lattice, where Perlin noise is always 0
				const float scale = m.Scale == 0.0f ? 0.0f : 1.0f / m.Scale;
				const float n = PerlinFbm(glm::vec2((t - m.Offset) * scale + 0.61803398874f, m.Phase), float(m.Depth), m.Roughness, m.Lacunarity);
				switch (m.Blend) {
				case NoiseBlend::Add: v = v + n * m.Strength; break;
				case NoiseBlend::Subtract: v = v - n * m.Strength; break;
				case NoiseBlend::Multiply: v = v * n * m.Strength; break;
				case NoiseBlend::Replace: v = v + (n - 0.5f) * m.Strength; break;
				}
				break;
			}
			case FModifierType::Limits:
				if (m.UseMinY && v < m.MinY) v = m.MinY;
				if (m.UseMaxY && v > m.MaxY) v = m.MaxY;
				break;
			case FModifierType::Stepped:
				break;
			}
		}
	}

	// -------------------------------------------------------------------- easing

	namespace Ease {
		namespace {
			float BackIn(float t, float b, float c, float d, float s) { t /= d; return c * t * t * ((s + 1) * t - s) + b; }
			float BackOut(float t, float b, float c, float d, float s) { t = t / d - 1; return c * (t * t * ((s + 1) * t + s) + 1) + b; }
			float BackInOut(float t, float b, float c, float d, float s) {
				s *= 1.525f;
				if ((t /= d / 2) < 1.0f) return c / 2 * (t * t * ((s + 1) * t - s)) + b;
				t -= 2.0f;
				return c / 2 * (t * t * ((s + 1) * t + s) + 2) + b;
			}
			float BounceOut(float t, float b, float c, float d) {
				t /= d;
				if (t < (1 / 2.75f)) return c * (7.5625f * t * t) + b;
				if (t < (2 / 2.75f)) { t -= (1.5f / 2.75f); return c * ((7.5625f * t) * t + 0.75f) + b; }
				if (t < (2.5f / 2.75f)) { t -= (2.25f / 2.75f); return c * ((7.5625f * t) * t + 0.9375f) + b; }
				t -= (2.625f / 2.75f);
				return c * ((7.5625f * t) * t + 0.984375f) + b;
			}
			float BounceIn(float t, float b, float c, float d) { return c - BounceOut(d - t, 0, c, d) + b; }
			float BounceInOut(float t, float b, float c, float d) {
				if (t < d / 2) return BounceIn(t * 2, 0, c, d) * 0.5f + b;
				return BounceOut(t * 2 - d, 0, c, d) * 0.5f + c * 0.5f + b;
			}
			float CircIn(float t, float b, float c, float d) { t /= d; return -c * (std::sqrt(1 - t * t) - 1) + b; }
			float CircOut(float t, float b, float c, float d) { t = t / d - 1; return c * std::sqrt(1 - t * t) + b; }
			float CircInOut(float t, float b, float c, float d) {
				if ((t /= d / 2) < 1.0f) return -c / 2 * (std::sqrt(1 - t * t) - 1) + b;
				t -= 2.0f;
				return c / 2 * (std::sqrt(1 - t * t) + 1) + b;
			}
			float CubicIn(float t, float b, float c, float d) { t /= d; return c * t * t * t + b; }
			float CubicOut(float t, float b, float c, float d) { t = t / d - 1; return c * (t * t * t + 1) + b; }
			float CubicInOut(float t, float b, float c, float d) {
				if ((t /= d / 2) < 1.0f) return c / 2 * t * t * t + b;
				t -= 2.0f;
				return c / 2 * (t * t * t + 2) + b;
			}

			float ElasticBlend(float time, float change, float duration, float amplitude, float s, float f) {
				if (change != 0.0f) {
					const float t = std::fabs(s);
					if (amplitude != 0.0f) f *= amplitude / std::fabs(change);
					else f = 0.0f;
					if (std::fabs(time * duration) < t) {
						const float l = std::fabs(time * duration) / t;
						f = (f * l) + (1.0f - l);
					}
				}
				return f;
			}
			float ElasticIn(float t, float b, float c, float d, float a, float p) {
				float s, f = 1.0f;
				if (t == 0.0f) return b;
				if ((t /= d) == 1.0f) return b + c;
				t -= 1.0f;
				if (p == 0.0f) p = d * 0.3f;
				if (a == 0.0f || a < std::fabs(c)) {
					s = p / 4;
					f = ElasticBlend(t, c, d, a, s, f);
					a = c;
				}
				else s = p / (2 * kPi) * std::asin(c / a);
				return (-f * (a * std::pow(2.0f, 10 * t) * std::sin((t * d - s) * (2 * kPi) / p))) + b;
			}
			float ElasticOut(float t, float b, float c, float d, float a, float p) {
				float s, f = 1.0f;
				if (t == 0.0f) return b;
				if ((t /= d) == 1.0f) return b + c;
				t = -t;
				if (p == 0.0f) p = d * 0.3f;
				if (a == 0.0f || a < std::fabs(c)) {
					s = p / 4;
					f = ElasticBlend(t, c, d, a, s, f);
					a = c;
				}
				else s = p / (2 * kPi) * std::asin(c / a);
				return (f * (a * std::pow(2.0f, 10 * t) * std::sin((t * d - s) * (2 * kPi) / p))) + c + b;
			}
			float ElasticInOut(float t, float b, float c, float d, float a, float p) {
				float s, f = 1.0f;
				if (t == 0.0f) return b;
				if ((t /= d / 2) == 2.0f) return b + c;
				t -= 1.0f;
				if (p == 0.0f) p = d * (0.3f * 1.5f);
				if (a == 0.0f || a < std::fabs(c)) {
					s = p / 4;
					f = ElasticBlend(t, c, d, a, s, f);
					a = c;
				}
				else s = p / (2 * kPi) * std::asin(c / a);
				if (t < 0.0f) {
					f *= -0.5f;
					return (f * (a * std::pow(2.0f, 10 * t) * std::sin((t * d - s) * (2 * kPi) / p))) + b;
				}
				t = -t;
				f *= 0.5f;
				return (f * (a * std::pow(2.0f, 10 * t) * std::sin((t * d - s) * (2 * kPi) / p))) + c + b;
			}

			constexpr float kPowMin = 0.0009765625f;
			constexpr float kPowScale = 1.0f / (1.0f - 0.0009765625f);
			float ExpoIn(float t, float b, float c, float d) {
				if (t == 0.0f) return b;
				return c * (std::pow(2.0f, 10 * (t / d - 1)) - kPowMin) * kPowScale + b;
			}
			float ExpoOut(float t, float b, float c, float d) {
				if (t == 0.0f) return b;
				return c * (1 - (std::pow(2.0f, -10 * t / d) - kPowMin) * kPowScale) + b;
			}
			float ExpoInOut(float t, float b, float c, float d) {
				d *= 0.5f;
				c *= 0.5f;
				if (t <= d) return ExpoIn(t, b, c, d);
				return ExpoOut(t - d, b + c, c, d);
			}

			float QuadIn(float t, float b, float c, float d) { t /= d; return c * t * t + b; }
			float QuadOut(float t, float b, float c, float d) { t /= d; return -c * t * (t - 2) + b; }
			float QuadInOut(float t, float b, float c, float d) {
				if ((t /= d / 2) < 1.0f) return c / 2 * t * t + b;
				t -= 1.0f;
				return -c / 2 * (t * (t - 2) - 1) + b;
			}
			float QuartIn(float t, float b, float c, float d) { t /= d; return c * t * t * t * t + b; }
			float QuartOut(float t, float b, float c, float d) { t = t / d - 1; return -c * (t * t * t * t - 1) + b; }
			float QuartInOut(float t, float b, float c, float d) {
				if ((t /= d / 2) < 1.0f) return c / 2 * t * t * t * t + b;
				t -= 2.0f;
				return -c / 2 * (t * t * t * t - 2) + b;
			}
			float QuintIn(float t, float b, float c, float d) { t /= d; return c * t * t * t * t * t + b; }
			float QuintOut(float t, float b, float c, float d) { t = t / d - 1; return c * (t * t * t * t * t + 1) + b; }
			float QuintInOut(float t, float b, float c, float d) {
				if ((t /= d / 2) < 1.0f) return c / 2 * t * t * t * t * t + b;
				t -= 2.0f;
				return c / 2 * (t * t * t * t * t + 2) + b;
			}
			float SineIn(float t, float b, float c, float d) { return -c * std::cos(t / d * (kPi / 2)) + c + b; }
			float SineOut(float t, float b, float c, float d) { return c * std::sin(t / d * (kPi / 2)) + b; }
			float SineInOut(float t, float b, float c, float d) { return -c / 2 * (std::cos(kPi * t / d) - 1) + b; }
		}

		float Evaluate(Interpolation interp, Easing e, float t, float b, float c, float d, float back, float amp, float period) {
			switch (interp) {
			case Interpolation::Linear: return c * t / d + b;
			case Interpolation::Back:
				return e == Easing::In ? BackIn(t, b, c, d, back) : e == Easing::InOut ? BackInOut(t, b, c, d, back) : BackOut(t, b, c, d, back);
			case Interpolation::Bounce:
				return e == Easing::In ? BounceIn(t, b, c, d) : e == Easing::InOut ? BounceInOut(t, b, c, d) : BounceOut(t, b, c, d);
			case Interpolation::Circ:
				return e == Easing::Out ? CircOut(t, b, c, d) : e == Easing::InOut ? CircInOut(t, b, c, d) : CircIn(t, b, c, d);
			case Interpolation::Cubic:
				return e == Easing::Out ? CubicOut(t, b, c, d) : e == Easing::InOut ? CubicInOut(t, b, c, d) : CubicIn(t, b, c, d);
			case Interpolation::Elastic:
				return e == Easing::In ? ElasticIn(t, b, c, d, amp, period) : e == Easing::InOut ? ElasticInOut(t, b, c, d, amp, period) : ElasticOut(t, b, c, d, amp, period);
			case Interpolation::Expo:
				return e == Easing::Out ? ExpoOut(t, b, c, d) : e == Easing::InOut ? ExpoInOut(t, b, c, d) : ExpoIn(t, b, c, d);
			case Interpolation::Quad:
				return e == Easing::Out ? QuadOut(t, b, c, d) : e == Easing::InOut ? QuadInOut(t, b, c, d) : QuadIn(t, b, c, d);
			case Interpolation::Quart:
				return e == Easing::Out ? QuartOut(t, b, c, d) : e == Easing::InOut ? QuartInOut(t, b, c, d) : QuartIn(t, b, c, d);
			case Interpolation::Quint:
				return e == Easing::Out ? QuintOut(t, b, c, d) : e == Easing::InOut ? QuintInOut(t, b, c, d) : QuintIn(t, b, c, d);
			case Interpolation::Sine:
				return e == Easing::Out ? SineOut(t, b, c, d) : e == Easing::InOut ? SineInOut(t, b, c, d) : SineIn(t, b, c, d);
			default: return b;
			}
		}
	}

	// -------------------------------------------------------------------- Bezier segment

	void CorrectBezierSegment(const glm::vec2& v1, glm::vec2& v2, glm::vec2& v3, const glm::vec2& v4) {
		const glm::vec2 h1 = v1 - v2;
		const glm::vec2 h2 = v4 - v3;
		const float len = v4.x - v1.x;
		const float len1 = std::fabs(h1.x);
		const float len2 = std::fabs(h2.x);
		if ((len1 + len2) == 0.0f) return;
		// Each handle may reach the other key but not past it
		if (len1 > len) v2 = v1 - (len / len1) * h1;
		if (len2 > len) v3 = v4 - (len / len2) * h2;
	}

	float SolveBezierSegment(float x, const glm::vec2& v1, const glm::vec2& v2, const glm::vec2& v3, const glm::vec2& v4, bool& ok) {
		float roots[3];
		ok = FindZero(x, v1.x, v2.x, v3.x, v4.x, roots) > 0;
		if (!ok) return 0.0f;
		return BezierY(v1.y, v2.y, v3.y, v4.y, roots[0]);
	}

	// -------------------------------------------------------------------- FCurve

	int FCurve::FindKey(const std::vector<Keyframe>& keys, float frame, bool& exact) {
		constexpr float threshold = 0.0001f;
		auto eq = [&](float a, float b) { return a > b ? (a - b <= threshold) : (b - a <= threshold); };
		exact = false;
		const int n = int(keys.size());
		if (n == 0) return 0;
		float f = keys[0].Co.x;
		if (eq(frame, f)) { exact = true; return 0; }
		if (frame < f) return 0;
		f = keys[n - 1].Co.x;
		if (eq(frame, f)) { exact = true; return n - 1; }
		if (frame > f) return n;
		int start = 0, end = n;
		for (int loop = 0; start <= end && loop < n * 2; loop++) {
			const int mid = start + (end - start) / 2;
			const float midf = keys[mid].Co.x;
			if (eq(frame, midf)) { exact = true; return mid; }
			if (frame > midf) start = mid + 1;
			else if (frame < midf) end = mid - 1;
		}
		return start;
	}

	float FCurve::EvaluateKeys(float t) const {
		if (Keys.empty()) return 0.0f;
		const Keyframe& first = Keys.front();
		const Keyframe& last = Keys.back();
		const int n = int(Keys.size());

		auto extrapolate = [&](const Keyframe& end, const Keyframe& neighbor, bool before) {
			if (end.Interp == Interpolation::Constant || Extrap == Extrapolation::Constant || DiscreteValues)
				return end.Co.y;
			if (end.Interp == Interpolation::Linear) {
				if (n == 1) return end.Co.y;
				const float dx = end.Co.x - t;
				float fac = neighbor.Co.x - end.Co.x;
				if (fac == 0.0f) return end.Co.y;
				fac = (neighbor.Co.y - end.Co.y) / fac;
				return end.Co.y - fac * dx;
			}
			const glm::vec2 h = before ? end.HandleLeft : end.HandleRight;
			const float dx = end.Co.x - t;
			float fac = end.Co.x - h.x;
			if (fac == 0.0f) return end.Co.y;
			fac = (end.Co.y - h.y) / fac;
			return end.Co.y - fac * dx;
		};

		if (first.Co.x >= t) return extrapolate(first, n > 1 ? Keys[1] : first, true);
		if (last.Co.x <= t) return extrapolate(last, n > 1 ? Keys[n - 2] : last, false);

		bool exact = false;
		const int a = FindKey(Keys, t, exact);
		const Keyframe& key = Keys[std::min(a, n - 1)];
		if (exact) return key.Co.y;
		const Keyframe& prev = a > 0 ? Keys[a - 1] : key;
		if (std::fabs(key.Co.x - t) < 1.e-8f) return key.Co.y;
		if (t < prev.Co.x || key.Co.x < t) return 0.0f;

		const float begin = prev.Co.y;
		const float change = key.Co.y - prev.Co.y;
		const float duration = key.Co.x - prev.Co.x;
		const float time = t - prev.Co.x;

		if (prev.Interp == Interpolation::Constant || DiscreteValues || duration == 0.0f) return prev.Co.y;

		if (prev.Interp == Interpolation::Bezier) {
			glm::vec2 v1 = prev.Co, v2 = prev.HandleRight, v3 = key.HandleLeft, v4 = key.Co;
			if (std::fabs(v1.y - v4.y) < FLT_EPSILON && std::fabs(v2.y - v3.y) < FLT_EPSILON && std::fabs(v3.y - v4.y) < FLT_EPSILON)
				return v1.y;
			CorrectBezierSegment(v1, v2, v3, v4);
			bool ok;
			const float v = SolveBezierSegment(t, v1, v2, v3, v4, ok);
			return ok ? v : 0.0f;
		}
		return Ease::Evaluate(prev.Interp, prev.Ease, time, begin, change, duration, prev.Back, prev.Amplitude, prev.Period);
	}

	float FCurve::Evaluate(float frame) const { return EvaluateImpl(frame, 0.0f); }

	float FCurve::EvaluateDriven(float driverValue) const {
		// Without keys the driver value passes through, unless a modifier restricted to a
		// frame range is outside it (Blender's evaluate_fcurve_driver)
		float base = 0.0f;
		if (Keys.empty()) {
			bool linear = true;
			if (!ModifiersOff)
				for (const FModifier& m : Modifiers)
					if (m.UseRange && !(m.FrameStart <= driverValue && m.FrameEnd >= driverValue)) linear = false;
			if (linear) base = driverValue;
		}
		return EvaluateImpl(driverValue, base);
	}

	float FCurve::EvaluateImpl(float frame, float noKeysValue) const {
		float t = frame;
		const bool useMods = !Modifiers.empty() && !ModifiersOff;
		float cyclesOffset = 0.0f;

		if (useMods) {
			// Time modifiers run from the last to the first, like in Blender
			for (int i = int(Modifiers.size()) - 1; i >= 0; i--) {
				const FModifier& m = Modifiers[i];
				if (m.Muted || !InModifierRange(m, t)) continue;
				float nt = t;
				if (m.Type == FModifierType::Cycles) {
					if (i != 0) continue;   // Cycles only works first in the stack
					nt = CyclesTime(*this, m, t, cyclesOffset);
				}
				else if (m.Type == FModifierType::Limits) {
					if (m.UseMinX && t < m.MinX) nt = m.MinX;
					else if (m.UseMaxX && t > m.MaxX) nt = m.MaxX;
				}
				else if (m.Type == FModifierType::Stepped) {
					if ((m.UseStepStart && t < m.StepStart) || (m.UseStepEnd && t > m.StepEnd)) nt = t;
					else {
						const int block = int((t - m.StepOffset) / m.StepSize);
						nt = float(block) * m.StepSize + m.StepOffset;
					}
				}
				else continue;
				t = Lerp(nt, t, ModifierInfluence(m, t));
			}
		}

		float v = Keys.empty() ? noKeysValue : EvaluateKeys(t);

		if (useMods) {
			for (size_t i = 0; i < Modifiers.size(); i++) {
				const FModifier& m = Modifiers[i];
				if (m.Muted || !InModifierRange(m, t)) continue;
				if (m.Type == FModifierType::Stepped) continue;
				if (m.Type == FModifierType::Cycles && i != 0) continue;
				float nv = v;
				ModifierValue(m, nv, t, cyclesOffset);
				v = Lerp(nv, v, ModifierInfluence(m, t));
			}
		}

		if (IntegerValues) v = std::floor(v + 0.5f);
		return v;
	}

	bool FCurve::IsCyclic() const {
		if (Modifiers.empty()) return false;
		const FModifier& m = Modifiers.front();
		if (m.Type != FModifierType::Cycles || m.Muted || m.UseRange || m.UseInfluence) return false;
		auto cyc = [](CycleMode c) { return c == CycleMode::Repeat || c == CycleMode::RepeatOffset; };
		return m.CyclesBefore == 0 && m.CyclesAfter == 0 && cyc(m.Before) && cyc(m.After);
	}

	void FCurve::SortKeys() {
		std::stable_sort(Keys.begin(), Keys.end(), [](const Keyframe& a, const Keyframe& b) { return a.Co.x < b.Co.x; });
	}

	glm::vec2 FCurve::KeyRange() const {
		if (Keys.empty()) return glm::vec2(0.0f);
		return { Keys.front().Co.x, Keys.back().Co.x };
	}

	int FCurve::InsertKey(float frame, float value, Interpolation interp, HandleType handles) {
		bool exact = false;
		const int at = FindKey(Keys, frame, exact);
		if (exact) {
			Keyframe& k = Keys[at];
			const glm::vec2 delta(0.0f, value - k.Co.y);
			k.Co.y = value;
			k.HandleLeft += delta;
			k.HandleRight += delta;
			RecalculateHandles();
			return at;
		}
		Keyframe k;
		k.Co = { frame, value };
		k.HandleLeft = { frame - 1.0f, value };
		k.HandleRight = { frame + 1.0f, value };
		k.Interp = interp;
		k.LeftType = k.RightType = handles;
		Keys.insert(Keys.begin() + at, k);
		RecalculateHandles();
		return at;
	}

	void FCurve::RecalculateHandles() {
		SortKeys();
		const int n = int(Keys.size());
		if (n < 2) return;

		const bool smoothing = Smoothing != AutoSmoothing::None;
		Keyframe& first = Keys.front();
		Keyframe& last = Keys.back();
		const bool cycle = IsCyclic() && first.IsAuto() && last.IsAuto();

		// With a Cycles modifier the neighbour of an end key is the far end, moved by one cycle
		auto shifted = [](const Keyframe& in, const Keyframe& from, const Keyframe& to) {
			Keyframe out = in;
			const glm::vec2 delta = to.Co - from.Co;
			out.HandleLeft += delta; out.Co += delta; out.HandleRight += delta;
			return out;
		};
		Keyframe tmpPrev, tmpNext;

		for (int i = 0; i < n; i++) {
			Keyframe& k = Keys[i];
			if (k.HandleLeft.x > k.Co.x) k.HandleLeft.x = k.Co.x;
			if (k.HandleRight.x < k.Co.x) k.HandleRight.x = k.Co.x;

			const Keyframe* prev = nullptr;
			const Keyframe* next = nullptr;
			if (i > 0) prev = &Keys[i - 1];
			else if (cycle) { tmpPrev = shifted(Keys[n - 2], last, first); prev = &tmpPrev; }
			if (i < n - 1) next = &Keys[i + 1];
			else if (cycle) { tmpNext = shifted(Keys[1], first, last); next = &tmpNext; }

			CalcHandle(k, prev, next, smoothing);

			if (k.IsAuto() && !cycle && (i == 0 || i == n - 1) && Extrap == Extrapolation::Constant) {
				k.HandleLeft.y = k.HandleRight.y = k.Co.y;
				k.AutoLocked = true;
			}
		}

		if (cycle && (first.AutoLocked || last.AutoLocked)) {
			first.HandleLeft.y = first.HandleRight.y = first.Co.y;
			last.HandleLeft.y = last.HandleRight.y = last.Co.y;
			first.AutoLocked = last.AutoLocked = true;
		}

		if (smoothing) SmoothCurve(Keys, cycle);
	}
}
