#pragma once

/**
 * @file GeometryComponents.h
 * @brief Procedural geometry: a geometry node graph (.lugeo) that builds the entity's mesh, like
 * Blender's Geometry Nodes modifier. The graph receives the entity's own mesh through its first
 * Geometry input and its result replaces MeshComponent::MeshModel while the component exists.
 */

#include "Core/Core.h"
#include "ParticleEffect.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace Lunex {

	class Model;
	namespace Geo { class GeometrySet; }

	// What the GeometryNodesSystem keeps between evaluations. Copied with the component (play
	// mode, undo): the copy still knows which model is its source and which one it generated
	struct GeometryNodesState {
		struct Message {
			uint64_t Node = 0;   // graph node (0 = the component itself)
			std::string Text;
		};

		Ref<Model> Source;                                   // the entity's own mesh, input of the graph
		std::shared_ptr<const Geo::GeometrySet> SourceGeometry;   // Source as geometry (built once)
		uint64_t SourceGroups = 0;                           // revision of the vertex groups it was built with
		Ref<Model> Result;                                   // what MeshModel shows; null = not evaluated
		uint64_t Key = 0;                                    // inputs of the last evaluation
		std::vector<std::string> Dependencies;               // entities read by Object Info
		std::vector<Message> Errors;
		size_t Triangles = 0;
		ParticleEffect Particles;                            // the emitters of the result
		float Time = 0.0f;                                   // Scene Time (play mode)
		bool UsesTime = false;
	};

	struct GeometryNodesComponent {
		std::string GraphPath;                       // .lugeo, relative to the asset directory when possible
		std::map<std::string, glm::vec4> Values;     // Group Input values changed on this entity
		std::map<std::string, std::string> Texts;    // String / Material Group Inputs changed on this entity
		bool PlayParticles = true;                   // its particles start with the game (or else a script plays them)
		GeometryNodesState State;                    // runtime, not saved
	};

}
