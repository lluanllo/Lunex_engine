#pragma once

#include <glm/glm.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace Lunex::Anim {

	// One vertex group of one vertex
	struct Influence {
		int Group = 0;
		float Weight = 0.0f;
	};
	using VertexWeights = std::vector<Influence>;   // each group at most once, weight > 0

	/**
	 * Vertex groups of a skinned model, as Blender keeps them: every vertex may belong to any number
	 * of groups, each with its own weight. A group deforms the vertex when a bone has its name.
	 * The GPU takes the 8 largest of each vertex (PackInfluences).
	 */
	struct SkinWeights {
		std::vector<std::string> Groups;                    // names (= the bones they follow)
		std::vector<std::vector<VertexWeights>> Meshes;     // [submesh][vertex]

		int FindGroup(const std::string& name) const;
		int AddGroup(const std::string& name);              // the existing one if there is
		void RemoveGroup(int group);                        // the later groups move down one
		void RenameGroup(int group, const std::string& name);

		float Get(size_t mesh, size_t vertex, int group) const;
		void Set(size_t mesh, size_t vertex, int group, float weight);   // <= 0 removes it
		size_t VertexCount() const;
		size_t InfluenceCount() const;
		int MaxInfluences() const;

		// Weights of each vertex add up to 1. Locked groups keep theirs; the others share what is
		// left. 'keep' (the group being painted) is changed only when the rest cannot take it all
		void Normalize(size_t mesh, size_t vertex, const std::vector<bool>* locked = nullptr, int keep = -1);
		void NormalizeAll(const std::vector<bool>* locked = nullptr);
		size_t Clean(float threshold);                      // removes small weights; how many went
		size_t LimitTotal(int limit);                       // keeps the largest; how many went
		void Quantize(int steps);                           // weights to multiples of 1/steps

		// Right side from the left (and back): partner[mesh][vertex] is the vertex at the mirrored
		// position (-1 none); groups trade places with their other-side group (MirrorBoneName)
		void Mirror(const std::vector<std::vector<int>>& partner, bool onlySelected = false,
			const std::vector<std::vector<uint8_t>>* selected = nullptr);

		// Compact text for scene files: groups apart, weights as 16-bit steps, varints, base64
		std::string EncodeWeights() const;
		bool DecodeWeights(const std::string& text);
	};

	// The 8 largest influences of a vertex, normalized, with groups turned into bone palette indices
	// (groupToBone, -1 = the group has no bone and does not deform). Unweighted vertices follow bone 0
	// with weight 0, so the shader sees them as rigid (static) vertices
	void PackInfluences(const VertexWeights& weights, const std::vector<int>& groupToBone, int ids[8], float out[8]);

	// partner[v] = the vertex mirrored across 'axis' (0 x, 1 y, 2 z) within 'tolerance', or -1
	std::vector<int> BuildMirrorMap(const std::vector<glm::vec3>& positions, int axis, float tolerance);
}
