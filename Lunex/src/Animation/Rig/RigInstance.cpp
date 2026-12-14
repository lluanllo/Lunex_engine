#include "stpch.h"
#include "RigInstance.h"

namespace Lunex::Anim {

	void RigInstance::SetArmature(std::shared_ptr<const Armature> arm) {
		Arm = std::move(arm);
		if (Arm) {
			PoseData.Resize(*Arm);
			Constraints.resize(Arm->Bones.size());
		}
		m_PreparedArm = nullptr;
	}

	void RigInstance::Prepare() {
		m_DriverErrors.clear();
		const int n = Arm ? int(Arm->Bones.size()) : 0;
		if (int(PoseData.Channels.size()) != n && Arm) PoseData.Resize(*Arm);
		Constraints.resize(n);

		m_Bindings.assign(Drivers.size(), {});
		m_DriversOfBone.assign(n, {});
		m_ObjectDrivers.clear();
		std::vector<std::vector<int>> deps(n);

		// The bone a driver variable makes us wait for (same object only)
		auto boneOf = [&](const DriverTarget& t, bool property) -> int {
			if (!t.Object.empty() || !Arm) return -1;
			if (property) {
				const PropertyPath p = PropertyPath::Parse(t.Path);
				return p.IsBone() ? Arm->Find(p.BoneName) : -1;
			}
			return t.Bone.empty() ? -1 : Arm->Find(t.Bone);
		};

		for (size_t i = 0; i < Drivers.size(); i++) {
			DriverBinding& b = m_Bindings[i];
			b.Path = PropertyPath::Parse(Drivers[i].DataPath);
			if (!b.Path.Valid()) { m_DriverErrors.push_back("Invalid driver path: " + Drivers[i].DataPath); continue; }
			if (b.Path.IsBone()) {
				b.Bone = Arm ? Arm->Find(b.Path.BoneName) : -1;
				if (b.Bone < 0) { m_DriverErrors.push_back("Driver on a missing bone: " + b.Path.BoneName); continue; }
				m_DriversOfBone[b.Bone].push_back(int(i));
			}
			else m_ObjectDrivers.push_back(int(i));
			if (Drivers[i].D.Type == DriverType::Scripted && !Drivers[i].D.Compile())
				m_DriverErrors.push_back(Drivers[i].DataPath + ": " + Drivers[i].D.Error());
		}

		// A bone waits for the bones its drivers read: transforms need the bone evaluated;
		// properties only need that bone's own drivers to have run (so only driven bones
		// count). Reading a descendant would be a cycle, as in Blender: it reads last frame's.
		for (size_t i = 0; i < Drivers.size(); i++) {
			const int owner = m_Bindings[i].Bone;
			if (owner < 0) continue;
			for (const DriverVariable& v : Drivers[i].D.Variables) {
				const bool property = v.Type == DriverVarType::SingleProperty;
				const int count = (v.Type == DriverVarType::RotationalDifference || v.Type == DriverVarType::LocationDifference) ? 2 : 1;
				for (int k = 0; k < count; k++) {
					const int dep = boneOf(v.Targets[k], property);
					if (dep < 0 || dep == owner || Arm->IsAncestor(owner, dep)) continue;
					if (property && m_DriversOfBone[dep].empty()) continue;
					deps[owner].push_back(dep);
				}
			}
		}

		if (Arm) m_Evaluator.Prepare(*Arm, Constraints, deps);
		m_PreparedDrivers = Drivers.size();
		m_PreparedConstraints = 0;
		for (const BoneConstraints& c : Constraints) m_PreparedConstraints += c.List.size();
		m_PreparedArm = Arm.get();
	}

	bool RigInstance::ResolveProperty(const DriverTarget& t, float& out) {
		if (!t.Object.empty()) return ExternalProperty && ExternalProperty(t.Object, t.Path, out);
		const PropertyPath p = PropertyPath::Parse(t.Path);
		if (!p.Valid()) return false;
		const float* v = State().Resolve(p, p.Index >= 0 ? p.Index : 0);
		if (!v) return false;
		out = *v;
		return true;
	}

	bool RigInstance::ResolveTransform(const DriverTarget& t, DriverTargetInfo& out) {
		if (!t.Object.empty()) return ExternalTransform && ExternalTransform(t.Object, t.Bone, out);
		const glm::mat4 world = WorldMatrix();
		if (!t.Bone.empty()) {
			const int bone = Arm ? Arm->Find(t.Bone) : -1;
			if (bone < 0) return false;
			out = DriverInfoForBone(*Arm, PoseData, world, bone);
			return true;
		}
		// The object without object constraints: local is its transform relative to the parent
		out = DriverInfoForObject(Object, world, ObjectLocalSpace(Object, world, HasParent ? &ParentMatrix : nullptr));
		return true;
	}

	float RigInstance::DriverValue(size_t i, bool* valid) {
		DriverContext ctx;
		ctx.Frame = m_Frame;
		ctx.Property = [this](const DriverTarget& t, float& v) { return ResolveProperty(t, v); };
		ctx.Transform = [this](const DriverTarget& t, DriverTargetInfo& info) { return ResolveTransform(t, info); };
		return Drivers[i].D.Evaluate(ctx, valid);
	}

	void RigInstance::RunDriver(size_t i, float frame) {
		const DrivenProperty& d = Drivers[i];
		const DriverBinding& b = m_Bindings[i];
		if (d.Muted || !b.Path.Valid()) return;
		float* dst = State().Resolve(b.Path, d.Index, b.Bone);
		if (!dst) return;
		m_Frame = frame;
		*dst = d.Map(DriverValue(i));
	}

	void RigInstance::Evaluate(float frame, const Action* action) {
		if (!Arm) return;
		size_t consCount = 0;
		for (const BoneConstraints& c : Constraints) consCount += c.List.size();
		if (m_PreparedArm != Arm.get() || m_PreparedDrivers != Drivers.size() || m_PreparedConstraints != consCount || Constraints.size() != Arm->Bones.size())
			Prepare();

		m_Frame = frame;
		if (action) action->Apply(State(), frame);

		for (int i : m_ObjectDrivers) RunDriver(size_t(i), frame);

		RigContext ctx;
		ctx.ObjectMatrix = WorldMatrix();
		ctx.ResolveExternal = ExternalConstraintTarget;
		m_Evaluator.Evaluate(*Arm, PoseData, Constraints, ctx, [&](int bone) {
			for (int d : m_DriversOfBone[bone]) RunDriver(size_t(d), frame);
		});
	}
}
