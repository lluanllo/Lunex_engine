#include "stpch.h"
#include "SoftBodySolver.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include <xmmintrin.h>

namespace Lunex {

	namespace {
		constexpr float kMaxSpeed = 80.0f;       // of a point, m/s
		constexpr float kPushOut = 3.0f;         // how fast it gets out of what it is already inside of, m/s
	}

	// ========================================================================
	// RIGID BODIES
	// ========================================================================

	void SoftRigid::Move(float h) {
		Linear += Acceleration * h;
		Position += Linear * h;
		const glm::quat spin(0.0f, Angular.x, Angular.y, Angular.z);
		Rotation = glm::normalize(Rotation + spin * Rotation * (0.5f * h));
	}

	void SoftRigid::Push(const glm::vec3& p, const glm::vec3& displacement, float h) {
		if (InvMass == 0.0f) return;
		const glm::vec3 turn = InvInertia * glm::cross(p - Position, displacement);
		Position += displacement * InvMass;
		Linear += displacement * (InvMass / h);
		Rotation = glm::normalize(Rotation + glm::quat(0.0f, turn.x, turn.y, turn.z) * Rotation * 0.5f);
		Angular += turn / h;
	}

	// ========================================================================
	// A SOFT BODY
	// ========================================================================

	SoftBody::SoftBody(std::shared_ptr<const SoftLattice> rest, float mass, const glm::vec3& position, const glm::quat& rotation)
		: m_Rest(std::move(rest)), m_Mass(std::max(mass, 1e-3f)) {
		m_InvMass.reserve(m_Rest->Points.size());
		for (float share : m_Rest->Share) m_InvMass.push_back(1.0f / std::max(share * m_Mass, 1e-7f));
		Reset(position, rotation);
	}

	void SoftBody::Reset(const glm::vec3& position, const glm::quat& rotation) {
		const size_t count = m_Rest->Points.size();
		Position.resize(count);
		for (size_t i = 0; i < count; i++) Position[i] = position + rotation * m_Rest->Points[i];
		Velocity.assign(count, glm::vec3(0.0f));
		m_Previous = Position;
		m_Turn = rotation;
		m_Elements.clear();
		for (const SoftTetra& tetra : m_Rest->Tetras) m_Elements.push_back({ tetra.InverseRest, tetra.Volume, {} });
		Still = 0.0f;
	}

	void SoftBody::Bounds(glm::vec3& lo, glm::vec3& hi) const {
		lo = glm::vec3(std::numeric_limits<float>::max()); hi = -lo;
		for (const glm::vec3& p : Position) { lo = glm::min(lo, p); hi = glm::max(hi, p); }
	}

	glm::vec3 SoftBody::Center() const {
		glm::vec3 c(0.0f);
		for (size_t i = 0; i < Position.size(); i++) c += Position[i] * m_Rest->Share[i];
		return c;
	}

	glm::vec3 SoftBody::LinearVelocity() const {
		glm::vec3 v(0.0f);
		for (size_t i = 0; i < Velocity.size(); i++) v += Velocity[i] * m_Rest->Share[i];
		return v;
	}

	glm::quat SoftBody::Turn() {
		// (Müller et al. 2016, A Robust Method to Extract the Rotational Part of Deformations)
		const glm::vec3 center = Center();
		glm::mat3 a(0.0f);
		for (size_t i = 0; i < Position.size(); i++) a += glm::outerProduct((Position[i] - center) * m_Rest->Share[i], m_Rest->Points[i] - m_Rest->Center);
		for (int i = 0; i < 20; i++) {
			const glm::mat3 r = glm::mat3_cast(m_Turn);
			const glm::vec3 w = (glm::cross(r[0], a[0]) + glm::cross(r[1], a[1]) + glm::cross(r[2], a[2])) /
				(std::abs(glm::dot(r[0], a[0]) + glm::dot(r[1], a[1]) + glm::dot(r[2], a[2])) + 1e-12f);
			const float angle = glm::length(w);
			if (angle < 1e-6f) break;
			m_Turn = glm::normalize(glm::angleAxis(angle, w / angle) * m_Turn);
		}
		return m_Turn;
	}

	float SoftBody::Volume() const {
		float now = 0.0f, rest = 0.0f;
		for (const SoftTetra& t : m_Rest->Tetras) {
			const glm::mat3 d(Position[t.P[1]] - Position[t.P[0]], Position[t.P[2]] - Position[t.P[0]], Position[t.P[3]] - Position[t.P[0]]);
			now += t.Volume * glm::determinant(d) * glm::determinant(t.InverseRest);
			rest += t.Volume;
		}
		return rest > 0.0f ? now / rest : 1.0f;
	}

	float SoftBody::Speed() const {
		float sum = 0.0f;
		for (size_t i = 0; i < Velocity.size(); i++) sum += glm::dot(Velocity[i], Velocity[i]) * m_Rest->Share[i];
		return std::sqrt(sum);
	}

