#include "stpch.h"
#include "ParticleEffectGraphs.h"

#include "Core/Core.h"

#include <initializer_list>
#include <string>
#include <utility>

namespace Lunex::GeometryNodes {

	using namespace Graph;

	namespace {
		// A graph written down in a few lines: rows of nodes linked one after the other
		class Sketch {
		public:
			using Values = std::initializer_list<std::pair<const char*, glm::vec4>>;
			using Props = std::initializer_list<std::pair<const char*, const char*>>;

			explicit Sketch(NodeGraph& graph) : m_Graph(graph) {
				for (const Node& n : graph.GetNodes()) {
					if (n.TypeName == GroupInputType) m_In = n.NodeID;
					if (n.TypeName == GroupOutputType) m_Out = n.NodeID;
				}
				// The mesh does not go through unless the effect says so
				if (const Graph::Link* link = graph.GetLinkInto(graph.FindNode(m_Out)->FindInput("Geometry")->PinID)) graph.RemoveLink(link->LinkID);
			}

			ID Add(const char* type, float x, float y, Values values = {}, Props props = {}) {
				Node* n = m_Graph.AddNode(type, { x, y });
				LNX_CORE_ASSERT(n, "Unknown node in a particle effect graph");
				for (const auto& [name, value] : values) {
					Pin* pin = n->FindInput(name);
					LNX_CORE_ASSERT(pin, "Unknown input in a particle effect graph");
					pin->DefaultValue = value;
				}
				for (const auto& [key, value] : props) n->Properties[key] = value;
				return n->NodeID;
			}
			void Link(ID from, const char* output, ID to, const char* input) {
				const Pin* a = m_Graph.FindNode(from)->FindOutput(output);
				const Pin* b = m_Graph.FindNode(to)->FindInput(input);
				LNX_CORE_ASSERT(a && b, "Unknown socket in a particle effect graph");
				m_Graph.Connect(a->PinID, b->PinID);
			}
			// Each one takes the particles of the one before
			ID Chain(std::initializer_list<ID> nodes) {
				ID last = 0;
				for (ID n : nodes) { if (last) Link(last, "Particles", n, "Particles"); last = n; }
				return last;
			}
			// Color (and optionally size) along the life: Particle Life -> Color Ramp / Float Curve -> Particles over Life
			ID OverLife(float x, float y, const char* stops, const char* sizes) {
				const ID over = Add("Geo.ParticleOverLife", x, y), life = Add("Geo.ParticleLife", x - 520.0f, y + 170.0f);
				const ID ramp = Add("Geo.ColorRamp", x - 280.0f, y + 170.0f, {}, { { "Stops", stops } });
				Link(life, "Life", ramp, "Factor");
				Link(ramp, "Color", over, "Color");
				if (sizes) {
					const ID curve = Add("Geo.FloatCurve", x - 280.0f, y + 420.0f, {}, { { "Curve V", sizes } });
					Link(life, "Life", curve, "Value");
					Link(curve, "Value", over, "Size");
				}
				return over;
			}
			ID Parameter(const char* name, PinType type, const glm::vec4& value, const glm::vec2& range = glm::vec2(0.0f)) {
				m_Graph.AddInterfaceSocket(true, name, type, value, range);
				m_Graph.SyncInterfaceNodes();
				return m_In;
			}
			void Finish(std::initializer_list<ID> parts, float x, bool withMesh = false) {
				const ID join = Add("Geo.JoinGeometry", x, 0.0f);
				if (withMesh) Link(m_In, "Geometry", join, "Geometry");
				for (ID p : parts) Link(p, "Particles", join, "Geometry");
				Link(join, "Geometry", m_Out, "Geometry");
				m_Graph.FindNode(m_Out)->Position = { x + 220.0f, 0.0f };
			}
			ID In() const { return m_In; }
			void PlaceInput(float x, float y) { m_Graph.FindNode(m_In)->Position = { x, y }; }

		private:
			NodeGraph& m_Graph;
			ID m_In = 0, m_Out = 0;
		};

		glm::vec4 N(float v) { return glm::vec4(v); }
		glm::vec4 V(float x, float y, float z) { return { x, y, z, 0.0f }; }

		constexpr const char* kFire = "0:1,0.6,0.22,0;0.12:1,0.48,0.14,0.6;0.45:1,0.22,0.03,0.5;1:0.25,0.02,0.01,0";
		constexpr const char* kSmoke = "0:0.12,0.11,0.1,0;0.15:0.16,0.15,0.14,0.5;0.6:0.3,0.3,0.3,0.25;1:0.45,0.45,0.45,0";

