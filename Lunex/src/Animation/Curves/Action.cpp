#include "stpch.h"
#include "Action.h"

#include <algorithm>
#include <cstring>

namespace Lunex::Anim {

	namespace {
		struct PropName { const char* Name; AnimProperty Prop; };
		const PropName kProps[] = {
			{ "location", AnimProperty::Location },
			{ "rotation_quaternion", AnimProperty::RotationQuaternion },
			{ "rotation_euler", AnimProperty::RotationEuler },
			{ "rotation_axis_angle", AnimProperty::RotationAxisAngle },
			{ "scale", AnimProperty::Scale },
			{ "bbone_curveinx", AnimProperty::BBoneCurveInX },
			{ "bbone_curveinz", AnimProperty::BBoneCurveInZ },
			{ "bbone_curveoutx", AnimProperty::BBoneCurveOutX },
			{ "bbone_curveoutz", AnimProperty::BBoneCurveOutZ },
			{ "bbone_rollin", AnimProperty::BBoneRollIn },
			{ "bbone_rollout", AnimProperty::BBoneRollOut },
			{ "bbone_easein", AnimProperty::BBoneEaseIn },
			{ "bbone_easeout", AnimProperty::BBoneEaseOut },
			{ "bbone_scalein", AnimProperty::BBoneScaleIn },
			{ "bbone_scaleout", AnimProperty::BBoneScaleOut },
		};

		// Reads a quoted string at s[i] ('"' or '\''), handling backslash escapes
		bool ReadQuoted(const std::string& s, size_t& i, std::string& out) {
			if (i >= s.size() || (s[i] != '"' && s[i] != '\'')) return false;
			const char q = s[i++];
			out.clear();
			while (i < s.size() && s[i] != q) {
				if (s[i] == '\\' && i + 1 < s.size()) i++;
				out += s[i++];
			}
			if (i >= s.size()) return false;
			i++;
			return true;
		}

		// ["name"] at s[i]
		bool ReadKey(const std::string& s, size_t& i, std::string& out) {
			if (i >= s.size() || s[i] != '[') return false;
			size_t j = i + 1;
			if (!ReadQuoted(s, j, out) || j >= s.size() || s[j] != ']') return false;
			i = j + 1;
			return true;
		}

		float* Component(glm::vec3& v, int i) { return (i >= 0 && i < 3) ? &v[i] : nullptr; }
	}

	PropertyPath PropertyPath::Parse(const std::string& path) {
		PropertyPath p;
		size_t i = 0;
		static const char kBones[] = "pose.bones";
		if (path.compare(0, sizeof(kBones) - 1, kBones) == 0) {
			i = sizeof(kBones) - 1;
			if (!ReadKey(path, i, p.BoneName) || p.BoneName.empty()) return {};
			if (i < path.size() && path[i] == '.') i++;
		}
		if (i < path.size() && path[i] == '[' && i + 1 < path.size() && (path[i + 1] == '"' || path[i + 1] == '\'')) {
			if (!ReadKey(path, i, p.CustomName)) return {};
			p.Prop = AnimProperty::Custom;
		}
		else {
			size_t end = i;
			while (end < path.size() && path[end] != '[') end++;
			const std::string name = path.substr(i, end - i);
			for (const PropName& pn : kProps) if (name == pn.Name) p.Prop = pn.Prop;
			if (!p.Valid()) return {};
			i = end;
		}
		if (i < path.size() && path[i] == '[') {
			const size_t close = path.find(']', i);
			if (close == std::string::npos) return {};
			p.Index = std::atoi(path.c_str() + i + 1);
			i = close + 1;
		}
		if (i != path.size()) return {};
		return p;
	}

	std::string PropertyPath::Quote(const std::string& name) {
		std::string out = "\"";
		for (char c : name) {
			if (c == '"' || c == '\\') out += '\\';
			out += c;
		}
		return out + "\"";
	}

	glm::mat4 ObjectTransform::Matrix() const {
		PoseChannel ch;
		ch.Location = Location;
		ch.Rotation = Rotation;
		ch.Euler = Euler;
		ch.AxisAngleAxis = AxisAngleAxis;
		ch.AxisAngle = AxisAngle;
		ch.Scale = Scale;
		ch.Mode = Mode;
		return ch.LocalMatrix();
	}

	std::string AnimState::CustomKey(const std::string& bone, const std::string& name) {
		return bone.empty() ? name : bone + '\x1f' + name;
	}

	float* AnimState::Resolve(const PropertyPath& path, int index) const {
		int bone = -1;
		if (path.IsBone()) {
			if (!Arm) return nullptr;
			bone = Arm->Find(path.BoneName);
			if (bone < 0) return nullptr;
		}
		return Resolve(path, index, bone);
	}