	void SoftBody::AddVelocity(const glm::vec3& velocity) {
		for (glm::vec3& v : Velocity) v += velocity;
		Still = 0.0f;
	}

	void SoftBody::SetVelocity(const glm::vec3& velocity, const glm::vec3& spin) {
		const glm::vec3 center = Center();
		for (size_t i = 0; i < Velocity.size(); i++) Velocity[i] = velocity + glm::cross(spin, Position[i] - center);
		Still = 0.0f;
	}

	void SoftBody::Push(const glm::vec3& at, const glm::vec3& impulse, float radius) {
		// At least the cell under it, however small the radius
		float nearest = std::numeric_limits<float>::max();
		for (const glm::vec3& p : Position) nearest = std::min(nearest, glm::distance(p, at));
		radius = std::max(radius, nearest + glm::length(m_Rest->CellSize) * 0.75f);
		float total = 0.0f;
		const auto weight = [&](size_t i) { const float d = glm::distance(Position[i], at) / radius; return d < 1.0f ? (1.0f - d * d) * m_Rest->Share[i] : 0.0f; };
		for (size_t i = 0; i < Position.size(); i++) total += weight(i);
		if (total <= 0.0f) return;
		for (size_t i = 0; i < Position.size(); i++) Velocity[i] += impulse * (weight(i) / total * m_InvMass[i]);
		Still = 0.0f;
	}

	void SoftBody::Carry(const glm::vec3& from, const glm::quat& turnFrom, const glm::vec3& to, const glm::quat& turnTo) {
		const glm::quat turn = turnTo * glm::conjugate(turnFrom);
		for (glm::vec3& p : Position) p = to + turn * (p - from);
		for (glm::vec3& v : Velocity) v = turn * v;
		m_Previous = Position;
		m_Turn = glm::normalize(turn * m_Turn);
		Still = 0.0f;
	}

	bool SoftBody::Broken() const {
		for (const glm::vec3& p : Position) if (!(std::abs(p.x) + std::abs(p.y) + std::abs(p.z) < 1e7f)) return true;
		return false;
	}

	// ========================================================================
	// A STEP
	// ========================================================================

	struct SoftSolver {
		// What touches a member, for a whole step: which tetrahedron of the other a point of its skin may enter
		struct Near { int Of = 0, In = 0; uint32_t Skin = 0, Tetra = 0; glm::vec3 At{ 0.0f }, Normal{ 0.0f }; };   // At, Normal: the surface there, at rest
		// What touched in this substep
		struct Touched { int Of = 0, Rigid = -1; uint32_t Skin = 0; const Near* Other = nullptr; glm::vec3 Normal{ 0.0f }; };

		// Four at a time, or one
		struct Four {
			__m128 V;
			Four() = default;
			Four(__m128 v) : V(v) {}
			Four(float v) : V(_mm_set1_ps(v)) {}
			friend Four operator+(Four a, Four b) { return _mm_add_ps(a.V, b.V); }
			friend Four operator-(Four a, Four b) { return _mm_sub_ps(a.V, b.V); }
			friend Four operator*(Four a, Four b) { return _mm_mul_ps(a.V, b.V); }
			friend Four operator/(Four a, Four b) { return _mm_div_ps(a.V, b.V); }
			static Four Root(Four a) { return _mm_sqrt_ps(a.V); }
			// `yes` where a < b
			static Four Less(Four a, Four b, Four yes, Four no) { const __m128 m = _mm_cmplt_ps(a.V, b.V); return _mm_or_ps(_mm_and_ps(m, yes.V), _mm_andnot_ps(m, no.V)); }
			static void Load(const glm::vec4* const* from, Four* out) {
				__m128 a = _mm_loadu_ps(&from[0]->x), b = _mm_loadu_ps(&from[1]->x), c = _mm_loadu_ps(&from[2]->x), d = _mm_loadu_ps(&from[3]->x);
				_MM_TRANSPOSE4_PS(a, b, c, d);
				out[0].V = a; out[1].V = b; out[2].V = c; out[3].V = d;
			}
			static void Store(glm::vec4* const* to, const Four* in) {
				__m128 a = in[0].V, b = in[1].V, c = in[2].V, d = in[3].V;
				_MM_TRANSPOSE4_PS(a, b, c, d);
				_mm_storeu_ps(&to[0]->x, a); _mm_storeu_ps(&to[1]->x, b); _mm_storeu_ps(&to[2]->x, c); _mm_storeu_ps(&to[3]->x, d);
			}
			static constexpr int kLanes = 4;
		};
		struct One {
			float V;
			One() = default;
			One(float v) : V(v) {}
			friend One operator+(One a, One b) { return a.V + b.V; }
			friend One operator-(One a, One b) { return a.V - b.V; }
			friend One operator*(One a, One b) { return a.V * b.V; }
			friend One operator/(One a, One b) { return a.V / b.V; }
			static One Root(One a) { return std::sqrt(a.V); }
			static One Less(One a, One b, One yes, One no) { return a.V < b.V ? yes : no; }
			static void Load(const glm::vec4* const* from, One* out) { for (int i = 0; i < 4; i++) out[i].V = (*from[0])[i]; }
			static void Store(glm::vec4* const* to, const One* in) { *to[0] = { in[0].V, in[1].V, in[2].V, in[3].V }; }
			static constexpr int kLanes = 1;
		};

