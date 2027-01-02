#include "stpch.h"
#include "SimAsset.h"
#include "SimGraph.h"

#include <initializer_list>
#include <utility>

// The simulations to start from, written as graphs

namespace Lunex::Sim {

	using namespace Graph;

	namespace {
		// A graph written down in a few lines
		class Sketch {
		public:
			using Values = std::initializer_list<std::pair<const char*, glm::vec4>>;
			using Props = std::initializer_list<std::pair<const char*, const char*>>;
			explicit Sketch(NodeGraph& graph) : m_Graph(graph) {}

			ID Add(const char* type, float x, float y, Values values = {}, Props props = {}) {
				Node* n = m_Graph.AddNode(type, { x, y });
				LNX_CORE_ASSERT(n, "Unknown node in a simulation preset");
				for (const auto& [name, value] : values) {
					Pin* pin = n->FindInput(name);
					LNX_CORE_ASSERT(pin, "Unknown input in a simulation preset");
					// (one number for the three of a vector is all of them)
					pin->DefaultValue = value;
				}
				for (const auto& [key, value] : props) n->Properties[key] = value;
				return n->NodeID;
			}
			void Link(ID from, const char* output, ID to, const char* input) {
				const Pin* a = m_Graph.FindNode(from)->FindOutput(output);
				const Pin* b = m_Graph.FindNode(to)->FindInput(input);
				LNX_CORE_ASSERT(a && b, "Unknown socket in a simulation preset");
				m_Graph.Connect(a->PinID, b->PinID);
			}
			ID Parameter(const char* name, PinType type, const glm::vec4& value, const glm::vec2& range = glm::vec2(0.0f)) {
				m_Graph.AddInterfaceSocket(true, name, type, value, range);
				Node* in = m_Graph.FindNodeByType(GroupInputType);
				if (!in) in = m_Graph.AddNode(GroupInputType, { -760.0f, -260.0f });
				const ID id = in->NodeID;
				m_Graph.SyncInterfaceNodes();
				return id;
			}
			// gas -> look -> output
			void End(ID gas, Values look, Props lookProps, float duration, bool loop) {
				const float x = m_Graph.FindNode(gas)->Position.x + 290.0f;
				m_Look = Add("Sim.Look", x, 0.0f, look, lookProps);
				const ID out = Add("Sim.Output", x + 300.0f, 0.0f, { { "Duration", glm::vec4(duration) } }, { { "Loop", loop ? "1" : "0" } });
				Link(gas, "Gas", m_Look, "Gas");
				Link(m_Look, "Gas", out, "Simulation");
			}
			// liquid -> look -> output
			void EndLiquid(ID liquid, Values look, float duration = 0.0f, bool loop = false) {
				const float x = m_Graph.FindNode(liquid)->Position.x + 290.0f;
				m_Look = Add("Sim.LiquidLook", x, 0.0f, look);
				const ID out = Add("Sim.Output", x + 300.0f, 0.0f, { { "Duration", glm::vec4(duration) } }, { { "Loop", loop ? "1" : "0" } });
				Link(liquid, "Liquid", m_Look, "Liquid");
				Link(m_Look, "Liquid", out, "Simulation");
			}
			ID Look() const { return m_Look; }

		private:
			NodeGraph& m_Graph;
			ID m_Look = 0;
		};
		glm::vec4 N(float v) { return glm::vec4(v); }
		glm::vec4 V(float x, float y, float z) { return { x, y, z, 1.0f }; }

