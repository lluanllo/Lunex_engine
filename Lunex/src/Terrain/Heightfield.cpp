#include "stpch.h"
#include "Heightfield.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace Lunex::Terrain {

	void SampleRect::Include(const SampleRect& other) {
		if (other.IsEmpty()) return;
		if (IsEmpty()) { *this = other; return; }
		Min = glm::min(Min, other.Min);
		Max = glm::max(Max, other.Max);
	}

	SampleRect SampleRect::Grown(int by, int resolution) const {
		if (IsEmpty()) return *this;
		return { glm::max(Min - by, glm::ivec2(0)), glm::min(Max + by, glm::ivec2(resolution - 1)) };
	}

	uint32_t Heightfield::ClampResolution(uint32_t resolution) {
		return std::clamp(resolution, kMinResolution, kMaxResolution);
	}

	Heightfield::Heightfield(uint32_t resolution, float size)
		: m_Resolution(ClampResolution(resolution)), m_Size(std::max(size, 0.01f)),
		m_Heights(static_cast<size_t>(m_Resolution) * m_Resolution, 0.0f), m_Dirty(All()) {}

	void Heightfield::MarkDirty(const SampleRect& rect) {
		m_Dirty.Include(rect);
		m_Revision++;
	}

	void Heightfield::Assign(uint32_t resolution, float size, std::vector<float> heights) {
		m_Resolution = ClampResolution(resolution);
		m_Size = std::max(size, 0.01f);
		heights.resize(static_cast<size_t>(m_Resolution) * m_Resolution, 0.0f);
		m_Heights = std::move(heights);
		MarkDirty(All());
	}

	void Heightfield::Resample(uint32_t resolution) {
		resolution = ClampResolution(resolution);
		if (resolution == m_Resolution) return;
		std::vector<float> heights(static_cast<size_t>(resolution) * resolution);
		const float scale = static_cast<float>(m_Resolution - 1) / static_cast<float>(resolution - 1);
		for (uint32_t z = 0; z < resolution; z++)
			for (uint32_t x = 0; x < resolution; x++)
				heights[static_cast<size_t>(z) * resolution + x] = HeightAt(SampleToLocal(x * scale, z * scale));
		Assign(resolution, m_Size, std::move(heights));
	}

	void Heightfield::SetSize(float size) {
		m_Size = std::max(size, 0.01f);
		MarkDirty(All());
	}

	void Heightfield::Fill(float height) {
		std::fill(m_Heights.begin(), m_Heights.end(), height);
		MarkDirty(All());
	}

	SampleRect Heightfield::TakeDirty() {
		SampleRect dirty = m_Dirty;
		m_Dirty = SampleRect{};
		return dirty;
	}

	glm::vec2 Heightfield::SampleToLocal(float x, float z) const {
		const float spacing = GetSpacing();
		return glm::vec2(x * spacing - m_Size * 0.5f, z * spacing - m_Size * 0.5f);
	}

	glm::vec2 Heightfield::LocalToSample(const glm::vec2& xz) const {
		return (xz + glm::vec2(m_Size * 0.5f)) / GetSpacing();
	}

	float Heightfield::HeightAt(const glm::vec2& xz) const {
		const float last = static_cast<float>(m_Resolution - 1);
		const glm::vec2 s = glm::clamp(LocalToSample(xz), glm::vec2(0.0f), glm::vec2(last));
		const int x0 = std::min(static_cast<int>(s.x), static_cast<int>(m_Resolution) - 2);
		const int z0 = std::min(static_cast<int>(s.y), static_cast<int>(m_Resolution) - 2);
		const float fx = s.x - x0, fz = s.y - z0;
		const float a = glm::mix(At(x0, z0), At(x0 + 1, z0), fx);
		const float b = glm::mix(At(x0, z0 + 1), At(x0 + 1, z0 + 1), fx);
		return glm::mix(a, b, fz);
	}

	glm::vec3 Heightfield::NormalAt(int x, int z) const {
		const int last = static_cast<int>(m_Resolution) - 1;
		const int x0 = std::max(x - 1, 0), x1 = std::min(x + 1, last);
		const int z0 = std::max(z - 1, 0), z1 = std::min(z + 1, last);
		const float spacing = GetSpacing();
		const float dx = (At(x1, z) - At(x0, z)) / (spacing * static_cast<float>(x1 - x0));
		const float dz = (At(x, z1) - At(x, z0)) / (spacing * static_cast<float>(z1 - z0));
		return glm::normalize(glm::vec3(-dx, 1.0f, -dz));
	}

	glm::vec2 Heightfield::GetHeightRange() const {
		const auto [lo, hi] = std::minmax_element(m_Heights.begin(), m_Heights.end());
		return glm::vec2(*lo, *hi);
	}

	std::optional<glm::vec3> Heightfield::Raycast(const glm::vec3& origin, const glm::vec3& direction) const {
		// The box around the surface, then steps of half a sample until the ray goes below it
		const glm::vec2 range = GetHeightRange();
		const float half = m_Size * 0.5f, pad = GetSpacing();
		const glm::vec3 lo(-half, range.x - pad, -half), hi(half, range.y + pad, half);
		float t0 = 0.0f, t1 = std::numeric_limits<float>::max();
		for (int a = 0; a < 3; a++) {
			if (std::abs(direction[a]) < 1e-8f) {
				if (origin[a] < lo[a] || origin[a] > hi[a]) return std::nullopt;
				continue;
			}
			float tNear = (lo[a] - origin[a]) / direction[a], tFar = (hi[a] - origin[a]) / direction[a];
			if (tNear > tFar) std::swap(tNear, tFar);
			t0 = std::max(t0, tNear);
			t1 = std::min(t1, tFar);
			if (t0 > t1) return std::nullopt;
		}

		auto above = [&](float t) { const glm::vec3 p = origin + direction * t; return p.y - HeightAt({ p.x, p.z }); };
		const float step = GetSpacing() * 0.5f / std::max(glm::length(glm::vec2(direction.x, direction.z)) + std::abs(direction.y), 1e-4f);
		float previous = t0;
		if (above(t0) < 0.0f) return origin + direction * t0;   // starts under the surface
		for (float t = t0 + step; previous < t1; t += step) {
			t = std::min(t, t1);
			const float h = above(t);
			if (h <= 0.0f) {
				float a = previous, b = t;
				for (int i = 0; i < 12; i++) {
					const float m = (a + b) * 0.5f;
					if (above(m) > 0.0f) a = m; else b = m;
				}
				return origin + direction * b;
			}
			previous = t;
		}
		return std::nullopt;
	}

}