		struct Elasticity { float Mu, Lambda, RestJ, H2, Grow; };

		// The same tetrahedron of several cells that share no corner
		template<typename F> static void Stretch(SoftBody& body, const Elasticity& e, uint32_t cell, uint32_t which) {
			glm::vec4* corner[4][4];
			F x[4][4];   // x y z 1/mass
			const glm::vec4* rows[3][4];
			for (int lane = 0; lane < F::kLanes; lane++) {
				const uint32_t t = (cell + lane) * 5 + which;
				const float* element = &body.m_Elements[t].InverseRest[0][0];
				for (int r = 0; r < 3; r++) rows[r][lane] = reinterpret_cast<const glm::vec4*>(element + r * 4);
				for (int i = 0; i < 4; i++) corner[i][lane] = &body.m_Work[body.m_Rest->Tetras[t].P[i]];
			}
			for (int i = 0; i < 4; i++) F::Load(corner[i], x[i]);
			F b[12];     // columns of the inverse, the volume, nothing
			for (int r = 0; r < 3; r++) F::Load(rows[r], b + r * 4);
			for (int i = 0; i < 9; i++) b[i] = b[i] * F(e.Grow);
			F d[3][3], f[3][3];
			for (int c = 0; c < 3; c++) for (int r = 0; r < 3; r++) d[c][r] = x[c + 1][r] - x[0][r];
			for (int c = 0; c < 3; c++) for (int r = 0; r < 3; r++) f[c][r] = d[0][r] * b[c * 3] + d[1][r] * b[c * 3 + 1] + d[2][r] * b[c * 3 + 2];
			const auto dot = [](const F* a, const F* c) { return a[0] * c[0] + a[1] * c[1] + a[2] * c[2]; };
			const auto cross = [](const F* a, const F* c, F* out) { out[0] = a[1] * c[2] - a[2] * c[1]; out[1] = a[2] * c[0] - a[0] * c[2]; out[2] = a[0] * c[1] - a[1] * c[0]; };
			// Its shape and its volume, both at once: one after the other they would fight. (Crushed to a crumb only its
			// volume counts: the pull of its shape would keep it there)
			const F size = F::Root(dot(f[0], f[0]) + dot(f[1], f[1]) + dot(f[2], f[2]));
			const F over = F::Less(size, F(0.5f), F(0.0f), F(1.0f) / F::Less(size, F(0.5f), F(1.0f), size));
			F v[3][3];
			cross(f[1], f[2], v[0]); cross(f[2], f[0], v[1]); cross(f[0], f[1], v[2]);
			F gs[4][3], gv[4][3];
			for (int i = 0; i < 3; i++) for (int r = 0; r < 3; r++) {
				gs[i + 1][r] = (f[0][r] * b[i] + f[1][r] * b[3 + i] + f[2][r] * b[6 + i]) * over;
				gv[i + 1][r] = v[0][r] * b[i] + v[1][r] * b[3 + i] + v[2][r] * b[6 + i];
			}
			for (int r = 0; r < 3; r++) { gs[0][r] = F(0.0f) - (gs[1][r] + gs[2][r] + gs[3][r]); gv[0][r] = F(0.0f) - (gv[1][r] + gv[2][r] + gv[3][r]); }
			const F soft = F(1.0f) / (b[9] * F(e.H2));
			F ss = soft * F(1.0f / e.Mu), sv = F(0.0f), vv = soft * F(1.0f / e.Lambda);
			for (int i = 0; i < 4; i++) { ss = ss + x[i][3] * dot(gs[i], gs[i]); sv = sv + x[i][3] * dot(gs[i], gv[i]); vv = vv + x[i][3] * dot(gv[i], gv[i]); }
			const F cs = size * size * over, cv = dot(f[0], v[0]) - F(e.RestJ);
			const F det = F(1.0f) / (ss * vv - sv * sv);
			const F ls = (sv * cv - vv * cs) * det, lv = (sv * cs - ss * cv) * det;
			for (int i = 0; i < 4; i++) {
				for (int r = 0; r < 3; r++) x[i][r] = x[i][r] + (gs[i][r] * ls + gv[i][r] * lv) * x[i][3];
				F::Store(corner[i], x[i]);
			}
		}

