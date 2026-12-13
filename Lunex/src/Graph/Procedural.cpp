#include "stpch.h"
#include "Procedural.h"

#include <glm/gtc/constants.hpp>

#include <algorithm>
#include <cmath>

namespace Lunex::Graph::Procedural {

	namespace {
		float Grad(uint32_t h, float x, float y, float z) {
			const uint32_t k = h & 15;
			const float u = k < 8 ? x : y, v = k < 4 ? y : (k == 12 || k == 14 ? x : z);
			return ((k & 1) ? -u : u) + ((k & 2) ? -v : v);
		}
		float FloorMod(float a, float b) { return b != 0.0f ? a - b * std::floor(a / b) : 0.0f; }

		glm::ivec3 Cell(const glm::vec3& p) { return { static_cast<int>(std::floor(p.x)), static_cast<int>(std::floor(p.y)), static_cast<int>(std::floor(p.z)) }; }
		glm::vec3 CellOffset(const glm::ivec3& c) { return { Hash01(c.x, c.y, c.z), Hash01(c.x + 17, c.y, c.z), Hash01(c.x, c.y + 41, c.z) }; }
		glm::vec3 CellColor(const glm::ivec3& c) { return { Hash01(c.x, c.y, c.z + 7), Hash01(c.x + 5, c.y, c.z), Hash01(c.x, c.y + 9, c.z) }; }

		float Distance(const glm::vec3& d, VoronoiMetric metric) {
			switch (metric) {
				case VoronoiMetric::Manhattan: return std::abs(d.x) + std::abs(d.y) + std::abs(d.z);
				case VoronoiMetric::Chebyshev: return std::max(std::abs(d.x), std::max(std::abs(d.y), std::abs(d.z)));
				default: return glm::length(d);
			}
		}
	}

	uint32_t Hash(int x, int y, int z) {
		uint32_t h = static_cast<uint32_t>(x) * 374761393u + static_cast<uint32_t>(y) * 668265263u + static_cast<uint32_t>(z) * 2147483647u;
		h = (h ^ (h >> 13)) * 1274126177u;
		return h ^ (h >> 16);
	}

	float Hash01(int x, int y, int z) { return static_cast<float>(Hash(x, y, z) & 0xFFFFFF) / 16777215.0f; }

