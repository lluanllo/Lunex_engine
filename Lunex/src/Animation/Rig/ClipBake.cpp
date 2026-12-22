#include "stpch.h"
#include "ClipBake.h"

#include <algorithm>
#include <cmath>
#include <map>

namespace Lunex::Anim {

	std::string BonePath(const std::string& bone, const char* property) {
		return "pose.bones[" + PropertyPath::Quote(bone) + "]." + property;
	}

	namespace {
		struct Sample { float Frame; glm::vec3 Loc; Quat Rot; glm::vec3 Scale; };

		void AddCurve(Action& action, const std::string& bone, const char* prop, int index,
			const std::vector<Sample>& samples, float (*get)(const Sample&, int), float restValue, const BakeOptions& o)
		{
			bool moves = false;
			for (const Sample& s : samples) moves |= std::fabs(get(s, index) - restValue) > o.Tolerance;
			if (!moves) return;
			FCurve& fc = action.FindOrAdd(BonePath(bone, prop), index, bone);
			fc.Keys.clear();
			fc.Keys.reserve(samples.size());
			for (const Sample& s : samples) {
				Keyframe k;
				k.Co = { s.Frame, get(s, index) };
				k.Interp = o.BezierKeys ? Interpolation::Bezier : Interpolation::Linear;
				fc.Keys.push_back(k);
			}
			fc.RecalculateHandles();
		}
	}

	Action BakeClip(const SkeletonRig& rig, const Skeleton& skeleton, const AnimationClip& clip, const BakeOptions& o) {
		Action action;
		action.Name = clip.Name;
		const float tps = clip.TicksPerSecond > 0.0f ? clip.TicksPerSecond : 25.0f;
		const Armature& arm = *rig.GetArmature();

		// The times each node is keyed at, and all of them together
		std::map<int, std::vector<float>> nodeTimes;
		std::vector<float> all;
		for (const AnimationChannel& ch : clip.Channels) {
			auto& t = nodeTimes[ch.NodeIndex];
			for (const auto& k : ch.Positions) t.push_back(k.Time);
			for (const auto& k : ch.Rotations) t.push_back(k.Time);
			for (const auto& k : ch.Scales) t.push_back(k.Time);
			std::sort(t.begin(), t.end());
			t.erase(std::unique(t.begin(), t.end()), t.end());
			all.insert(all.end(), t.begin(), t.end());
		}
		std::sort(all.begin(), all.end());
		all.erase(std::unique(all.begin(), all.end()), all.end());

		// Channel values of every keyed bone at each of its key times
		std::map<int, std::vector<Sample>> samples;   // by bone
		std::vector<NodeTRS> local;
		Pose pose;
		pose.Resize(arm);
		for (float t : all) {
			AnimationSampler::SampleLocalPose(skeleton, &clip, t / tps, false, local);
			rig.PoseFromNodes(skeleton, local, pose);
			for (const auto& [node, times] : nodeTimes) {
				if (!std::binary_search(times.begin(), times.end(), t)) continue;
				const int b = rig.BoneOfNode(node);
				if (b < 0) continue;
				const PoseChannel& c = pose.Channels[b];
				auto& list = samples[b];
				Quat q = c.Rotation;
				// Shortest path from the previous key, as Blender's importers keep it
				if (!list.empty() && glm::dot(list.back().Rot, q) < 0.0f) q = -q;
				list.push_back({ t / tps * o.FrameRate, c.Location, q, c.Scale });
			}
		}

		for (const auto& [b, list] : samples) {
			const std::string& name = arm.Bones[b].Name;
			for (int i = 0; i < 3; i++) AddCurve(action, name, "location", i, list, [](const Sample& s, int i) { return s.Loc[i]; }, 0.0f, o);
			for (int i = 0; i < 4; i++) AddCurve(action, name, "rotation_quaternion", i, list, [](const Sample& s, int i) { return s.Rot[i]; }, i == 0 ? 1.0f : 0.0f, o);
			for (int i = 0; i < 3; i++) AddCurve(action, name, "scale", i, list, [](const Sample& s, int i) { return s.Scale[i]; }, 1.0f, o);
		}
		action.ManualFrameRange = true;
		action.FrameRange = { 0.0f, clip.DurationTicks / tps * o.FrameRate };
		action.InvalidateBindings();
		// Shape keys the clip animates: key_blocks["Name"].value, keyed where the clip keys them
		for (const MorphChannel& morph : clip.Morphs) {
			FCurve& fc = action.FindOrAdd("key_blocks[" + PropertyPath::Quote(morph.Key) + "].value", 0, "Shape Keys");
			fc.Keys.clear();
			for (const auto& v : morph.Values) {
				Keyframe k;
				k.Co = { v.Time / tps * o.FrameRate, v.Value };
				k.Interp = Interpolation::Linear;
				fc.Keys.push_back(k);
			}
			fc.RecalculateHandles();
		}
		return action;
	}

	void SampleAction(const SkeletonRig& rig, const Skeleton& skeleton, const Action& action, float frame,
		std::vector<NodeTRS>& outLocal, Pose& scratch)
	{
		const Armature& arm = *rig.GetArmature();
		if (scratch.Channels.size() != arm.Bones.size()) scratch.Resize(arm);
		scratch.Reset();
		AnimState state{ &arm, &scratch, nullptr, nullptr };
		action.Apply(state, frame, 1.0f);
		scratch.Evaluate(arm);
		std::vector<glm::mat4> model;
		rig.NodesFromPose(scratch, model);
		AnimationSampler::LocalFromModelSpace(skeleton, model, outLocal);
	}
}
