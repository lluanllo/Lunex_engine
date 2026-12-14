#pragma once

/**
 * @file Driver.h
 * @brief Blender drivers: a property computed from other values every frame. A driver reads
 * variables (a property, a transform channel of an object or bone, the rotational difference
 * or the distance between two of them), combines them (average, sum, min, max or a scripted
 * expression) and maps the result through its F-curve before writing the property.
 */

#include "Expression.h"
#include "FCurve.h"
#include "Action.h"

#include <glm/glm.hpp>
#include <functional>
#include <string>
#include <vector>

namespace Lunex::Anim {

	enum class DriverType : uint8_t { Average, Sum, Scripted, Min, Max };
	enum class DriverVarType : uint8_t { SingleProperty, TransformChannel, RotationalDifference, LocationDifference };
	enum class TransformChannelType : uint8_t { LocX, LocY, LocZ, RotX, RotY, RotZ, RotW, ScaleX, ScaleY, ScaleZ, ScaleAvg };
	// World: final world transform. Transform: the raw channel values (no constraints, no
	// parent). Local: the result after constraints, relative to the parent and rest pose.
	enum class DriverSpace : uint8_t { World, Transform, Local };

	struct DriverTarget {
		std::string Object;   // empty: the object that owns the driver
		std::string Bone;     // empty: the object itself
		std::string Path;     // SingleProperty: data path on the object, with [n] for arrays
		TransformChannelType Channel = TransformChannelType::LocX;
		DriverSpace Space = DriverSpace::World;
		// 0 auto (the bone's own Euler order, or XYZ), 1-6 Euler orders, 7 quaternion,
		// 8-10 swing and twist around X/Y/Z, like the Transformation constraint
		uint8_t RotationMode = 0;
	};

	struct DriverVariable {
		std::string Name = "var";
		DriverVarType Type = DriverVarType::SingleProperty;
		DriverTarget Targets[2];
	};

	// What a transform target looks like, as the host resolves it
	struct DriverTargetInfo {
		glm::mat4 World{ 1.0f };          // world matrix (bones: object * pose matrix)
		glm::mat4 TransformSpace{ 1.0f }; // raw channel matrix
		glm::mat4 LocalSpace{ 1.0f };     // after constraints, without parent and rest
		glm::mat4 RotationMatrix{ 1.0f }; // what Rotational Difference compares (bones: pose matrix)
		glm::vec3 WorldLocation{ 0.0f };  // bones: head in world space
		glm::vec3 TransformLocation{ 0.0f };
		bool UseEulers = false;           // the target rotates with Euler angles
		RotationMode EulerOrder = RotationMode::XYZ;
		glm::vec3 Euler{ 0.0f };          // its current Euler values
	};

	struct DriverContext {
		float Frame = 0.0f;
		std::function<bool(const DriverTarget&, float&)> Property;
		std::function<bool(const DriverTarget&, DriverTargetInfo&)> Transform;
	};

	class Driver {
	public:
		DriverType Type = DriverType::Scripted;
		std::string Expression;
		std::vector<DriverVariable> Variables;

		// Compiles the expression (done on first evaluation; call again after edits)
		bool Compile() const;
		// The driver's raw value (before its F-curve). `valid` is false when a variable can't
		// be resolved or the expression fails.
		float Evaluate(const DriverContext& ctx, bool* valid = nullptr) const;
		const std::string& Error() const { return m_Error; }

		// One variable's value
		static float EvaluateVariable(const DriverVariable& var, const DriverContext& ctx, bool& valid);

	private:
		mutable Anim::Expression m_Compiled;
		mutable std::string m_CompiledFrom;
		mutable size_t m_CompiledVars = size_t(-1);
		mutable bool m_CompiledOk = false;
		mutable std::string m_Error;
	};

	// A driven property: data path and index, the driver, and the F-curve mapping its value
	struct DrivenProperty {
		std::string DataPath;
		int Index = 0;
		Driver D;
		FCurve Curve;   // no keys and no modifiers: the driver value is used as is
		bool Muted = false;

		float Map(float driverValue) const;
	};

	// Fills a target info for a bone of an evaluated pose (Local uses the pose-to-local
	// conversion constraints use)
	DriverTargetInfo DriverInfoForBone(const Armature& arm, const Pose& pose, const glm::mat4& objectMatrix, int bone);
	DriverTargetInfo DriverInfoForObject(const ObjectTransform& transform, const glm::mat4& world, const glm::mat4& localWithConstraints);

	// Blender's world-to-local conversion for an object: relative to the parent, or for an
	// object without one, with its own rotation taken out (Blender's convention)
	glm::mat4 ObjectLocalSpace(const ObjectTransform& transform, const glm::mat4& world, const glm::mat4* parentWorld);
}