		void Simple(NodeGraph& graph) {
			Sketch s(graph);
			s.PlaceInput(-900.0f, 0.0f);
			const ID emitter = s.Add("Geo.ParticleEmitter", -420.0f, 0.0f, { { "Rate", N(200.0f) }, { "Speed", N(3.0f) }, { "Spread", N(20.0f) }, { "Size", N(0.12f) } });
			const ID forces = s.Add("Geo.ParticleForces", -180.0f, 0.0f, { { "Gravity", N(0.5f) }, { "Drag", N(0.3f) } });
			s.Finish({ s.Chain({ emitter, forces, s.OverLife(60.0f, 0.0f, "0:1,0.9,0.5,1;1:1,0.2,0.05,0", nullptr) }) }, 320.0f);
		}

		void Campfire(NodeGraph& graph) {
			Sketch s(graph);
			s.PlaceInput(-1400.0f, 0.0f);
			const ID bed = s.Add("Geo.MeshCircle", -1140.0f, 0.0f, { { "Radius", N(0.35f) } }, { { "Fill Type", "N-Gon" } });
			const auto flames = [&] {
				const ID e = s.Add("Geo.ParticleEmitter", -900.0f, -700.0f, { { "Rate", N(140.0f) }, { "Max Particles", N(400.0f) }, { "Lifetime", N(1.0f) }, { "Speed", N(0.9f) }, { "Spread", N(12.0f) }, { "Size", N(0.55f) }, { "Spin", N(60.0f) } });
				s.Link(bed, "Mesh", e, "Source");
				return s.Chain({ e, s.Add("Geo.ParticleForces", -660.0f, -700.0f, { { "Gravity", N(-0.18f) }, { "Drag", N(0.6f) } }),
					s.Add("Geo.ParticleAttractor", -460.0f, -700.0f, { { "Position", V(0.0f, 1.3f, 0.0f) }, { "Strength", N(1.6f) } }),
					s.Add("Geo.ParticleTurbulence", -260.0f, -700.0f, { { "Strength", N(1.6f) }, { "Size", N(0.6f) }, { "Speed", N(1.2f) } }),
					s.OverLife(260.0f, -700.0f, kFire, "0,0.55;0.3,1;1,0.25"),
					s.Add("Geo.ParticleSprite", 480.0f, -700.0f, { { "Intensity", N(1.8f) }, { "Break Up", N(0.95f) } }) });
			}();
			const ID e = s.Add("Geo.ParticleEmitter", -900.0f, 0.0f, { { "Rate", N(16.0f) }, { "Max Particles", N(200.0f) }, { "Delay", N(0.4f) }, { "Lifetime", N(5.0f) }, { "Speed", N(0.9f) }, { "Spread", N(10.0f) }, { "Size", N(0.7f) }, { "Spin", N(20.0f) } });
			s.Link(bed, "Mesh", e, "Source");
			const ID smoke = s.Chain({ e, s.Add("Geo.ParticleForces", -660.0f, 0.0f, { { "Gravity", N(-0.05f) }, { "Drag", N(0.4f) }, { "Wind", V(0.5f, 0.8f, 0.0f) } }),
				s.Add("Geo.ParticleTurbulence", -460.0f, 0.0f, { { "Strength", N(0.8f) }, { "Size", N(1.2f) } }),
				s.OverLife(260.0f, 0.0f, kSmoke, "0,0.4;1,1"),
				s.Add("Geo.ParticleSprite", 480.0f, 0.0f, { { "Break Up", N(0.8f) }, { "Softness", N(0.6f) } }, { { "Shading", "Lit" } }) });
			const ID e2 = s.Add("Geo.ParticleEmitter", -900.0f, 700.0f, { { "Rate", N(14.0f) }, { "Max Particles", N(100.0f) }, { "Lifetime", N(2.2f) }, { "Speed", N(1.8f) }, { "Speed Random", N(0.6f) }, { "Spread", N(25.0f) }, { "Size", N(0.03f) } });
			s.Link(bed, "Mesh", e2, "Source");
			const ID embers = s.Chain({ e2, s.Add("Geo.ParticleForces", -660.0f, 700.0f, { { "Gravity", N(-0.08f) }, { "Drag", N(0.5f) }, { "Wind", V(0.4f, 0.6f, 0.0f) } }),
				s.Add("Geo.ParticleTurbulence", -460.0f, 700.0f, { { "Strength", N(5.0f) }, { "Size", N(0.8f) }, { "Speed", N(0.8f) } }),
				s.OverLife(260.0f, 700.0f, "0:1,0.7,0.3,1;0.7:1,0.35,0.08,1;1:0.6,0.08,0,0", nullptr),
				s.Add("Geo.ParticleSprite", 480.0f, 700.0f, { { "Intensity", N(6.0f) } }, { { "Shading", "Additive" } }),
				s.Add("Geo.ParticleTrail", 700.0f, 700.0f, { { "Length", N(0.15f) }, { "Width", N(0.7f) } }) });
			s.Finish({ smoke, flames, embers }, 940.0f);
		}

