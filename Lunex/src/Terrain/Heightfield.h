#pragma once

/**
 * @file Heightfield.h
 * @brief The heights of a terrain: a square grid of samples in the XZ plane of the entity, centred
 * on its origin, one height (local Y) per sample. What the sculpt brushes change and what the
 * terrain mesh is built from.
 *
 * Every change is recorded as a dirty rectangle of samples and bumps the revision, so the mesh
 * rebuilds only the part that changed.
 */

#include <glm/glm.hpp>

#include <cstdint>
#include <optional>
#include <vector>

namespace Lunex::Terrain {

	// Samples [Min, Max] (inclusive) of a heightfield; empty when Min > Max
	struct SampleRect {
		glm::ivec2 Min{ 1 }, Max{ 0 };

		bool IsEmpty() const { return Min.x > Max.x || Min.y > Max.y; }
		void Include(const SampleRect& other);
		SampleRect Grown(int by, int resolution) const;
	};

	class Heightfield {
	public:
		static constexpr uint32_t kMinResolution = 17;
		static constexpr uint32_t kMaxResolution = 2049;

		Heightfield() : Heightfield(257, 100.0f) {}
		Heightfield(uint32_t resolution, float size);

		// Samples per side and side length (world units of the entity)
		uint32_t GetResolution() const { return m_Resolution; }
		float GetSize() const { return m_Size; }
		float GetSpacing() const { return m_Size / static_cast<float>(m_Resolution - 1); }
		uint64_t GetRevision() const { return m_Revision; }

		float At(int x, int z) const { return m_Heights[Index(x, z)]; }
		const std::vector<float>& GetHeights() const { return m_Heights; }

		// ---- Changes (each one marks its samples dirty) ----
		void Set(int x, int z, float height) { m_Heights[Index(x, z)] = height; }
		// After writing samples with Set: what changed
		void MarkDirty(const SampleRect& rect);
		// Every height at once (`heights` has resolution^2 values)
		void Assign(uint32_t resolution, float size, std::vector<float> heights);
		// Bilinear resampling to another resolution (same size)
		void Resample(uint32_t resolution);
		void SetSize(float size);
		void Fill(float height);

		// What changed since the last call (the whole grid after a resize)
		SampleRect TakeDirty();

		// ---- Geometry (local space of the entity) ----
		glm::vec2 SampleToLocal(float x, float z) const;
		glm::vec2 LocalToSample(const glm::vec2& xz) const;
		// Bilinear height at a local XZ position (clamped to the edges)
		float HeightAt(const glm::vec2& xz) const;
		// Normal of the surface at a sample (central differences)
		glm::vec3 NormalAt(int x, int z) const;
		glm::vec2 GetHeightRange() const;
		// First hit of a ray (local space) with the surface
		std::optional<glm::vec3> Raycast(const glm::vec3& origin, const glm::vec3& direction) const;

		bool Contains(int x, int z) const { return x >= 0 && z >= 0 && x < static_cast<int>(m_Resolution) && z < static_cast<int>(m_Resolution); }
		size_t Index(int x, int z) const { return static_cast<size_t>(z) * m_Resolution + static_cast<size_t>(x); }
		SampleRect All() const { return { glm::ivec2(0), glm::ivec2(static_cast<int>(m_Resolution) - 1) }; }

		static uint32_t ClampResolution(uint32_t resolution);

	private:
		uint32_t m_Resolution;
		float m_Size;
		std::vector<float> m_Heights;
		SampleRect m_Dirty;
		uint64_t m_Revision = 1;
	};

}