		static void Elastic(SoftBody& body, float h) {
			const SoftMaterial& m = body.Material;
			const float young = std::max(m.Young, 1.0f), poisson = std::clamp(m.Poisson, 0.0f, 0.495f);
			Elasticity e;
			e.Mu = young / (2.0f * (1.0f + poisson));
			e.Lambda = std::max(young * poisson / ((1.0f + poisson) * (1.0f - 2.0f * poisson)), e.Mu * 0.05f);
			e.RestJ = 1.0f + e.Mu / e.Lambda;
			e.H2 = h * h;
			e.Grow = 1.0f / std::cbrt(std::max(m.Inflation, 0.01f));
			body.m_Work.resize(body.Position.size());
			for (size_t i = 0; i < body.Position.size(); i++) body.m_Work[i] = glm::vec4(body.Position[i], body.m_InvMass[i]);
			// (one substep from the first group to the last and the next one back: no side of it always has the last word)
			body.m_Backwards = !body.m_Backwards;
			for (int g = 0; g < 8; g++) {
				const int group = body.m_Backwards ? 7 - g : g;
				const uint32_t last = body.m_Rest->First[group + 1];
				for (uint32_t cell = body.m_Rest->First[group]; cell < last;) {
					const bool four = cell + 4 <= last;
					for (uint32_t k = 0; k < 5; k++) if (four) Stretch<Four>(body, e, cell, k); else Stretch<One>(body, e, cell, k);
					cell += four ? 4 : 1;
				}
			}
			for (size_t i = 0; i < body.Position.size(); i++) body.Position[i] = glm::vec3(body.m_Work[i]);
		}

		// Past its yield it takes the new shape as its own
		static void Dent(SoftBody& body, float dt) {
			const float yield = body.Material.Yield;
			if (yield <= 0.0f) return;
			const float rate = 1.0f - std::exp(-20.0f * dt), grow = 1.0f / std::cbrt(std::max(body.Material.Inflation, 0.01f));
			for (size_t i = 0; i < body.m_Elements.size(); i++) {
				const SoftTetra& t = body.m_Rest->Tetras[i];
				const glm::vec3 o = body.Position[t.P[0]];
				const glm::mat3 d(body.Position[t.P[1]] - o, body.Position[t.P[2]] - o, body.Position[t.P[3]] - o), f = d * body.m_Elements[i].InverseRest * grow;
				glm::mat3 strain = (glm::transpose(f) * f - glm::mat3(1.0f)) * 0.5f;
				const float mean = (strain[0][0] + strain[1][1] + strain[2][2]) / 3.0f;
				for (int k = 0; k < 3; k++) strain[k][k] -= mean;
				const float amount = std::sqrt(glm::dot(strain[0], strain[0]) + glm::dot(strain[1], strain[1]) + glm::dot(strain[2], strain[2]));
				if (amount <= yield || !std::isfinite(amount)) continue;
				glm::mat3 flow = glm::mat3(1.0f) + strain * (std::min((amount - yield) / amount * rate, 0.25f / amount));
				const float j = glm::determinant(flow);
				if (!(j > 0.1f)) continue;
				flow *= 1.0f / std::cbrt(j);
				const glm::mat3 next = body.m_Elements[i].InverseRest * glm::inverse(flow);
				// (never further than a few times its first shape: thin slivers stop the rest)
				const glm::mat3 whole = glm::inverse(t.InverseRest) * next;
				const float stretch = glm::dot(whole[0], whole[0]) + glm::dot(whole[1], whole[1]) + glm::dot(whole[2], whole[2]);
				if (stretch < 20.0f) body.m_Elements[i].InverseRest = next;
			}
		}

		// Its points towards moving as one piece. Touching something, that piece turns less and less too: what is soft
		// does not roll or rock for long
		static void Damp(SoftBody& body, bool touching, float h) {
			if (body.Material.Damping <= 0.0f) return;
			const float keep = std::exp(-body.Material.Damping * h);
			const glm::vec3 center = body.Center(), velocity = body.LinearVelocity();
			glm::vec3 momentum(0.0f);
			glm::mat3 inertia(0.0f);
			for (size_t i = 0; i < body.Position.size(); i++) {
				const glm::vec3 r = body.Position[i] - center;
				const float share = body.m_Rest->Share[i];
				momentum += glm::cross(r, body.Velocity[i]) * share;
				inertia += (glm::mat3(glm::dot(r, r)) - glm::outerProduct(r, r)) * share;
			}
			const float det = glm::determinant(inertia);
			const glm::vec3 spin = det > 1e-20f ? glm::inverse(inertia) * momentum : glm::vec3(0.0f);
			for (size_t i = 0; i < body.Position.size(); i++) {
				const glm::vec3 whole = velocity + glm::cross(touching ? spin * keep : spin, body.Position[i] - center);
				body.Velocity[i] = whole + (body.Velocity[i] - whole) * keep;
			}
		}

