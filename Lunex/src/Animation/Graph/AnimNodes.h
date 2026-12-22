#pragma once

/**
 * @file AnimNodes.h
 * @brief The nodes of animation graphs (Unreal's Anim Graph, Hazel's animation graph): poses flow
 * from players through blends, layers, slots and bone controllers into the Output Pose.
 *
 * A graph is a Graph::NodeGraph edited with the same canvas as the shading and geometry nodes.
 * Two node types own a graph of their own, opened with Tab / double-click:
 *  - State Machine: states, conduits, an Entry and Any State, wired through Transition nodes
 *    (state Out -> Transition -> state In); a transition's Condition is a Bool pin fed by value
 *    nodes of the state machine graph, and/or an expression.
 *  - State: a pose graph with its own Output Pose.
 *
 * Value nodes (parameters, math, compare, logic, state info, curves) feed Float / Bool / Vector
 * pins anywhere. Parameters belong to the document; game code sets them.
 */

#include "AnimGraph.h"
#include "Graph/NodeGraph.h"

#include <memory>
#include <string>
#include <vector>

namespace Lunex::Anim {

	namespace Nodes {
		// Pose
		inline constexpr const char* Output = "Anim.Output";
		inline constexpr const char* Clip = "Anim.Clip";
		inline constexpr const char* BlendSpace1D = "Anim.BlendSpace1D";
		inline constexpr const char* BlendSpace2D = "Anim.BlendSpace2D";
		inline constexpr const char* BindPose = "Anim.BindPose";
		inline constexpr const char* EvaluateClip = "Anim.EvaluateClip";
		inline constexpr const char* StateMachine = "Anim.StateMachine";
		inline constexpr const char* SavePose = "Anim.SavePose";
		inline constexpr const char* UsePose = "Anim.UsePose";
		inline constexpr const char* Slot = "Anim.Slot";
		inline constexpr const char* RandomPlayer = "Anim.RandomPlayer";
		// Blends
		inline constexpr const char* Blend = "Anim.Blend";
		inline constexpr const char* BlendBool = "Anim.BlendBool";
		inline constexpr const char* BlendInt = "Anim.BlendInt";
		inline constexpr const char* LayeredBlend = "Anim.LayeredBlend";
		inline constexpr const char* ApplyAdditive = "Anim.ApplyAdditive";
		inline constexpr const char* Inertialize = "Anim.Inertialize";
		inline constexpr const char* Mirror = "Anim.Mirror";
		inline constexpr const char* AimOffset = "Anim.AimOffset";
		// Bones
		inline constexpr const char* TwoBoneIK = "Anim.TwoBoneIK";
		inline constexpr const char* LookAt = "Anim.LookAt";
		inline constexpr const char* TransformBone = "Anim.TransformBone";
		inline constexpr const char* CopyBone = "Anim.CopyBone";
		inline constexpr const char* Fabrik = "Anim.FABRIK";
		inline constexpr const char* SpringBone = "Anim.SpringBone";
		// Procedural
		inline constexpr const char* WiggleBone = "Anim.WiggleBone";
		inline constexpr const char* OscillateBone = "Anim.OscillateBone";
		inline constexpr const char* JiggleChain = "Anim.JiggleChain";
		inline constexpr const char* Lean = "Anim.Lean";
		inline constexpr const char* FootPlacement = "Anim.FootPlacement";
		inline constexpr const char* ProceduralLegs = "Anim.ProceduralLegs";
		// State machine graphs
		inline constexpr const char* Entry = "Anim.SM.Entry";
		inline constexpr const char* State = "Anim.SM.State";
		inline constexpr const char* Conduit = "Anim.SM.Conduit";
		inline constexpr const char* AnyState = "Anim.SM.AnyState";
		inline constexpr const char* Transition = "Anim.SM.Transition";
		// Values
		inline constexpr const char* Parameter = "Anim.Parameter";
		inline constexpr const char* Float = "Anim.Float";
		inline constexpr const char* Bool = "Anim.Bool";
		inline constexpr const char* Vector = "Anim.Vector";
		inline constexpr const char* Math = "Anim.Math";
		inline constexpr const char* Compare = "Anim.Compare";
		inline constexpr const char* Logic = "Anim.Logic";
		inline constexpr const char* Clamp = "Anim.Clamp";
		inline constexpr const char* MapRange = "Anim.MapRange";
		inline constexpr const char* Select = "Anim.Select";
		inline constexpr const char* Expression = "Anim.Expression";
		inline constexpr const char* StateInfo = "Anim.StateInfo";
		inline constexpr const char* Curve = "Anim.Curve";
		inline constexpr const char* Time = "Anim.Time";
		inline constexpr const char* Oscillator = "Anim.Oscillator";
		inline constexpr const char* Noise = "Anim.Noise";
		inline constexpr const char* Smooth = "Anim.Smooth";
		inline constexpr const char* SpringValue = "Anim.SpringValue";
		inline constexpr const char* Random = "Anim.Random";
		inline constexpr const char* Motion = "Anim.Motion";
	}

	// Where a node type may be added
	enum class AnimGraphKind : uint8_t { Pose, StateMachine };
	bool IsStateMachineNode(const std::string& type);   // only inside a state machine
	bool IsPoseNode(const std::string& type);           // only inside pose graphs
	bool IsValueNode(const std::string& type);          // anywhere

	const Graph::NodeRegistry& AnimNodeRegistry();

	// A .luanimgraph: the parameters game code sets and the root pose graph
	struct AnimGraphDocument {
		std::vector<GraphParameter> Parameters;
		std::shared_ptr<Graph::NodeGraph> Root;

		AnimGraphDocument();
		AnimGraphDocument(const AnimGraphDocument& other);              // deep copy of the graph
		AnimGraphDocument& operator=(const AnimGraphDocument& other);
		int FindParameter(const std::string& name) const;
	};

	// ---- Properties of nodes stored as text (Node::Properties) ----
	// Notifies: "footstep_l@0.25;footstep_r@0.75" (normalized time of a loop)
	std::vector<Notify> ParseNotifies(const std::string& text);
	std::string FormatNotifies(const std::vector<Notify>& notifies);
	// Blend space samples: "walk|0|0|1;run|1|0|1" (clip | x | y | speed)
	std::vector<MotionSample> ParseSamples(const std::string& text);
	std::string FormatSamples(const std::vector<MotionSample>& samples);
	// Bone lists: "mixamorig:Spine1, mixamorig:Neck"
	std::vector<std::string> ParseNames(const std::string& text);
	// Custom blend curves: "0,0;0.5,0.8;1,1" (linear between points)
	std::string FormatCurvePoints(const FCurve& curve);
	void ParseCurvePoints(const std::string& text, FCurve& curve);

	BlendCurve BlendCurveFromName(const std::string& name);
	const char* BlendCurveName(BlendCurve curve);

	// ---- Building graphs ----
	// The layered graphs of the first .luanimgraph files as nodes: one state machine per layer,
	// layered with Blend / Layered Blend / Apply Additive the way the layers were
	AnimGraphDocument ConvertLegacy(const AnimGraph& legacy);
	// A starting graph: one state per clip, an Int parameter "clip" that picks it
	AnimGraphDocument FromClips(const std::vector<std::string>& clips);
	// An empty graph: Output Pose fed by a state machine with an Entry
	AnimGraphDocument NewDocument();
}