	float* AnimState::Resolve(const PropertyPath& path, int index, int bone) const {
		if (path.Index >= 0) index = path.Index;
		if (path.Prop == AnimProperty::Custom) {
			if (!Properties) return nullptr;
			auto it = Properties->find(CustomKey(path.BoneName, path.CustomName));
			return it != Properties->end() ? &it->second : nullptr;
		}
		if (path.IsBone()) {
			if (!PoseData || bone < 0 || bone >= int(PoseData->Channels.size())) return nullptr;
			PoseChannel& ch = PoseData->Channels[bone];
			switch (path.Prop) {
			case AnimProperty::Location: return Component(ch.Location, index);
			case AnimProperty::RotationQuaternion: return (index >= 0 && index < 4) ? &ch.Rotation[index] : nullptr;
			case AnimProperty::RotationEuler: return Component(ch.Euler, index);
			case AnimProperty::RotationAxisAngle:
				if (index == 0) return &ch.AxisAngle;
				return Component(ch.AxisAngleAxis, index - 1);
			case AnimProperty::Scale: return Component(ch.Scale, index);
			case AnimProperty::BBoneCurveInX: return &ch.CurveIn.x;
			case AnimProperty::BBoneCurveInZ: return &ch.CurveIn.y;
			case AnimProperty::BBoneCurveOutX: return &ch.CurveOut.x;
			case AnimProperty::BBoneCurveOutZ: return &ch.CurveOut.y;
			case AnimProperty::BBoneRollIn: return &ch.RollIn;
			case AnimProperty::BBoneRollOut: return &ch.RollOut;
			case AnimProperty::BBoneEaseIn: return &ch.EaseIn;
			case AnimProperty::BBoneEaseOut: return &ch.EaseOut;
			case AnimProperty::BBoneScaleIn: return Component(ch.ScaleIn, index);
			case AnimProperty::BBoneScaleOut: return Component(ch.ScaleOut, index);
			default: return nullptr;
			}
		}
		if (!Object) return nullptr;
		switch (path.Prop) {
		case AnimProperty::Location: return Component(Object->Location, index);
		case AnimProperty::RotationQuaternion: return (index >= 0 && index < 4) ? &Object->Rotation[index] : nullptr;
		case AnimProperty::RotationEuler: return Component(Object->Euler, index);
		case AnimProperty::RotationAxisAngle:
			if (index == 0) return &Object->AxisAngle;
			return Component(Object->AxisAngleAxis, index - 1);
		case AnimProperty::Scale: return Component(Object->Scale, index);
		default: return nullptr;
		}
	}

	glm::vec2 Action::Range() const {
		if (ManualFrameRange) return FrameRange;
		bool any = false;
		glm::vec2 r(0.0f);
		for (const FCurve& c : Curves) {
			if (c.Keys.empty()) continue;
			const glm::vec2 k = c.KeyRange();
			r = any ? glm::vec2(std::min(r.x, k.x), std::max(r.y, k.y)) : k;
			any = true;
		}
		if (any && r.y <= r.x) r.y = r.x + 1.0f;
		return r;
	}

	void Action::Bind(const Armature* arm) const {
		m_BoundArmature = arm;
		m_BoundCount = Curves.size();
		m_Paths.resize(Curves.size());
		m_Bones.assign(Curves.size(), -1);
		for (size_t i = 0; i < Curves.size(); i++) {
			m_Paths[i] = PropertyPath::Parse(Curves[i].DataPath);
			if (m_Paths[i].IsBone() && arm) m_Bones[i] = arm->Find(m_Paths[i].BoneName);
		}
	}

	void Action::Apply(const AnimState& state, float frame, float influence) const {
		if (m_BoundArmature != state.Arm || m_BoundCount != Curves.size() || m_Paths.size() != Curves.size()) Bind(state.Arm);
		for (size_t i = 0; i < Curves.size(); i++) {
			const FCurve& c = Curves[i];
			if (c.Muted || (c.Keys.empty() && c.Modifiers.empty())) continue;
			float* dst = state.Resolve(m_Paths[i], c.ArrayIndex, m_Bones[i]);
			if (!dst) continue;
			const float v = c.Evaluate(frame);
			*dst = influence >= 1.0f ? v : *dst + (v - *dst) * influence;
		}
	}

	void Action::Evaluate(float frame, const std::function<void(const FCurve&, float)>& sink) const {
		for (const FCurve& c : Curves)
			if (!c.Muted && (!c.Keys.empty() || !c.Modifiers.empty())) sink(c, c.Evaluate(frame));
	}

	FCurve* Action::Find(const std::string& dataPath, int index) {
		for (FCurve& c : Curves) if (c.ArrayIndex == index && c.DataPath == dataPath) return &c;
		return nullptr;
	}

	FCurve& Action::FindOrAdd(const std::string& dataPath, int index, const std::string& group) {
		if (FCurve* c = Find(dataPath, index)) return *c;
		FCurve c;
		c.DataPath = dataPath;
		c.ArrayIndex = index;
		c.Group = group;
		Curves.push_back(std::move(c));
		InvalidateBindings();
		return Curves.back();
	}
}