		static void Report(SoftIsland& island, int member, const SoftCollider* collider, int other, const glm::vec3& point, const glm::vec3& normal, const glm::vec3& impulse) {
			SoftIsland::Contact* contact = nullptr;
			for (auto it = island.Contacts.rbegin(); it != island.Contacts.rend() && !contact; ++it)
				if (it->Member == member && it->Collider == collider && it->Other == other) contact = &*it;
			if (!contact) { island.Contacts.push_back({ member, collider, other }); contact = &island.Contacts.back(); }
			contact->Impulse += impulse;
			if (const float size = glm::dot(impulse, normal); size >= contact->Most) { contact->Most = size; contact->Point = point; contact->Normal = normal; }
		}

		static void MoveSkin(SoftBody& body, const SoftBinding& skin, const std::array<float, 8>& weights, const glm::vec3& displacement) {
			const auto& cell = body.m_Rest->Cells[skin.Cell];
			for (int c = 0; c < 8; c++) body.Position[cell[c]] += displacement * (weights[c] * body.m_InvMass[cell[c]]);
		}

		// The points of the skin that may get to a collider in this step
		struct Reach { int Of = 0; const SoftCollider* Collider = nullptr; std::vector<uint32_t> Skins; };

		static void FindReach(SoftIsland& island, std::vector<Reach>& reach, const glm::vec3& gravity, float dt) {
			std::vector<glm::vec3> skin;
			for (int m = 0; m < static_cast<int>(island.Members.size()); m++) {
				const SoftBody& body = *island.Members[m].Body;
				if (island.Members[m].Colliders.empty()) continue;
				float fastest = 0.0f;
				for (const glm::vec3& v : body.Velocity) fastest = std::max(fastest, glm::dot(v, v));
				skin.clear();
				for (const SoftBinding& s : body.m_Rest->Skin) skin.push_back(body.SkinPoint(s));
				for (const SoftCollider* collider : island.Members[m].Colliders) {
					const SoftRigid& rigid = island.Rigids[collider->Rigid];
					const glm::vec3 half = (collider->Max - collider->Min) * 0.5f;
					// (what it is pushed by counts too: twice its speed, and a little for one that lies still)
					const float margin = body.Material.Thickness + 0.03f + (2.0f * std::sqrt(fastest) + glm::length(rigid.Linear) + glm::length(rigid.Angular) * std::min(glm::length(half), 10.0f) + glm::length(gravity) * dt) * dt;
					Reach r{ m, collider };
					for (uint32_t i = 0; i < skin.size(); i++)
						if (!glm::any(glm::lessThan(skin[i], collider->Min - margin)) && !glm::any(glm::greaterThan(skin[i], collider->Max + margin))) r.Skins.push_back(i);
					if (!r.Skins.empty()) reach.push_back(std::move(r));
				}
			}
		}

		static void Collide(SoftIsland& island, const Reach& reach, std::vector<Touched>& touched, float h) {
			SoftBody& body = *island.Members[reach.Of].Body;
			const SoftCollider* collider = reach.Collider;
			SoftRigid& rigid = island.Rigids[collider->Rigid];
			const float friction = body.Material.Friction * collider->Friction;
			for (const uint32_t index : reach.Skins) {
				const SoftBinding& skin = body.m_Rest->Skin[index];
				const auto& cell = body.m_Rest->Cells[skin.Cell];
				const std::array<float, 8> weights = SoftLattice::Weights(skin.At);
				glm::vec3 at(0.0f);
				for (int c = 0; c < 8; c++) at += body.Position[cell[c]] * weights[c];
				const glm::vec3 now = rigid.ToStart(at);
				if (glm::any(glm::lessThan(now, collider->Min)) || glm::any(glm::greaterThan(now, collider->Max))) continue;
				// Where it came from, as the collider sees it: with its own motion taken out
				glm::vec3 slide = at - rigid.VelocityAt(at) * h;
				for (int c = 0; c < 8; c++) slide -= body.m_Previous[cell[c]] * weights[c];
				glm::vec3 normal;
				float depth;
				if (!collider->Touch(rigid.ToStart(at - slide), now, body.Material.Thickness, normal, depth) || depth <= 0.0f) continue;
				normal = rigid.Rotation * (glm::conjugate(rigid.StartRotation) * normal);
				// What it came in by goes at once; what was already in, little by little
				depth = std::min(depth, std::max(-glm::dot(slide, normal), 0.0f) + kPushOut * h);

				float ease = 0.0f;
				for (int c = 0; c < 8; c++) ease += weights[c] * weights[c] * body.m_InvMass[cell[c]];
				const float against = ease + rigid.Ease(at, normal);
				if (against <= 0.0f) continue;
				glm::vec3 push = normal * (depth / against);
				glm::vec3 along = slide - normal * glm::dot(slide, normal);
				if (const float l = glm::length(along); l > 1e-7f && friction > 0.0f) {
					along /= l;
					push -= along * std::min(l / (ease + rigid.Ease(at, along)), friction * depth / against);
				}
				MoveSkin(body, skin, weights, push);
				rigid.Push(at, -push, h);
				touched.push_back({ reach.Of, collider->Rigid, index, nullptr, normal });
				Report(island, reach.Of, collider, -1, at, normal, push / h);
			}
		}