		void Campfire(NodeGraph& g) {
			Sketch s(g);
			const ID size = s.Parameter("Fire", PinType::Float, N(1.0f), { 0.0f, 2.0f });
			const ID bed = s.Add("Sim.Primitive", -760, 0, { { "Position", V(0, 0.1f, 0) }, { "Size", V(0.6f, 0.16f, 0.6f) } }, { { "Type", "Cylinder" } });
			const ID torn = s.Add("Sim.BreakUp", -520, 0, { { "Amount", N(0.22f) }, { "Size", N(0.16f) }, { "Speed", N(1.2f) } });
			const ID flicker = s.Add("Sim.Flicker", -760, 260, { { "Per Second", N(5) }, { "Low", N(0.75f) }, { "High", N(1.15f) } });
			const ID times = s.Add("Sim.Math", -520, 260);
			const ID fire = s.Add("Sim.Emitter", -280, 0, { { "Velocity", V(0, 1, 0) } });
			const ID gas = s.Add("Sim.Gas", 0, 0, { { "Size", V(2, 3.2f, 2) }, { "Resolution", N(160) }, { "Oxygen", N(0.25f) }, { "Soot", N(0.4f) }, { "Thin Smoke Fade", N(0.08f) } });
			s.Link(bed, "Shape", torn, "Shape"); s.Link(torn, "Shape", fire, "Shape");
			s.Link(flicker, "Value", times, "A"); s.Link(size, "Fire", times, "B"); s.Link(times, "Result", fire, "Fuel");
			s.Link(fire, "Emitter", gas, "Emitters");
			s.End(gas, {}, {}, 0.0f, false);
		}
		void Torch(NodeGraph& g) {
			Sketch s(g);
			const ID head = s.Add("Sim.Primitive", -760, 0, { { "Position", V(0, 0.18f, 0) }, { "Size", V(0.14f, 0.16f, 0.14f) } });
			const ID torn = s.Add("Sim.BreakUp", -520, 0, { { "Amount", N(0.05f) }, { "Size", N(0.06f) }, { "Speed", N(2.0f) } });
			const ID fire = s.Add("Sim.Emitter", -280, 0, { { "Fuel", N(1.1f) }, { "Flow", N(20) } });
			const ID gas = s.Add("Sim.Gas", 0, 0, { { "Size", V(0.8f, 1.4f, 0.8f) }, { "Resolution", N(112) }, { "Turbulence Size", N(0.1f) }, { "Soot", N(0.35f) }, { "Cooling", N(4.0f) } });
			s.Link(head, "Shape", torn, "Shape"); s.Link(torn, "Shape", fire, "Shape"); s.Link(fire, "Emitter", gas, "Emitters");
			s.End(gas, {}, {}, 0.0f, false);
		}
		void Explosion(NodeGraph& g) {
			Sketch s(g);
			const ID ball = s.Add("Sim.Primitive", -760, 0, { { "Position", V(0, 0.7f, 0) }, { "Size", N(1.3f) } });
			const ID torn = s.Add("Sim.BreakUp", -520, 0, { { "Amount", N(0.5f) }, { "Size", N(0.45f) } });
			const ID blast = s.Add("Sim.Emitter", -280, 0, { { "Fuel", N(5) }, { "Temperature", N(1.2f) }, { "Smoke", N(0.4f) }, { "Flow", N(90) }, { "Velocity", V(0, 3, 0) }, { "Outward", N(16) }, { "Duration", N(0.07f) } });
			const ID pieces = s.Add("Sim.Burst", -760, 260, { { "Count", N(16) }, { "Speed", N(12) }, { "Size", N(0.28f) }, { "Life", N(1.3f) }, { "Spread", N(85) } });
			const ID trails = s.Add("Sim.Emitter", -280, 330, { { "Fuel", N(1.3f) }, { "Temperature", N(1.1f) }, { "Smoke", N(0.7f) }, { "Flow", N(60) }, { "Velocity", V(0, 0, 0) }, { "Inherit Velocity", N(0.25f) } });
			const ID shock = s.Add("Sim.Shock", -280, 660, { { "Position", V(0, 0.4f, 0) }, { "Reach", N(5.5f) }, { "Dust", N(4) } });
			const ID gas = s.Add("Sim.Gas", 20, 0, { { "Size", V(14, 11, 14) }, { "Resolution", N(208) }, { "Burn Rate", N(8) }, { "Heat", N(0.5f) }, { "Soot", N(1.2f) }, { "Expansion", N(0.95f) }, { "Oxygen", N(0.45f) }, { "Cooling", N(5) },
				{ "Lift", N(1) }, { "Swirl", N(0.8f) }, { "Large Swirl", N(0.6f) }, { "Turbulence", N(40) }, { "Turbulence Size", N(0.8f) }, { "Shred", N(8) }, { "Air Drag", N(0.6f) }, { "Smoke Fade", N(0.3f) }, { "Thin Smoke Fade", N(0.08f) } });
			s.Link(ball, "Shape", torn, "Shape"); s.Link(torn, "Shape", blast, "Shape"); s.Link(pieces, "Shape", trails, "Shape");
			s.Link(blast, "Emitter", gas, "Emitters"); s.Link(trails, "Emitter", gas, "Emitters"); s.Link(shock, "Force", gas, "Forces");
			s.End(gas, { { "Smoke Color", V(0.3f, 0.28f, 0.26f) }, { "Smoke Density", N(5) }, { "Flame Temperature", N(1850) }, { "Fire Intensity", N(4) } }, {}, 7.0f, false);
		}
		void GroundBlast(NodeGraph& g) {
			Sketch s(g);
			const ID cone = s.Add("Sim.Primitive", -760, 0, { { "Position", V(0, 0.5f, 0) }, { "Rotation", V(180, 0, 0) }, { "Size", V(1.0f, 1.1f, 1.0f) } }, { { "Type", "Cone" } });
			const ID torn = s.Add("Sim.BreakUp", -520, 0, { { "Amount", N(0.35f) }, { "Size", N(0.3f) } });
			const ID earth = s.Add("Sim.Emitter", -280, 0, { { "Fuel", N(0.8f) }, { "Temperature", N(1.0f) }, { "Smoke", N(4) }, { "Smoke Color", V(0.5f, 0.38f, 0.26f) }, { "Flow", N(80) }, { "Velocity", V(0, 15, 0) }, { "Outward", N(6) }, { "Duration", N(0.14f) } });
			const ID clods = s.Add("Sim.Burst", -760, 260, { { "Count", N(20) }, { "Speed", N(13) }, { "Spread", N(42) }, { "Size", N(0.24f) }, { "Life", N(1.6f) } });
			const ID trails = s.Add("Sim.Emitter", -280, 330, { { "Fuel", N(0) }, { "Temperature", N(0) }, { "Smoke", N(2.2f) }, { "Smoke Color", V(0.42f, 0.32f, 0.22f) }, { "Flow", N(50) }, { "Velocity", V(0, 0, 0) }, { "Inherit Velocity", N(0.3f) } });
			const ID shock = s.Add("Sim.Shock", -280, 660, { { "Position", V(0, 0.1f, 0) }, { "Reach", N(4.2f) }, { "Dust", N(9) } });
			const ID gas = s.Add("Sim.Gas", 20, 0, { { "Size", V(10, 9, 10) }, { "Resolution", N(184) }, { "Burn Rate", N(10) }, { "Heat", N(0.3f) }, { "Soot", N(0.6f) }, { "Cooling", N(6) }, { "Lift", N(0.4f) }, { "Smoke Weight", N(0.16f) },
				{ "Swirl", N(0.7f) }, { "Large Swirl", N(0.5f) }, { "Turbulence", N(20) }, { "Turbulence Size", N(0.7f) }, { "Shred", N(14) }, { "Air Drag", N(1.0f) }, { "Smoke Fade", N(0.25f) }, { "Thin Smoke Fade", N(0.15f) } });
			s.Link(cone, "Shape", torn, "Shape"); s.Link(torn, "Shape", earth, "Shape"); s.Link(clods, "Shape", trails, "Shape");
			s.Link(earth, "Emitter", gas, "Emitters"); s.Link(trails, "Emitter", gas, "Emitters"); s.Link(shock, "Force", gas, "Forces");
			s.End(gas, { { "Smoke Color", V(0.95f, 0.95f, 0.95f) }, { "Smoke Density", N(4) }, { "Fire Intensity", N(3) } }, {}, 7.0f, false);
		}
		void Missile(NodeGraph& g) {
			Sketch s(g);
			const ID speed = s.Parameter("Speed", PinType::Float, N(7.0f), { 1.0f, 30.0f });
			const ID time = s.Add("Sim.Time", -1240, 0);
			const ID way = s.Add("Sim.Math", -1040, 0);
			const ID place = s.Add("Sim.Math", -840, 0, { { "B", N(-5.5f) } }, { { "Operation", "Add" } });
			const ID wave = s.Add("Sim.Oscillator", -1040, 200, { { "Per Second", N(0.7f) }, { "Low", N(1.4f) }, { "High", N(2.0f) } });
			const ID at = s.Add("Sim.Vector", -640, 0);
			const ID tail = s.Add("Sim.Primitive", -440, 0, { { "Size", V(0.3f, 0.22f, 0.22f) } });
			const ID jet = s.Add("Sim.Emitter", -200, 0, { { "Fuel", N(2.2f) }, { "Temperature", N(1.3f) }, { "Smoke", N(1.8f) }, { "Flow", N(120) }, { "Velocity", V(-9, 0, 0) }, { "Inherit Velocity", N(0.1f) } });
			const ID gas = s.Add("Sim.Gas", 80, 0, { { "Size", V(12, 3.5f, 3) }, { "Resolution", N(256) }, { "Burn Rate", N(12) }, { "Heat", N(0.6f) }, { "Soot", N(1.0f) }, { "Cooling", N(6) }, { "Lift", N(0.3f) }, { "Turbulence", N(14) },
				{ "Turbulence Size", N(0.3f) }, { "Air Drag", N(1.2f) }, { "Smoke Fade", N(0.25f) } });
			s.Link(time, "Seconds", way, "A"); s.Link(speed, "Speed", way, "B"); s.Link(way, "Result", place, "A");
			s.Link(place, "Result", at, "X"); s.Link(wave, "Value", at, "Y"); s.Link(at, "Vector", tail, "Position");
			s.Link(tail, "Shape", jet, "Shape"); s.Link(jet, "Emitter", gas, "Emitters");
			s.End(gas, { { "Smoke Color", V(0.75f, 0.75f, 0.78f) }, { "Smoke Density", N(6) }, { "Flame Temperature", N(2300) }, { "Fire Intensity", N(5) } }, {}, 4.0f, true);
		}
		void Flamethrower(NodeGraph& g) {
			Sketch s(g);
			const ID nozzle = s.Add("Sim.Primitive", -760, 0, { { "Position", V(-2.9f, 1.1f, 0) }, { "Rotation", V(0, 0, 90) }, { "Size", V(0.28f, 0.8f, 0.28f) } }, { { "Type", "Capsule" } });
			const ID torn = s.Add("Sim.BreakUp", -520, 0, { { "Amount", N(0.06f) }, { "Size", N(0.15f) }, { "Speed", N(4) } });
			const ID on = s.Add("Sim.Envelope", -760, 260, { { "Hold", N(2.5f) }, { "Repeat", N(4) }, { "High", N(3) } });
			const ID jet = s.Add("Sim.Emitter", -280, 0, { { "Temperature", N(1.2f) }, { "Flow", N(90) }, { "Velocity", V(16, 0.6f, 0) } });
			const ID gas = s.Add("Sim.Gas", 0, 0, { { "Size", V(7, 3.5f, 3) }, { "Resolution", N(224) }, { "Burn Rate", N(5) }, { "Heat", N(1.1f) }, { "Soot", N(0.35f) }, { "Cooling", N(3) }, { "Turbulence", N(40) }, { "Turbulence Size", N(0.3f) }, { "Swirl", N(0.7f) }, { "Oxygen", N(0.5f) } });
			s.Link(nozzle, "Shape", torn, "Shape"); s.Link(torn, "Shape", jet, "Shape"); s.Link(on, "Value", jet, "Fuel"); s.Link(jet, "Emitter", gas, "Emitters");
			s.End(gas, { { "Fire Intensity", N(3) } }, {}, 0.0f, false);
		}
		void Tornado(NodeGraph& g) {
			Sketch s(g);
			const ID ring = s.Add("Sim.Primitive", -760, 0, { { "Position", V(0, 0.12f, 0) }, { "Size", V(1.5f, 0.22f, 1.5f) } }, { { "Type", "Ring" } });
			const ID torn = s.Add("Sim.BreakUp", -520, 0, { { "Amount", N(0.12f) }, { "Size", N(0.25f) } });
			const ID fire = s.Add("Sim.Emitter", -280, 0, { { "Fuel", N(1.6f) }, { "Flow", N(16) }, { "Spin", N(5) } });
			const ID vortex = s.Add("Sim.Vortex", -280, 380, { { "Position", V(0, 2.2f, 0) }, { "Area", V(3.4f, 6.5f, 3.4f) }, { "Speed", N(7) }, { "Pull", N(3.5f) }, { "Lift", N(3) }, { "Falloff", N(0.3f) } }, { { "Area", "Box" } });
			const ID gas = s.Add("Sim.Gas", 0, 0, { { "Size", V(3.6f, 5.5f, 3.6f) }, { "Resolution", N(192) }, { "Burn Rate", N(2.4f) }, { "Heat", N(1.5f) }, { "Soot", N(0.5f) }, { "Cooling", N(2.0f) }, { "Large Swirl", N(0.8f) } });
			s.Link(ring, "Shape", torn, "Shape"); s.Link(torn, "Shape", fire, "Shape"); s.Link(fire, "Emitter", gas, "Emitters"); s.Link(vortex, "Force", gas, "Forces");
			s.End(gas, { { "Fire Intensity", N(2.6f) } }, {}, 0.0f, false);
		}
		void SmokeColumn(NodeGraph& g) {
			Sketch s(g);
			const ID bed = s.Add("Sim.Primitive", -760, 0, { { "Position", V(0, 0.2f, 0) }, { "Size", V(0.8f, 0.3f, 0.8f) } }, { { "Type", "Cylinder" } });
			const ID torn = s.Add("Sim.BreakUp", -520, 0, { { "Amount", N(0.25f) }, { "Size", N(0.25f) }, { "Speed", N(0.6f) } });
			const ID smoke = s.Add("Sim.Emitter", -280, 0, { { "Fuel", N(0) }, { "Temperature", N(0.5f) }, { "Smoke", N(1.3f) }, { "Flow", N(10) }, { "Velocity", V(0, 1.5f, 0) } });
			const ID gas = s.Add("Sim.Gas", 0, 0, { { "Size", V(5, 9, 5) }, { "Resolution", N(192) }, { "Wind", V(0.8f, 0, 0.15f) }, { "Air Drag", N(0.25f) }, { "Lift", N(1.1f) }, { "Cooling", N(0.2f) }, { "Swirl", N(0.5f) }, { "Large Swirl", N(0.5f) }, { "Turbulence", N(6) }, { "Turbulence Size", N(0.5f) }, { "Shred", N(3) }, { "Smoke Fade", N(0.05f) } });
			s.Link(bed, "Shape", torn, "Shape"); s.Link(torn, "Shape", smoke, "Shape"); s.Link(smoke, "Emitter", gas, "Emitters");
			s.End(gas, { { "Smoke Color", V(0.55f, 0.53f, 0.5f) }, { "Fire Intensity", N(0) } }, {}, 0.0f, false);
		}
		void ColoredSmoke(NodeGraph& g) {
			Sketch s(g);
			const ID gas = s.Add("Sim.Gas", 60, 0, { { "Size", V(5, 5, 5) }, { "Resolution", N(176) }, { "Lift", N(0.8f) }, { "Smoke Weight", N(0.02f) }, { "Cooling", N(0.3f) }, { "Swirl", N(0.6f) }, { "Large Swirl", N(0.8f) }, { "Turbulence", N(5) }, { "Turbulence Size", N(0.5f) }, { "Smoke Fade", N(0.15f) }, { "Air Drag", N(0.3f) } });
			const glm::vec4 colors[3] = { V(0.95f, 0.12f, 0.16f), V(0.1f, 0.35f, 0.95f), V(0.98f, 0.72f, 0.08f) };
			for (int i = 0; i < 3; i++) {
				const float a = i * 2.0944f, y = -380.0f + 380.0f * i;
				const ID pot = s.Add("Sim.Primitive", -760, y, { { "Position", V(1.5f * std::sin(a), 0.2f, 1.5f * std::cos(a)) }, { "Size", N(0.35f) } });
				const ID torn = s.Add("Sim.BreakUp", -520, y, { { "Amount", N(0.08f) }, { "Size", N(0.12f) }, { "Speed", N(2) } });
				const ID smoke = s.Add("Sim.Emitter", -240, y, { { "Fuel", N(0) }, { "Temperature", N(0.4f) }, { "Smoke", N(1.8f) }, { "Smoke Color", colors[i] }, { "Flow", N(30) }, { "Velocity", V(-2.2f * std::sin(a + 0.5f), 2.4f, -2.2f * std::cos(a + 0.5f)) } });
				s.Link(pot, "Shape", torn, "Shape"); s.Link(torn, "Shape", smoke, "Shape"); s.Link(smoke, "Emitter", gas, "Emitters");
			}
			s.End(gas, { { "Smoke Color", V(0.95f, 0.95f, 0.95f) }, { "Smoke Density", N(7) }, { "Fire Intensity", N(0) }, { "Deep Light", N(0.5f) } }, {}, 0.0f, false);
		}
		void GroundFog(NodeGraph& g) {
			Sketch s(g);
			const ID bed = s.Add("Sim.Primitive", -760, 0, { { "Position", V(0, 0.15f, 0) }, { "Size", V(4.5f, 0.3f, 4.5f) } }, { { "Type", "Box" } });
			const ID torn = s.Add("Sim.BreakUp", -520, 0, { { "Amount", N(1.1f) }, { "Size", N(0.8f) }, { "Speed", N(0.2f) }, { "Detail", N(0.9f) } });
			const ID smoke = s.Add("Sim.Emitter", -280, 0, { { "Fuel", N(0) }, { "Temperature", N(0) }, { "Smoke", N(0.5f) }, { "Flow", N(1.2f) }, { "Velocity", V(0, 0, 0) } });
			const ID wind = s.Add("Sim.Wind", -280, 380, { { "Speed", N(0.4f) }, { "Gusts", N(0.5f) } });
			const ID gas = s.Add("Sim.Gas", 0, 0, { { "Size", V(6, 1.6f, 6) }, { "Resolution", N(160) }, { "Lift", N(0) }, { "Smoke Weight", N(0.12f) }, { "Swirl", N(0.5f) }, { "Large Swirl", N(0.5f) }, { "Turbulence", N(5) }, { "Turbulence Size", N(0.7f) }, { "Smoke Fade", N(0.35f) } });
			s.Link(bed, "Shape", torn, "Shape"); s.Link(torn, "Shape", smoke, "Shape"); s.Link(smoke, "Emitter", gas, "Emitters"); s.Link(wind, "Force", gas, "Forces");
			s.End(gas, { { "Smoke Color", V(0.9f, 0.92f, 0.95f) }, { "Smoke Density", N(4) }, { "Fire Intensity", N(0) } }, {}, 0.0f, false);
		}
		void MagicFire(NodeGraph& g) {
			Sketch s(g);
			const ID orbit = s.Add("Sim.Orbit", -1000, 0, { { "Middle", V(0, 0.9f, 0) }, { "Radius", N(0.7f) }, { "Turns Per Second", N(0.9f) } });
			const ID other = s.Add("Sim.Orbit", -1000, 300, { { "Middle", V(0, 0.9f, 0) }, { "Radius", N(0.7f) }, { "Turns Per Second", N(0.9f) }, { "Phase", N(0.5f) } });
			const ID a = s.Add("Sim.Primitive", -760, 0, { { "Size", N(0.22f) } }), b = s.Add("Sim.Primitive", -760, 300, { { "Size", N(0.22f) } });
			const ID both = s.Add("Sim.Combine", -520, 100);
			const ID fire = s.Add("Sim.Emitter", -280, 0, { { "Fuel", N(1.6f) }, { "Flow", N(50) }, { "Velocity", V(0, 0.4f, 0) }, { "Inherit Velocity", N(0.3f) } });
			const ID pull = s.Add("Sim.Attract", -280, 380, { { "Position", V(0, 1.1f, 0) }, { "Area", N(2.4f) }, { "Strength", N(9) } }, { { "Area", "Sphere" } });
			const ID gas = s.Add("Sim.Gas", 0, 0, { { "Size", V(2.4f, 2.6f, 2.4f) }, { "Resolution", N(160) }, { "Lift", N(0.25f) }, { "Soot", N(0.05f) }, { "Cooling", N(3.2f) }, { "Large Swirl", N(0.8f) }, { "Turbulence Size", N(0.15f) } });
			s.Link(orbit, "Position", a, "Position"); s.Link(other, "Position", b, "Position"); s.Link(a, "Shape", both, "A"); s.Link(b, "Shape", both, "B");
			s.Link(both, "Shape", fire, "Shape"); s.Link(fire, "Emitter", gas, "Emitters"); s.Link(pull, "Force", gas, "Forces");
			s.End(gas, { { "Fire Intensity", N(4) }, { "Smoke Density", N(2) } }, { { "Fire Color", "Colors" }, { "Stops", "0:0.02,0,0.12,1;0.35:0.25,0.05,0.9,1;0.7:0.1,0.6,1,1;1:0.85,1,1,1" } }, 0.0f, false);
		}
		void Portal(NodeGraph& g) {
			Sketch s(g);
			const ID ring = s.Add("Sim.Primitive", -760, 0, { { "Position", V(0, 1.5f, 0) }, { "Rotation", V(90, 0, 0) }, { "Size", V(2.2f, 0.16f, 2.2f) } }, { { "Type", "Ring" } });
			const ID torn = s.Add("Sim.BreakUp", -520, 0, { { "Amount", N(0.07f) }, { "Size", N(0.16f) }, { "Speed", N(2) } });
			const ID fire = s.Add("Sim.Emitter", -280, 0, { { "Fuel", N(1.3f) }, { "Flow", N(40) }, { "Velocity", V(0, 0, 0) } });
			const ID vortex = s.Add("Sim.Vortex", -280, 380, { { "Position", V(0, 1.5f, 0) }, { "Axis", V(0, 0, 1) }, { "Area", V(3.2f, 3.2f, 1.2f) }, { "Speed", N(5) }, { "Pull", N(1.2f) }, { "Lift", N(0) }, { "Falloff", N(0.3f) } }, { { "Area", "Box" } });
			const ID gas = s.Add("Sim.Gas", 0, 0, { { "Size", V(3.2f, 3.2f, 1.2f) }, { "Resolution", N(192) }, { "Lift", N(0.05f) }, { "Soot", N(0.02f) }, { "Cooling", N(3) }, { "Turbulence Size", N(0.15f) } });
			s.Link(ring, "Shape", torn, "Shape"); s.Link(torn, "Shape", fire, "Shape"); s.Link(fire, "Emitter", gas, "Emitters"); s.Link(vortex, "Force", gas, "Forces");
			s.End(gas, { { "Fire Intensity", N(5) }, { "Smoke Density", N(1) } }, { { "Fire Color", "Colors" }, { "Stops", "0:0.1,0.01,0,1;0.4:0.9,0.2,0.02,1;1:1,0.85,0.4,1" } }, 0.0f, false);
		}
		void Steam(NodeGraph& g) {
			Sketch s(g);
			const ID hole = s.Add("Sim.Primitive", -760, 0, { { "Position", V(0, 0.08f, 0) }, { "Size", V(0.14f, 0.1f, 0.14f) } }, { { "Type", "Cylinder" } });
			const ID force = s.Add("Sim.Flicker", -760, 260, { { "Per Second", N(3) }, { "Low", N(7) }, { "High", N(11) } });
			const ID up = s.Add("Sim.Vector", -520, 260);
			const ID jet = s.Add("Sim.Emitter", -280, 0, { { "Fuel", N(0) }, { "Temperature", N(0.25f) }, { "Smoke", N(1.4f) }, { "Flow", N(100) } });
			const ID gas = s.Add("Sim.Gas", 0, 0, { { "Size", V(1.8f, 3.6f, 1.8f) }, { "Resolution", N(160) }, { "Lift", N(0.7f) }, { "Cooling", N(1.5f) }, { "Turbulence", N(14) }, { "Turbulence Size", N(0.15f) }, { "Shred", N(6) }, { "Smoke Fade", N(0.9f) }, { "Thin Smoke Fade", N(0.12f) } });
			s.Link(force, "Value", up, "Y"); s.Link(up, "Vector", jet, "Velocity"); s.Link(hole, "Shape", jet, "Shape"); s.Link(jet, "Emitter", gas, "Emitters");
			s.End(gas, { { "Smoke Color", V(0.95f, 0.96f, 0.98f) }, { "Smoke Density", N(4) }, { "Fire Intensity", N(0) }, { "Deep Light", N(0.6f) } }, {}, 0.0f, false);
		}
	}

