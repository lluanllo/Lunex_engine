#pragma once

/**
 * @file RigInstance.h
 * @brief An armature in the world with everything that moves it: the pose, the object
 * transform, custom properties, bone constraints and drivers. Evaluate() runs a frame the
 * way Blender's dependency graph does: the action writes the channels, object drivers run,
 * then each bone runs its drivers right before it's evaluated (after every bone they read),
 * then its parenting and constraints.
 */

#include "Armature.h"
#include "Constraints.h"
#include "Pose.h"
#include "Animation/Curves/Action.h"
#include "Animation/Curves/Driver.h"

#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace Lunex::Anim {

	class RigInstance {
	public:
		std::shared_ptr<const Armature> Arm;
		Pose PoseData;
		ObjectTransform Object;
		glm::mat4 ParentMatrix{ 1.0f };   // world matrix of what the object hangs from
		bool HasParent = false;
		std::unordered_map<std::string, float> Properties;
		std::vector<BoneConstraints> Constraints;   // one entry per bone
		std::vector<DrivenProperty> Drivers;

		// Other objects drivers and constraints can point at (by name)
		std::function<bool(const std::string& object, const std::string& bone, DriverTargetInfo&)> ExternalTransform;
		std::function<bool(const std::string& object, const std::string& path, float&)> ExternalProperty;
		std::function<bool(const ConstraintTarget&, glm::mat4&)> ExternalConstraintTarget;

		void SetArmature(std::shared_ptr<const Armature> arm);

		// Call after drivers or constraints change (Evaluate does it when counts change)
		void Prepare();

		// Applies `action` at `frame` (if any), runs drivers and evaluates the pose
		void Evaluate(float frame, const Action* action = nullptr);

		glm::mat4 WorldMatrix() const { return ParentMatrix * Object.Matrix(); }
		AnimState State() { return { Arm.get(), &PoseData, &Object, &Properties }; }

		// Custom properties ("prop" on the object or on a bone), created on first set
		void SetProperty(const std::string& bone, const std::string& name, float value) { Properties[AnimState::CustomKey(bone, name)] = value; }

		// A driver's raw value against the current state (for the editor's driver display)
		float DriverValue(size_t index, bool* valid = nullptr);

		// Driver problems found while preparing or evaluating
		const std::vector<std::string>& DriverErrors() const { return m_DriverErrors; }

	private:
		void RunDriver(size_t index, float frame);
		bool ResolveTransform(const DriverTarget& t, DriverTargetInfo& out);
		bool ResolveProperty(const DriverTarget& t, float& out);

		struct DriverBinding {
			PropertyPath Path;
			int Bone = -1;   // destination bone, -1 for the object
		};
		std::vector<DriverBinding> m_Bindings;
		std::vector<std::vector<int>> m_DriversOfBone;
		std::vector<int> m_ObjectDrivers;
		RigEvaluator m_Evaluator;
		size_t m_PreparedDrivers = size_t(-1);
		size_t m_PreparedConstraints = size_t(-1);
		const Armature* m_PreparedArm = nullptr;
		std::vector<std::string> m_DriverErrors;
		float m_Frame = 0.0f;
	};
}
