#pragma once

/**
 * @file Procedural.h
 * @brief The procedural textures and color operations that graphs evaluate on the CPU
 * (blueprints, geometry nodes): hashes, Perlin / fractal noise, Voronoi, white noise, HSV and
 * the blend modes of the Mix node.
 * Material graphs compute the same on the GPU (material_graph/*.glsl).
 */

#include <glm/glm.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace Lunex::Graph::Procedural {

	uint32_t Hash(int x, int y, int z);
	// [0, 1]
	float Hash01(int x, int y, int z);

	// Gradient noise in about [-1, 1]
	float Perlin(const glm::vec3& p);
	// Fractal noise in [0, 1]: `detail` octaves (fraction blends the last one)
	float Fbm(glm::vec3 p, float detail, float roughness, float lacunarity);
	// Noise texture of the nodes: optional distortion, Fac and a color from three offsets
	struct NoiseSample { float Fac = 0.0f; glm::vec3 Color{ 0.0f }; };
	NoiseSample Noise(const glm::vec3& p, float detail, float roughness, float lacunarity, float distortion);

	enum class VoronoiFeature { F1, F2, SmoothF1, DistanceToEdge };
	enum class VoronoiMetric { Euclidean, Manhattan, Chebyshev };
	struct VoronoiSample { float Distance = 0.0f; glm::vec3 Color{ 0.0f }; glm::vec3 Position{ 0.0f }; };
	// `p` already scaled; Position in the same space
	VoronoiSample Voronoi(const glm::vec3& p, float randomness, VoronoiFeature feature, VoronoiMetric metric, float smoothness = 1.0f);

	// Gradient Texture: Linear, Quadratic, Easing, Diagonal, Spherical, Quadratic Sphere, Radial (not clamped)
	float Gradient(const std::string& type, const glm::vec3& p);
	// Wave Texture in [0, 1]: `p` already scaled; direction X / Y / Z / Diagonal, profile Sine / Saw / Triangle
	float Wave(const glm::vec3& p, bool rings, const std::string& direction, const std::string& profile,
		float distortion, float detail, float detailScale, float detailRoughness, float phase);
	// Checker Texture: 1 on the cells of Color1, 0 on the others (`p` already scaled)
	float Checker(const glm::vec3& p);

	// One random value and color per point of space (cells of 1/1000)
	float WhiteNoise(const glm::vec3& p);
	glm::vec3 WhiteNoiseColor(const glm::vec3& p);

	glm::vec3 RgbToHsv(const glm::vec3& rgb);
	glm::vec3 HsvToRgb(const glm::vec3& hsv);

	// Blend modes of the Mix node (Blender's list and order); Blend gives the blended color,
	// before the factor mixes it with `a`
	const std::vector<std::string>& BlendModes();
	glm::vec3 Blend(const std::string& mode, const glm::vec3& a, const glm::vec3& b);

}
