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

	namespace {
		// Templates are written as Blender has them (x left, y back, z up), turned to Y-up at the end
		struct RigWriter {
			std::vector<ArmatureBone> Bones;
			void Add(const std::string& name, const std::string& parent, const glm::vec3& head, const glm::vec3& tail) {
				Bones.push_back({ name, parent, head, tail, 0.0f, true });
			}
			// prefix, prefix.001... through the points; the parent of what comes after it is returned
			std::string Chain(const std::string& prefix, const std::string& parent, const std::vector<glm::vec3>& points, const std::string& suffix = {}, int first = 0) {
				std::string last = parent;
				for (size_t i = 0; i + 1 < points.size(); i++) {
					char number[8] = "";
					const int n = first + static_cast<int>(i);
					if (n > 0) std::snprintf(number, sizeof(number), ".%03d", n);
					const std::string name = prefix + number + suffix;
					Add(name, last, points[i], points[i + 1]);
					last = name;
				}
				return last;
			}
			std::vector<ArmatureBone> Finish() {
				for (auto& b : Bones) {
					b.Head = glm::vec3(b.Head.x, b.Head.z, -b.Head.y);
					b.Tail = glm::vec3(b.Tail.x, b.Tail.z, -b.Tail.y);
				}
				return std::move(Bones);
			}
		};

		std::vector<ArmatureBone> Quadruped() {
			RigWriter w;
			w.Chain("spine", "", { { 0, 0.42f, 0.80f }, { 0, 0.20f, 0.82f }, { 0, -0.04f, 0.81f }, { 0, -0.28f, 0.80f },
				{ 0, -0.42f, 0.88f }, { 0, -0.56f, 1.02f }, { 0, -0.66f, 1.12f } });                    // hips to neck
			w.Add("head", "spine.005", { 0, -0.66f, 1.12f }, { 0, -0.90f, 1.06f });
			w.Add("jaw", "head", { 0, -0.70f, 1.07f }, { 0, -0.88f, 1.01f });
			w.Chain("tail", "spine", { { 0, 0.42f, 0.80f }, { 0, 0.56f, 0.78f }, { 0, 0.70f, 0.72f }, { 0, 0.83f, 0.64f }, { 0, 0.94f, 0.54f } });
			for (const float s : { 1.0f, -1.0f }) {
				const std::string side = s > 0.0f ? ".L" : ".R";
				w.Add("ear" + side, "head", { 0.05f * s, -0.68f, 1.16f }, { 0.08f * s, -0.66f, 1.27f });
				w.Add("thigh" + side, "spine", { 0.11f * s, 0.36f, 0.76f }, { 0.12f * s, 0.26f, 0.48f });
				w.Add("shin" + side, "thigh" + side, { 0.12f * s, 0.26f, 0.48f }, { 0.12f * s, 0.45f, 0.24f });
				w.Add("foot" + side, "shin" + side, { 0.12f * s, 0.45f, 0.24f }, { 0.12f * s, 0.40f, 0.05f });
				w.Add("toe" + side, "foot" + side, { 0.12f * s, 0.40f, 0.05f }, { 0.12f * s, 0.30f, 0.01f });
				w.Add("front_shoulder" + side, "spine.002", { 0.06f * s, -0.20f, 0.84f }, { 0.12f * s, -0.32f, 0.66f });
				w.Add("front_thigh" + side, "front_shoulder" + side, { 0.12f * s, -0.32f, 0.66f }, { 0.12f * s, -0.22f, 0.46f });
				w.Add("front_shin" + side, "front_thigh" + side, { 0.12f * s, -0.22f, 0.46f }, { 0.12f * s, -0.26f, 0.20f });
				w.Add("front_foot" + side, "front_shin" + side, { 0.12f * s, -0.26f, 0.20f }, { 0.12f * s, -0.29f, 0.05f });
				w.Add("front_toe" + side, "front_foot" + side, { 0.12f * s, -0.29f, 0.05f }, { 0.12f * s, -0.38f, 0.01f });
			}
			return w.Finish();
		}

		std::vector<ArmatureBone> Bird() {
			RigWriter w;
			w.Chain("spine", "", { { 0, 0.10f, 0.30f }, { 0, 0.02f, 0.32f }, { 0, -0.07f, 0.35f }, { 0, -0.11f, 0.41f }, { 0, -0.13f, 0.47f } });
			w.Add("head", "spine.003", { 0, -0.13f, 0.47f }, { 0, -0.15f, 0.54f });
			w.Add("beak", "head", { 0, -0.19f, 0.50f }, { 0, -0.27f, 0.49f });
			w.Chain("tail", "spine", { { 0, 0.10f, 0.30f }, { 0, 0.20f, 0.28f }, { 0, 0.32f, 0.26f } });
			for (const float s : { 1.0f, -1.0f }) {
				const std::string side = s > 0.0f ? ".L" : ".R";
				// Wings spread, as a T-pose
				w.Add("wing_shoulder" + side, "spine.001", { 0.02f * s, -0.04f, 0.37f }, { 0.07f * s, -0.04f, 0.38f });
				w.Add("wing_upper" + side, "wing_shoulder" + side, { 0.07f * s, -0.04f, 0.38f }, { 0.22f * s, 0.00f, 0.39f });
				w.Add("wing_lower" + side, "wing_upper" + side, { 0.22f * s, 0.00f, 0.39f }, { 0.42f * s, -0.04f, 0.39f });
				w.Add("wing_hand" + side, "wing_lower" + side, { 0.42f * s, -0.04f, 0.39f }, { 0.60f * s, 0.00f, 0.39f });
				w.Add("feathers_upper" + side, "wing_upper" + side, { 0.15f * s, 0.00f, 0.385f }, { 0.15f * s, 0.18f, 0.38f });
				w.Add("feathers_lower" + side, "wing_lower" + side, { 0.32f * s, 0.00f, 0.39f }, { 0.34f * s, 0.20f, 0.38f });
				w.Add("feathers_hand" + side, "wing_hand" + side, { 0.52f * s, 0.00f, 0.39f }, { 0.60f * s, 0.18f, 0.38f });
				w.Add("thigh" + side, "spine", { 0.05f * s, 0.05f, 0.28f }, { 0.06f * s, -0.02f, 0.19f });
				w.Add("shin" + side, "thigh" + side, { 0.06f * s, -0.02f, 0.19f }, { 0.06f * s, 0.05f, 0.10f });
				w.Add("foot" + side, "shin" + side, { 0.06f * s, 0.05f, 0.10f }, { 0.06f * s, 0.01f, 0.01f });
				const glm::vec3 ankle(0.06f * s, 0.01f, 0.01f);
				w.Add("toe_inner" + side, "foot" + side, ankle, ankle + glm::vec3(-0.03f * s, -0.06f, -0.01f));
				w.Add("toe_middle" + side, "foot" + side, ankle, ankle + glm::vec3(0.0f, -0.08f, -0.01f));
				w.Add("toe_outer" + side, "foot" + side, ankle, ankle + glm::vec3(0.03f * s, -0.06f, -0.01f));
				w.Add("toe_back" + side, "foot" + side, ankle, ankle + glm::vec3(0.0f, 0.04f, -0.01f));
			}
			return w.Finish();
		}

		std::vector<ArmatureBone> Fish() {
			RigWriter w;
			w.Chain("spine", "", { { 0, -0.15f, 0.2f }, { 0, 0.02f, 0.2f }, { 0, 0.18f, 0.2f }, { 0, 0.33f, 0.2f }, { 0, 0.46f, 0.2f }, { 0, 0.56f, 0.2f } });
			w.Add("head", "spine", { 0, -0.15f, 0.2f }, { 0, -0.42f, 0.2f });
			w.Add("jaw", "head", { 0, -0.24f, 0.15f }, { 0, -0.40f, 0.15f });
			w.Add("tail_fin_top", "spine.004", { 0, 0.56f, 0.2f }, { 0, 0.70f, 0.36f });
			w.Add("tail_fin_bottom", "spine.004", { 0, 0.56f, 0.2f }, { 0, 0.70f, 0.04f });
			w.Add("dorsal_fin", "spine.001", { 0, 0.06f, 0.32f }, { 0, 0.16f, 0.46f });
			for (const float s : { 1.0f, -1.0f }) {
				const std::string side = s > 0.0f ? ".L" : ".R";
				w.Chain("fin", "spine", { { 0.08f * s, -0.12f, 0.14f }, { 0.20f * s, -0.06f, 0.10f }, { 0.31f * s, 0.02f, 0.07f } }, side);
			}
			return w.Finish();
		}

		std::vector<ArmatureBone> Spider() {
			RigWriter w;
			w.Add("body", "", { 0, 0.12f, 0.35f }, { 0, -0.14f, 0.35f });
			w.Add("head", "body", { 0, -0.14f, 0.35f }, { 0, -0.26f, 0.34f });
			w.Add("abdomen", "body", { 0, 0.12f, 0.35f }, { 0, 0.50f, 0.42f });
			const float angles[] = { -55.0f, -20.0f, 18.0f, 55.0f };
			for (const float s : { 1.0f, -1.0f }) {
				const std::string side = s > 0.0f ? ".L" : ".R";
				for (int i = 0; i < 4; i++) {
					const float a = glm::radians(angles[i]);
					const glm::vec3 d(std::cos(a) * s, std::sin(a), 0.0f);
					const glm::vec3 hip(0.10f * s, -0.12f + 0.08f * static_cast<float>(i), 0.35f);
					const glm::vec3 knee = hip + d * 0.30f + glm::vec3(0, 0, 0.22f), foot(hip.x + d.x * 0.62f, hip.y + d.y * 0.62f, 0.03f);
					const std::string n = std::to_string(i + 1);
					w.Add("thigh" + n + side, "body", hip, knee);
					w.Add("shin" + n + side, "thigh" + n + side, knee, foot);
					w.Add("foot" + n + side, "shin" + n + side, foot, foot - glm::vec3(0, 0, 0.03f));
				}
			}
			return w.Finish();
		}

		std::vector<ArmatureBone> ChainRig() {
			RigWriter w;
			std::vector<glm::vec3> points;
			for (int i = 0; i <= 8; i++) points.push_back({ 0.0f, 0.0f, 0.125f * static_cast<float>(i) });
			w.Chain("bone", "", points);
			return w.Finish();
		}

		std::vector<ArmatureBone> HumanNoFingers() {
			auto bones = HumanMetarig();
			bones.erase(std::remove_if(bones.begin(), bones.end(), [](const ArmatureBone& b) {
				return b.Name.rfind("f_", 0) == 0 || b.Name.rfind("thumb", 0) == 0; }), bones.end());
			return bones;
		}
	}

	const std::vector<std::string>& MetarigNames() {
		static const std::vector<std::string> names = { "Human", "Human (No Fingers)", "Quadruped", "Bird", "Fish", "Spider", "Chain" };
		return names;
	}

	std::vector<ArmatureBone> MakeMetarig(const std::string& name) {
		if (name == "Human (No Fingers)") return HumanNoFingers();
		if (name == "Quadruped") return Quadruped();
		if (name == "Bird") return Bird();
		if (name == "Fish") return Fish();
		if (name == "Spider") return Spider();
		if (name == "Chain") return ChainRig();
		return HumanMetarig();
	}

	float RollToward(const ArmatureBone& bone, const glm::vec3& direction) {
		ArmatureBone flat = bone;
		flat.Roll = 0.0f;
		const glm::mat4 rest = BoneRest(flat);
		const glm::vec3 x(rest[0]), y(rest[1]), z(rest[2]);
		const glm::vec3 d = direction - y * glm::dot(direction, y);
		if (glm::length(d) < 1e-6f) return bone.Roll;   // along the bone: no roll turns Z there
		return std::atan2(glm::dot(d, x), glm::dot(d, z));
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
		const glm::vec3 size = bhi - blo;
		const int axis = size.y >= size.x && size.y >= size.z ? 1 : (size.z >= size.x ? 2 : 0);
		if (size[axis] <= 1e-6f) return;
		const float scale = (hi[axis] - lo[axis]) / size[axis];
		if (scale <= 1e-9f) return;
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
