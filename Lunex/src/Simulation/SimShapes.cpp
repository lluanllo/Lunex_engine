#include "stpch.h"
#include "SimTypes.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>

namespace Lunex::Sim {

	namespace {
		float Smallest(const glm::mat4& m) { return std::min(glm::length(glm::vec3(m[0])), std::min(glm::length(glm::vec3(m[1])), glm::length(glm::vec3(m[2])))); }

		float Hash(const glm::ivec3& p) {
			uint32_t h = static_cast<uint32_t>(p.x) * 374761393u + static_cast<uint32_t>(p.y) * 668265263u + static_cast<uint32_t>(p.z) * 2147483647u;
			h = (h ^ (h >> 13)) * 1274126177u;
			return static_cast<float>((h ^ (h >> 16)) & 0xFFFFu) / 65535.0f;
		}
		float Noise(const glm::vec3& p) {
			const glm::ivec3 i(glm::floor(p));
			glm::vec3 f = p - glm::vec3(i);
			f = f * f * (3.0f - 2.0f * f);
			const auto at = [&](int x, int y, int z) { return Hash(i + glm::ivec3(x, y, z)); };
			return glm::mix(glm::mix(glm::mix(at(0, 0, 0), at(1, 0, 0), f.x), glm::mix(at(0, 1, 0), at(1, 1, 0), f.x), f.y),
				glm::mix(glm::mix(at(0, 0, 1), at(1, 0, 1), f.x), glm::mix(at(0, 1, 1), at(1, 1, 1), f.x), f.y), f.z);
		}

		float Solid(const ShapeOp& op, const glm::vec3& at) {
			glm::vec3 p(op.ToShape * glm::vec4(at, 1.0f));
			const glm::vec3 h = glm::max(glm::vec3(op.Size), glm::vec3(1e-4f));
			float d = 0.0f;
			switch (static_cast<int>(op.Size.w)) {
				case ShapeOp::Sphere: d = (glm::length(p / h) - 1.0f) * std::min(h.x, std::min(h.y, h.z)); break;
				case ShapeOp::Box: { const glm::vec3 q = glm::abs(p) - h + op.Mix.z; d = glm::length(glm::max(q, glm::vec3(0.0f))) + std::min(std::max(q.x, std::max(q.y, q.z)), 0.0f) - op.Mix.z; break; }
				case ShapeOp::Cylinder: {
					const glm::vec2 q((glm::length(glm::vec2(p.x / h.x, p.z / h.z)) - 1.0f) * std::min(h.x, h.z) + op.Mix.z, std::abs(p.y) - h.y + op.Mix.z);
					d = glm::length(glm::max(q, glm::vec2(0.0f))) + std::min(std::max(q.x, q.y), 0.0f) - op.Mix.z;
					break;
				}
				case ShapeOp::Capsule: { const float l = std::max(h.y - h.x, 0.0f); p.y -= glm::clamp(p.y, -l, l); d = glm::length(p) - h.x; break; }
				case ShapeOp::Cone: {
					const float r = glm::length(glm::vec2(p.x, p.z));
					d = std::max(glm::dot(glm::normalize(glm::vec2(2.0f * h.y, h.x)), glm::vec2(r, p.y - h.y)), -p.y - h.y);
					break;
				}
				default: d = glm::length(glm::vec2(glm::length(glm::vec2(p.x, p.z)) - h.x, p.y)) - h.y; break;
			}
			return d * op.Mix.w;
		}

		// (the polynomial one: it only changes what is nearer than k)
		float Join(float a, float b, float k) {
			if (k <= 0.0f) return std::min(a, b);
			const float h = std::max(k - std::abs(a - b), 0.0f) / k;
			return std::min(a, b) - h * h * k * 0.25f;
		}
	}

	float Distance(std::span<const ShapeOp> ops, const glm::vec3& at) {
		float stack[Shape::kDepth];
		int top = -1;
		for (const ShapeOp& op : ops) {
			const int kind = static_cast<int>(op.Size.w);
			if (kind <= ShapeOp::Torus) {
				const float d = Solid(op, at);
				if (op.Mix.y > 0.5f && top >= 0) stack[top] = Join(stack[top], d, op.Mix.x);
				else if (top + 1 < Shape::kDepth) stack[++top] = d;
				continue;
			}
			if (top < 0) continue;
			if (kind <= ShapeOp::Overlap) {
				if (top < 1) continue;
				const float b = stack[top--];
				float& a = stack[top];
				a = kind == ShapeOp::Join ? Join(a, b, op.Mix.x) : kind == ShapeOp::Cut ? -Join(-a, b, op.Mix.x) : -Join(-a, -b, op.Mix.x);
			}
			else if (kind == ShapeOp::BreakUp) {
				const glm::vec3 q = glm::vec3(op.ToShape * glm::vec4(at, 1.0f)) * op.Extra.x + glm::vec3(0.0f, -op.Extra.z * 1.3f, 0.0f) + op.Extra.y;
				stack[top] += op.Mix.x * (glm::mix(0.9f, 0.55f, op.Extra.w) * Noise(q) + glm::mix(0.1f, 0.45f, op.Extra.w) * Noise(q * 2.3f + op.Extra.z) - 0.5f);
			}
			else if (kind == ShapeOp::Shell) stack[top] = std::abs(stack[top]) - op.Mix.x * 0.5f;
			else stack[top] -= op.Mix.x;
		}
		return top >= 0 ? stack[top] : 1e9f;
	}

