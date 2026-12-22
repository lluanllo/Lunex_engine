#include "stpch.h"
#include "Driver.h"

#include "Animation/Rig/Constraints.h"
#include "Animation/Rig/RigMath.h"

#include <algorithm>
#include <cmath>

namespace Lunex::Anim {

	namespace {
		constexpr float kPi = 3.14159265358979323846f;

		float SafeAcos(float x) { return std::acos(std::clamp(x, -1.0f, 1.0f)); }
		float PseudoAngle(float x) { return 2.0f * std::asin(std::clamp(x, -1.0f, 1.0f)); }

		// The rotation channels a driver reads: r[0] = W, r[1..3] = X, Y, Z. Euler modes give
		// angles (W = 0), quaternion mode the raw components, swing-twist modes the swing as
		// pseudo-angles (W = its angle) with the twist angle on its axis (measured in Blender).
		glm::vec4 RotationChannels(const glm::mat4& m, RotationMode autoOrder, uint8_t mode, int channel) {
			glm::vec4 r(0.0f);
			if (mode <= 6) {
				const glm::vec3 e = RigMath::Mat3ToEuler(glm::mat3(m), mode == 0 ? autoOrder : RotationMode(mode));
				r = glm::vec4(0.0f, e);
			}
			else if (mode == 7) {
				const Quat q = RigMath::Mat3ToQuat(glm::mat3(m));
				r = glm::vec4(q[0], q[1], q[2], q[3]);
			}
			else {
				const int axis = mode - 8;
				const Quat raw = RigMath::Mat3ToQuat(glm::mat3(m));
				if (channel == axis + 1) {
					r[axis + 1] = RigMath::QuatSplitSwingTwist(raw, axis, nullptr, nullptr);
				}
				else {
					Quat swing;
					const float twist = RigMath::QuatSplitSwingTwist(raw, axis, &swing, nullptr);
					r = glm::vec4(2.0f * SafeAcos(swing[0]), PseudoAngle(swing[1]), PseudoAngle(swing[2]), PseudoAngle(swing[3]));
					r[axis + 1] = twist;
				}
			}
			return r;
		}
	}

	bool Driver::Compile() const {
		std::vector<std::string> names;
		names.reserve(Variables.size() + 1);
		names.push_back("frame");
		for (const DriverVariable& v : Variables) names.push_back(v.Name);
		m_CompiledFrom = Expression;
		m_CompiledVars = Variables.size();
		m_CompiledOk = m_Compiled.Compile(Expression, names);
		m_Error = m_CompiledOk ? std::string() : m_Compiled.Error();
		return m_CompiledOk;
	}

	float Driver::EvaluateVariable(const DriverVariable& var, const DriverContext& ctx, bool& valid) {
		switch (var.Type) {
		case DriverVarType::SingleProperty: {
			float v = 0.0f;
			if (!ctx.Property || !ctx.Property(var.Targets[0], v)) { valid = false; return 0.0f; }
			return v;
		}
		case DriverVarType::TransformChannel: {
			const DriverTarget& t = var.Targets[0];
			DriverTargetInfo info;
			if (!ctx.Transform || !ctx.Transform(t, info)) { valid = false; return 0.0f; }
			const glm::mat4& m = t.Space == DriverSpace::World ? info.World : t.Space == DriverSpace::Transform ? info.TransformSpace : info.LocalSpace;
			switch (t.Channel) {
			case TransformChannelType::LocX: return m[3][0];
			case TransformChannelType::LocY: return m[3][1];
			case TransformChannelType::LocZ: return m[3][2];
			case TransformChannelType::ScaleX: return glm::length(glm::vec3(m[0]));
			case TransformChannelType::ScaleY: return glm::length(glm::vec3(m[1]));
			case TransformChannelType::ScaleZ: return glm::length(glm::vec3(m[2]));
			case TransformChannelType::ScaleAvg: return std::cbrt(glm::determinant(glm::mat3(m)));
			default: {
				const int channel = t.Channel == TransformChannelType::RotW ? 0 : 1 + int(t.Channel) - int(TransformChannelType::RotX);
				const RotationMode order = info.UseEulers ? info.EulerOrder : RotationMode::XYZ;
				glm::vec4 r = RotationChannels(m, order, t.RotationMode, channel);
				if (info.UseEulers && t.RotationMode == 0) {
					glm::vec3 e(r[1], r[2], r[3]);
					RigMath::MakeEulerCompatible(e, info.Euler);
					r = glm::vec4(r[0], e);
				}
				return r[channel];
			}
			}
		}
		case DriverVarType::RotationalDifference: {
			DriverTargetInfo a, b;
			if (!ctx.Transform || !ctx.Transform(var.Targets[0], a) || !ctx.Transform(var.Targets[1], b)) { valid = false; return 0.0f; }
			Quat q1 = RigMath::Mat3ToQuat(glm::mat3(a.RotationMatrix));
			const Quat q2 = RigMath::Mat3ToQuat(glm::mat3(b.RotationMatrix));
			q1 = Quat(q1[0], -q1[1], -q1[2], -q1[3]);   // inverse of a unit quaternion
			const Quat d = RigMath::QuatMul(q1, q2);
			const float angle = std::fabs(2.0f * SafeAcos(d[0]));
			return angle > kPi ? 2.0f * kPi - angle : angle;
		}
		case DriverVarType::LocationDifference: {
			glm::vec3 loc[2];
			for (int i = 0; i < 2; i++) {
				const DriverTarget& t = var.Targets[i];
				DriverTargetInfo info;
				if (!ctx.Transform || !ctx.Transform(t, info)) { valid = false; return 0.0f; }
				loc[i] = t.Space == DriverSpace::World ? info.WorldLocation : t.Space == DriverSpace::Transform ? info.TransformLocation : glm::vec3(info.LocalSpace[3]);
			}
			return glm::length(loc[0] - loc[1]);
		}
		}
		return 0.0f;
	}

