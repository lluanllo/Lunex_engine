#pragma once

#include "AutoWeights.h"
#include "SkinWeights.h"

#include <glm/glm.hpp>

#include <string>
#include <vector>

namespace Lunex {
	class Model;
	struct Skeleton;
}

namespace Lunex::Anim {

	// Vertex groups from what the model has now (the imported weights): one group per bone
	SkinWeights ReadSkinWeights(const Model& model);

	// Writes the weights into the model's meshes (8 largest per vertex). Groups named like a node
	// that is not a bone yet become bones. Returns false (and why) when the weights do not fit
	// the model: another number of submeshes or vertices
	bool ApplySkinWeights(Model& model, const SkinWeights& weights, std::vector<std::string>* errors = nullptr);

	// Node transforms of the rest pose in mesh space (where the vertices are)
	std::vector<glm::mat4> RestNodesInMeshSpace(const Skeleton& skeleton);

	// Helper nodes of FBX imports ("Hips_$AssimpFbx$_Translation"): not real bones
	bool IsHelperNode(const std::string& name);

	// The bones that deform, as segments in mesh space: the skin's bones, or with allNodes every
	// node that is not a helper. Heads at the nodes; tails at the child that continues the chain
	std::vector<BoneSegment> DeformBones(const Skeleton& skeleton, bool allNodes = false);

	// Positions of each submesh (for automatic weights and mirroring)
	std::vector<std::vector<glm::vec3>> MeshPositions(const Model& model);
}
