#include "stpch.h"
#include "Humanoid.h"

#include <algorithm>
#include <cctype>
#include <vector>

namespace Lunex::Anim {

	namespace {
		const char* kNames[] = {
			"Hips", "Spine", "Chest", "Upper Chest", "Neck", "Head",
			"Left Shoulder", "Left Upper Arm", "Left Lower Arm", "Left Hand",
			"Right Shoulder", "Right Upper Arm", "Right Lower Arm", "Right Hand",
			"Left Upper Leg", "Left Lower Leg", "Left Foot", "Left Toes",
			"Right Upper Leg", "Right Lower Leg", "Right Foot", "Right Toes",
			"Left Thumb 1", "Left Thumb 2", "Left Thumb 3", "Left Index 1", "Left Index 2", "Left Index 3", "Left Middle 1", "Left Middle 2", "Left Middle 3",
			"Left Ring 1", "Left Ring 2", "Left Ring 3", "Left Little 1", "Left Little 2", "Left Little 3",
			"Right Thumb 1", "Right Thumb 2", "Right Thumb 3", "Right Index 1", "Right Index 2", "Right Index 3", "Right Middle 1", "Right Middle 2", "Right Middle 3",
			"Right Ring 1", "Right Ring 2", "Right Ring 3", "Right Little 1", "Right Little 2", "Right Little 3",
		};
		static_assert(sizeof(kNames) / sizeof(kNames[0]) == kHumanBoneCount);

		enum class Side { None, Left, Right };

		// A name as side + core: lower case, without namespace ("mixamorig:"), separators, side
		// words or letters, and leading zeros of numbers ("f_index.01.L" -> Left, "findex1")
		struct Parsed { Side S = Side::None; std::string Core; };

		Parsed Parse(const std::string& raw) {
			std::string name = raw;
			if (const size_t colon = name.rfind(':'); colon != std::string::npos) name = name.substr(colon + 1);
			if (name.find("$AssimpFbx$") != std::string::npos) return { Side::None, "" };
			// Words: split at separators and at lower -> Upper case changes (LeftForeArm -> Left Fore Arm)
			std::vector<std::string> words;
			std::string word;
			for (size_t i = 0; i < name.size(); i++) {
				const char c = name[i];
				if (c == '.' || c == '_' || c == '-' || c == ' ') { if (!word.empty()) words.push_back(word); word.clear(); continue; }
				if (std::isupper(static_cast<unsigned char>(c)) && !word.empty() && std::islower(static_cast<unsigned char>(word.back()))) { words.push_back(word); word.clear(); }
				word += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
			}
			if (!word.empty()) words.push_back(word);
			Parsed p;
			std::vector<std::string> kept;
			for (size_t i = 0; i < words.size(); i++) {
				const std::string& w = words[i];
				if (w == "left" || w == "l") { p.S = Side::Left; continue; }
				if (w == "right" || w == "r") { p.S = Side::Right; continue; }
				kept.push_back(w);
			}
			// "lthigh", "rhand" (no separator) at the start
			for (const auto& w : kept) p.Core += w;
			std::string out;
			for (size_t i = 0; i < p.Core.size(); i++) {
				const char c = p.Core[i];
				// Leading zeros of a number
				if (c == '0' && (out.empty() || !std::isdigit(static_cast<unsigned char>(out.back()))) && i + 1 < p.Core.size() && std::isdigit(static_cast<unsigned char>(p.Core[i + 1]))) continue;
				out += c;
			}
			p.Core = out;
			return p;
		}

		struct Alias { HumanBone Center, Left, Right; std::vector<const char*> Names; };

		// Fingers: "thumb1", "handthumb1" (Mixamo), "fthumb1" / "findex1" (Rigify), "thumb01" (Unreal)
		std::string FingerCore(const std::string& core) {
			static const char* kFingers[] = { "thumb", "index", "middle", "ring", "pinky", "little" };
			for (const char* f : kFingers) {
				const size_t at = core.find(f);
				if (at == std::string::npos) continue;
				const std::string prefix = core.substr(0, at);
				if (!(prefix.empty() || prefix == "hand" || prefix == "f")) continue;
				std::string rest = core.substr(at);
				if (rest.compare(0, 5, "pinky") == 0) rest = "little" + rest.substr(5);
				return rest;
			}
			return {};
		}
	}

	const char* HumanBoneName(HumanBone bone) { return static_cast<size_t>(bone) < kHumanBoneCount ? kNames[static_cast<size_t>(bone)] : "?"; }

	bool HumanoidMap::IsBody() const {
		return (*this)[HumanBone::Hips] >= 0 && (*this)[HumanBone::Head] >= 0 &&
			(*this)[HumanBone::LeftUpperArm] >= 0 && (*this)[HumanBone::RightUpperArm] >= 0 &&
			(*this)[HumanBone::LeftUpperLeg] >= 0 && (*this)[HumanBone::RightUpperLeg] >= 0;
	}

