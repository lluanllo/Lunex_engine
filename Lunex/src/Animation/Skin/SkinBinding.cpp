#include "stpch.h"
#include "SkinBinding.h"

#include "Animation/Rig/BoneNames.h"
#include "Resources/Animation/Animation.h"
#include "Resources/Mesh/Mesh.h"
#include "Resources/Mesh/Model.h"

#include <algorithm>
#include <functional>

namespace Lunex::Anim {

	SkinWeights ReadSkinWeights(const Model& model) {
		SkinWeights w;
		const auto skeleton = model.GetSkeleton();
		if (!skeleton) return w;
		// Groups in palette order: bone i -> group i
		w.Groups.resize(skeleton->BoneOffsets.size());
		for (const auto& [name, index] : skeleton->BoneIndexByName)
			if (index >= 0 && index < static_cast<int>(w.Groups.size())) w.Groups[index] = name;
		for (size_t i = 0; i < w.Groups.size(); i++) if (w.Groups[i].empty()) w.Groups[i] = "Bone " + std::to_string(i);

		for (const auto& mesh : model.GetMeshes()) {
			auto& out = w.Meshes.emplace_back();
			out.resize(mesh->GetVertices().size());
			if (!mesh->IsSkinned() || mesh->GetBoneIDs().size() != out.size()) continue;
			for (size_t v = 0; v < out.size(); v++)
				for (int slot = 0; slot < MAX_BONE_INFLUENCES; slot++) {
					float weight = 0.0f;
					const int bone = mesh->GetInfluence(v, slot, weight);
					if (weight <= 0.0f || bone < 0 || bone >= static_cast<int>(w.Groups.size())) continue;
					bool merged = false;
					for (Influence& i : out[v]) if (i.Group == bone) { i.Weight += weight; merged = true; }
					if (!merged) out[v].push_back({ bone, weight });
				}
		}
		return w;
	}

	std::vector<glm::mat4> RestNodesInMeshSpace(const Skeleton& skeleton) {
		std::vector<glm::mat4> global(skeleton.Nodes.size());
		for (size_t i = 0; i < skeleton.Nodes.size(); i++) {
			const int parent = skeleton.Nodes[i].Parent;
			global[i] = parent >= 0 ? global[static_cast<size_t>(parent)] * skeleton.Nodes[i].LocalBindTransform : skeleton.Nodes[i].LocalBindTransform;
		}
		for (glm::mat4& m : global) m = skeleton.GlobalInverse * m;
		return global;
	}

	bool ApplySkinWeights(Model& model, const SkinWeights& weights, std::vector<std::string>* errors) {
		const auto skeleton = model.GetSkeleton();
		if (!skeleton) { if (errors) errors->push_back("The model has no skeleton"); return false; }
		const auto& meshes = model.GetMeshes();
		if (weights.Meshes.size() != meshes.size()) {
			if (errors) errors->push_back("Weights for " + std::to_string(weights.Meshes.size()) + " submeshes, the model has " + std::to_string(meshes.size()));
			return false;
		}
		for (size_t m = 0; m < meshes.size(); m++)
			if (weights.Meshes[m].size() != meshes[m]->GetVertices().size()) {
				if (errors) errors->push_back("Submesh " + std::to_string(m) + ": weights for " + std::to_string(weights.Meshes[m].size()) +
					" vertices, it has " + std::to_string(meshes[m]->GetVertices().size()));
				return false;
			}

		// Each group to its bone; a group named like a plain node makes it a bone
		std::vector<int> groupToBone(weights.Groups.size(), -1);
		std::vector<glm::mat4> rest;
		for (size_t g = 0; g < weights.Groups.size(); g++) {
			const std::string& name = weights.Groups[g];
			if (auto it = skeleton->BoneIndexByName.find(name); it != skeleton->BoneIndexByName.end()) { groupToBone[g] = it->second; continue; }
			auto node = skeleton->NodeIndexByName.find(name);
			if (node == skeleton->NodeIndexByName.end()) continue;   // no such bone: does not deform
			if (rest.empty()) rest = RestNodesInMeshSpace(*skeleton);
			const int index = skeleton->AddBone(name, glm::inverse(rest[static_cast<size_t>(node->second)]));
			skeleton->Nodes[static_cast<size_t>(node->second)].BoneIndex = index;
			groupToBone[g] = index;
		}

		for (size_t m = 0; m < meshes.size(); m++) {
			const size_t count = weights.Meshes[m].size();
			std::vector<glm::ivec4> ids(count), ids2(count);
			std::vector<glm::vec4> w(count), w2(count);
			int id[8];
			float wt[8];
			for (size_t v = 0; v < count; v++) {
				PackInfluences(weights.Meshes[m][v], groupToBone, id, wt);
				ids[v] = { id[0], id[1], id[2], id[3] };
				w[v] = { wt[0], wt[1], wt[2], wt[3] };
				ids2[v] = { id[4], id[5], id[6], id[7] };
				w2[v] = { wt[4], wt[5], wt[6], wt[7] };
			}
			meshes[m]->SetBoneData(ids, w, ids2, w2);
		}
		return true;
	}

