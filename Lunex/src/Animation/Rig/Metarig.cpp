#include "stpch.h"
#include "Metarig.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtx/quaternion.hpp>

#include <algorithm>
#include <cmath>
#include <functional>
#include <unordered_map>

namespace Lunex::Anim {

	int FindBone(const std::vector<ArmatureBone>& bones, const std::string& name) {
		for (size_t i = 0; i < bones.size(); i++) if (bones[i].Name == name) return static_cast<int>(i);
		return -1;
	}

	std::vector<ArmatureBone> HumanMetarig() {
		std::vector<ArmatureBone> b;
		// Written as Blender has it (x left, y back, z up), turned to Y-up (x, z, -y) below
		auto add = [&](const std::string& name, const std::string& parent, glm::vec3 head, glm::vec3 tail, bool deform = true) {
			b.push_back({ name, parent, head, tail, 0.0f, deform });
		};
		add("spine", "", { 0, 0.0f, 0.98f }, { 0, 0.01f, 1.08f });
		add("spine.001", "spine", { 0, 0.01f, 1.08f }, { 0, 0.0f, 1.20f });
		add("spine.002", "spine.001", { 0, 0.0f, 1.20f }, { 0, -0.01f, 1.32f });
		add("spine.003", "spine.002", { 0, -0.01f, 1.32f }, { 0, 0.0f, 1.46f });
		add("spine.004", "spine.003", { 0, 0.0f, 1.46f }, { 0, -0.01f, 1.53f });
		add("spine.005", "spine.004", { 0, -0.01f, 1.53f }, { 0, -0.01f, 1.58f });
		add("spine.006", "spine.005", { 0, -0.01f, 1.58f }, { 0, -0.01f, 1.78f });
		for (int sideIndex = 0; sideIndex < 2; sideIndex++) {
			const float s = sideIndex == 0 ? 1.0f : -1.0f;
			const std::string side = sideIndex == 0 ? ".L" : ".R";
			add("shoulder" + side, "spine.003", { 0.02f * s, -0.02f, 1.43f }, { 0.17f * s, 0.0f, 1.42f });
			const float a = glm::radians(40.0f);
			const glm::vec3 d(std::cos(a) * s, 0.0f, -std::sin(a));
			const glm::vec3 sh(0.19f * s, 0.0f, 1.42f);
			add("upper_arm" + side, "shoulder" + side, sh, sh + d * 0.30f);
			add("forearm" + side, "upper_arm" + side, sh + d * 0.30f, sh + d * 0.56f);
			const glm::vec3 hand = sh + d * 0.56f;
			add("hand" + side, "forearm" + side, hand, hand + d * 0.08f);
			const char* fingers[] = { "thumb", "f_index", "f_middle", "f_ring", "f_pinky" };
			const float offsets[] = { -0.03f, -0.02f, 0.0f, 0.015f, 0.03f };
			for (int f = 0; f < 5; f++) {
				glm::vec3 base = hand + d * 0.08f + glm::vec3(0.0f, offsets[f], 0.0f);
				if (f == 0) base = hand + d * 0.03f + glm::vec3(0.0f, -0.04f, 0.0f);
				std::string parent = "hand" + side;
				for (int j = 1; j <= 3; j++) {
					char name[32];
					std::snprintf(name, sizeof(name), "%s.%02d%s", fingers[f], j, side.c_str());
					add(name, parent, base + d * (0.025f * static_cast<float>(j - 1)), base + d * (0.025f * static_cast<float>(j)));
					parent = name;
				}
			}
			add("thigh" + side, "spine", { 0.10f * s, 0.0f, 0.96f }, { 0.11f * s, 0.01f, 0.52f });
			add("shin" + side, "thigh" + side, { 0.11f * s, 0.01f, 0.52f }, { 0.12f * s, 0.03f, 0.09f });
			add("foot" + side, "shin" + side, { 0.12f * s, 0.03f, 0.09f }, { 0.12f * s, -0.10f, 0.03f });
			add("toe" + side, "foot" + side, { 0.12f * s, -0.10f, 0.03f }, { 0.12f * s, -0.16f, 0.02f });
			add("pelvis" + side, "spine", { 0.0f, 0.0f, 0.98f }, { 0.12f * s, -0.04f, 1.06f }, false);
		}
		for (auto& bone : b) {
			bone.Head = glm::vec3(bone.Head.x, bone.Head.z, -bone.Head.y);
			bone.Tail = glm::vec3(bone.Tail.x, bone.Tail.z, -bone.Tail.y);
		}
		return b;
	}

