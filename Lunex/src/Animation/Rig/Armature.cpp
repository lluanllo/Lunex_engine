#include "stpch.h"
#include "Armature.h"

#include <algorithm>
#include <functional>

namespace Lunex::Anim {

	int Armature::Find(const std::string& name) const {
		auto it = m_Lookup.find(name);
		if (it != m_Lookup.end() && it->second < int(Bones.size()) && Bones[it->second].Name == name) return it->second;
		for (int i = 0; i < int(Bones.size()); i++)
			if (Bones[i].Name == name) return i;
		return -1;
	}

	int Armature::AddBone(const std::string& name, const glm::vec3& head, const glm::vec3& tail, float roll, int parent) {
		Bone b;
		b.Name = name;
		b.Head = head;
		b.Tail = tail;
		b.Roll = roll;
		b.Parent = parent;
		Bones.push_back(b);
		m_Lookup[name] = int(Bones.size()) - 1;
		return int(Bones.size()) - 1;
	}

	std::vector<int> Armature::Children(int bone) const {
		std::vector<int> out;
		for (int i = 0; i < int(Bones.size()); i++)
			if (Bones[i].Parent == bone) out.push_back(i);
		return out;
	}

	bool Armature::IsAncestor(int ancestor, int bone) const {
		for (int p = bone >= 0 ? Bones[bone].Parent : -1; p >= 0; p = Bones[p].Parent)
			if (p == ancestor) return true;
		return false;
	}

	void Armature::Rebuild() {
		// Order parents first (depth-first, keeping sibling order)
		const int n = int(Bones.size());
		std::vector<int> order;
		order.reserve(n);
		std::vector<char> placed(n, 0);
		std::function<void(int)> visit = [&](int i) {
			if (placed[i]) return;
			placed[i] = 1;
			order.push_back(i);
			for (int c = 0; c < n; c++)
				if (Bones[c].Parent == i) visit(c);
		};
		for (int i = 0; i < n; i++)
			if (Bones[i].Parent < 0 || Bones[i].Parent >= n) { Bones[i].Parent = -1; visit(i); }
		for (int i = 0; i < n; i++) visit(i);   // cycles: break them

		std::vector<int> remap(n);
		for (int i = 0; i < n; i++) remap[order[i]] = i;
		std::vector<Bone> sorted(n);
		for (int i = 0; i < n; i++) {
			sorted[i] = std::move(Bones[order[i]]);
			if (sorted[i].Parent >= 0) sorted[i].Parent = remap[sorted[i].Parent];
			if (sorted[i].Parent >= i) sorted[i].Parent = -1;
		}
		Bones = std::move(sorted);

		m_Lookup.clear();
		for (int i = 0; i < n; i++) {
			Bone& b = Bones[i];
			m_Lookup[b.Name] = i;
			const glm::vec3 vec = b.Tail - b.Head;
			b.Length = glm::length(vec);
			const glm::mat3 rot = RigMath::VecRollToMat3(vec, b.Roll);
			b.RestMatrix = glm::mat4(rot);
			b.RestMatrix[3] = glm::vec4(b.Head, 1.0f);
			b.InverseRest = glm::inverse(b.RestMatrix);
			if (b.Parent >= 0) {
				// Offset from the parent's rest frame: Blender keeps it as bone_mat + head relative
				// to the parent's tail, which is the same thing
				b.RestOffset = Bones[b.Parent].InverseRest * b.RestMatrix;
			}
			else b.RestOffset = b.RestMatrix;
		}
	}
}