	bool IsHelperNode(const std::string& name) {
		return name.find("$AssimpFbx$") != std::string::npos;
	}

	std::vector<BoneSegment> DeformBones(const Skeleton& skeleton, bool allNodes) {
		const std::vector<glm::mat4> rest = RestNodesInMeshSpace(skeleton);
		const size_t n = skeleton.Nodes.size();
		std::vector<std::vector<int>> children(n);
		for (size_t i = 0; i < n; i++)
			if (skeleton.Nodes[i].Parent >= 0) children[static_cast<size_t>(skeleton.Nodes[i].Parent)].push_back(static_cast<int>(i));

		// Where a bone is in the bind pose: its inverse bind matrix (exactly where the skin was bound,
		// which may differ from the nodes' rest transforms in FBX files); other nodes: their rest
		auto head = [&](int node) {
			const int bone = skeleton.Nodes[static_cast<size_t>(node)].BoneIndex;
			if (bone >= 0 && bone < static_cast<int>(skeleton.BoneOffsets.size()))
				return glm::vec3(glm::inverse(skeleton.BoneOffsets[static_cast<size_t>(bone)])[3]);
			return glm::vec3(rest[static_cast<size_t>(node)][3]);
		};
		// Children past helper nodes (a helper's children count as the node's)
		std::function<void(int, std::vector<int>&)> realChildren = [&](int node, std::vector<int>& out) {
			for (int c : children[static_cast<size_t>(node)]) {
				if (IsHelperNode(skeleton.Nodes[static_cast<size_t>(c)].Name)) realChildren(c, out);
				else out.push_back(c);
			}
		};
		auto realParent = [&](int node) {
			int p = skeleton.Nodes[static_cast<size_t>(node)].Parent;
			while (p >= 0 && IsHelperNode(skeleton.Nodes[static_cast<size_t>(p)].Name)) p = skeleton.Nodes[static_cast<size_t>(p)].Parent;
			return p;
		};

		std::vector<BoneSegment> bones;
		for (size_t i = 0; i < n; i++) {
			const SkeletonNode& node = skeleton.Nodes[i];
			if (IsHelperNode(node.Name)) continue;
			if (!allNodes && skeleton.BoneIndexByName.find(node.Name) == skeleton.BoneIndexByName.end()) continue;
			BoneSegment b;
			b.Name = node.Name;
			b.Head = head(static_cast<int>(i));
			std::vector<int> kids;
			realChildren(static_cast<int>(i), kids);
			// Away from the head: children at the head do not give a direction
			kids.erase(std::remove_if(kids.begin(), kids.end(), [&](int c) { return glm::length(head(c) - b.Head) < 1e-6f; }), kids.end());
			if (kids.size() == 1) b.Tail = head(kids[0]);
			else if (!kids.empty()) {
				// The chain goes on through the middle child (hips -> spine, not a leg)
				std::vector<int> middle;
				for (int c : kids) if (MirrorBoneName(skeleton.Nodes[static_cast<size_t>(c)].Name) == skeleton.Nodes[static_cast<size_t>(c)].Name) middle.push_back(c);
				if (middle.size() == 1) b.Tail = head(middle[0]);
				else {
					glm::vec3 sum(0.0f);
					for (int c : kids) sum += head(c);
					b.Tail = sum / static_cast<float>(kids.size());
				}
			}
			else {
				// A last bone: on along its parent's direction, half its parent's length
				const int parent = realParent(static_cast<int>(i));
				if (parent >= 0 && glm::length(b.Head - head(parent)) > 1e-6f) {
					const glm::vec3 d = b.Head - head(parent);
					b.Tail = b.Head + d * 0.5f;
				}
				else b.Tail = b.Head + glm::vec3(0.0f, 0.1f, 0.0f);
			}
			bones.push_back(b);
		}
		return bones;
	}

	std::vector<std::vector<glm::vec3>> MeshPositions(const Model& model) {
		std::vector<std::vector<glm::vec3>> out;
		for (const auto& mesh : model.GetMeshes()) {
			auto& p = out.emplace_back();
			p.reserve(mesh->GetVertices().size());
			for (const Vertex& v : mesh->GetVertices()) p.push_back(v.Position);
		}
		return out;
	}
}