	std::vector<ArmatureBone> BonesFromSkeleton(const Skeleton& skeleton) {
		std::vector<glm::mat4> rest(skeleton.Nodes.size());
		for (size_t i = 0; i < skeleton.Nodes.size(); i++) {
			const int p = skeleton.Nodes[i].Parent;
			rest[i] = (p >= 0 ? rest[static_cast<size_t>(p)] : glm::mat4(1.0f)) * skeleton.Nodes[i].LocalBindTransform;
		}
		for (auto& m : rest) m = skeleton.GlobalInverse * m;
		std::vector<ArmatureBone> out;
		for (size_t i = 0; i < skeleton.Nodes.size(); i++) {
			const auto& node = skeleton.Nodes[i];
			if (node.Name.find("$AssimpFbx$") != std::string::npos) continue;
			ArmatureBone b;
			b.Name = node.Name;
			int parent = node.Parent;
			while (parent >= 0 && skeleton.Nodes[static_cast<size_t>(parent)].Name.find("$AssimpFbx$") != std::string::npos) parent = skeleton.Nodes[static_cast<size_t>(parent)].Parent;
			if (parent >= 0) b.Parent = skeleton.Nodes[static_cast<size_t>(parent)].Name;
			b.Head = glm::vec3(rest[i][3]);
			// Tail at the first child that is elsewhere, else along the parent's direction
			glm::vec3 tail = b.Head;
			for (size_t c = 0; c < skeleton.Nodes.size(); c++)
				if (skeleton.Nodes[c].Parent == static_cast<int>(i) && glm::length(glm::vec3(rest[c][3]) - b.Head) > 1e-5f) { tail = glm::vec3(rest[c][3]); break; }
			if (glm::length(tail - b.Head) < 1e-5f) {
				const glm::vec3 axis = glm::normalize(glm::vec3(rest[i][1]));
				const float length = parent >= 0 ? std::max(glm::length(b.Head - glm::vec3(rest[static_cast<size_t>(parent)][3])) * 0.5f, 1e-3f) : 0.1f;
				tail = b.Head + axis * length;
			}
			b.Tail = tail;
			b.Deform = skeleton.BoneIndexByName.count(node.Name) > 0;
			out.push_back(b);
		}
		return out;
	}

	void FitToBounds(std::vector<ArmatureBone>& bones, const glm::vec3& lo, const glm::vec3& hi) {
		if (bones.empty()) return;
		glm::vec3 blo(1e30f), bhi(-1e30f);
		for (const auto& b : bones) { blo = glm::min(blo, glm::min(b.Head, b.Tail)); bhi = glm::max(bhi, glm::max(b.Head, b.Tail)); }
		const float height = bhi.y - blo.y;
		if (height <= 1e-6f) return;
		const float scale = (hi.y - lo.y) / height;
		const glm::vec3 from((blo.x + bhi.x) * 0.5f, blo.y, (blo.z + bhi.z) * 0.5f);
		const glm::vec3 to((lo.x + hi.x) * 0.5f, lo.y, (lo.z + hi.z) * 0.5f);
		for (auto& b : bones) {
			b.Head = to + (b.Head - from) * scale;
			b.Tail = to + (b.Tail - from) * scale;
		}
	}

	glm::mat4 BoneRest(const ArmatureBone& bone) {
		glm::vec3 y = bone.Tail - bone.Head;
		if (glm::length(y) < 1e-8f) y = glm::vec3(0.0f, 1.0f, 0.0f);
		y = glm::normalize(y);
		// The shortest turn from +Y, then the roll around the bone (Blender's vec_roll_to_mat3 idea)
		const glm::quat aim = glm::rotation(glm::vec3(0.0f, 1.0f, 0.0f), y);
		const glm::quat roll = glm::angleAxis(bone.Roll, y);
		return glm::translate(glm::mat4(1.0f), bone.Head) * glm::toMat4(roll * aim);
	}

	Ref<Skeleton> BuildSkeleton(const std::vector<ArmatureBone>& bones) {
		auto skeleton = CreateRef<Skeleton>();
		// Parents first
		std::vector<int> order;
		std::vector<char> placed(bones.size(), 0);
		std::function<void(int)> place = [&](int i) {
			if (placed[static_cast<size_t>(i)]) return;
			placed[static_cast<size_t>(i)] = 1;
			const int parent = FindBone(bones, bones[static_cast<size_t>(i)].Parent);
			if (parent >= 0 && parent != i) place(parent);
			order.push_back(i);
		};
		for (size_t i = 0; i < bones.size(); i++) place(static_cast<int>(i));
		std::unordered_map<std::string, glm::mat4> world;
		for (int i : order) {
			const ArmatureBone& b = bones[static_cast<size_t>(i)];
			const glm::mat4 rest = BoneRest(b);
			SkeletonNode node;
			node.Name = b.Name;
			auto parent = skeleton->NodeIndexByName.find(b.Parent);
			node.Parent = parent != skeleton->NodeIndexByName.end() ? parent->second : -1;
			node.LocalBindTransform = node.Parent >= 0 ? glm::inverse(world[b.Parent]) * rest : rest;
			world[b.Name] = rest;
			skeleton->NodeIndexByName[b.Name] = static_cast<int>(skeleton->Nodes.size());
			skeleton->Nodes.push_back(node);
			if (b.Deform) skeleton->Nodes.back().BoneIndex = skeleton->AddBone(b.Name, glm::inverse(rest));
		}
		return skeleton;
	}

	std::vector<BoneSegment> DeformSegments(const std::vector<ArmatureBone>& bones) {
		std::vector<BoneSegment> out;
		for (const auto& b : bones) if (b.Deform) out.push_back({ b.Name, b.Head, b.Tail });
		return out;
	}
}