		void Explosion(NodeGraph& graph) {
			Sketch s(graph);
			s.PlaceInput(-1400.0f, 0.0f);
			// (its lowest point on the floor: what is born under it would stay there)
			const ID sphere = s.Add("Geo.IcoSphere", -1340.0f, 0.0f, { { "Radius", N(0.5f) }, { "Subdivisions", N(3.0f) } });
			const ID ball = s.Add("Geo.TransformGeometry", -1140.0f, 0.0f, { { "Translation", V(0.0f, 0.5f, 0.0f) } });
			s.Link(sphere, "Mesh", ball, "Geometry");
			const auto emitter = [&](float y, Sketch::Values values, Sketch::Props props = {}) {
				const ID e = s.Add("Geo.ParticleEmitter", -900.0f, y, values, props);
				s.Link(ball, "Geometry", e, "Source");
				return e;
			};
			const glm::vec4 no = N(0.0f);
			const ID dust = s.Chain({ emitter(-1400.0f, { { "Rate", no }, { "Burst", N(160.0f) }, { "Loop", no }, { "Duration", N(0.2f) }, { "Lifetime", N(4.5f) }, { "Speed", N(7.0f) }, { "Speed Random", N(0.8f) }, { "Spread", N(25.0f) }, { "Size", N(2.4f) }, { "Spin", N(25.0f) } }, { { "From", "Inside" } }),
				s.Add("Geo.ParticleForces", -660.0f, -1400.0f, { { "Gravity", N(-0.04f) }, { "Drag", N(2.4f) } }),
				s.Add("Geo.ParticleTurbulence", -460.0f, -1400.0f, { { "Strength", N(1.2f) }, { "Size", N(2.0f) } }),
				s.OverLife(260.0f, -1400.0f, "0:0.05,0.04,0.035,0;0.06:0.07,0.06,0.05,0.85;0.5:0.16,0.15,0.14,0.5;1:0.3,0.3,0.3,0", "0,0.35;0.25,0.8;1,1"),
				s.Add("Geo.ParticleSprite", 480.0f, -1400.0f, { { "Break Up", N(0.75f) }, { "Softness", N(0.8f) } }, { { "Shading", "Lit" } }) });
			const ID fire = s.Chain({ emitter(-700.0f, { { "Rate", no }, { "Burst", N(140.0f) }, { "Loop", no }, { "Duration", N(0.2f) }, { "Lifetime", N(0.8f) }, { "Speed", N(7.0f) }, { "Speed Random", N(0.8f) }, { "Spread", N(25.0f) }, { "Size", N(1.7f) }, { "Spin", N(90.0f) } }, { { "From", "Inside" } }),
				s.Add("Geo.ParticleForces", -660.0f, -700.0f, { { "Gravity", N(-0.1f) }, { "Drag", N(3.2f) } }),
				s.OverLife(260.0f, -700.0f, "0:1,0.85,0.55,1;0.12:1,0.6,0.2,0.95;0.45:1,0.22,0.03,0.7;1:0.2,0.02,0,0", "0,0.3;0.2,0.85;1,1"),
				s.Add("Geo.ParticleSprite", 480.0f, -700.0f, { { "Intensity", N(5.0f) }, { "Break Up", N(0.85f) } }) });
			const ID sparks = s.Chain({ emitter(0.0f, { { "Rate", no }, { "Burst", N(220.0f) }, { "Loop", no }, { "Duration", N(0.2f) }, { "Lifetime", N(1.8f) }, { "Lifetime Random", N(0.6f) }, { "Speed", N(17.0f) }, { "Speed Random", N(0.75f) }, { "Spread", N(20.0f) }, { "Size", N(0.05f) } }),
				s.Add("Geo.ParticleForces", -660.0f, 0.0f, { { "Gravity", N(1.0f) }, { "Drag", N(0.7f) } }),
				s.Add("Geo.ParticleCollide", -460.0f, 0.0f, { { "Bounce", N(0.45f) } }),
				s.OverLife(260.0f, 0.0f, "0:1,0.9,0.6,1;0.6:1,0.45,0.1,1;1:0.5,0.05,0,0", nullptr),
				s.Add("Geo.ParticleSprite", 480.0f, 0.0f, { { "Intensity", N(10.0f) } }, { { "Shading", "Additive" } }),
				s.Add("Geo.ParticleTrail", 700.0f, 0.0f, { { "Length", N(0.14f) }, { "Width", N(0.9f) } }) });
			const ID ring = s.Add("Geo.CurveCircle", -1140.0f, 700.0f, { { "Radius", N(0.6f) }, { "Resolution", N(64.0f) } });
			const ID e = s.Add("Geo.ParticleEmitter", -900.0f, 700.0f, { { "Rate", no }, { "Burst", N(200.0f) }, { "Loop", no }, { "Duration", N(0.2f) }, { "Lifetime", N(1.1f) }, { "Speed", N(13.0f) }, { "Speed Random", N(0.2f) }, { "Spread", N(4.0f) }, { "Size", N(0.8f) } });
			s.Link(ring, "Curve", e, "Source");
			// Away from the middle: the place itself is the direction
			s.Link(s.Add("Geo.Position", -1140.0f, 1000.0f), "Position", e, "Direction");
			const ID wave = s.Chain({ e, s.Add("Geo.ParticleForces", -660.0f, 700.0f, { { "Drag", N(2.6f) } }),
				s.OverLife(260.0f, 700.0f, "0:0.5,0.45,0.4,0.45;1:0.5,0.47,0.44,0", "0,0.5;1,1"),
				s.Add("Geo.ParticleSprite", 480.0f, 700.0f, { { "Break Up", N(0.6f) }, { "Softness", N(0.5f) } }, { { "Shading", "Lit" } }) });
			s.Finish({ wave, dust, fire, sparks }, 940.0f);
		}