	Shape Shape::Of(ShapeOp::Kind kind, const glm::vec3& half, float round) {
		Shape s;
		ShapeOp op;
		op.Size = glm::vec4(glm::max(half, glm::vec3(1e-4f)), static_cast<float>(kind));
		op.Mix.z = glm::clamp(round, 0.0f, std::min(half.x, std::min(half.y, half.z)));
		s.Ops.push_back(op);
		glm::vec3 reach(op.Size);
		if (kind == ShapeOp::Torus) reach = glm::vec3(half.x + half.y, half.y, half.x + half.y);
		if (kind == ShapeOp::Capsule || kind == ShapeOp::Cone) reach = glm::vec3(half.x, std::max(half.y, kind == ShapeOp::Capsule ? half.x : 0.0f), half.x);
		s.Min = -reach;
		s.Max = reach;
		return s;
	}

	void Shape::Move(const glm::mat4& by) {
		if (Ops.empty()) return;
		const glm::mat4 back = glm::inverse(by);
		const float scale = Smallest(by);
		for (ShapeOp& op : Ops) {
			op.ToShape = op.ToShape * back;
			op.Mix.w *= scale;
			if (static_cast<int>(op.Size.w) > ShapeOp::Torus) op.Mix.x *= scale;
		}
		glm::vec3 lo(1e30f), hi(-1e30f);
		for (int i = 0; i < 8; i++) {
			const glm::vec3 p(by * glm::vec4(i & 1 ? Max.x : Min.x, i & 2 ? Max.y : Min.y, i & 4 ? Max.z : Min.z, 1.0f));
			lo = glm::min(lo, p);
			hi = glm::max(hi, p);
		}
		Min = lo;
		Max = hi;
	}

	void Shape::Combine(const Shape& b, ShapeOp::Kind how, float blend) {
		if (b.Empty()) { if (how == ShapeOp::Overlap) *this = {}; return; }
		if (Empty()) { if (how == ShapeOp::Join) *this = b; return; }
		const size_t from = Ops.size();
		Ops.insert(Ops.end(), b.Ops.begin(), b.Ops.end());
		if (how == ShapeOp::Join) {
			// (a row of solids joined with this same blend goes on joining to the top)
			const bool row = std::all_of(b.Ops.begin(), b.Ops.end(), [&](const ShapeOp& op) { return static_cast<int>(op.Size.w) <= ShapeOp::Torus && (&op == b.Ops.data() || (op.Mix.y > 0.5f && op.Mix.x == blend)); });
			Min = glm::min(Min, b.Min - blend * 0.25f);
			Max = glm::max(Max, b.Max + blend * 0.25f);
			if (row) { Ops[from].Mix.x = blend; Ops[from].Mix.y = 1.0f; return; }
		}
		if (how == ShapeOp::Overlap) { Min = glm::max(Min, b.Min); Max = glm::max(glm::min(Max, b.Max), Min); }
		ShapeOp op;
		op.Size.w = static_cast<float>(how);
		op.Mix.x = blend;
		Ops.push_back(op);
	}

	void Shape::BreakUp(float amount, float size, float seed, float seconds, float detail) {
		if (Empty() || amount <= 0.0f) return;
		ShapeOp op;
		op.Size.w = static_cast<float>(ShapeOp::BreakUp);
		op.Mix.x = amount;
		op.Extra = glm::vec4(1.0f / std::max(size, 1e-3f), seed, seconds, glm::clamp(detail, 0.0f, 1.0f));
		Ops.push_back(op);
		Min -= amount * 0.5f;
		Max += amount * 0.5f;
	}

	void Shape::Shell(float thickness) {
		if (Empty()) return;
		ShapeOp op;
		op.Size.w = static_cast<float>(ShapeOp::Shell);
		op.Mix.x = std::max(thickness, 1e-4f);
		Ops.push_back(op);
		Min -= op.Mix.x * 0.5f;
		Max += op.Mix.x * 0.5f;
	}

	void Shape::Grow(float by) {
		if (Empty() || by == 0.0f) return;
		ShapeOp op;
		op.Size.w = static_cast<float>(ShapeOp::Grow);
		op.Mix.x = by;
		Ops.push_back(op);
		Min -= std::max(by, 0.0f);
		Max += std::max(by, 0.0f);
	}

	bool Frame::Colored() const {
		for (const Emitter& e : Emitters) if (e.Color != glm::vec3(1.0f)) return true;
		return false;
	}

}
