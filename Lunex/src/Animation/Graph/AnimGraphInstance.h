#pragma once

/**
 * @file AnimGraphInstance.h
 * @brief Runs an animation node graph for one character, the way Unreal runs an Anim Blueprint:
 *
 *  - Update(dt): advances players, state machines (transitions, exit times, triggers, conduits),
 *    blends, montages and sync groups, with the weight of every branch; fires notifies; gathers
 *    root motion and curves.
 *  - Evaluate(): the pose of the frame, pulled from the Output Pose through the node tree.
 *
 * Bind() compiles the graph (a copy: the document can change while it runs). Parameters keep
 * their values across rebinding, and state machines stay in the state of the same name.
 */

#include "AnimNodes.h"

#include <glm/gtc/quaternion.hpp>

#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace Lunex::Anim {

	namespace Runtime { struct Context; class PoseNode; class StateMachineNode; }

	struct GraphMessage {
		Graph::ID Node = 0;     // the node it is about (0: the graph)
		std::string Text;
	};

	// Montage: a clip played over a Slot from code (attacks, emotes, hit reactions)
	struct MontageSettings {
		std::string Slot = "DefaultSlot";
		float Rate = 1.0f;
		float BlendIn = 0.2f;
		float BlendOut = 0.2f;
		float Start = 0.0f;      // seconds
		bool Loop = false;
		// Sections (Unreal's montage sections): "Start@0; Loop@0.8>Loop; End@2.1>" (name@seconds). After
		// a section comes the next one in time; ">Name" jumps to another (itself: it loops), ">" ends
		// the montage there. Scripts jump between them and relink them while it plays
		std::string Sections;
		std::string StartSection;   // plays from this section ("" = from Start)
	};

	enum class RootMotionMode : uint8_t { Off = 0, InPlace, Apply };

	class AnimGraphInstance {
	public:
		AnimGraphInstance();
		~AnimGraphInstance();

		void Bind(std::shared_ptr<const AnimGraphDocument> document);
		const std::shared_ptr<const AnimGraphDocument>& Document() const { return m_Document; }
		// Every clip name the graph and its montages use; slot i of the MotionSource is ClipNames()[i]
		const std::vector<std::string>& ClipNames() const { return m_ClipNames; }
		const std::vector<GraphMessage>& Messages() const { return m_Messages; }

		// ---- parameters
		bool SetFloat(const std::string& name, float value);
		bool SetInt(const std::string& name, int value) { return SetFloat(name, float(value)); }
		bool SetBool(const std::string& name, bool value) { return SetFloat(name, value ? 1.0f : 0.0f); }
		bool SetTrigger(const std::string& name) { return SetFloat(name, 1.0f); }
		bool ResetTrigger(const std::string& name) { return SetFloat(name, 0.0f); }
		bool SetVector(const std::string& name, const glm::vec3& value);
		float Get(const std::string& name) const;
		glm::vec3 GetVector(const std::string& name) const;
		bool HasParameter(const std::string& name) const;
		// By index of Document()->Parameters
		glm::vec3& ValueAt(size_t parameter) { return m_Values[parameter]; }
		const std::vector<glm::vec3>& Values() const { return m_Values; }
		// How many times a trigger was set (it wraps around): the graph takes it back when it uses it
		uint8_t TimesFired(size_t parameter) const { return parameter < m_Fired.size() ? m_Fired[parameter] : 0; }

		// ---- montages
		bool PlayMontage(const std::string& clip, const MontageSettings& settings = {});
		void StopMontage(const std::string& slot = "", float blendOut = -1.0f);   // "" = every slot; < 0: its own blend out
		bool IsMontagePlaying(const std::string& slot = "") const;
		float MontagePosition(const std::string& slot = "") const;                // seconds, -1 if none
		bool JumpToSection(const std::string& section, const std::string& slot = "");
		// What follows `section` ("" = the montage ends after it)
		bool SetNextSection(const std::string& section, const std::string& next, const std::string& slot = "");
		std::string CurrentSection(const std::string& slot = "") const;

		// ---- root motion (the motion of a root bone moves the character instead of the bone)
		void SetRootMotion(RootMotionMode mode, const std::string& bone, bool rotation);
		// This frame's motion of the root bone, in the model's space (meters of the model, yaw radians)
		glm::vec3 RootMotionTranslation() const { return m_RootDeltaModel; }
		float RootMotionYaw() const { return m_RootYaw; }

		// ---- running
		void Update(float dt, const MotionSource& source);
		void Evaluate(const Skeleton& skeleton, const MotionSource& source, std::vector<NodeTRS>& out);
		// World <- model matrix of the character (World space targets of IK / Look At)
		void SetModelToWorld(const glm::mat4& m) { m_ModelToWorld = m; }
		// The ground for Foot Placement and Procedural Legs: a ray from -> to (world), true with the
		// point and normal hit. Without it the feet stay as animated
		using RaycastFn = std::function<bool(const glm::vec3& from, const glm::vec3& to, glm::vec3& hit, glm::vec3& normal)>;
		void SetRaycast(RaycastFn fn) { m_Raycast = std::move(fn); }
		void Reset();

		// ---- what is going on (scripts, inspector, the graph editor)
		struct MachineInfo {
			std::string Name;           // the State Machine node's title
			Graph::ID Node = 0;
			std::string State;          // current state
			Graph::ID StateNode = 0;
			float StateTime = 0.0f;     // seconds in it
			float Normalized = 0.0f;    // of its main clip (loops add up)
			bool InTransition = false;
			Graph::ID TransitionNode = 0;
		};
		std::vector<MachineInfo> Machines() const;
		// Machine by index (in graph order) or by its title
		const std::string& CurrentStateName(int machine = 0) const;
		const std::string& CurrentStateName(const std::string& machine) const;
		bool InTransition(int machine = 0) const;
		float StateTime(int machine = 0) const;
		// Notifies, state events and montage events fired by the last Update
		const std::vector<std::string>& Events() const { return m_Events; }
		// Curves of the playing clips (weighted)
		float GetCurve(const std::string& name) const;
		const std::unordered_map<std::string, float>& Curves() const { return m_Curves; }
		// Weight each node had in the last Update (0 = not used): the editor lights them up
		float NodeWeight(Graph::ID node) const;
		const std::unordered_map<Graph::ID, float>& NodeWeights() const { return m_NodeWeights; }

	private:
		void ResolveSyncGroups(float dt);
		void UpdateMontages(float dt);
		int ClipSlot(const std::string& name);

		std::shared_ptr<const AnimGraphDocument> m_Document;
		std::unique_ptr<Runtime::Context> m_Ctx;
		std::vector<std::string> m_ClipNames;
		std::vector<GraphMessage> m_Messages;
		std::vector<glm::vec3> m_Values;
		std::vector<uint8_t> m_Fired;
		std::vector<std::string> m_Events;
		std::unordered_map<std::string, float> m_Curves;
		std::unordered_map<Graph::ID, float> m_NodeWeights;
		glm::mat4 m_ModelToWorld{ 1.0f };
		RaycastFn m_Raycast;

		RootMotionMode m_RootMode = RootMotionMode::Off;
		std::string m_RootBone;
		bool m_RootRotation = false;
		glm::vec3 m_RootDeltaModel{ 0.0f };
		float m_RootYaw = 0.0f;
	};
}
