#pragma once

/**
 * @file AnimGraph.h
 * @brief What animation graphs share: parameters, blend spaces, blend curves, the MotionSource
 * that gives them clips, and the first (layered) format of .luanimgraph files.
 *
 * Graphs are node graphs now (AnimNodes.h) run by AnimGraphInstance (AnimGraphInstance.h).
 * The layered `AnimGraph` below is only read from old files and converted to nodes
 * (Anim::ConvertLegacy): each layer becomes a state machine node.
 */

#include "Animation/Curves/Expression.h"
#include "Animation/Curves/FCurve.h"
#include "Resources/Animation/Animation.h"

#include <glm/glm.hpp>

#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace Lunex::Anim {

	enum class ParamType : uint8_t { Float, Int, Bool, Trigger, Vector };

	struct GraphParameter {
		std::string Name;
		ParamType Type = ParamType::Float;
		float Default = 0.0f;
		glm::vec3 DefaultVector{ 0.0f };      // Vector parameters
	};
	const char* ParamTypeName(ParamType type);

	enum class MotionType : uint8_t { Clip, BlendSpace1D, BlendSpace2D, BindPose };

	struct MotionSample {
		std::string Clip;
		glm::vec2 Position{ 0.0f };
		float Speed = 1.0f;
	};

	struct Motion {
		MotionType Type = MotionType::Clip;
		std::string Clip;                     // Clip: a model clip name or an asset path
		std::vector<MotionSample> Samples;    // blend spaces
		std::string ParamX, ParamY;           // blend space axes
		bool Loop = true;
	};

	// An event at a point of a state's motion (footsteps, sounds, hit frames)
	struct Notify {
		std::string Name;
		float Time = 0.0f;    // normalized, 0..1 of a loop
	};

	struct GraphState {
		std::string Name = "State";
		Motion M;
		float Speed = 1.0f;
		std::string SpeedParam;               // multiplies Speed when set
		std::vector<Notify> Notifies;
		glm::vec2 EditorPosition{ 0.0f };
	};

	enum class BlendCurve : uint8_t { Linear, SmoothStep, EaseIn, EaseOut, EaseInOut, Custom };

	struct Transition {
		int From = -1;                        // -1: from any state
		int To = 0;
		// Expression over the parameters (triggers read 1 while set) and state_time,
		// normalized_time and remaining of the current state. Empty: true.
		std::string Condition;
		bool HasExitTime = false;
		float ExitTime = 1.0f;                // normalized; below 1 it is tested every loop
		float Duration = 0.2f;                // seconds of crossfade
		BlendCurve Curve = BlendCurve::SmoothStep;
		FCurve CustomCurve;                   // Custom: weight over 0..1 of the blend
		bool CanInterrupt = true;             // another transition may cut this one short
		bool ToSelf = false;                  // any-state transitions: also when already in To
	};

	struct GraphLayer {
		std::string Name = "Base";
		std::vector<GraphState> States;
		std::vector<Transition> Transitions;
		int Entry = 0;
		float Weight = 1.0f;
		std::string WeightParam;              // multiplies Weight when set
		std::string MaskBone;                 // only this node and its children (empty: all)
		bool Additive = false;                // adds its difference from the bind pose
	};

	struct AnimGraph {
		std::vector<GraphParameter> Parameters;
		std::vector<GraphLayer> Layers;

		int FindParameter(const std::string& name) const;
	};

	// Weights of blend space samples at a point (sum 1; exact at the samples)
	void BlendSpaceWeights(const Motion& motion, glm::vec2 point, std::vector<float>& weights);
	void BlendSpaceWeights(const std::vector<MotionSample>& samples, bool twoD, glm::vec2 point, std::vector<float>& weights);
	float ApplyBlendCurve(const Transition& t, float x);
	float ApplyBlendCurve(BlendCurve curve, const FCurve* custom, float x);

	// What a running graph needs from the outside: the named clips (slot i = the i-th name the
	// instance asked for)
	class MotionSource {
	public:
		virtual ~MotionSource() = default;
		virtual float Duration(int slot) const = 0;   // seconds, 0 if unknown
		virtual void Sample(int slot, float seconds, bool loop, std::vector<NodeTRS>& out) const = 0;
		virtual void BindPose(std::vector<NodeTRS>& out) const = 0;
		// One node of a clip (root motion). The default samples the whole pose.
		virtual bool SampleNode(int slot, float seconds, bool loop, int node, NodeTRS& out) const {
			Sample(slot, seconds, loop, m_NodeScratch);
			if (node < 0 || node >= int(m_NodeScratch.size())) return false;
			out = m_NodeScratch[node];
			return true;
		}
		// Float curves of a clip at a time (Blender custom properties of an action: ["name"])
		virtual void SampleCurves(int slot, float seconds, bool loop, const std::function<void(const std::string&, float)>& sink) const {}
	private:
		mutable std::vector<NodeTRS> m_NodeScratch;
	};
}
