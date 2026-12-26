#include "../Suite.h"
#include "stpch.h"

#include "Geometry/Asset/ParticleEffectGraphs.h"
#include "Geometry/Data/GeoMath.h"
#include "Geometry/Evaluation/GeometryEvaluator.h"
#include "Geometry/Nodes/NodeDefinitions.h"
#include "Geometry/Operations/CurveOperations.h"
#include "Geometry/Operations/MeshPrimitives.h"
#include "Geometry/Operations/ParticleOperations.h"

#include "Graph/ImageSampler.h"

#include <cstdio>
#include <set>

// Particle emitters made with geometry nodes: where particles are born, what the nodes change, joins, instances

// The nodes link with it, but no test reads an image (the real one needs a project)
namespace Lunex::Graph::ImageSampler {
	std::shared_ptr<const Image> Load(const std::string&) { return nullptr; }
	glm::vec4 Sample(const Image&, const glm::vec2&, Interpolation, Extension) { return glm::vec4(0.0f); }
}

namespace {

	using namespace Lunex;
	using namespace Lunex::Geo;
	using namespace Lunex::Graph;
	int s_Passed = 0, s_Failed = 0;
	void Check(bool ok, const char* what) {
		if (ok) { s_Passed++; return; }
		s_Failed++;
		std::printf("  FAIL %s\n", what);
	}
	bool Near(float a, float b, float e = 1e-3f) { return std::abs(a - b) <= e; }
	bool Near(const glm::vec3& a, const glm::vec3& b, float e = 1e-3f) { return glm::length(a - b) <= e; }

	struct TestGraph {
		NodeGraph Graph{ &GeometryNodes::Registry() };
		ID Out = 0;
		TestGraph() {
			GeometryNodes::InitializeGraph(Graph);
			for (const Node& n : Graph.GetNodes()) if (n.TypeName == GroupOutputType) Out = n.NodeID;
			Graph.RemoveLink(Graph.GetLinkInto(Graph.FindNode(Out)->FindInput("Geometry")->PinID)->LinkID);
		}
		ID Add(const char* type) { return Graph.AddNode(type)->NodeID; }
		void Set(ID node, const char* pin, const glm::vec4& v) { Graph.FindNode(node)->FindInput(pin)->DefaultValue = v; }
		void Set(ID node, const char* pin, float v) { Set(node, pin, glm::vec4(v)); }
		void Link(ID a, const char* output, ID b, const char* input) { Graph.Connect(Graph.FindNode(a)->FindOutput(output)->PinID, Graph.FindNode(b)->FindInput(input)->PinID); }
		std::vector<ParticleEmitter> Run(ID last, const char* output = "Particles") {
			Link(last, output, Out, "Geometry");
			Result = GeometryNodes::Evaluate(Graph, {});
			return RealizeEmitters(Result.Geometry);
		}
		GeometryNodes::EvaluationResult Result;
	};

	void TestBirths() {
		float jitter = 0.0f;
		GeometrySet none;
		GeometrySet points = ParticleOperations::BirthPoints(none, true, 1000, 0, jitter);
		Check(points.Points()->Count() == 1 && Near(points.Points()->Positions[0], glm::vec3(0.0f)) && jitter == 0.0f, "nothing given: one point at the origin");

		GeometrySet cube;
		cube.SetMesh(MeshPrimitives::Cube(glm::vec3(2.0f), 2, 2, 2));
		points = ParticleOperations::BirthPoints(cube, true, 2000, 0, jitter);
		const size_t n = points.Points()->Count();
		Check(n > 1900 && n < 2100, "a surface is sampled about as many times as asked");
		bool on = true;
		for (const glm::vec3& p : points.Points()->Positions) on = on && Near(std::max({ std::abs(p.x), std::abs(p.y), std::abs(p.z) }), 1.0f);
		Check(on, "every sample is on the surface");
		Check(jitter > 0.0f && jitter < 0.1f, "the space between samples is small");
		points = ParticleOperations::BirthPoints(cube, false, 2000, 0, jitter);
		Check(points.Points()->Count() == cube.Mesh()->PointCount() && jitter == 0.0f, "vertices: one place each");

		GeometrySet lines;
		lines.CurvesForWrite().AddCurve({ glm::vec3(0.0f), glm::vec3(3.0f, 0.0f, 0.0f) }, false);
		lines.CurvesForWrite().AddCurve({ glm::vec3(0.0f, 5.0f, 0.0f), glm::vec3(1.0f, 5.0f, 0.0f) }, false);
		points = ParticleOperations::BirthPoints(lines, true, 400, 0, jitter);
		int first = 0;
		for (const glm::vec3& p : points.Points()->Positions) first += p.y < 1.0f;
		Check(points.Points()->Count() == 400 && first == 300, "curves share the places by their length");
	}

