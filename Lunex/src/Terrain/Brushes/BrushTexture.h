#pragma once

/**
 * @file BrushTexture.h
 * @brief The texture of a sculpt brush (Blender's brush texture): a mask that scales the effect of
 * every dab sample by a pattern. Procedural noise, Voronoi cells, an image, or a material graph
 * (its color: a Voronoi mixed with a noise in the shading nodes deforms the ground with that
 * shape).
 *
 * Mapping World keeps the pattern fixed on the terrain (strokes reveal it); Brush moves it with
 * the brush, one copy across its circle (stamps).
 */

#include <glm/glm.hpp>

#include <cstdint>
#include <memory>
#include <string>

namespace Lunex::Terrain {

	enum class BrushTextureType : uint8_t { None = 0, Noise, Voronoi, Image, Material, Count };
	enum class BrushTextureMapping : uint8_t { World = 0, Brush, Count };

	struct BrushTexture {
		BrushTextureType Type = BrushTextureType::None;
		BrushTextureMapping Mapping = BrushTextureMapping::World;
		float TileSize = 20.0f;      // World: terrain units of one copy of the pattern
		float Scale = 4.0f;          // features of the procedural patterns per copy
		float Angle = 0.0f;          // degrees
		glm::vec2 Offset{ 0.0f };    // in copies
		float Contrast = 1.0f;       // around the middle grey
		float Amount = 1.0f;         // 0: the brush ignores the texture
		bool Invert = false;

		// Noise
		float Detail = 4.0f;
		float Roughness = 0.5f;
		// Voronoi: 0 cells (F1), 1 cracks (distance to edge), 2 F2
		int VoronoiFeature = 0;
		float Randomness = 1.0f;

		std::string Path;            // Image: picture file; Material: .lumat (relative to the assets)
	};

	namespace BrushTextures {

		const char* TypeName(BrushTextureType type);
		const char* MappingName(BrushTextureMapping mapping);

		// The texture ready to sample: images and material graphs loaded (cached by file, reloaded
		// when the file changes). Null when the brush has no texture
		class Sampler {
		public:
			virtual ~Sampler() = default;
			// Weight factor at a point of the terrain (local XZ), for a dab at `center` of `radius`
			virtual float At(const glm::vec2& local, const glm::vec2& center, float radius) const = 0;
			// What went wrong loading it (empty: fine)
			virtual const std::string& Problem() const = 0;
		};

		std::shared_ptr<const Sampler> Prepare(const BrushTexture& texture);

	}

}