	float Perlin(const glm::vec3& p) {
		const glm::vec3 f = glm::floor(p), t = p - f;
		const int X = static_cast<int>(f.x), Y = static_cast<int>(f.y), Z = static_cast<int>(f.z);
		const glm::vec3 w = t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f);
		float v[2][2][2];
		for (int k = 0; k < 2; k++) for (int j = 0; j < 2; j++) for (int i = 0; i < 2; i++)
			v[k][j][i] = Grad(Hash(X + i, Y + j, Z + k), t.x - i, t.y - j, t.z - k);
		auto mix = [](float a, float b, float s) { return a + (b - a) * s; };
		return mix(mix(mix(v[0][0][0], v[0][0][1], w.x), mix(v[0][1][0], v[0][1][1], w.x), w.y),
			mix(mix(v[1][0][0], v[1][0][1], w.x), mix(v[1][1][0], v[1][1][1], w.x), w.y), w.z);
	}

	float Fbm(glm::vec3 p, float detail, float roughness, float lacunarity) {
		detail = std::clamp(detail, 0.0f, 15.0f);
		const int octaves = static_cast<int>(detail);
		float sum = 0.0f, amp = 1.0f, total = 0.0f;
		for (int i = 0; i <= octaves; i++) { sum += Perlin(p) * amp; total += amp; amp *= roughness; p *= lacunarity; }
		const float rest = detail - static_cast<float>(octaves);
		if (rest > 0.0f) {
			const float withNext = (sum + Perlin(p) * amp) / (total + amp);
			return 0.5f + 0.5f * ((1.0f - rest) * (sum / total) + rest * withNext);
		}
		return 0.5f + 0.5f * sum / total;
	}

	NoiseSample Noise(const glm::vec3& point, float detail, float roughness, float lacunarity, float distortion) {
		glm::vec3 p = point;
		if (distortion != 0.0f)
			p += glm::vec3(Perlin(p + glm::vec3(13.5f)), Perlin(p + glm::vec3(-7.3f, 4.1f, 9.9f)), Perlin(p + glm::vec3(2.7f, -11.2f, 5.6f))) * distortion;
		NoiseSample s;
		s.Fac = Fbm(p, detail, roughness, lacunarity);
		s.Color = { s.Fac, Fbm(p + 37.1f, detail, roughness, lacunarity), Fbm(p + 91.7f, detail, roughness, lacunarity) };
		return s;
	}

	VoronoiSample Voronoi(const glm::vec3& p, float randomness, VoronoiFeature feature, VoronoiMetric metric, float smoothness) {
		randomness = std::clamp(randomness, 0.0f, 1.0f);
		const glm::ivec3 base = Cell(p);
		VoronoiSample result;

		if (feature == VoronoiFeature::DistanceToEdge) {
			// Closest point first, then the nearest bisector plane to any neighbour
			glm::vec3 closest(0.0f);
			float best = 1e9f;
			for (int k = -1; k <= 1; k++) for (int j = -1; j <= 1; j++) for (int i = -1; i <= 1; i++) {
				const glm::ivec3 c = base + glm::ivec3(i, j, k);
				const glm::vec3 q = glm::vec3(c) + CellOffset(c) * randomness;
				const float d = glm::distance(p, q);
				if (d < best) { best = d; closest = q; }
			}
			float edge = 1e9f;
			for (int k = -1; k <= 1; k++) for (int j = -1; j <= 1; j++) for (int i = -1; i <= 1; i++) {
				const glm::ivec3 c = base + glm::ivec3(i, j, k);
				const glm::vec3 q = glm::vec3(c) + CellOffset(c) * randomness;
				const glm::vec3 toOther = q - closest;
				if (glm::dot(toOther, toOther) < 1e-8f) continue;
				edge = std::min(edge, glm::dot((closest + q) * 0.5f - p, glm::normalize(toOther)));
			}
			result.Distance = edge;
			return result;
		}

		float d1 = 1e9f, d2 = 1e9f;
		glm::vec3 q1(0.0f), q2(0.0f), c1(0.0f), c2(0.0f);
		float smoothDistance = 0.0f;
		glm::vec3 smoothColor(0.0f), smoothPosition(0.0f);
		const float k = std::max(smoothness, 1e-4f);
		bool firstSmooth = true;
		for (int z = -1; z <= 1; z++) for (int y = -1; y <= 1; y++) for (int x = -1; x <= 1; x++) {
			const glm::ivec3 c = base + glm::ivec3(x, y, z);
			const glm::vec3 q = glm::vec3(c) + CellOffset(c) * randomness;
			const float d = Distance(q - p, metric);
			const glm::vec3 color = CellColor(c);
			if (feature == VoronoiFeature::SmoothF1) {
				if (firstSmooth) { smoothDistance = d; smoothColor = color; smoothPosition = q; firstSmooth = false; continue; }
				const float h = std::clamp(0.5f + 0.5f * (smoothDistance - d) / k, 0.0f, 1.0f);
				const float correction = k * h * (1.0f - h);
				smoothDistance = smoothDistance + (d - smoothDistance) * h - correction;
				smoothColor = glm::mix(smoothColor, color, h) - correction / (1.0f + 3.0f * k);
				smoothPosition = glm::mix(smoothPosition, q, h) - correction / (1.0f + 3.0f * k);
				continue;
			}
			if (d < d1) { d2 = d1; q2 = q1; c2 = c1; d1 = d; q1 = q; c1 = color; }
			else if (d < d2) { d2 = d; q2 = q; c2 = color; }
		}
		if (feature == VoronoiFeature::SmoothF1) { result.Distance = smoothDistance; result.Color = smoothColor; result.Position = smoothPosition; }
		else if (feature == VoronoiFeature::F2) { result.Distance = d2; result.Color = c2; result.Position = q2; }
		else { result.Distance = d1; result.Color = c1; result.Position = q1; }
		return result;
	}

	float WhiteNoise(const glm::vec3& p) {
		const glm::ivec3 c = Cell(p * 1000.0f);
		return Hash01(c.x, c.y, c.z);
	}

	glm::vec3 WhiteNoiseColor(const glm::vec3& p) {
		const glm::ivec3 c = Cell(p * 1000.0f);
		return { Hash01(c.x, c.y, c.z), Hash01(c.x + 17, c.y, c.z), Hash01(c.x, c.y + 41, c.z) };
	}

	glm::vec3 RgbToHsv(const glm::vec3& c) {
		const float mx = std::max(c.r, std::max(c.g, c.b)), mn = std::min(c.r, std::min(c.g, c.b)), d = mx - mn;
		float h = 0.0f;
		if (d > 0.0f) {
			if (mx == c.r) h = FloorMod((c.g - c.b) / d, 6.0f);
			else if (mx == c.g) h = (c.b - c.r) / d + 2.0f;
			else h = (c.r - c.g) / d + 4.0f;
		}
		return { h / 6.0f, mx > 0.0f ? d / mx : 0.0f, mx };
	}

	glm::vec3 HsvToRgb(const glm::vec3& c) {
		const float h = FloorMod(c.x, 1.0f) * 6.0f, f = h - std::floor(h);
		const float p = c.z * (1 - c.y), q = c.z * (1 - c.y * f), t = c.z * (1 - c.y * (1 - f));
		switch (static_cast<int>(h)) {
			case 0: return { c.z, t, p }; case 1: return { q, c.z, p }; case 2: return { p, c.z, t };
			case 3: return { p, q, c.z }; case 4: return { t, p, c.z }; default: return { c.z, p, q };
		}
	}

	const std::vector<std::string>& BlendModes() {
		static const std::vector<std::string> modes = { "Mix", "Darken", "Multiply", "Color Burn", "Lighten", "Screen", "Color Dodge", "Add",
			"Overlay", "Soft Light", "Linear Light", "Difference", "Exclusion", "Subtract", "Divide", "Hue", "Saturation", "Color", "Value" };
		return modes;
	}

	glm::vec3 Blend(const std::string& m, const glm::vec3& a, const glm::vec3& b) {
		const glm::vec3 one(1.0f);
		glm::vec3 r = b;
		if (m == "Darken") r = glm::min(a, b);
		else if (m == "Multiply") r = a * b;
		else if (m == "Lighten") r = glm::max(a, b);
		else if (m == "Screen") r = one - (one - a) * (one - b);
		else if (m == "Add") r = a + b;
		else if (m == "Subtract") r = a - b;
		else if (m == "Difference") r = glm::abs(a - b);
		else if (m == "Exclusion") r = a + b - 2.0f * a * b;
		else if (m == "Linear Light") r = a + 2.0f * b - one;
		else if (m == "Soft Light") r = (one - a) * b * a + a * (one - (one - b) * (one - a));
		else if (m == "Hue" || m == "Saturation" || m == "Color" || m == "Value") {
			glm::vec3 ha = RgbToHsv(a);
			const glm::vec3 hb = RgbToHsv(b);
			if (m == "Hue") ha.x = hb.x;
			else if (m == "Saturation") ha.y = hb.y;
			else if (m == "Value") ha.z = hb.z;
			else { ha.x = hb.x; ha.y = hb.y; }
			r = HsvToRgb(ha);
		}
		else for (int i = 0; i < 3; i++) {
			if (m == "Color Burn") r[i] = b[i] > 0.0f ? 1.0f - std::min(1.0f, (1.0f - a[i]) / b[i]) : 0.0f;
			else if (m == "Color Dodge") r[i] = b[i] < 1.0f ? std::min(1.0f, a[i] / (1.0f - b[i])) : 1.0f;
			else if (m == "Divide") r[i] = b[i] != 0.0f ? a[i] / b[i] : 0.0f;
			else if (m == "Overlay") r[i] = a[i] < 0.5f ? 2.0f * a[i] * b[i] : 1.0f - 2.0f * (1.0f - a[i]) * (1.0f - b[i]);
		}
		return r;
	}

	float Gradient(const std::string& type, const glm::vec3& p) {
		if (type == "Quadratic") { const float r = std::max(p.x, 0.0f); return r * r; }
		if (type == "Easing") { const float r = std::clamp(p.x, 0.0f, 1.0f), t = r * r; return 3.0f * t - 2.0f * t * r; }
		if (type == "Diagonal") return (p.x + p.y) * 0.5f;
		if (type == "Radial") return std::atan2(p.y, p.x) / glm::two_pi<float>() + 0.5f;
		if (type == "Quadratic Sphere") { const float r = std::max(0.999999f - glm::length(p), 0.0f); return r * r; }
		if (type == "Spherical") return std::max(0.999999f - glm::length(p), 0.0f);
		return p.x;
	}

	float Wave(const glm::vec3& p, bool rings, const std::string& direction, const std::string& profile,
		float distortion, float detail, float detailScale, float detailRoughness, float phase) {
		float n;
		if (rings) {
			glm::vec3 r = p;
			if (direction == "X") r.x = 0.0f;
			else if (direction == "Y") r.y = 0.0f;
			else if (direction == "Z") r.z = 0.0f;
			n = glm::length(r) * 20.0f;
		}
		else if (direction == "Y") n = p.y * 20.0f;
		else if (direction == "Z") n = p.z * 20.0f;
		else if (direction == "Diagonal") n = (p.x + p.y + p.z) * 10.0f;
		else n = p.x * 20.0f;
		n += phase;
		if (distortion != 0.0f) n += distortion * (Fbm(p * detailScale, detail, detailRoughness, 2.0f) * 2.0f - 1.0f);
		if (profile == "Saw") { n /= glm::two_pi<float>(); return n - std::floor(n); }
		if (profile == "Triangle") { n /= glm::two_pi<float>(); return std::abs(n - std::floor(n + 0.5f)) * 2.0f; }
		return 0.5f + 0.5f * std::sin(n - glm::half_pi<float>());
	}

	float Checker(const glm::vec3& v) {
		const glm::vec3 p = (v + 0.000001f) * 0.999999f;
		const int x = std::abs(static_cast<int>(std::floor(p.x))) % 2, y = std::abs(static_cast<int>(std::floor(p.y))) % 2, z = std::abs(static_cast<int>(std::floor(p.z))) % 2;
		return ((x == y) == (z == 1)) ? 0.0f : 1.0f;
	}

}