		void Portal(NodeGraph& graph) {
			Sketch s(graph);
			s.PlaceInput(-1400.0f, 0.0f);
			s.Parameter("Radius", PinType::Float, N(1.2f), { 0.1f, 20.0f });
			const ID in = s.Parameter("Color", PinType::Color, { 0.25f, 0.55f, 1.0f, 1.0f });
			// Standing: the circle lies on the floor and is turned with everything born from it
			const ID ring = s.Add("Geo.CurveCircle", -1140.0f, 0.0f, { { "Resolution", N(96.0f) } });
			const ID turn = s.Add("Geo.TransformGeometry", -1140.0f, 260.0f, { { "Rotation", V(1.5707963f, 0.0f, 0.0f) } });
			s.Link(in, "Radius", ring, "Radius");
			s.Link(ring, "Curve", turn, "Geometry");
			const auto emitter = [&](float y, Sketch::Values values) {
				const ID e = s.Add("Geo.ParticleEmitter", -900.0f, y, values);
				s.Link(turn, "Geometry", e, "Source");
				s.Link(in, "Color", e, "Color");
				return e;
			};
			const glm::vec4 axis = V(0.0f, 0.0f, 1.0f);
			const ID rim = s.Chain({ emitter(-700.0f, { { "Rate", N(900.0f) }, { "Max Particles", N(2000.0f) }, { "Lifetime", N(0.9f) }, { "Speed", N(0.3f) }, { "Spread", N(180.0f) }, { "Size", N(0.07f) } }),
				s.Add("Geo.ParticleVortex", -660.0f, -700.0f, { { "Axis", axis }, { "Strength", N(9.0f) }, { "Pull", N(5.0f) } }),
				s.Add("Geo.ParticleTurbulence", -460.0f, -700.0f, { { "Strength", N(4.0f) }, { "Size", N(0.5f) } }),
				s.OverLife(260.0f, -700.0f, "0:1,1,1,0;0.1:1,1,1,1;1:0.4,0.3,1,0", nullptr),
				s.Add("Geo.ParticleSprite", 480.0f, -700.0f, { { "Intensity", N(2.5f) } }, { { "Shading", "Additive" } }),
				s.Add("Geo.ParticleTrail", 700.0f, -700.0f, { { "Length", N(0.35f) }, { "Width", N(0.6f) }, { "Points", N(16.0f) } }) });
			const ID inside = s.Chain({ emitter(0.0f, { { "Rate", N(120.0f) }, { "Max Particles", N(400.0f) }, { "Lifetime", N(1.6f) }, { "Speed", N(0.0f) }, { "Size", N(0.5f) }, { "Spin", N(60.0f) } }),
				s.Add("Geo.ParticleVortex", -660.0f, 0.0f, { { "Axis", axis }, { "Strength", N(2.5f) }, { "Pull", N(2.2f) } }),
				s.OverLife(260.0f, 0.0f, "0:0.6,0.6,1,0;0.3:0.5,0.5,1,0.25;1:0.2,0.1,0.8,0", "0,0.4;1,1"),
				s.Add("Geo.ParticleSprite", 480.0f, 0.0f, { { "Intensity", N(1.2f) }, { "Break Up", N(0.7f) } }, { { "Shading", "Additive" } }) });
			s.Finish({ inside, rim }, 940.0f);
		}