		// ---- Two soft bodies: the skin of one inside the tetrahedra of the other ----

		static void FindNear(SoftIsland& island, std::vector<Near>& meets, float dt) {
			const int count = static_cast<int>(island.Members.size());
			std::vector<glm::vec3> lo(count), hi(count);
			for (int i = 0; i < count; i++) island.Members[i].Body->Bounds(lo[i], hi[i]);
			std::vector<std::vector<uint32_t>> grid;
			for (int b = 0; b < count; b++) {
				const SoftBody& in = *island.Members[b].Body;
				bool made = false;
				glm::ivec3 cells(0);
				glm::vec3 step(1.0f);
				const float margin = in.Material.Thickness + 4.0f * dt;
				const glm::vec3 from = lo[b] - margin, to = hi[b] + margin;
				for (int a = 0; a < count; a++) {
					if (a == b || glm::any(glm::greaterThan(lo[a], to)) || glm::any(glm::lessThan(hi[a], from))) continue;
					if (!made) {
						// Its cells in a grid of its own size
						made = true;
						const float side = std::max({ in.m_Rest->CellSize.x, in.m_Rest->CellSize.y, in.m_Rest->CellSize.z });
						cells = glm::clamp(glm::ivec3(glm::ceil((to - from) / side)), glm::ivec3(1), glm::ivec3(40));
						step = (to - from) / glm::vec3(cells);
						grid.assign(static_cast<size_t>(cells.x) * cells.y * cells.z, {});
						for (uint32_t c = 0; c < in.m_Rest->Cells.size(); c++) {
							glm::vec3 cl(std::numeric_limits<float>::max()), ch(-cl);
							for (uint32_t p : in.m_Rest->Cells[c]) { cl = glm::min(cl, in.Position[p]); ch = glm::max(ch, in.Position[p]); }
							const glm::ivec3 g0 = glm::clamp(glm::ivec3((cl - margin - from) / step), glm::ivec3(0), cells - 1), g1 = glm::clamp(glm::ivec3((ch + margin - from) / step), glm::ivec3(0), cells - 1);
							for (int z = g0.z; z <= g1.z; z++) for (int y = g0.y; y <= g1.y; y++) for (int x = g0.x; x <= g1.x; x++)
								grid[(static_cast<size_t>(z) * cells.y + y) * cells.x + x].push_back(c);
						}
					}
					const SoftBody& of = *island.Members[a].Body;
					for (uint32_t s = 0; s < of.m_Rest->Skin.size(); s++) {
						const glm::vec3 p = of.SkinPoint(of.m_Rest->Skin[s]);
						if (glm::any(glm::lessThan(p, from)) || glm::any(glm::greaterThan(p, to))) continue;
						const glm::ivec3 g = glm::clamp(glm::ivec3((p - from) / step), glm::ivec3(0), cells - 1);
						// The one it is in, or the one it is least out of
						float best = -0.75f;
						uint32_t chosen = std::numeric_limits<uint32_t>::max();
						for (uint32_t c : grid[(static_cast<size_t>(g.z) * cells.y + g.y) * cells.x + g.x])
							for (uint32_t t = c * 5; t < c * 5 + 5; t++) {
								const glm::vec4 w = Inside(in, in.m_Rest->Tetras[t], p);
								if (const float least = std::min({ w.x, w.y, w.z, w.w }); least > best) { best = least; chosen = t; }
							}
						if (chosen == std::numeric_limits<uint32_t>::max()) continue;
						const SoftTetra& t = in.m_Rest->Tetras[chosen];
						Near found{ a, b, s, chosen };
						const glm::vec3 there = AtRest(*in.m_Rest, t, Inside(in, t, p));
						in.m_Rest->Surface(there, found.At, found.Normal);
						// (far from its surface and out of it: it cannot get there in this step)
						if (glm::dot(there - found.At, found.Normal) < margin * 2.0f) meets.push_back(found);
					}
				}
			}
		}

