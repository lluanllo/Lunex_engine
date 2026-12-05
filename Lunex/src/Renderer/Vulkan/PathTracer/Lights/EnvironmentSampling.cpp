#include "stpch.h"
#include "EnvironmentSampling.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

namespace Lunex::PathTrace {

	void EnvironmentSampling::Create() {
		// Sobol points of every byte of the index (dimensions 2, 3, 4), low byte and high byte
		static const uint32_t kSobol[3][16] = {
			{ 0x80000000u, 0xc0000000u, 0xa0000000u, 0xf0000000u, 0x88000000u, 0xcc000000u, 0xaa000000u, 0xff000000u, 0x80800000u, 0xc0c00000u, 0xa0a00000u, 0xf0f00000u, 0x88880000u, 0xcccc0000u, 0xaaaa0000u, 0xffff0000u },
			{ 0x80000000u, 0xc0000000u, 0x60000000u, 0x90000000u, 0xe8000000u, 0x5c000000u, 0x8e000000u, 0xc5000000u, 0x68800000u, 0x9cc00000u, 0xee600000u, 0x55900000u, 0x80680000u, 0xc09c0000u, 0x60ee0000u, 0x90550000u },
			{ 0x80000000u, 0xc0000000u, 0x20000000u, 0x50000000u, 0xf8000000u, 0x74000000u, 0xa2000000u, 0x93000000u, 0xd8800000u, 0x25400000u, 0x59e00000u, 0xe6d00000u, 0x78080000u, 0xb40c0000u, 0x82020000u, 0xc3050000u } };
		std::vector<uint32_t> table(512 * 3, 0);
		for (uint32_t k = 0; k < 2; k++)
			for (uint32_t i = 0; i < 256; i++)
				for (uint32_t d = 0; d < 3; d++)
					for (uint32_t b = 0; b < 8; b++) if (i & (1u << b)) table[(k * 256 + i) * 3 + d] ^= kSobol[d][k * 8 + b];
		m_Sobol.resize(table.size());
		std::memcpy(m_Sobol.data(), table.data(), table.size() * 4);
		m_Cdf = Upload(m_Sobol.data(), m_Sobol.size() * sizeof(float), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
	}

	float EnvironmentSampling::Excess(float level) const {
		const size_t i = std::upper_bound(m_Sorted.begin(), m_Sorted.end(), level) - m_Sorted.begin();
		return i < m_Sorted.size() ? std::max(m_SumL[i] - level * m_SumW[i], 0.0f) : 0.0f;
	}

	void EnvironmentSampling::Set(uint32_t w, uint32_t h, const std::vector<float>& lum) {
		m_Integral = 0.0f;
		m_Width = m_Height = 0;
		m_Sorted.clear();
		if (w == 0 || h == 0 || lum.size() < static_cast<size_t>(w) * h) return;
		std::vector<float> cdf(h + static_cast<size_t>(w) * h);
		std::vector<double> rows(h);
		double total = 0.0;
		for (uint32_t y = 0; y < h; y++) {
			const double st = std::sin(3.14159265358979 * (y + 0.5) / h);
			double sum = 0.0;
			for (uint32_t x = 0; x < w; x++) { sum += std::max(lum[static_cast<size_t>(y) * w + x], 0.0f) * st; cdf[h + static_cast<size_t>(y) * w + x] = static_cast<float>(sum); }
			float* row = &cdf[h + static_cast<size_t>(y) * w];
			for (uint32_t x = 0; x < w; x++) row[x] = sum > 0.0 ? static_cast<float>(row[x] / sum) : static_cast<float>(x + 1) / w;
			row[w - 1] = 1.0f;
			total += sum;
			rows[y] = total;
		}
		if (total <= 0.0) return;
		for (uint32_t y = 0; y < h; y++) cdf[y] = static_cast<float>(rows[y] / total);
		cdf[h - 1] = 1.0f;
		{
			// Density of every texel (what is left is 1 / sine of the polar angle), and where each search starts
			const size_t texels = static_cast<size_t>(w) * h, starts = h + 2 * texels;
			cdf.resize(starts + h + texels);
			for (uint32_t y = 0; y < h; y++) {
				const double pm = static_cast<double>(cdf[y]) - (y > 0 ? cdf[y - 1] : 0.0f);
				const float* row = &cdf[h + static_cast<size_t>(y) * w];
				for (uint32_t x = 0; x < w; x++)
					cdf[h + texels + static_cast<size_t>(y) * w + x] = static_cast<float>(pm * (static_cast<double>(row[x]) - (x > 0 ? row[x - 1] : 0.0f)) * static_cast<double>(texels) / (2.0 * 3.14159265358979 * 3.14159265358979));
			}
			auto index = [&](const float* values, uint32_t count, float* out) {
				int at = 0;
				for (uint32_t k = 0; k < count; k++) {
					while (at < static_cast<int>(count) - 1 && values[at] < static_cast<float>(k) / static_cast<float>(count)) at++;
					std::memcpy(&out[k], &at, 4);
				}
			};
			index(&cdf[0], h, &cdf[starts]);
			for (uint32_t y = 0; y < h; y++) index(&cdf[h + static_cast<size_t>(y) * w], w, &cdf[starts + h + static_cast<size_t>(y) * w]);
		}
		cdf.insert(cdf.begin(), m_Sobol.begin(), m_Sobol.end());
		Drop(m_Cdf);
		m_Cdf = Upload(cdf.data(), cdf.size() * sizeof(float), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
		m_Width = w;
		m_Height = h;
		m_Integral = static_cast<float>(total);
		{
			std::vector<std::pair<float, float>> texels;
			for (uint32_t y = 0; y < h; y++) {
				const float solid = static_cast<float>(2.0 * 3.14159265358979 * 3.14159265358979 / (static_cast<double>(w) * h) * std::sin(3.14159265358979 * (y + 0.5) / h));
				for (uint32_t x = 0; x < w; x++) { const float l = lum[static_cast<size_t>(y) * w + x]; if (l > 0.1f) texels.emplace_back(l, solid); }
			}
			std::sort(texels.begin(), texels.end());
			m_Sorted.resize(texels.size()); m_SumL.resize(texels.size()); m_SumW.resize(texels.size());
			double sl = 0.0, sw = 0.0;
			for (size_t i = texels.size(); i-- > 0;) {
				sl += static_cast<double>(texels[i].first) * texels[i].second;
				sw += texels[i].second;
				m_Sorted[i] = texels[i].first; m_SumL[i] = static_cast<float>(sl); m_SumW[i] = static_cast<float>(sw);
			}
		}
	}

}
