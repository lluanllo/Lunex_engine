#pragma once

/**
 * @file GeometryEvaluationInputs.h
 * @brief What one evaluation of an entity's geometry node graph reads from the scene, copied on
 * the main thread so the graph can run on any thread: the graph itself (the editor may change the
 * asset meanwhile), the entity's values, its own mesh as geometry, the time and the entities that
 * Object Info may read.
 *
 * GeometryKey hashes the inputs a result depends on: the same key, the same result.
 */

#include "Core/Core.h"
#include "Geometry/Data/GeometrySet.h"
#include "Graph/NodeGraph.h"

#include <entt.hpp>
#include <glm/glm.hpp>

#include <map>
#include <memory>
#include <string>
#include <vector>

namespace Lunex {

	class Model;
	class Scene;
	class MaterialAsset;
	namespace Anim { struct SkinWeights; }
	struct CurveComponent;
	struct GeometryNodesComponent;
	namespace GeometryNodes { class GeometryNodesAsset; }
	namespace Terrain { class Heightfield; }

	// Another entity as Object Info sees it
	struct GeometryObject {
		entt::entity Entity = entt::null;                  // null: no entity has that name
		glm::mat4 Transform{ 1.0f };                       // world
		const void* MeshIdentity = nullptr;                // its mesh model (for the key)
		uint64_t Version = 0;                              // of its curve and its terrain (for the key)
		std::shared_ptr<const Terrain::Heightfield> Heights;   // a copy (null: no terrain, key only)
		std::shared_ptr<const Geo::GeometrySet> Geometry;  // null: nothing to read (no mesh nor curve, itself, key only)
		bool ReadsBack = false;                            // its own graph reads this entity: a cycle
	};

	struct GeometryEvaluationInputs {
		std::shared_ptr<const Graph::NodeGraph> Graph;     // a copy (null when only the key is wanted)
		const void* GraphIdentity = nullptr;
		uint64_t GraphVersion = 0;
		const void* Source = nullptr;                      // the entity's own mesh
		std::shared_ptr<const Geo::GeometrySet> SourceGeometry;   // with its own curve
		uint64_t SourceVersion = 0;                        // of its own curve
		uint64_t SourceGroups = 0;                         // of its vertex groups
		std::shared_ptr<const Terrain::Heightfield> Heights;   // of its own terrain, when the graph asks for it
		std::map<std::string, glm::vec4> Values;
		std::map<std::string, std::string> Texts;
		float Time = 0.0f;
		glm::mat4 Self{ 1.0f };                            // the entity's world transform
		std::map<std::string, GeometryObject> Objects;     // by entity name
	};

	namespace GeometryEvaluation {

		// The geometry of a model (one material slot per submesh, by asset path)
		std::shared_ptr<const Geo::GeometrySet> GeometryOf(const Ref<Model>& model, const std::vector<Ref<MaterialAsset>>& materials,
			const Anim::SkinWeights* groups = nullptr);

		// The curve of a Curve component as points close enough to each other to look the same
		Geo::Curves CurvesOf(const CurveComponent& curve);
		// Changes when the curve does; 0 without one
		uint64_t VersionOf(const CurveComponent* curve);

		// Inputs of an evaluation. `forRun`: with a copy of the graph and the geometry of every entity
		// Object Info may read (`dependencies` of the last run and the names written in the graph);
		// otherwise only what the key needs, for the names in `dependencies`
		GeometryEvaluationInputs Gather(Scene& scene, entt::registry& registry, entt::entity entity, const GeometryNodesComponent& component,
			const GeometryNodes::GeometryNodesAsset& asset, const std::vector<std::string>& dependencies, bool forRun);

		// Hash of what a result made from `inputs` depends on
		uint64_t Key(const GeometryEvaluationInputs& inputs, bool usesTime, const std::vector<std::string>& dependencies);

	}

}
