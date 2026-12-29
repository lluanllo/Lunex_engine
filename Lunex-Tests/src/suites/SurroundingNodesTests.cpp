#include "../Suite.h"
#include "stpch.h"

#include "Geometry/Asset/CurveGraphs.h"
#include "Geometry/Data/MeshSearch.h"
#include "Geometry/Evaluation/GeometryEvaluator.h"
#include "Geometry/Nodes/NodeDefinitions.h"
#include "Geometry/Operations/MeshPrimitives.h"
#include "Terrain/Heightfield.h"

#include <chrono>
#include <cstdio>
#include <random>

// What is around: the search in a mesh against looking at every triangle, and the nodes that use it (Raycast, Geometry
// Proximity, Sample Nearest Surface), Sample Terrain and Fracture Mesh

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
		GeometryNodes::EvaluationSettings Settings;
		GeometryNodes::EvaluationResult Result;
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
		const GeometrySet& Run(ID last, const char* output = "Geometry") {
			Link(last, output, Out, "Geometry");
			Result = GeometryNodes::Evaluate(Graph, Settings);
			return Result.Geometry;
		}
	};

	// A ball of random bumps: no two triangles alike
	GeoMesh Rock() {
		GeoMesh mesh = MeshPrimitives::UVSphere(1.0f, 48, 32);
		std::mt19937 random(7);
		std::uniform_real_distribution<float> bump(0.8f, 1.2f);
		for (glm::vec3& p : mesh.Positions) p *= bump(random);
		return mesh;
	}

	void TestSearch() {
		const GeoMesh rock = Rock();
		const MeshSearch search(rock);
		std::mt19937 random(3);
		std::uniform_real_distribution<float> any(-2.0f, 2.0f);
		// Against a tree of one triangle each: the same answers without any box ruled out
		std::vector<MeshSearch> alone;
		for (size_t f = 0; f < rock.FaceCount(); f++) {
			GeoMesh one;
			std::vector<int> corners;
			for (int i = 0; i < rock.FaceSize(f); i++) corners.push_back(one.AddPoint(rock.Positions[rock.CornerPoints[rock.FaceStart(f) + i]]));
			one.AddFace(corners.data(), corners.size());
			alone.emplace_back(one);
		}
		int rays = 0, places = 0, hits = 0;
		for (int i = 0; i < 300; i++) {
			const glm::vec3 from(any(random), any(random), any(random)), way(any(random), any(random), any(random));
			float ray = 1e30f, close = 1e30f;
			for (const MeshSearch& s : alone) {
				if (const auto h = s.Raycast(from, way, 100.0f); h.Found) ray = std::min(ray, h.Distance);
				if (const auto h = s.Closest(from); h.Found) close = std::min(close, h.Distance);
			}
			const auto h = search.Raycast(from, way, 100.0f);
			hits += h.Found;
			if (h.Found == (ray < 1e29f) && (!h.Found || (Near(h.Distance, ray, 1e-4f) && Near(h.Position, from + glm::normalize(way) * h.Distance)))) rays++;
			const auto c = search.Closest(from);
			if (c.Found && Near(c.Distance, close, 1e-4f) && Near(glm::length(c.Position - from), c.Distance, 1e-4f)) places++;
		}
		Check(rays == 300 && hits > 30, "300 rays: the same hits as looking at every face");
		Check(places == 300, "300 points: the same closest places as looking at every face");
		Check(!search.Raycast(glm::vec3(0.0f, 5.0f, 0.0f), glm::vec3(0.0f, -1.0f, 0.0f), 1.0f).Found, "nothing further than asked");
		Check(!search.Raycast(glm::vec3(0.0f), glm::vec3(0.0f), 1.0f).Found, "a ray without a direction hits nothing");
		const MeshSearch none{ GeoMesh{} };
		Check(none.Empty() && !none.Closest(glm::vec3(0.0f)).Found && !none.Raycast(glm::vec3(0.0f), glm::vec3(1.0f), 1.0f).Found, "an empty mesh gives nothing");
		// All its triangles in the same place: it cannot be halved
		GeoMesh same;
		const int a = same.AddPoint({ 0, 0, 0 }), b = same.AddPoint({ 1, 0, 0 }), c = same.AddPoint({ 0, 0, 1 });
		for (int i = 0; i < 100; i++) same.AddFace({ a, b, c });
		Check(Near(MeshSearch(same).Closest(glm::vec3(0.2f, 1.0f, 0.2f)).Distance, 1.0f), "a hundred equal triangles");
	}

	void TestRaycast() {
		TestGraph g;
		const ID points = g.Add("Geo.Grid"), target = g.Add("Geo.Cube"), ray = g.Add("Geo.Raycast"), set = g.Add("Geo.SetPosition"), up = g.Add("Geo.TransformGeometry");
		g.Set(points, "Size X", 4.0f); g.Set(points, "Size Y", 4.0f); g.Set(points, "Vertices X", 9.0f); g.Set(points, "Vertices Y", 9.0f);
		g.Set(target, "Size", glm::vec4(2.0f));
		g.Link(points, "Mesh", up, "Geometry"); g.Set(up, "Translation", { 0.0f, 5.0f, 0.0f, 0.0f });
		g.Link(target, "Mesh", ray, "Target Geometry");
		g.Link(up, "Geometry", set, "Geometry"); g.Link(ray, "Hit Position", set, "Position");
		const GeometrySet& out = g.Run(set);
		int laid = 0, stay = 0;
		if (out.Mesh()) for (const glm::vec3& p : out.Mesh()->Positions) {
			const float side = std::max(std::abs(p.x), std::abs(p.z));
			if (side < 0.99f && Near(p.y, 1.0f)) laid++;
			if (side > 1.01f && Near(p.y, 5.0f)) stay++;
		}
		Check(g.Result.Errors.empty() && laid == 9 && stay == 81 - 25, "a grid falls on a cube, and what misses it stays");
	}

	void TestProximityAndSample() {
		TestGraph g;
		const ID points = g.Add("Geo.Grid"), line = g.Add("Geo.CurveLine"), close = g.Add("Geo.Proximity"), move = g.Add("Geo.SetPosition"), join = g.Add("Geo.CombineXYZ");
		g.Set(points, "Size X", 4.0f); g.Set(points, "Size Y", 4.0f); g.Set(points, "Vertices X", 5.0f); g.Set(points, "Vertices Y", 5.0f);
		g.Set(line, "Start", { -10.0f, 0.0f, 0.0f, 0.0f }); g.Set(line, "End", { 10.0f, 0.0f, 0.0f, 0.0f });
		g.Link(line, "Curve", close, "Target");
		g.Link(close, "Distance", join, "Y");
		g.Link(points, "Mesh", move, "Geometry"); g.Link(join, "Vector", move, "Offset");
		const GeometrySet& out = g.Run(move);
		bool right = out.HasMesh();
		if (out.Mesh()) for (const glm::vec3& p : out.Mesh()->Positions) right = right && Near(p.y, std::abs(p.z));
		Check(right, "the distance to a curve is to its line, not to its points");

		TestGraph s;
		const ID from = s.Add("Geo.Grid"), to = s.Add("Geo.Grid"), position = s.Add("Geo.Position"), xyz = s.Add("Geo.SeparateXYZ"), sample = s.Add("Geo.SampleNearestSurface"), lift = s.Add("Geo.SetPosition"), y = s.Add("Geo.CombineXYZ");
		for (const ID grid : { from, to }) { s.Set(grid, "Size X", 2.0f); s.Set(grid, "Size Y", 2.0f); }
		s.Set(from, "Vertices X", 7.0f); s.Set(from, "Vertices Y", 7.0f); s.Set(to, "Vertices X", 2.0f); s.Set(to, "Vertices Y", 2.0f);
		s.Link(to, "Mesh", sample, "Mesh"); s.Link(position, "Position", xyz, "Vector"); s.Link(xyz, "X", sample, "Value Float");
		s.Link(sample, "Value Float", y, "Y"); s.Link(from, "Mesh", lift, "Geometry"); s.Link(y, "Vector", lift, "Offset");
		const GeometrySet& sampled = s.Run(lift);
		right = sampled.HasMesh();
		if (sampled.Mesh()) for (const glm::vec3& p : sampled.Mesh()->Positions) right = right && Near(p.y, p.x);
		Check(right && s.Result.Errors.empty(), "a value of the corners is mixed over the face");
	}

	void TestTerrain() {
		auto heights = std::make_shared<Terrain::Heightfield>(33, 32.0f);
		for (int z = 0; z < 33; z++) for (int x = 0; x < 33; x++) heights->Set(x, z, static_cast<float>(x) * 0.5f);   // a ramp: half a metre each metre
		TestGraph g;
		const ID points = g.Add("Geo.Grid"), ground = g.Add("Geo.SampleTerrain"), set = g.Add("Geo.SetPosition");
		g.Set(points, "Size X", 4.0f); g.Set(points, "Size Y", 4.0f); g.Set(points, "Vertices X", 5.0f); g.Set(points, "Vertices Y", 5.0f);
		g.Link(points, "Mesh", set, "Geometry"); g.Link(ground, "Ground", set, "Position");
		std::string asked = "-";
		g.Settings.ObjectTerrain = [&](const std::string& name, GeometryNodes::TerrainOfScene& terrain) {
			asked = name;
			terrain.Heights = heights;
			terrain.Transform[3] = glm::vec4(10.0f, 2.0f, 0.0f, 1.0f);
			return true;
		};
		const GeometrySet& out = g.Run(set);
		bool right = out.HasMesh();
		if (out.Mesh()) for (const glm::vec3& p : out.Mesh()->Positions) right = right && Near(p.y, 2.0f + (p.x - 10.0f + 16.0f) * 0.5f);
		Check(right && asked.empty() && g.Result.Errors.empty(), "a grid is laid on a ramp that is somewhere else");
		g.Settings.ObjectTerrain = nullptr;
		Check(GeometryNodes::Evaluate(g.Graph, g.Settings).Errors.size() == 1, "without a terrain it says so");
	}

	void TestFracture() {
		TestGraph g;
		const ID cube = g.Add("Geo.Cube"), fracture = g.Add("Geo.FractureMesh");
		g.Set(cube, "Size", glm::vec4(2.0f));
		g.Link(cube, "Mesh", fracture, "Mesh"); g.Set(fracture, "Pieces", 12.0f);
		const GeometrySet& out = g.Run(fracture, "Instances");
		Check(out.HasInstances() && out.InstancesData()->Count() >= 12 && g.Result.Errors.empty(), "a cube in twelve pieces, an instance each");
		const GeometrySet all = Realize(out);
		float volume = 0.0f;
		glm::vec3 mn(1e9f), mx(-1e9f);
		if (const GeoMesh* mesh = all.Mesh())
			for (size_t f = 0; f < mesh->FaceCount(); f++) {
				const int* c = mesh->CornerPoints.data() + mesh->FaceStart(f);
				volume += glm::dot(mesh->Positions[c[0]], glm::cross(mesh->Positions[c[1]], mesh->Positions[c[2]])) / 6.0f;
				for (int i = 0; i < 3; i++) { mn = glm::min(mn, mesh->Positions[c[i]]); mx = glm::max(mx, mesh->Positions[c[i]]); }
			}
		Check(Near(volume, 8.0f, 0.02f), "together they have the volume of the cube");
		Check(Near(mn, glm::vec3(-1.0f)) && Near(mx, glm::vec3(1.0f)), "each one is where it was");
		Check(all.Mesh() && all.Mesh()->FaceAttributes.Has("inside"), "the cut faces are marked");
	}

	void TestGas() {
		TestGraph g;
		const ID emitter = g.Add("Geo.ParticleEmitter"), gas = g.Add("Geo.ParticleGas");
		g.Link(emitter, "Particles", gas, "Particles"); g.Set(gas, "Smoke", 0.5f);
		const auto emitters = RealizeEmitters(g.Run(gas, "Particles"));
		Check(emitters.size() == 1 && emitters[0].Gas.Flow > 0.0f && Near(emitters[0].Gas.Smoke, 0.5f) && !emitters[0].ShowSprite, "an emitter that feeds the gas and is not drawn");
	}

	// The Nature node: what the scene makes of its recipe, whole or as an instance to put on points
	void TestNature() {
		TestGraph g;
		const ID nature = g.Add("Geo.Nature");
		g.Graph.FindNode(nature)->FindInput("Recipe")->StringValue = "Nature/Oak.lunature";
		g.Set(nature, "Variation", 3.0f);
		g.Run(nature);
		Check(!g.Result.Errors.empty(), "without a scene to make it, it says so");
		std::string asked;
		int variation = 0;
		g.Settings.Nature = [&](const std::string& recipe, int which, float, float, GeometrySet& made) { asked = recipe; variation = which; made.SetMesh(MeshPrimitives::Cube(glm::vec3(1.0f), 2, 2, 2)); return true; };
		g.Run(nature);
		Check(g.Result.Errors.empty() && asked == "Nature/Oak.lunature" && variation == 3 && g.Result.Geometry.HasMesh() && g.Result.Geometry.Mesh()->Positions.size() == 8, "the plant comes out as a mesh");
		g.Set(nature, "As Instance", 1.0f);
		g.Run(nature);
		Check(g.Result.Errors.empty() && !g.Result.Geometry.HasMesh() && g.Result.Geometry.HasInstances() && g.Result.Geometry.InstancesData()->Count() == 1, "or as one instance");
	}

	// What the starters for curves make, on flat ground and on a slope
	void TestCurveGraphs() {
		auto heights = std::make_shared<Terrain::Heightfield>(33, 64.0f);
		for (int z = 0; z < 33; z++) for (int x = 0; x < 33; x++) heights->Set(x, z, static_cast<float>(x) * 0.5f);   // a quarter of a metre each metre
		for (const auto& starter : GeometryNodes::CurveGraphs())
			for (const bool ground : { false, true }) {
				NodeGraph graph(&GeometryNodes::Registry());
				GeometryNodes::InitializeGraph(graph);
				starter.Build(graph, ground);
				Curves curve;
				curve.AddCurve({ { -8, 0, 0 }, { -3, 0, 0.5f }, { 3, 0, 0.3f }, { 8, 0, 1 } }, false);   // (a turn tighter than half the road would fold it)
				GeometryNodes::EvaluationSettings settings;
				settings.Inputs["Geometry"].Geometry.SetCurves(curve);
				settings.Inputs["Geometry"].Geometry.SetMesh(MeshPrimitives::Cube(glm::vec3(20.0f), 2, 2, 2));   // (left out)
				settings.Inputs["Terrain"].Text = "Hills";
				settings.ObjectTerrain = [&](const std::string& name, GeometryNodes::TerrainOfScene& terrain) { terrain.Heights = heights; return name == "Hills"; };
				const auto result = GeometryNodes::Evaluate(graph, settings);
				if (!result.Errors.empty()) std::printf("  in %s: %s\n", starter.Name, result.Errors[0].Text.c_str());
				Check(result.Errors.empty(), "a curve starter without errors");
				const auto emitters = RealizeEmitters(result.Geometry);
				if (starter.Burns) { Check(emitters.size() == 1 && emitters[0].Gas.Flow > 0.0f && emitters[0].Births && emitters[0].Births->size() > 50, "fire is born along the curve"); continue; }
				const GeometrySet all = Realize(result.Geometry);
				glm::vec3 mn(1e9f), mx(-1e9f);
				if (all.Mesh()) for (const glm::vec3& p : all.Mesh()->Positions) { mn = glm::min(mn, p); mx = glm::max(mx, p); }
				Check(all.HasMesh() && mn.x < -7.5f && mn.x > -9.0f && mx.x > 7.5f && mx.x < 9.0f && mn.z > -3.0f && mx.z < 4.0f, "it reaches from one end to the other");
				Check(ground ? mx.y > 8.0f : mx.y < 1.3f, "it is on the ground");
				if (std::string(starter.Name) != "Road") continue;
				// Seen from above, and level (flat) or as steep as the ground
				bool up = true, laid = true;
				const auto normals = all.Mesh()->FaceNormals();
				for (const glm::vec3& n : normals) up = up && n.y > 0.9f;
				if (ground) for (const glm::vec3& p : all.Mesh()->Positions) laid = laid && Near(p.y, heights->HeightAt({ p.x, p.z }) + 0.05f, 1e-2f);
				Check(up, "a road faces up");
				Check(laid, "a road is on the ground from side to side");
			}
	}

	int Run() {
		TestCurveGraphs();
		TestNature();
		TestSearch();
		TestRaycast();
		TestProximityAndSample();
		TestTerrain();
		TestFracture();
		TestGas();
		std::printf("Surrounding nodes: %d passed, %d failed\n", s_Passed, s_Failed);
		return s_Failed;
	}

	static LunexTests::Registrar s_Registrar("SurroundingNodes", Run);

}