		// The weights of the corners of a tetrahedron, as it is now, at a point
		static glm::vec4 Inside(const SoftBody& body, const SoftTetra& t, const glm::vec3& p) {
			const glm::vec3 o = body.Position[t.P[0]];
			const glm::vec3 a = body.Position[t.P[1]] - o, b = body.Position[t.P[2]] - o, c = body.Position[t.P[3]] - o, d = p - o, bc = glm::cross(b, c);
			const float det = glm::dot(a, bc);
			if (std::abs(det) < 1e-20f) return glm::vec4(-1e3f);
			const glm::vec3 w(glm::dot(d, bc) / det, glm::dot(d, glm::cross(c, a)) / det, glm::dot(d, glm::cross(a, b)) / det);
			return { 1.0f - w.x - w.y - w.z, w };
		}

		static glm::vec3 AtRest(const SoftLattice& rest, const SoftTetra& t, const glm::vec4& w) {
			return rest.Points[t.P[0]] * w.x + rest.Points[t.P[1]] * w.y + rest.Points[t.P[2]] * w.z + rest.Points[t.P[3]] * w.w;
		}

		static void Meet(SoftIsland& island, const std::vector<Near>& meets, std::vector<Touched>& touched, float h) {
			for (const Near& n : meets) {
				SoftBody& of = *island.Members[n.Of].Body;
				SoftBody& in = *island.Members[n.In].Body;
				const SoftBinding& skin = of.m_Rest->Skin[n.Skin];
				const SoftTetra& t = in.m_Rest->Tetras[n.Tetra];
				const glm::vec3 p = of.SkinPoint(skin);
				const glm::vec4 w = Inside(in, t, p);
				if (std::min({ w.x, w.y, w.z, w.w }) < -1.5f) continue;
				const float d = glm::dot(AtRest(*in.m_Rest, t, w) - n.At, n.Normal);
				// From the shape at rest to the one it has now
				const glm::vec3 o = in.Position[t.P[0]];
				const glm::mat3 f = glm::mat3(in.Position[t.P[1]] - o, in.Position[t.P[2]] - o, in.Position[t.P[3]] - o) * t.InverseRest;
				if (std::abs(glm::determinant(f)) < 1e-6f) continue;
				glm::vec3 normal = glm::transpose(glm::inverse(f)) * n.Normal;
				const float steep = glm::length(normal);
				if (steep < 1e-6f) continue;
				normal /= steep;
				const float thickness = std::max(of.Material.Thickness, in.Material.Thickness);
				float depth = thickness - d / steep;
				if (depth <= 0.0f) continue;

				const std::array<float, 8> weights = SoftLattice::Weights(skin.At);
				const auto& cell = of.m_Rest->Cells[skin.Cell];
				float ease = 0.0f, other = 0.0f;
				glm::vec3 moved(0.0f);
				for (int c = 0; c < 8; c++) {
					ease += weights[c] * weights[c] * of.m_InvMass[cell[c]];
					moved += (of.Position[cell[c]] - of.m_Previous[cell[c]]) * weights[c];
				}
				for (int c = 0; c < 4; c++) {
					other += w[c] * w[c] * in.m_InvMass[t.P[c]];
					moved -= (in.Position[t.P[c]] - in.m_Previous[t.P[c]]) * w[c];
				}
				if (ease + other <= 0.0f) continue;
				depth = std::min(depth, std::max(-glm::dot(moved, normal), 0.0f) + kPushOut * h);
				glm::vec3 push = normal * depth, along = moved - normal * glm::dot(moved, normal);
				const float friction = std::sqrt(std::max(of.Material.Friction * in.Material.Friction, 0.0f));
				if (const float l = glm::length(along); l > 1e-7f) push -= along * (std::min(l, friction * depth) / l);
				push /= ease + other;
				MoveSkin(of, skin, weights, push);
				for (int c = 0; c < 4; c++) in.Position[t.P[c]] -= push * (w[c] * in.m_InvMass[t.P[c]]);
				touched.push_back({ n.Of, -1, n.Skin, &n, normal });
				Report(island, n.Of, nullptr, n.In, p, normal, push / h);
			}
		}

		// Being pushed out of something is not a throw: it gets no speed from it
		static void Calm(SoftIsland& island, const std::vector<Touched>& touched) {
			for (const Touched& t : touched) {
				SoftBody& of = *island.Members[t.Of].Body;
				const SoftBinding& skin = of.m_Rest->Skin[t.Skin];
				const std::array<float, 8> weights = SoftLattice::Weights(skin.At);
				const auto& cell = of.m_Rest->Cells[skin.Cell];
				const glm::vec3 p = of.SkinPoint(skin);
				glm::vec3 velocity(0.0f);
				float ease = 0.0f;
				for (int c = 0; c < 8; c++) { velocity += of.Velocity[cell[c]] * weights[c]; ease += weights[c] * weights[c] * of.m_InvMass[cell[c]]; }
				SoftBody* in = t.Other ? island.Members[t.Other->In].Body : nullptr;
				const SoftTetra* tetra = in ? &in->m_Rest->Tetras[t.Other->Tetra] : nullptr;
				glm::vec4 w(0.0f);
				if (in) {
					w = Inside(*in, *tetra, p);
					for (int c = 0; c < 4; c++) { velocity -= in->Velocity[tetra->P[c]] * w[c]; ease += w[c] * w[c] * in->m_InvMass[tetra->P[c]]; }
				}
				else { velocity -= island.Rigids[t.Rigid].VelocityAt(p); ease += island.Rigids[t.Rigid].Ease(p, t.Normal); }
				const float leaving = glm::dot(velocity, t.Normal);
				if (leaving <= 0.0f || ease <= 0.0f) continue;
				const glm::vec3 impulse = t.Normal * (-leaving / ease);
				for (int c = 0; c < 8; c++) of.Velocity[cell[c]] += impulse * (weights[c] * of.m_InvMass[cell[c]]);
				if (in) for (int c = 0; c < 4; c++) in->Velocity[tetra->P[c]] -= impulse * (w[c] * in->m_InvMass[tetra->P[c]]);
				else island.Rigids[t.Rigid].Kick(p, -impulse);
			}
		}

