#pragma once

/**
 * @file Action.h
 * @brief Blender-style actions: a set of F-curves, each bound to a property through its data
 * path ("pose.bones[\"Arm\"].rotation_quaternion", index 2), and what they animate on a rig:
 * the pose channels, the object transform and custom properties.
 */

#include "FCurve.h"
#include "Animation/Rig/Pose.h"

#include <glm/glm.hpp>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace Lunex::Anim {

	enum class AnimProperty : uint8_t {
		Invalid,
		Location, RotationQuaternion, RotationEuler, RotationAxisAngle, Scale,
		BBoneCurveInX, BBoneCurveInZ, BBoneCurveOutX, BBoneCurveOutZ,
		BBoneRollIn, BBoneRollOut, BBoneEaseIn, BBoneEaseOut, BBoneScaleIn, BBoneScaleOut,
		Custom
	};

	// A parsed data path. Bone paths start with pose.bones["Name"]; anything else is on the
	// object. A trailing [n] (as in driver variable paths) sets Index.
	struct PropertyPath {
		std::string BoneName;      // empty: object level
		AnimProperty Prop = AnimProperty::Invalid;
		std::string CustomName;    // for ["name"]
		int Index = -1;            // from a trailing [n]; -1 when the path has none

		bool IsBone() const { return !BoneName.empty(); }
		bool Valid() const { return Prop != AnimProperty::Invalid; }
		static PropertyPath Parse(const std::string& path);
		static std::string Quote(const std::string& name);   // "name" with Blender's escaping
	};

	struct ObjectTransform {
		glm::vec3 Location{ 0.0f };
		Quat Rotation{ 1.0f, 0.0f, 0.0f, 0.0f };
		glm::vec3 Euler{ 0.0f };
		glm::vec3 AxisAngleAxis{ 0.0f, 1.0f, 0.0f };
		float AxisAngle = 0.0f;
		glm::vec3 Scale{ 1.0f };
		RotationMode Mode = RotationMode::XYZ;

		glm::mat4 Matrix() const;   // loc * rot * scale
	};

	// The animatable state of an armature object: pose channels, object transform and custom
	// properties. Actions write into it and drivers read from it.
	struct AnimState {
		const Armature* Arm = nullptr;
		Pose* PoseData = nullptr;
		ObjectTransform* Object = nullptr;
		std::unordered_map<std::string, float>* Properties = nullptr;   // keyed by CustomKey()

		// The float a path and index point at, or null when it doesn't exist. `bone` is the
		// resolved bone index of the path (-1 for object level) to skip the name lookup.
		float* Resolve(const PropertyPath& path, int index, int bone) const;
		float* Resolve(const PropertyPath& path, int index) const;
		static std::string CustomKey(const std::string& bone, const std::string& name);
	};

	class Action {
	public:
		std::string Name;
		std::vector<FCurve> Curves;
		bool ManualFrameRange = false;
		glm::vec2 FrameRange{ 0.0f };
		bool Cyclic = false;

		// The keyed range, or the manual one
		glm::vec2 Range() const;

		// Evaluates every curve at `frame` and writes it into the state; with `influence` < 1
		// the result is mixed with what's there (Blender's Replace blending, per component)
		void Apply(const AnimState& state, float frame, float influence = 1.0f) const;

		// Raw evaluation for other kinds of targets: calls `sink` with each unmuted curve's value
		void Evaluate(float frame, const std::function<void(const FCurve&, float)>& sink) const;

		FCurve* Find(const std::string& dataPath, int index);
		FCurve& FindOrAdd(const std::string& dataPath, int index, const std::string& group = {});

		// Call after adding or renaming curves
		void InvalidateBindings() const { m_BoundArmature = nullptr; m_Paths.clear(); }

	private:
		void Bind(const Armature* arm) const;
		mutable const Armature* m_BoundArmature = nullptr;
		mutable std::vector<PropertyPath> m_Paths;
		mutable std::vector<int> m_Bones;
		mutable size_t m_BoundCount = 0;
	};
}
