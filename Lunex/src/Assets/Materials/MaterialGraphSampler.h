#pragma once

/**
 * @file MaterialGraphSampler.h
 * @brief The color part of a material graph evaluated on the CPU at any point: what reaches the
 * Surface of its output (the Base Color / Color of the shader there, mixed through Mix / Add
 * Shader, or a color linked straight in). Used where a node graph paints something that is not
 * a pixel: the masks of the sculpt brushes.
 *
 * Covers the nodes that make patterns: textures (noise, Voronoi, wave, checker, gradient, white
 * noise, image), Math, Vector Math, Map Range, Clamp, Color Ramp, Mix, color adjustments,
 * separate / combine, Mapping and the coordinates. Nodes that need a shaded pixel (lighting,
 * camera, curvature...) give their default value and are listed in Unsupported().
 * Same conventions as the GLSL the graph compiles to (material_graph/*.glsl).
 */

#include "Graph/NodeGraph.h"

#include <glm/glm.hpp>

#include <map>
#include <memory>
#include <string>
#include <vector>

namespace Lunex::Graph::ImageSampler { struct Image; }

namespace Lunex::MaterialGraph {

	// Where the graph is evaluated, in the coordinates its Texture Coordinate node gives
	struct SamplePoint {
		glm::vec3 Object{ 0.0f };      // Object (and Geometry > Position): the default of the procedural textures
		glm::vec3 Generated{ 0.0f };   // 0..1 across the object
		glm::vec2 UV{ 0.0f };          // the default of the Image Texture
	};

	class GraphSampler {
	public:
		explicit GraphSampler(const Graph::NodeGraph& graph);
		// Holds pointers into its own copy of the graph
		GraphSampler(const GraphSampler&) = delete;
		GraphSampler& operator=(const GraphSampler&) = delete;

		// Something is linked into the output
		bool IsValid() const { return m_Valid; }
		// Titles of the nodes used whose value is only their default here
		const std::vector<std::string>& Unsupported() const { return m_Unsupported; }

		glm::vec4 Sample(const SamplePoint& point) const;
		// The sample as one number (luminance), what a mask reads
		float SampleValue(const SamplePoint& point) const;

	private:
		enum class VT : uint8_t { Float, Vec3, Color };
		struct Val { glm::vec4 V{ 0.0f }; VT Type = VT::Float; };
		struct Context;

		Val Evaluate(const Graph::Node& node, const Graph::Pin& output, Context& context) const;
		Val Input(const Graph::Node& node, const char* name, Context& context, const Val* implicit = nullptr) const;
		float InF(const Graph::Node& node, const char* name, Context& context) const;
		glm::vec3 InV(const Graph::Node& node, const char* name, Context& context, const Val* implicit = nullptr) const;
		glm::vec4 InC(const Graph::Node& node, const char* name, Context& context) const;
		// The color a shader node shows (Base Color / Color), through Mix and Add Shader
		glm::vec4 ShaderColor(const Graph::Node& node, Context& context, int depth) const;
		void CollectUnsupported(const Graph::Node& node, std::vector<Graph::ID>& visited);

		static glm::vec4 Convert(const Val& value, VT to);
		static VT TypeOf(Graph::PinType type);

		Graph::NodeGraph m_Graph;
		const Graph::Node* m_Root = nullptr;      // node linked into the output's Surface
		const Graph::Pin* m_RootPin = nullptr;
		bool m_Valid = false;
		std::vector<std::string> m_Unsupported;
		std::map<Graph::ID, std::shared_ptr<const Graph::ImageSampler::Image>> m_Images;
	};

}