	void TestNodes() {
		TestGraph g;
		const ID emitter = g.Add("Geo.ParticleEmitter"), forces = g.Add("Geo.ParticleForces"), vortex = g.Add("Geo.ParticleVortex");
		g.Set(emitter, "Speed", 4.0f); g.Set(emitter, "Rate", 10.0f); g.Set(emitter, "Color", { 0.5f, 1.0f, 0.0f, 1.0f });
		g.Set(emitter, "Spin", 10.0f); g.Set(emitter, "Spin Random", 1.0f); g.Set(emitter, "Rotation Random", 0.0f);
		g.Set(forces, "Gravity", 2.0f); g.Set(vortex, "Axis", { 0.0f, 0.0f, 3.0f, 0.0f });
		g.Link(emitter, "Particles", forces, "Particles");
		g.Link(forces, "Particles", vortex, "Particles");
		// Color and size along the life
		const ID over = g.Add("Geo.ParticleOverLife"), life = g.Add("Geo.ParticleLife"), ramp = g.Add("Geo.ColorRamp"), curve = g.Add("Geo.FloatCurve");
		g.Graph.FindNode(ramp)->Properties["Stops"] = "0:1,0,0,1;1:0,0,1,0";
		g.Graph.FindNode(curve)->Properties["Curve V"] = "0,1;1,0";
		g.Link(vortex, "Particles", over, "Particles");
		g.Link(life, "Life", ramp, "Factor"); g.Link(ramp, "Color", over, "Color");
		g.Link(life, "Life", curve, "Value"); g.Link(curve, "Value", over, "Size");
		const auto emitters = g.Run(over);
		Check(emitters.size() == 1 && g.Result.Errors.empty(), "one emitter comes out, without errors");
		if (emitters.size() != 1) return;
		const ParticleEmitter& e = emitters[0];
		Check(e.Key == emitter && e.Rate == 10.0f, "it keeps the node that made it and its settings");
		Check(e.Births->size() == 1 && Near((*e.Births)[0].Velocity, glm::vec3(0.0f, 4.0f, 0.0f)), "without a source it goes up at Speed");
		Check(Near(glm::vec3((*e.Births)[0].Color), glm::vec3(0.5f, 1.0f, 0.0f)), "and has its color");
		Check(Near(e.Spin.x, -10.0f) && Near(e.Spin.y, 10.0f) && e.Rotation.x == e.Rotation.y, "Spin Random 1 turns both ways");
		Check(e.Gravity == 2.0f && e.Forces.size() == 1 && Near(e.Forces[0].Axis, glm::vec3(0.0f, 0.0f, 1.0f)), "the forces add up along the chain");
		Check(Near(e.ColorOverLife[0].r, 1.0f) && Near(e.ColorOverLife[63].b, 1.0f) && Near(e.ColorOverLife[63].a, 0.0f), "the ramp is read along the life");
		Check(Near(e.SizeOverLife[0], 1.0f) && Near(e.SizeOverLife[63], 0.0f) && Near(e.SizeOverLife[31], 1.0f - 31.0f / 63.0f, 0.02f), "and the curve");
	}

	void TestFields() {
		// Speed changes from place to place; a selection leaves places out
		TestGraph g;
		const ID line = g.Add("Geo.CurveLine"), emitter = g.Add("Geo.ParticleEmitter"), position = g.Add("Geo.Position"), xyz = g.Add("Geo.SeparateXYZ");
		g.Set(line, "Start", glm::vec4(0.0f)); g.Set(line, "End", { 1.0f, 0.0f, 0.0f, 0.0f });
		g.Link(line, "Curve", emitter, "Source");
		g.Link(position, "Position", xyz, "Vector");
		g.Link(xyz, "X", emitter, "Speed");
		const auto emitters = g.Run(emitter);
		Check(emitters.size() == 1, "an emitter from a curve");
		if (emitters.empty()) return;
		bool grows = true;
		for (const ParticleBirth& b : *emitters[0].Births) grows = grows && Near(glm::length(b.Velocity), b.Position.x, 1e-2f);
		Check(grows, "a field gives each place its speed");
	}

