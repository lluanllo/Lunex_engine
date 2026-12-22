#pragma once

#include "SkinWeights.h"

#include <glm/glm.hpp>

#include <string>
#include <vector>

namespace Lunex::Anim {

	// A deforming bone as a segment in mesh (bind) space
	struct BoneSegment {
		std::string Name;
		glm::vec3 Head{ 0.0f };
		glm::vec3 Tail{ 0.0f };
	};

	enum class AutoWeightMode {
		Heat,       // Blender's "With Automatic Weights": heat diffusing from the bones over the surface
		Distance,   // smooth blend by distance to the bones (no surface, works on any mess)
		Nearest     // each vertex all to its nearest bone (rigid parts)
	};

	struct AutoWeightOptions {
		AutoWeightMode Mode = AutoWeightMode::Heat;
		bool Visibility = true;          // a bone heats a vertex only if the straight line between them stays inside
		float Threshold = 0.025f;        // smaller weights are dropped (Blender's limits 0.025 - 0.05)
		int MaxInfluences = 8;           // per vertex (the GPU takes 8)
		int MaxIterations = 4000;        // conjugate gradient, per bone
		float Tolerance = 1e-6f;         // residual, relative to the right side
	};

	// One submesh: positions in mesh space and its triangle list
	struct AutoWeightMesh {
		const std::vector<glm::vec3>* Positions = nullptr;
		const std::vector<uint32_t>* Indices = nullptr;
	};

	struct AutoWeightReport {
		size_t Vertices = 0;          // after welding the submeshes together
		size_t Triangles = 0;
		size_t Unreached = 0;         // vertices that see no bone (they take the nearest one)
		int MaxIterationsUsed = 0;
		double Seconds = 0.0;
	};

	// Weights for every vertex of the meshes, with one group per bone (in the order given).
	// Vertices at the same place in different submeshes are welded, so seams do not tear
	SkinWeights ComputeAutomaticWeights(const std::vector<AutoWeightMesh>& meshes, const std::vector<BoneSegment>& bones,
		const AutoWeightOptions& options = {}, AutoWeightReport* report = nullptr);

	// Closest point of a segment to p
	glm::vec3 ClosestOnSegment(const glm::vec3& p, const glm::vec3& a, const glm::vec3& b);
}