	HumanoidMap DetectHumanoid(const Skeleton& skeleton) {
		HumanoidMap map;
		using H = HumanBone;
		const std::vector<Alias> aliases = {
			{ H::Hips, H::Count, H::Count, { "hips", "pelvis", "hip" } },   // centre bones only (Rigify has pelvis.L)
			{ H::Neck, H::Count, H::Count, { "neck", "neck1" } },
			{ H::Head, H::Count, H::Count, { "head" } },
			{ H::Count, H::LeftShoulder, H::RightShoulder, { "shoulder", "clavicle", "collar", "collarbone" } },
			{ H::Count, H::LeftUpperArm, H::RightUpperArm, { "arm", "upperarm", "uparm" } },
			{ H::Count, H::LeftLowerArm, H::RightLowerArm, { "forearm", "lowerarm", "elbow" } },
			{ H::Count, H::LeftHand, H::RightHand, { "hand", "wrist" } },
			{ H::Count, H::LeftUpperLeg, H::RightUpperLeg, { "upleg", "thigh", "upperleg" } },
			{ H::Count, H::LeftLowerLeg, H::RightLowerLeg, { "leg", "shin", "calf", "lowerleg", "knee" } },
			{ H::Count, H::LeftFoot, H::RightFoot, { "foot", "ankle" } },
			{ H::Count, H::LeftToes, H::RightToes, { "toebase", "toe", "toes", "ball" } },
		};
		static const char* kFingerNames[] = { "thumb", "index", "middle", "ring", "little" };
		const size_t n = skeleton.Nodes.size();
		for (size_t i = 0; i < n; i++) {
			const Parsed p = Parse(skeleton.Nodes[i].Name);
			if (p.Core.empty()) continue;
			auto set = [&](HumanBone b) { if (b != HumanBone::Count && map[b] < 0) map[b] = static_cast<int>(i); };
			// Fingers
			if (p.S != Side::None) {
				const std::string finger = FingerCore(p.Core);
				if (!finger.empty() && std::isdigit(static_cast<unsigned char>(finger.back()))) {
					const int joint = finger.back() - '0';
					const std::string fname = finger.substr(0, finger.size() - 1);
					for (int f = 0; f < 5; f++)
						if (fname == kFingerNames[f] && joint >= 1 && joint <= 3) {
							const int base = static_cast<int>(p.S == Side::Left ? H::LeftThumb1 : H::RightThumb1);
							set(static_cast<HumanBone>(base + f * 3 + (joint - 1)));
						}
					continue;
				}
			}
			for (const Alias& a : aliases)
				for (const char* name : a.Names)
					if (p.Core == name) set(p.S == Side::Left ? a.Left : p.S == Side::Right ? a.Right : a.Center);
		}

		// Rigify numbers its trunk: the hips are "spine", the neck spine.004, the head spine.006
		// (only when the skeleton names no hips, neck or head itself)
		auto byCore = [&](const char* core) { for (size_t i = 0; i < n; i++) if (Parse(skeleton.Nodes[i].Name).Core == core) return static_cast<int>(i); return -1; };
		if (map[H::Hips] < 0) map[H::Hips] = byCore("spine");
		if (map[H::Neck] < 0) map[H::Neck] = byCore("spine4");
		if (map[H::Head] < 0) map[H::Head] = byCore("spine6");

		// The spine: the chain from the hips (exclusive) up to the neck (or the head)
		auto isAncestor = [&](int a, int b) { for (int p = b; p >= 0; p = skeleton.Nodes[static_cast<size_t>(p)].Parent) if (p == a) return true; return false; };
		const int hips = map[H::Hips];
		int top = map[H::Neck] >= 0 ? map[H::Neck] : map[H::Head];
		if (hips >= 0 && top >= 0 && isAncestor(hips, top)) {
			std::vector<int> chain;
			for (int p = skeleton.Nodes[static_cast<size_t>(top)].Parent; p >= 0 && p != hips; p = skeleton.Nodes[static_cast<size_t>(p)].Parent)
				if (!Parse(skeleton.Nodes[static_cast<size_t>(p)].Name).Core.empty()) chain.push_back(p);
			std::reverse(chain.begin(), chain.end());
			if (chain.size() == 1) map[H::Spine] = chain[0];
			else if (chain.size() == 2) { map[H::Spine] = chain[0]; map[H::Chest] = chain[1]; }
			else if (chain.size() >= 3) { map[H::Spine] = chain[0]; map[H::Chest] = chain[chain.size() / 2]; map[H::UpperChest] = chain.back(); }
		}
		// Neck missing: the head's parent when it sits between the chest and the head
		if (map[H::Neck] < 0 && map[H::Head] >= 0) {
			const int parent = skeleton.Nodes[static_cast<size_t>(map[H::Head])].Parent;
			const int chest = map[H::UpperChest] >= 0 ? map[H::UpperChest] : map[H::Chest];
			if (parent >= 0 && parent != chest && parent != map[H::Spine] && parent != hips) map[H::Neck] = parent;
		}
		return map;
	}
}
