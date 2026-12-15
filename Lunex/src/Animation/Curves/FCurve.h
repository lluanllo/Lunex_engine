#pragma once

/**
 * @file FCurve.h
 * @brief An animation curve that evaluates exactly like a Blender F-Curve: keyframes with Bezier
 * handles (free, aligned, vector, auto, auto clamped), Blender's automatic handle placement
 * including "continuous acceleration" smoothing, every interpolation and easing of the Graph
 * Editor (constant, linear, Bezier, sine, quad, cubic, quart, quint, expo, circ, back, bounce,
 * elastic), constant and linear extrapolation and the F-Curve modifier stack (generator,
 * built-in function, envelope, cycles, noise, limits, stepped) with frame ranges, blending and
 * influence.
 *
 * Time is in frames, like in Blender. The math follows Blender's fcurve.cc, curve.cc,
 * fmodifier.cc and BLI_easing so that curves imported from Blender sample to the same values;
 * it is checked against values Blender itself evaluates.
 */

#include <glm/glm.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace Lunex::Anim {

	enum class Interpolation : uint8_t {
		Constant, Linear, Bezier,
		Sine, Quad, Cubic, Quart, Quint, Expo, Circ,
		Back, Bounce, Elastic
	};

	// Which side of an easing interpolation has the effect; Auto is each type's usual side
	enum class Easing : uint8_t { Auto, In, Out, InOut };

	enum class HandleType : uint8_t { Free, Aligned, Vector, Auto, AutoClamped };

	enum class Extrapolation : uint8_t { Constant, Linear };

	// How automatic handles are placed: None is Blender's classic local rule, ContinuousAcceleration
	// solves the whole run of auto keys for a curve with no jumps in acceleration (Blender's default)
	enum class AutoSmoothing : uint8_t { None, ContinuousAcceleration };

	// What a key is for (Blender's keyframe types): only changes how editors draw it
	enum class KeyType : uint8_t { Keyframe, Breakdown, MovingHold, Extreme, Jitter, Generated };

	// Editor selection of a key and its handles (not saved)
	namespace KeySelect { enum : uint8_t { Key = 1, Left = 2, Right = 4, All = 7 }; }

	struct Keyframe {
		glm::vec2 HandleLeft{ 0.0f };
		glm::vec2 Co{ 0.0f };       // x = frame, y = value
		glm::vec2 HandleRight{ 0.0f };

		Interpolation Interp = Interpolation::Bezier;   // of the segment that starts at this key
		Easing Ease = Easing::Auto;
		HandleType LeftType = HandleType::AutoClamped;
		HandleType RightType = HandleType::AutoClamped;

		float Back = 1.70158f;     // overshoot of Back easing
		float Amplitude = 0.0f;    // Elastic: 0 uses the change of the segment
		float Period = 0.0f;       // Elastic: 0 uses 30% of the segment

		// Set by handle calculation: auto handles held flat (extremes of auto clamped keys and
		// the ends of a curve with constant extrapolation), which smoothing leaves alone
		bool AutoLocked = false;

		KeyType Type = KeyType::Keyframe;
		uint8_t Select = 0;        // KeySelect flags, editor only

		bool IsAuto() const {
			return (LeftType == HandleType::Auto || LeftType == HandleType::AutoClamped) &&
				(RightType == HandleType::Auto || RightType == HandleType::AutoClamped);
		}
	};

	enum class FModifierType : uint8_t { Generator, Function, Envelope, Cycles, Noise, Limits, Stepped };

	enum class CycleMode : uint8_t { None, Repeat, RepeatOffset, Mirror };
	enum class FunctionType : uint8_t { Sin, Cos, Tan, Sqrt, Ln, Sinc };
	enum class NoiseBlend : uint8_t { Replace, Add, Subtract, Multiply };

	struct EnvelopePoint {
		float Frame = 0.0f;
		float Min = -1.0f, Max = 1.0f;
	};

	struct FModifier {
		FModifierType Type = FModifierType::Generator;
		bool Muted = false;

		// Frame range: outside it the modifier does nothing; blend in/out ramps its influence
		bool UseRange = false;
		float FrameStart = 0.0f, FrameEnd = 0.0f;
		float BlendIn = 0.0f, BlendOut = 0.0f;

		bool UseInfluence = false;
		float Influence = 1.0f;

		// Generator: polynomial (coefficients from x^0 up) or factorised ((a*x + b) pairs)
		bool Additive = false;
		bool Factorised = false;
		int PolyOrder = 1;
		std::vector<float> Coefficients{ 0.0f, 1.0f };

		// Built-in function: Amplitude * fn(PhaseMultiplier * x + PhaseOffset) + ValueOffset
		FunctionType Function = FunctionType::Sin;
		float Amplitude = 1.0f, PhaseMultiplier = 1.0f, PhaseOffset = 0.0f, ValueOffset = 0.0f;

		// Envelope: maps [Reference + DefaultMin, Reference + DefaultMax] to the points' range
		float Reference = 0.0f, DefaultMin = -1.0f, DefaultMax = 1.0f;
		std::vector<EnvelopePoint> Envelope;

		// Cycles: repeat the keyed range before and after it (0 cycles = forever)
		CycleMode Before = CycleMode::Repeat, After = CycleMode::Repeat;
		int CyclesBefore = 0, CyclesAfter = 0;

		// Noise
		NoiseBlend Blend = NoiseBlend::Replace;
		float Scale = 1.0f, Strength = 1.0f, Phase = 1.0f, Offset = 0.0f;
		int Depth = 0;
		float Lacunarity = 2.0f, Roughness = 0.5f;

		// Limits
		bool UseMinX = false, UseMaxX = false, UseMinY = false, UseMaxY = false;
		float MinX = 0.0f, MaxX = 0.0f, MinY = 0.0f, MaxY = 0.0f;

		// Stepped: hold the value for StepSize frames, counted from StepOffset
		float StepSize = 2.0f, StepOffset = 0.0f;
		bool UseStepStart = false, UseStepEnd = false;
		float StepStart = 0.0f, StepEnd = 0.0f;
	};

	class FCurve {
	public:
		// What the curve animates, e.g. "pose.bones[\"Arm\"].rotation_quaternion" index 2
		std::string DataPath;
		int ArrayIndex = 0;
		std::string Group;

		std::vector<Keyframe> Keys;      // sorted by frame
		std::vector<FModifier> Modifiers;

		Extrapolation Extrap = Extrapolation::Constant;
		AutoSmoothing Smoothing = AutoSmoothing::ContinuousAcceleration;
		bool Muted = false;
		bool ModifiersOff = false;
		bool DiscreteValues = false;    // booleans and enums: never interpolated
		bool IntegerValues = false;     // rounded after evaluation

		// Value at a frame, keys and modifiers included
		float Evaluate(float frame) const;
		// Evaluates a driver's curve: x is the driver value; without keys it passes through
		float EvaluateDriven(float driverValue) const;

		// Value of the keys alone (no modifiers)
		float EvaluateKeys(float frame) const;

		// Sorts the keys and places automatic and vector handles, the way Blender does after
		// any edit. Call after changing keys.
		void RecalculateHandles();

		// Inserts or replaces a key, keeping the order; returns its index
		int InsertKey(float frame, float value, Interpolation interp = Interpolation::Bezier,
			HandleType handles = HandleType::AutoClamped);

		void SortKeys();

		// Frame range of the keys (both 0 when there are none)
		glm::vec2 KeyRange() const;

		// True when the first modifier is an endless Cycles one, which also makes auto handles
		// wrap around so the loop is smooth
		bool IsCyclic() const;

		// Index of the first key at or after the frame; `exact` when a key is within 1e-4
		static int FindKey(const std::vector<Keyframe>& keys, float frame, bool& exact);

	private:
		float EvaluateImpl(float frame, float noKeysValue) const;
	};

	// Easing functions exactly as Blender's BLI_easing (time in [0, duration])
	namespace Ease {
		float Evaluate(Interpolation interp, Easing easing, float time, float begin, float change,
			float duration, float back, float amplitude, float period);
	}

	// Moves the two inner control points of a Bezier segment so the curve can't loop back in time
	void CorrectBezierSegment(const glm::vec2& v1, glm::vec2& v2, glm::vec2& v3, const glm::vec2& v4);

	// Value of a time-monotonic 2D Bezier segment at x
	float SolveBezierSegment(float x, const glm::vec2& v1, const glm::vec2& v2, const glm::vec2& v3,
		const glm::vec2& v4, bool& ok);
}