	float Driver::Evaluate(const DriverContext& ctx, bool* validOut) const {
		bool valid = true;
		float result = 0.0f;
		switch (Type) {
		case DriverType::Average:
		case DriverType::Sum: {
			float sum = 0.0f;
			for (const DriverVariable& v : Variables) sum += EvaluateVariable(v, ctx, valid);
			result = (Type == DriverType::Average && !Variables.empty()) ? sum / float(Variables.size()) : sum;
			break;
		}
		case DriverType::Min:
		case DriverType::Max: {
			for (size_t i = 0; i < Variables.size(); i++) {
				const float v = EvaluateVariable(Variables[i], ctx, valid);
				if (i == 0) result = v;
				else if (Type == DriverType::Min ? v < result : v > result) result = v;
			}
			break;
		}
		case DriverType::Scripted: {
			if (Expression.empty()) break;
			if (m_CompiledFrom != Expression || m_CompiledVars != Variables.size()) Compile();
			if (!m_CompiledOk) { valid = false; break; }
			double values[65];
			const size_t n = std::min<size_t>(Variables.size(), 64);
			values[0] = double(ctx.Frame);
			for (size_t i = 0; i < n; i++) values[i + 1] = double(EvaluateVariable(Variables[i], ctx, valid));
			bool ok = true;
			const double r = m_Compiled.Evaluate(values, n + 1, &ok);
			if (!ok) { valid = false; m_Error = "math error"; break; }
			result = float(r);
			break;
		}
		}
		if (validOut) *validOut = valid;
		return result;
	}

	float DrivenProperty::Map(float driverValue) const {
		return Curve.EvaluateDriven(driverValue);
	}

	DriverTargetInfo DriverInfoForBone(const Armature& arm, const Pose& pose, const glm::mat4& objectMatrix, int bone) {
		DriverTargetInfo info;
		const PoseChannel& ch = pose.Channels[bone];
		info.World = objectMatrix * ch.PoseMatrix;
		info.RotationMatrix = ch.PoseMatrix;
		info.TransformSpace = ch.LocalMatrix();
		// Like BKE_pchan_to_mat4: a connected bone's location can't move it, so it's left out
		if (arm.Bones[bone].Connected) info.TransformSpace[3] = glm::vec4(0.0f, 0.0f, 0.0f, 1.0f);
		info.TransformLocation = ch.Location;
		info.WorldLocation = glm::vec3(objectMatrix * glm::vec4(ch.PoseHead, 1.0f));
		RigContext ctx;
		ctx.ObjectMatrix = objectMatrix;
		info.LocalSpace = ch.PoseMatrix;
		ConstraintMath::ConvertSpace(arm, pose, ctx, bone, bone, info.LocalSpace, ConstraintSpace::Pose, ConstraintSpace::Local);
		if (int(ch.Mode) > 0) {
			info.UseEulers = true;
			info.EulerOrder = ch.Mode;
			info.Euler = ch.Euler;
		}
		return info;
	}

	DriverTargetInfo DriverInfoForObject(const ObjectTransform& t, const glm::mat4& world, const glm::mat4& localWithConstraints) {
		DriverTargetInfo info;
		info.World = world;
		info.RotationMatrix = world;
		info.TransformSpace = t.Matrix();
		info.TransformLocation = t.Location;
		info.WorldLocation = glm::vec3(world[3]);
		info.LocalSpace = localWithConstraints;
		if (int(t.Mode) > 0) {
			info.UseEulers = true;
			info.EulerOrder = t.Mode;
			info.Euler = t.Euler;
		}
		return info;
	}

	glm::mat4 ObjectLocalSpace(const ObjectTransform& transform, const glm::mat4& world, const glm::mat4* parentWorld) {
		if (parentWorld) return glm::inverse(*parentWorld) * world;
		glm::mat4 rot = transform.Matrix();
		for (int i = 0; i < 3; i++) {
			const float len = glm::length(glm::vec3(rot[i]));
			if (len != 0.0f) rot[i] /= len;
		}
		rot[3] = glm::vec4(0.0f, 0.0f, 0.0f, 1.0f);
		return glm::inverse(rot) * world;
	}
}
