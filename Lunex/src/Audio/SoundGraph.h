#pragma once

/**
 * @file SoundGraph.h
 * @brief What a sound does, made with nodes: which clips play, in what order, over each other or by distance,
 * and values (game parameters, distance, chance, time) that move volume, pitch and muffling while they sound.
 *
 * The graph lives in a .luaudio asset, so everything that plays one plays its graph. It is compiled into a flat
 * program (Compile), and each time the sound plays a Run goes through it and says which clips start and when
 * (Parts). There is no audio device here: AudioEngine gives the clock and plays the parts.
 */

#include "AudioSlice.h"
#include "Graph/NodeGraph.h"
#include "Graph/RampCurve.h"

#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace Lunex::Sound {

	inline constexpr const char* OutputType = "Sound.Output";
	inline constexpr const char* ClipType = "Sound.Clip";
	const Graph::NodeRegistry& Registry();
	// A new graph: only its output
	std::shared_ptr<Graph::NodeGraph> CreateGraph();
	// Graphs to start from
	struct Template { const char* Name; const char* Help; std::shared_ptr<Graph::NodeGraph> (*Make)(); };
	const std::vector<Template>& Templates();

	// What the graph asks about the game while it plays
	struct Listening {
		std::function<float(const std::string&)> Parameter;
		std::function<std::string(const std::string&)> Switch;
		std::function<double(const std::string&)> Length;   // seconds of a clip, 0 = it cannot be played
		float Distance = 0.0f;                              // metres to the listener
	};

	// A number that is worked out while the sound plays
	struct Value {
		enum class Kind { Constant, Parameter, Distance, Time, Random, Wave, Math, MapRange, Curve };
		Kind What = Kind::Constant;
		float Number = 0.0f;                                // Constant
		std::string Name;                                   // Parameter
		int Option = 0;                                     // operation, shape or interpolation
		int In[5] = { -1, -1, -1, -1, -1 };                 // other values
		std::vector<Graph::CurvePoint> Points;              // Curve
	};

	struct Op {
		enum class Kind { Clip, Random, Switch, Chance, OnlyIf, After, Repeat, Delay, Mix, Blend, Adjust, Vary, Fade };
		Kind What = Kind::Clip;
		Graph::ID Node = 0;
		std::vector<int> Sounds;                            // -1: nothing connected there
		std::vector<int> Values;                            // the numbers of the node, by kind
		std::vector<std::string> Cases;                     // Switch
		std::string Text;                                   // file of the Clip, group of the Switch
		int Option = 0;                                     // order of the Random
		bool Loop = false;
		AudioSlice Slice;                                   // of the file of the Clip
	};

	struct Program {
		std::vector<Value> Values;
		std::vector<Op> Ops;
		int Root = -1;
		std::vector<std::string> Files, Parameters, Switches;           // what it uses, once each
		std::vector<std::pair<Graph::ID, std::string>> Problems;        // what will not be heard, by node
		std::vector<Graph::ID> Used;                                    // the nodes that reach the output
		// The turn of the nodes that remember it from one time to the next (no repeats, in order)
		struct Turn { int Last = -1; std::vector<int> Bag; };
		std::vector<Turn> Turns;
		// Only its numbers are different: it can take the place of the other one while it sounds
		bool SameShape(const Program& other) const;
	};
	std::shared_ptr<Program> Compile(const Graph::NodeGraph& graph);

	// Something a node does to the clips under it
	struct Change {
		int Op = 0;
		int Index = 0;                                      // Blend: which layer
		uint32_t Seed = 0;
		double Start = 0.0;
	};

	struct Heard { float Volume = 1.0f, Pitch = 1.0f, LowPass = 20000.0f; };

	// A clip that sounds, or is about to
	struct Part {
		uint32_t ID = 0;
		int Op = 0;
		Graph::ID Node = 0;
		std::string File;
		AudioSlice Slice;
		bool Loop = false;
		double Start = 0.0, End = 0.0;                      // End is corrected by who plays it (the pitch can move)
		std::vector<Change> Changes;
		uint64_t Voice = 0;                                 // of who plays it
		bool Begun = false;
	};

	class Run {
	public:
		Run(std::shared_ptr<Program> program, uint32_t seed);

		// Decides everything that begins before `now + ahead`. The parts that ended go away
		void Step(double now, const Listening& in, double ahead = 0.12);
		std::vector<Part>& Parts() { return m_Parts; }
		const std::vector<Part>& Parts() const { return m_Parts; }
		bool Done() const { return m_Done; }
		// How a part is heard now, from its own values and those of the nodes above it
		Heard Evaluate(const Part& part, double now, const Listening& in) const;
		// The nodes that are heard now, or that wait for their turn (for the editor)
		std::vector<Graph::ID> Active(double now, const Listening& in) const;
		// Another version of the same graph, when only numbers changed
		bool Replace(const std::shared_ptr<Program>& program);
		const Program& GetProgram() const { return *m_Program; }

	private:
		struct Frame {
			int Op = -1;
			double Start = 0.0, End = 0.0;
			bool Begun = false, Open = true;                // Open: something of it is not decided yet
			int At = 0;                                     // After: next one. Repeat: times done
			double Next = 0.0;                              // when it begins
			uint32_t Part = 0;
			uint32_t Seed = 0;
			std::vector<Change> Changes;
			std::vector<Frame> Kids;
		};
		Frame Make(int op, double at, const std::vector<Change>& changes);
		void Advance(Frame& frame, double horizon, double now, const Listening& in);
		void Begin(Frame& frame, const Listening& in);
		int Choose(const Op& op, int index, const Listening& in, uint32_t seed);
		float Number(int value, double time, uint32_t seed, const Listening& in, int depth = 0) const;
		float Layer(const Op& op, int index, double time, uint32_t seed, const Listening& in) const;
		const Part* Find(uint32_t id) const;
		struct FadeEnd { uint32_t Seed; double End; };      // when what a Fade is over ends, if it is known
		uint32_t Random();

		std::shared_ptr<Program> m_Program;
		Frame m_Root;
		std::vector<Part> m_Parts;
		std::vector<FadeEnd> m_Fades;
		uint32_t m_Random = 1, m_NextPart = 1;
		bool m_Done = false;
	};

}
