#include "stpch.h"
#include "TerrainMask.h"

#include "Terrain/Brushes/BrushKernels.h"

#include <algorithm>
#include <atomic>
#include <cmath>

namespace Lunex::Terrain {

	namespace {
		float Band(float v, float from, float to, float soft) {
			const float s = std::max(soft, 1e-4f);
			return std::clamp((v - from) / s + 0.5f, 0.0f, 1.0f) * std::clamp((to - v) / s + 0.5f, 0.0f, 1.0f);
		}

		template<typename Fn>
		void ForAll(const Heightfield& h, Fn&& fn) {
			const int n = static_cast<int>(h.GetResolution());
			for (int z = 0; z < n; z++) for (int x = 0; x < n; x++) fn(x, z, h.Index(x, z));
		}

		std::vector<float> Blurred(const Heightfield& h, const std::vector<float>& values, int samples) {
			BrushKernels::Snapshot s;
			s.Rect = h.All();
			s.Width = static_cast<int>(h.GetResolution());
			s.Heights = values;
			return std::move(BrushKernels::Blurred(s, std::max(samples, 1)).Heights);
		}
	}

	void TerrainMask::Touch() {
		static std::atomic<uint64_t> s_Next{ 1 };
		m_Revision = s_Next++;
	}

	std::vector<float> ResampleGrid(const std::vector<float>& values, int from, int to) {
		if (from < 2 || to < 2 || values.size() != static_cast<size_t>(from) * from) return {};
		if (from == to) return values;
		std::vector<float> out(static_cast<size_t>(to) * to);
		const float scale = static_cast<float>(from - 1) / static_cast<float>(to - 1);
		for (int z = 0; z < to; z++)
			for (int x = 0; x < to; x++) {
				const float fx = x * scale, fz = z * scale;
				const int x0 = std::min(static_cast<int>(fx), from - 2), z0 = std::min(static_cast<int>(fz), from - 2);
				const float u = fx - x0, v = fz - z0;
				const float* a = &values[static_cast<size_t>(z0) * from + x0];
				out[static_cast<size_t>(z) * to + x] = (a[0] * (1 - u) + a[1] * u) * (1 - v) + (a[from] * (1 - u) + a[from + 1] * u) * v;
			}
		return out;
	}

	void TerrainMask::Clear() {
		if (m_Values.empty()) return;
		m_Values.clear();
		m_Values.shrink_to_fit();
		Touch();
	}

	void TerrainMask::Assign(const Heightfield& heights, std::vector<float> values) {
		if (values.size() != heights.GetHeights().size()) values.clear();
		for (float& v : values) v = std::clamp(v, 0.0f, 1.0f);
		m_Values = std::move(values);
		Touch();
	}

	std::vector<float>& TerrainMask::Edit(const Heightfield& heights) {
		if (m_Values.size() != heights.GetHeights().size()) m_Values.assign(heights.GetHeights().size(), 0.0f);
		return m_Values;
	}

	void TerrainMask::Invert(const Heightfield& heights) {
		for (float& v : Edit(heights)) v = 1.0f - v;
		if (std::all_of(m_Values.begin(), m_Values.end(), [](float v) { return v <= 0.0f; })) Clear();
		else Touch();
	}

	void TerrainMask::Blur(const Heightfield& heights, int samples) {
		if (IsEmpty()) return;
		m_Values = Blurred(heights, m_Values, samples);
		Touch();
	}

	void TerrainMask::Sharpen(const Heightfield&) {
		if (IsEmpty()) return;
		for (float& v : m_Values) v = std::clamp((v - 0.5f) * 1.8f + 0.5f, 0.0f, 1.0f);
		Touch();
	}

	void TerrainMask::Grow(const Heightfield& heights, int samples) {
		if (IsEmpty() || samples == 0) return;
		const int n = static_cast<int>(heights.GetResolution()), reach = std::abs(samples);
		// One axis after the other: the most (or the least) of what is around
		auto pass = [&](int stride, int lineStride) {
			std::vector<float> line(static_cast<size_t>(n));
			for (int l = 0; l < n; l++) {
				const size_t base = static_cast<size_t>(l) * lineStride;
				for (int i = 0; i < n; i++) line[i] = m_Values[base + static_cast<size_t>(i) * stride];
				for (int i = 0; i < n; i++) {
					float v = line[i];
					for (int k = std::max(i - reach, 0); k <= std::min(i + reach, n - 1); k++) v = samples > 0 ? std::max(v, line[k]) : std::min(v, line[k]);
					m_Values[base + static_cast<size_t>(i) * stride] = v;
				}
			}
		};
		pass(1, n);
		pass(n, 1);
		Touch();
	}

	void TerrainMask::FromSlope(const Heightfield& heights, float from, float to, float soft) {
		std::vector<float>& values = Edit(heights);
		ForAll(heights, [&](int x, int z, size_t i) {
			values[i] = Band(glm::degrees(std::acos(std::clamp(heights.NormalAt(x, z).y, -1.0f, 1.0f))), from, to, soft);
		});
		Touch();
	}

	void TerrainMask::FromHeight(const Heightfield& heights, float from, float to, float soft) {
		std::vector<float>& values = Edit(heights);
		ForAll(heights, [&](int x, int z, size_t i) { values[i] = Band(heights.At(x, z), from, to, soft); });
		Touch();
	}

	void TerrainMask::FromHollows(const Heightfield& heights, int samples, bool ridges) {
		const std::vector<float> around = Blurred(heights, heights.GetHeights(), samples);
		std::vector<float>& values = Edit(heights);
		double sum = 0.0;
		for (size_t i = 0; i < values.size(); i++) {
			const float below = (around[i] - heights.GetHeights()[i]) * (ridges ? -1.0f : 1.0f);
			values[i] = std::max(below, 0.0f);
			sum += values[i];
		}
		// Full where it is about three times as deep as usual
		const float full = static_cast<float>(sum / static_cast<double>(values.size())) * 3.0f;
		if (full <= 1e-6f) { Clear(); return; }
		for (float& v : values) v = std::min(v / full, 1.0f);
		Touch();
	}

	void TerrainMask::Resample(const Heightfield& before, const Heightfield& after) {
		if (IsEmpty()) return;
		Assign(after, ResampleGrid(m_Values, static_cast<int>(before.GetResolution()), static_cast<int>(after.GetResolution())));
	}

}
