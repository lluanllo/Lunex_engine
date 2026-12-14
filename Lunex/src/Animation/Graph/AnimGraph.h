#pragma once

/**
 * @file AnimGraph.h
 * @brief Animation graphs in the spirit of Unreal's Anim Blueprints: parameters that game code
 * sets, layers of state machines whose transitions test those parameters (with expressions,
 * exit times and blend curves), blend spaces, bone masks, additive layers and notifies.
 *
 * The graph is data; AnimGraphInstance runs it for one character. Clips are named (a model
 * clip name or an asset path) and reached through a MotionSource, so the graph knows nothing
 * of models or files.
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

	enum class ParamType : uint8_t { Float, Int, Bool, Trigger };

	struct GraphParameter {
		std::string Name;
		ParamType Type = ParamType::Float;
		float Default = 0.0f;
	};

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
	float ApplyBlendCurve(const Transition& t, float x);

	// What the instance needs from the outside: the named clips
	class MotionSource {
	public:
		virtual ~MotionSource() = default;
		virtual float Duration(int slot) const = 0;   // seconds, 0 if unknown
		virtual void Sample(int slot, float seconds, bool loop, std::vector<NodeTRS>& out) const = 0;
		virtual void BindPose(std::vector<NodeTRS>& out) const = 0;
	};

	class AnimGraphInstance {
	public:
		void Bind(std::shared_ptr<const AnimGraph> graph);
		const std::shared_ptr<const AnimGraph>& Graph() const { return m_Graph; }
		// Every clip name the graph uses; slot i of the MotionSource is ClipNames()[i]
		const std::vector<std::string>& ClipNames() const { return m_ClipNames; }
		const std::vector<std::string>& Errors() const { return m_Errors; }

		// ---- parameters
		bool SetFloat(const std::string& name, float value);
		bool SetInt(const std::string& name, int value) { return SetFloat(name, float(value)); }
		bool SetBool(const std::string& name, bool value) { return SetFloat(name, value ? 1.0f : 0.0f); }
		bool SetTrigger(const std::string& name) { return SetFloat(name, 1.0f); }
		bool ResetTrigger(const std::string& name) { return SetFloat(name, 0.0f); }
		float Get(const std::string& name) const;
		std::vector<float>& Values() { return m_Values; }

		// ---- running
		// Advances the state machines: transitions, times and notifies
		void Update(float dt, const MotionSource& source);
		// The pose of this frame (layers blended)
		void Evaluate(const Skeleton& skeleton, const MotionSource& source, std::vector<NodeTRS>& out);

		// ---- state
		struct LayerRuntime {
			int Current = 0;
			float Phase = 0.0f;           // normalized time (loops add up past 1)
			float Seconds = 0.0f;         // since the state was entered
			int Previous = -1;            // state fading out, -2: a frozen pose
			float PreviousPhase = 0.0f;
			int Transition = -1;          // index of the running transition
			float Elapsed = 0.0f;
			std::vector<NodeTRS> Frozen;  // the blended pose when a transition was cut
			std::vector<NodeTRS> Last;    // this layer's pose last frame
		};
		const std::vector<LayerRuntime>& Layers() const { return m_Layers; }
		const std::string& CurrentStateName(int layer = 0) const;
		bool InTransition(int layer = 0) const { return layer < int(m_Layers.size()) && m_Layers[layer].Transition >= 0; }
		// Notifies fired by the last Update
		const std::vector<std::string>& Events() const { return m_Events; }
		void Reset();

	private:
		struct CompiledMotion { std::vector<int> Slots; int X = -1, Y = -1; };
		struct CompiledTransition { Expression Condition; std::vector<int> Triggers; bool Always = true; };

		float MotionDuration(int layer, int state, const MotionSource& source) const;
		void SampleState(int layer, int state, float phase, const MotionSource& source, std::vector<NodeTRS>& out);
		bool TransitionReady(int layer, const Transition& t, int index, float prevPhase) const;
		void Start(int layer, int transition);

		std::shared_ptr<const AnimGraph> m_Graph;
		std::vector<std::string> m_ClipNames;
		std::vector<std::string> m_Errors;
		std::vector<float> m_Values;
		std::vector<std::vector<CompiledMotion>> m_Motions;            // [layer][state]
		std::vector<std::vector<CompiledTransition>> m_Transitions;    // [layer][transition]
		std::vector<std::vector<int>> m_StateSpeed;                    // [layer][state] -> parameter
		std::vector<int> m_LayerWeight;                                // -> parameter
		std::vector<LayerRuntime> m_Layers;
		std::vector<std::string> m_Events;
		std::vector<NodeTRS> m_Scratch, m_Scratch2, m_LayerPose, m_Bind;
		std::vector<float> m_Weights;
		mutable std::vector<double> m_ExprValues;
		std::vector<std::vector<bool>> m_Masks;                        // [layer][node]
		const Skeleton* m_MaskSkeleton = nullptr;
	};
}
