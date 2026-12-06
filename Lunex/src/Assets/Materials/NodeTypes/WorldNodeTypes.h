#pragma once

/**
 * @file WorldNodeTypes.h
 * @brief Node types of the World graph (Blender world nodes): what the sky looks like and what
 * light it gives.
 *
 * A World graph is a material graph with a World Output: every texture, color, vector, converter and
 * input node of the shading editor works in it, plus Emission, Mix Shader and Add Shader. The nodes of
 * its own:
 *
 *   World Output        Surface (shader), Volume (shader)
 *   Background          Color, Strength -> Background (shader)
 *   World Volume        Color, Density, Anisotropy, Absorption, Emission, Emission Strength,
 *                       Height, Falloff, Distance -> Volume (shader): fog / haze filling the world
 *   Environment Texture Vector, Tint, Image (HDRI file), Rotation, Blur -> Color
 *   RGB                 -> Color (first version; the menus show the material RGB)
 *
 * Codegen/Nodes/WorldNodes.cpp writes their GLSL: the renderer bakes the sky from the Surface.
 */

#include "Graph/NodeGraph.h"

namespace Lunex::WorldNodes {

	inline constexpr const char* Output = "World.Output";
	inline constexpr const char* Background = "World.Background";
	inline constexpr const char* EnvironmentTexture = "World.EnvironmentTexture";
	inline constexpr const char* RGB = "World.RGB";
	inline constexpr const char* Volume = "World.Volume";

	// Property keys of Environment Texture
	inline constexpr const char* ImageProperty = "Image";
	inline constexpr const char* RotationProperty = "Rotation";
	inline constexpr const char* BlurProperty = "Blur";

	const Graph::NodeRegistry& Registry();

	// Number properties (Rotation, Blur) are stored as text
	float GetFloat(const Graph::Node& node, const char* key, float fallback = 0.0f);
	void SetFloat(Graph::Node& node, const char* key, float value);

}