	void TestJoinAndInstances() {
		TestGraph g;
		const ID a = g.Add("Geo.ParticleEmitter"), b = g.Add("Geo.ParticleEmitter"), join = g.Add("Geo.JoinGeometry"), move = g.Add("Geo.TransformGeometry");
		g.Link(a, "Particles", join, "Geometry"); g.Link(b, "Particles", join, "Geometry");
		g.Link(join, "Geometry", move, "Geometry");
		g.Set(move, "Translation", { 0.0f, 3.0f, 0.0f, 0.0f }); g.Set(move, "Scale", { 2.0f, 2.0f, 2.0f, 0.0f });
		auto emitters = g.Run(move, "Geometry");
		Check(emitters.size() == 2 && emitters[0].Key == a && emitters[1].Key == b, "Join Geometry keeps both, in order");
		if (emitters.size() == 2) {
			const ParticleBirth& birth = (*emitters[0].Births)[0];
			Check(Near(birth.Position, glm::vec3(0.0f, 3.0f, 0.0f)) && Near(birth.Velocity.y, 2.0f) && Near(birth.Size, 0.2f), "Transform Geometry moves and scales them");
		}

		TestGraph i;
		const ID points = i.Add("Geo.Grid"), emitter = i.Add("Geo.ParticleEmitter"), place = i.Add("Geo.InstanceOnPoints");
		i.Set(points, "Vertices X", 3.0f); i.Set(points, "Vertices Y", 3.0f);
		i.Set(emitter, "Rate", 5.0f); i.Set(emitter, "Max Particles", 100.0f);
		i.Link(points, "Mesh", place, "Points"); i.Link(emitter, "Particles", place, "Instance");
		emitters = i.Run(place, "Instances");
		Check(emitters.size() == 1, "instances of an emitter are one emitter");
		if (emitters.size() != 1) return;
		std::set<std::pair<int, int>> places;
		for (const ParticleBirth& p : *emitters[0].Births) places.insert({ static_cast<int>(std::round(p.Position.x * 100.0f)), static_cast<int>(std::round(p.Position.z * 100.0f)) });
		Check(places.size() == 9 && Near(emitters[0].Rate, 45.0f) && emitters[0].MaxParticles == 900, "born in the nine places, with nine times the rate");
	}

	void TestStarters() {
		for (const auto& effect : GeometryNodes::ParticleEffectGraphs()) {
			NodeGraph graph(&GeometryNodes::Registry());
			GeometryNodes::InitializeGraph(graph);
			effect.Build(graph);
			GeometryNodes::EvaluationSettings settings;
			if (effect.OnMesh) settings.Inputs["Geometry"].Geometry.SetMesh(MeshPrimitives::Cube(glm::vec3(1.0f), 2, 2, 2));
			const auto result = GeometryNodes::Evaluate(graph, settings);
			const auto emitters = RealizeEmitters(result.Geometry);
			bool births = !emitters.empty();
			for (const ParticleEmitter& e : emitters) births = births && e.Births && !e.Births->empty();
			if (!births || !result.Errors.empty()) std::printf("  in %s: %s\n", effect.Name, result.Errors.empty() ? "no particles" : result.Errors[0].Text.c_str());
			Check(births && result.Errors.empty(), "every starter effect makes particles without errors");
			Check(!effect.OnMesh || result.Geometry.HasMesh(), "the mesh stays when the effect is on it");
		}
	}

	// A node with the sockets of a file: they stay, with their links, while what the file says is not known
	void TestSockets() {
		static bool known = true, two = true;
		known = two = true;
		NodeRegistry registry;
		NodeTypeInfo value;
		value.TypeName = "Value";
		value.Build = [](Node& n) { Pin p; p.Name = "Out"; p.Type = PinType::Float; n.Outputs = { p }; };
		registry.Register(value);
		NodeTypeInfo file;
		file.TypeName = "File";
		file.Sockets = [](Node& n) {
			if (!known) return false;
			for (const char* name : { "A", "B" }) {
				if (!two && name[0] == 'B') continue;
				Pin p; p.Name = name; p.Type = PinType::Float;
				n.Inputs.push_back(p);
			}
			return true;
		};
		registry.Register(file);
		NodeGraph graph(&registry);
		const ID from = graph.AddNode("Value")->NodeID, to = graph.AddNode("File")->NodeID;
		graph.SyncSocketsDeep();
		Check(graph.FindNode(to)->Inputs.size() == 2, "the sockets of the file");
		for (const char* name : { "A", "B" }) graph.Connect(graph.FindNode(from)->Outputs[0].PinID, graph.FindNode(to)->FindInput(name)->PinID);
		known = false;
		Check(!graph.SyncSocketsDeep() && graph.FindNode(to)->Inputs.size() == 2 && graph.GetLinks().size() == 2, "a file that cannot be read takes nothing away");
		known = true;
		two = false;
		Check(graph.SyncSocketsDeep() && graph.FindNode(to)->Inputs.size() == 1 && graph.GetLinks().size() == 1, "a value taken out of it goes with its link");
	}

	int Run() {
		TestSockets();
		TestBirths();
		TestNodes();
		TestFields();
		TestJoinAndInstances();
		TestStarters();
		std::printf("Particle nodes: %d passed, %d failed\n", s_Passed, s_Failed);
		return s_Failed;
	}

	static LunexTests::Registrar s_Registrar("ParticleNodes", Run);

}