	namespace {
		void DamBreak(NodeGraph& g) {
			Sketch s(g);
			const ID water = s.Add("Sim.Primitive", -560, 0, { { "Position", V(-1.95f, 0.9f, 0) }, { "Size", V(1.5f, 1.8f, 2.2f) } }, { { "Type", "Box" } });
			const ID fill = s.Add("Sim.LiquidEmitter", -300, 0, { { "Duration", N(0.05f) } });
			const ID pillar = s.Add("Sim.Primitive", -560, 300, { { "Position", V(0.5f, 0.7f, 0) }, { "Size", V(0.28f, 1.4f, 0.28f) } }, { { "Type", "Box" } });
			const ID row = s.Add("Sim.Copies", -300, 300, { { "Count", N(3) }, { "Spacing", V(0, 0, 0.75f) } }, { { "Layout", "Row" } });
			const ID liquid = s.Add("Sim.Liquid", 0, 0, { { "Size", V(5.4f, 2.8f, 2.2f) }, { "Resolution", N(120) }, { "Most Drops", N(600000) } });
			s.Link(water, "Shape", fill, "Shape"); s.Link(fill, "Emitter", liquid, "Emitters"); s.Link(pillar, "Shape", row, "Shape"); s.Link(row, "Shape", liquid, "Obstacles");
			s.EndLiquid(liquid, {}, 9.0f, true);
		}
		void Fountain(NodeGraph& g) {
			Sketch s(g);
			const ID height = s.Parameter("Force", PinType::Float, N(5.5f), { 1.0f, 9.0f });
			const ID up = s.Add("Sim.Vector", -560, 260);
			const ID mouth = s.Add("Sim.Primitive", -560, 0, { { "Position", V(0, 0.5f, 0) }, { "Size", V(0.16f, 0.14f, 0.16f) } }, { { "Type", "Cylinder" } });
			const ID jet = s.Add("Sim.LiquidEmitter", -300, 0, { { "Outward", N(0.35f) } });
			const ID outside = s.Add("Sim.Primitive", -820, 420, { { "Position", V(0, 0.2f, 0) }, { "Size", V(2.3f, 0.4f, 2.3f) } }, { { "Type", "Cylinder" } });
			const ID inside = s.Add("Sim.Primitive", -820, 640, { { "Position", V(0, 0.28f, 0) }, { "Size", V(2.06f, 0.4f, 2.06f) } }, { { "Type", "Cylinder" } });
			const ID bowl = s.Add("Sim.Combine", -560, 480, {}, { { "Operation", "Cut" } });
			const ID liquid = s.Add("Sim.Liquid", 0, 0, { { "Size", V(3.2f, 2.6f, 3.2f) }, { "Resolution", N(112) }, { "Most Drops", N(400000) } }, { { "Open Sides", "1" }, { "Open Bottom", "1" } });
			s.Link(height, "Force", up, "Y"); s.Link(up, "Vector", jet, "Velocity");
			s.Link(mouth, "Shape", jet, "Shape"); s.Link(jet, "Emitter", liquid, "Emitters");
			s.Link(outside, "Shape", bowl, "A"); s.Link(inside, "Shape", bowl, "B"); s.Link(bowl, "Shape", liquid, "Obstacles");
			s.EndLiquid(liquid, { { "Foam", N(1.4f) } });
		}
		void Glass(NodeGraph& g) {
			Sketch s(g);
			const ID stream = s.Add("Sim.Primitive", -560, 0, { { "Position", V(0.012f, 0.27f, 0) }, { "Size", V(0.022f, 0.03f, 0.022f) } }, { { "Type", "Cylinder" } });
			const ID pour = s.Add("Sim.LiquidEmitter", -300, 0, { { "Velocity", V(0, -0.7f, 0) }, { "Duration", N(2.2f) } });
			const ID outside = s.Add("Sim.Primitive", -820, 420, { { "Position", V(0, 0.075f, 0) }, { "Size", V(0.1f, 0.15f, 0.1f) } }, { { "Type", "Cylinder" } });
			const ID inside = s.Add("Sim.Primitive", -820, 640, { { "Position", V(0, 0.09f, 0) }, { "Size", V(0.086f, 0.16f, 0.086f) } }, { { "Type", "Cylinder" } });
			const ID glass = s.Add("Sim.Combine", -560, 480, {}, { { "Operation", "Cut" } });
			const ID liquid = s.Add("Sim.Liquid", 0, 0, { { "Size", V(0.18f, 0.3f, 0.18f) }, { "Resolution", N(112) }, { "Speed", N(0.6f) }, { "Most Drops", N(300000) } }, { { "Open Sides", "1" }, { "Open Bottom", "1" } });
			s.Link(stream, "Shape", pour, "Shape"); s.Link(pour, "Emitter", liquid, "Emitters");
			s.Link(outside, "Shape", glass, "A"); s.Link(inside, "Shape", glass, "B"); s.Link(glass, "Shape", liquid, "Obstacles");
			s.EndLiquid(liquid, { { "Clarity", N(0.12f) }, { "Cloudiness", N(0.5f) }, { "Foam", N(0.6f) }, { "Obstacle Color", V(0.9f, 0.96f, 1.0f) }, { "Obstacle Opacity", N(0.06f) } });
		}
		void Honey(NodeGraph& g) {
			Sketch s(g);
			const ID stream = s.Add("Sim.Primitive", -560, 0, { { "Position", V(0, 0.27f, 0) }, { "Size", V(0.03f, 0.03f, 0.03f) } }, { { "Type", "Cylinder" } });
			const ID pour = s.Add("Sim.LiquidEmitter", -300, 0, { { "Velocity", V(0, -0.35f, 0) }, { "Duration", N(6) } });
			const ID bun = s.Add("Sim.Primitive", -560, 300, { { "Position", V(0, 0.03f, 0) }, { "Size", V(0.14f, 0.09f, 0.14f) } });
			const ID liquid = s.Add("Sim.Liquid", 0, 0, { { "Size", V(0.26f, 0.3f, 0.26f) }, { "Resolution", N(96) }, { "Viscosity", N(0.01f) }, { "Friction", N(1) } }, { { "Open Sides", "1" } });
			s.Link(stream, "Shape", pour, "Shape"); s.Link(pour, "Emitter", liquid, "Emitters"); s.Link(bun, "Shape", liquid, "Obstacles");
			s.EndLiquid(liquid, { { "Color", V(1.0f, 0.55f, 0.06f) }, { "Clarity", N(0.02f) }, { "Body Color", V(0.9f, 0.45f, 0.05f) }, { "Cloudiness", N(18) }, { "Refraction", N(1.49f) }, { "Foam", N(0) }, { "Obstacle Color", V(0.55f, 0.27f, 0.1f) } });
		}
		void Lava(NodeGraph& g) {
			Sketch s(g);
			const ID mouth = s.Add("Sim.Primitive", -560, 0, { { "Position", V(-1.5f, 1.5f, 0) }, { "Size", V(0.5f, 0.3f, 0.6f) } }, { { "Type", "Box" } });
			const ID flow = s.Add("Sim.LiquidEmitter", -300, 0, { { "Velocity", V(0.5f, -0.4f, 0) } });
			const ID slope = s.Add("Sim.Primitive", -560, 300, { { "Position", V(-0.4f, 0.2f, 0) }, { "Rotation", V(0, 0, -24) }, { "Size", V(4.5f, 0.9f, 3.0f) } }, { { "Type", "Box" } });
			const ID rocks = s.Add("Sim.BreakUp", -300, 300, { { "Amount", N(0.3f) }, { "Size", N(0.6f) }, { "Speed", N(0) } });
			const ID liquid = s.Add("Sim.Liquid", 0, 0, { { "Size", V(4, 2, 2.4f) }, { "Resolution", N(104) }, { "Viscosity", N(0.08f) }, { "Friction", N(0.8f) }, { "Most Drops", N(500000) } }, { { "Open Sides", "1" } });
			s.Link(mouth, "Shape", flow, "Shape"); s.Link(flow, "Emitter", liquid, "Emitters"); s.Link(slope, "Shape", rocks, "Shape"); s.Link(rocks, "Shape", liquid, "Obstacles");
			s.EndLiquid(liquid, { { "Color", V(0.9f, 0.2f, 0.02f) }, { "Clarity", N(0.05f) }, { "Body Color", V(0.12f, 0.04f, 0.02f) }, { "Cloudiness", N(60) }, { "Roughness", N(0.55f) }, { "Glow", V(1.0f, 0.2f, 0.025f) }, { "Glow Strength", N(3.0f) }, { "Crust Time", N(7) }, { "Foam", N(0) }, { "Obstacle Color", V(0.06f, 0.055f, 0.05f) } });
		}
		void Waterfall(NodeGraph& g) {
			Sketch s(g);
			const ID mouth = s.Add("Sim.Primitive", -560, 0, { { "Position", V(-1.75f, 2.35f, 0) }, { "Size", V(0.4f, 0.24f, 1.2f) } }, { { "Type", "Box" } });
			const ID river = s.Add("Sim.LiquidEmitter", -300, 0, { { "Velocity", V(1.6f, 0, 0) } });
			const ID top = s.Add("Sim.Primitive", -820, 300, { { "Position", V(-1.6f, 1.05f, 0) }, { "Size", V(1.2f, 2.2f, 2.4f) } }, { { "Type", "Box" } });
			const ID step = s.Add("Sim.Primitive", -820, 520, { { "Position", V(-0.8f, 0.45f, 0) }, { "Size", V(0.9f, 1.0f, 2.4f) } }, { { "Type", "Box" } });
			const ID both = s.Add("Sim.Combine", -560, 400, { { "Blend", N(0.2f) } });
			const ID rock = s.Add("Sim.BreakUp", -300, 400, { { "Amount", N(0.25f) }, { "Size", N(0.4f) }, { "Speed", N(0) } });
			const ID out = s.Add("Sim.Primitive", -300, 680, { { "Position", V(2.1f, 0.5f, 0) }, { "Size", V(0.2f, 0.6f, 2.4f) } }, { { "Type", "Box" } });
			const ID liquid = s.Add("Sim.Liquid", 0, 0, { { "Size", V(4.4f, 2.8f, 2.4f) }, { "Resolution", N(128) }, { "Most Drops", N(600000) } });
			s.Link(mouth, "Shape", river, "Shape"); s.Link(river, "Emitter", liquid, "Emitters"); s.Link(top, "Shape", both, "A"); s.Link(step, "Shape", both, "B");
			s.Link(both, "Shape", rock, "Shape"); s.Link(rock, "Shape", liquid, "Obstacles"); s.Link(out, "Shape", liquid, "Drains");
			s.EndLiquid(liquid, { { "Foam", N(0.55f) }, { "Foam Life", N(0.9f) } });
		}
		// A ball of fire over the sea, a crown of white water and the mist it leaves. The push moves the water of the scene
		void WaterBlast(NodeGraph& g) {
			Sketch s(g);
			const ID ball = s.Add("Sim.Primitive", -760, 0, { { "Position", V(0, 0.8f, 0) }, { "Size", V(2.4f, 1.6f, 2.4f) } });
			const ID torn = s.Add("Sim.BreakUp", -520, 0, { { "Amount", N(0.5f) }, { "Size", N(0.4f) } });
			const ID fire = s.Add("Sim.Emitter", -280, 0, { { "Fuel", N(12) }, { "Temperature", N(1.2f) }, { "Smoke", N(0) }, { "Flow", N(85) }, { "Velocity", V(0, 8, 0) }, { "Outward", N(7) }, { "Duration", N(0.14f) } });
			const ID jets = s.Add("Sim.Burst", -760, 260, { { "Count", N(48) }, { "Position", V(0, 0.2f, 0) }, { "Spread", N(50) }, { "Hollow", N(0.3f) }, { "Speed", N(19) }, { "Random", N(0.6f) }, { "Size", N(0.7f) }, { "Gravity", N(1.25f) }, { "Drag", N(0.35f) }, { "Life", N(1.5f) } });
			const ID drops = s.Add("Sim.BreakUp", -520, 330, { { "Amount", N(0.55f) }, { "Size", N(0.22f) }, { "Speed", N(4) } });
			const ID spray = s.Add("Sim.Emitter", -280, 330, { { "Fuel", N(0) }, { "Temperature", N(0) }, { "Smoke", N(10) }, { "Smoke Color", V(0.94f, 0.97f, 1.0f) }, { "Flow", N(90) }, { "Velocity", V(0, 0, 0) }, { "Inherit Velocity", N(0.8f) } });
			const ID ring = s.Add("Sim.Primitive", -760, 620, { { "Position", V(0, 0.15f, 0) }, { "Size", V(2.6f, 0.35f, 2.6f) } }, { { "Type", "Ring" } });
			const ID broken = s.Add("Sim.BreakUp", -520, 620, { { "Amount", N(0.5f) }, { "Size", N(0.35f) } });
			const ID mist = s.Add("Sim.Emitter", -280, 640, { { "Fuel", N(0) }, { "Temperature", N(0) }, { "Smoke", N(5) }, { "Smoke Color", V(0.94f, 0.97f, 1.0f) }, { "Flow", N(50) }, { "Velocity", V(0, 3, 0) }, { "Outward", N(5) }, { "Duration", N(0.25f) } });
			const ID shock = s.Add("Sim.Shock", -280, 980, { { "Position", V(0, 0.2f, 0) }, { "Reach", N(9) }, { "Push Gas", N(5) }, { "Dust", N(0) }, { "Push Bodies", N(900) } });
			const ID gas = s.Add("Sim.Gas", 60, 0, { { "Size", V(18, 12, 18) }, { "Resolution", N(240) }, { "Burn Rate", N(16) }, { "Heat", N(0.4f) }, { "Soot", N(0.06f) }, { "Expansion", N(0.45f) }, { "Oxygen", N(1) }, { "Cooling", N(6) }, { "Lift", N(0.4f) },
				{ "Smoke Weight", N(0.55f) }, { "Swirl", N(0.45f) }, { "Large Swirl", N(0.3f) }, { "Turbulence", N(26) }, { "Turbulence Size", N(0.35f) }, { "Shred", N(12) }, { "Air Drag", N(0.3f) }, { "Smoke Fade", N(0.35f) }, { "Thin Smoke Fade", N(0.3f) } });
			s.Link(ball, "Shape", torn, "Shape"); s.Link(torn, "Shape", fire, "Shape"); s.Link(jets, "Shape", drops, "Shape"); s.Link(drops, "Shape", spray, "Shape"); s.Link(ring, "Shape", broken, "Shape"); s.Link(broken, "Shape", mist, "Shape");
			s.Link(fire, "Emitter", gas, "Emitters"); s.Link(spray, "Emitter", gas, "Emitters"); s.Link(mist, "Emitter", gas, "Emitters");
			s.Link(shock, "Force", gas, "Forces");
			s.End(gas, { { "Smoke Color", V(1, 1, 1) }, { "Smoke Density", N(4.5f) }, { "Deep Light", N(1) }, { "Flame Temperature", N(2050) }, { "Fire Intensity", N(9) } }, {}, 7.0f, false);
		}
	}