		static void Hold(SoftIsland& island, SoftBody& body, float left, float h) {
			for (const SoftBody::Anchor& anchor : body.Anchors) {
				glm::vec3& x = body.Position[anchor.Point];
				if (anchor.Rigid < 0) { x = body.m_Previous[anchor.Point] + (anchor.At - body.m_Previous[anchor.Point]) * left; continue; }
				SoftRigid& rigid = island.Rigids[anchor.Rigid];
				const glm::vec3 to = rigid.FromStart(anchor.At), d = to - x;
				const float l = glm::length(d);
				if (l < 1e-8f) continue;
				const float ease = body.m_InvMass[anchor.Point], hold = rigid.Ease(to, d / l);
				const glm::vec3 push = d / (ease + hold);
				x += push * ease;
				rigid.Push(to, -push, h);
			}
		}
	};

	void SoftIsland::Step(const glm::vec3& gravity, float dt) {
		Contacts.clear();
		if (Members.empty() || dt <= 0.0f) return;
		int substeps = 1;
		for (const Member& m : Members) substeps = std::max(substeps, std::clamp(m.Body->Material.Substeps, 1, 40));
		const float h = dt / substeps;
		for (SoftRigid& rigid : Rigids) rigid.Begin();
		for (Member& m : Members) {
			// (what hangs from a fixed place weighs as much as the world)
			SoftBody& body = *m.Body;
			for (size_t i = 0; i < body.m_InvMass.size(); i++) body.m_InvMass[i] = 1.0f / std::max(body.m_Rest->Share[i] * body.m_Mass, 1e-7f);
			for (const SoftBody::Anchor& anchor : body.Anchors) if (anchor.Rigid < 0) body.m_InvMass[anchor.Point] = 0.0f;
		}
		std::vector<SoftSolver::Near> meets;
		if (Members.size() > 1) SoftSolver::FindNear(*this, meets, dt);

		std::vector<SoftSolver::Reach> reach;
		SoftSolver::FindReach(*this, reach, gravity, dt);
		std::vector<SoftSolver::Touched> touched;
		for (int s = 0; s < substeps; s++) {
			touched.clear();
			for (SoftRigid& rigid : Rigids) rigid.Move(h);
			for (Member& m : Members) {
				SoftBody& body = *m.Body;
				const glm::vec3 fall = gravity * (body.Material.GravityScale * h);
				for (size_t i = 0; i < body.Position.size(); i++) {
					body.m_Previous[i] = body.Position[i];
					glm::vec3& v = body.Velocity[i];
					v += fall;
					if (const float speed = glm::length(v); speed > kMaxSpeed) v *= kMaxSpeed / speed;
					body.Position[i] += v * h;
				}
				SoftSolver::Hold(*this, body, 1.0f / static_cast<float>(substeps - s), h);
				SoftSolver::Elastic(body, h);
				SoftSolver::Hold(*this, body, 1.0f / static_cast<float>(substeps - s), h);
			}
			if (!meets.empty()) SoftSolver::Meet(*this, meets, touched, h);
			for (const SoftSolver::Reach& r : reach) SoftSolver::Collide(*this, r, touched, h);
			for (Member& m : Members) {
				SoftBody& body = *m.Body;
				for (size_t i = 0; i < body.Position.size(); i++) body.Velocity[i] = (body.Position[i] - body.m_Previous[i]) / h;
			}
			SoftSolver::Calm(*this, touched);
			for (int m = 0; m < static_cast<int>(Members.size()); m++) {
				const bool touching = std::any_of(touched.begin(), touched.end(), [&](const auto& t) { return t.Of == m || (t.Other && t.Other->In == m); });
				SoftSolver::Damp(*Members[m].Body, touching, h);
			}
		}
		for (Member& m : Members) SoftSolver::Dent(*m.Body, dt);
	}

}