		void Burning(NodeGraph& graph) {
			Sketch s(graph);
			s.PlaceInput(-1600.0f, 0.0f);
			s.Parameter("Flames", PinType::Float, N(500.0f), { 0.0f, 10000.0f });
			const ID in = s.Parameter("Flame Size", PinType::Float, N(0.3f), { 0.01f, 5.0f });
			const auto times = [&](const char* what, float by, float y) {
				const ID n = s.Add("Geo.Math", -1160.0f, y, { { "B", N(by) } }, { { "Operation", "Multiply" } });
				s.Link(in, what, n, "A");
				return n;
			};
			const auto emitter = [&](float y, Sketch::Values values) {
				const ID e = s.Add("Geo.ParticleEmitter", -900.0f, y, values);
				s.Link(in, "Geometry", e, "Source");
				return e;
			};
			const ID fire = emitter(0.0f, { { "Max Particles", N(10000.0f) }, { "Lifetime", N(0.8f) }, { "Inherit Velocity", N(0.3f) }, { "Spin", N(60.0f) } });
			s.Link(in, "Flames", fire, "Rate");
			s.Link(in, "Flame Size", fire, "Size");
			// (out of the surface: half of a flame would be inside)
			s.Link(times("Flame Size", 2.0f, 200.0f), "Value", fire, "Speed");
			const ID flames = s.Chain({ fire,
				s.Add("Geo.ParticleForces", -660.0f, 0.0f, { { "Gravity", N(-0.35f) }, { "Drag", N(1.0f) } }),
				s.Add("Geo.ParticleTurbulence", -460.0f, 0.0f, { { "Strength", N(2.5f) }, { "Size", N(0.5f) }, { "Speed", N(1.2f) } }),
				s.OverLife(260.0f, 0.0f, kFire, "0,0.6;0.3,1;1,0.2"),
				s.Add("Geo.ParticleSprite", 480.0f, 0.0f, { { "Intensity", N(1.8f) }, { "Break Up", N(0.95f) }, { "Softness", N(0.15f) } }) });
			const ID fumes = emitter(700.0f, { { "Max Particles", N(2000.0f) }, { "Lifetime", N(3.5f) }, { "Speed", N(0.3f) }, { "Spin", N(20.0f) } });
			s.Link(times("Flames", 0.06f, 640.0f), "Value", fumes, "Rate");
			s.Link(times("Flame Size", 2.0f, 860.0f), "Value", fumes, "Size");
			const ID smoke = s.Chain({ fumes,
				s.Add("Geo.ParticleForces", -660.0f, 700.0f, { { "Drag", N(0.8f) }, { "Wind", V(0.3f, 1.4f, 0.0f) } }),
				s.Add("Geo.ParticleTurbulence", -460.0f, 700.0f, { { "Strength", N(1.0f) } }),
				s.OverLife(260.0f, 700.0f, kSmoke, "0,0.4;1,1"),
				s.Add("Geo.ParticleSprite", 480.0f, 700.0f, { { "Break Up", N(0.8f) } }, { { "Shading", "Lit" } }) });
			s.Finish({ smoke, flames }, 940.0f, true);
		}
	}

	const std::vector<ParticleEffectGraph>& ParticleEffectGraphs() {
		static const std::vector<ParticleEffectGraph> graphs = {
			{ "Simple", "One emitter with gravity and a color along its life", false, Simple },
			{ "Campfire", "Flames, smoke and embers with trails, born from a disc", false, Campfire },
			{ "Explosion", "Fire, smoke, sparks that bounce and a ring of dust, all at once", false, Explosion },
			{ "Portal", "Particles that turn round a ring. Radius and Color are set per entity", false, Portal },
			{ "Burning", "The mesh of the entity on fire. Flames (per second) and Flame Size are set per entity", true, Burning },
		};
		return graphs;
	}

}