	const std::vector<Preset>& Presets() {
		static const std::vector<Preset> presets = {
			{ "Campfire", "Fire", "Uneven flames on the ground, with a little smoke", Campfire },
			{ "Torch", "Fire", "A small flame for a wall or a hand", Torch },
			{ "Flamethrower", "Fire", "A jet of fire that comes and goes", Flamethrower },
			{ "Fire Tornado", "Fire", "Fire caught in a whirl", Tornado },
			{ "Explosion", "Explosions", "A ball of fire, pieces with trails and a shock wave that lifts dust", Explosion },
			{ "Ground Blast", "Explosions", "Earth thrown up from the ground", GroundBlast },
			{ "Water Blast", "Explosions", "Fire, a crown of white water and a ring of mist; it moves the water of the scene", WaterBlast },
			{ "Missile Trail", "Explosions", "A jet that crosses the box and leaves its trail", Missile },
			{ "Smoke Column", "Smoke", "Thick smoke that leans with the wind", SmokeColumn },
			{ "Colored Smoke", "Smoke", "Three colors that mix as they turn", ColoredSmoke },
			{ "Ground Fog", "Smoke", "Cold mist that stays low", GroundFog },
			{ "Steam Jet", "Smoke", "Steam under pressure", Steam },
			{ "Magic Fire", "Magic", "Blue fire that goes around a point", MagicFire },
			{ "Portal", "Magic", "A ring of sparks that turns", Portal },
			{ "Dam Break", "Liquids", "A wall of water that breaks against three pillars", DamBreak },
			{ "Fountain", "Liquids", "A jet that falls back in its bowl and spills", Fountain },
			{ "Waterfall", "Liquids", "A river that falls over two steps of rock", Waterfall },
			{ "Glass Of Water", "Liquids", "A glass that is filled", Glass },
			{ "Honey", "Liquids", "Thick and slow, it covers what it falls on", Honey },
			{ "Lava", "Liquids", "Glowing rock that goes down a slope", Lava },
		};
		return presets;
	}

	bool BuildPreset(NodeGraph& graph, const std::string& name) {
		for (const Preset& preset : Presets()) {
			if (name != preset.Name) continue;
			graph = NodeGraph(&Registry());
			preset.Build(graph);
			return true;
		}
		return false;
	}

	void InitializeGraph(NodeGraph& graph) { BuildPreset(graph, "Campfire"); }

}
