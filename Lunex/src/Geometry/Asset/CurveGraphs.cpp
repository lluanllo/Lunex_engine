#include "stpch.h"
#include "CurveGraphs.h"
#include "GraphSketch.h"

namespace Lunex::GeometryNodes {

	using namespace Graph;

	namespace {
		glm::vec4 N(float v) { return glm::vec4(v); }
		glm::vec4 V(float x, float y, float z) { return { x, y, z, 0.0f }; }

		// The curve of the entity with a point each `length` metres, on its feet when it goes up and down
		Flow Path(Sketch& s, float length, bool upright = true) {
			// (the mesh of the entity comes in too: it is not part of what is made)
			const ID curve = s.Add("Geo.SeparateComponents", -120.0f, 0.0f), points = s.Add("Geo.ResampleCurve", 80.0f, 0.0f, { { "Length", N(length) } }, { { "Mode", "Length" } });
			s.Link(s.In(), "Geometry", curve, "Geometry");
			s.Link(curve, "Curve", points, "Curve");
			if (!upright) return { points, "Curve" };
			const ID up = s.Add("Geo.SetCurveNormal", 260.0f, 0.0f, {}, { { "Mode", "Upright" } });
			s.Link(points, "Curve", up, "Curve");
			return { up, "Curve" };
		}

		// Each point (of the curve or of the mesh) on the ground, `above` it
		Flow OnGround(Sketch& s, Flow in, float x, float above) {
			s.Parameter("Terrain", PinType::String, N(0.0f));
			const ID ground = s.Add("Geo.SampleTerrain", x - 40.0f, 260.0f), set = s.Add("Geo.SetPosition", x + 200.0f, 0.0f, { { "Offset", V(0.0f, above, 0.0f) } });
			s.Link(s.In(), "Terrain", ground, "Object");
			s.Link(in.Node, in.Output, set, "Geometry");
			s.Link(ground, "Ground", set, "Position");
			return { set, "Geometry" };
		}

		Flow Sweep(Sketch& s, Flow path, Flow profile, float x, float y, bool caps) {
			const ID mesh = s.Add("Geo.CurveToMesh", x, y, { { "Fill Caps", N(caps ? 1.0f : 0.0f) } });
			s.Link(path.Node, path.Output, mesh, "Curve");
			s.Link(profile.Node, profile.Output, mesh, "Profile Curve");
			return { mesh, "Mesh" };
		}

		// A bar of `width` x `height` along the path, `side` metres to a side and `up` over it
		Flow Bar(Sketch& s, Flow path, float width, float height, float side, float up, float x, float y) {
			const ID shape = s.Add("Geo.Quadrilateral", x, y + 160.0f, { { "Width", N(width) }, { "Height", N(height) } });
			const ID place = s.Add("Geo.TransformGeometry", x + 200.0f, y + 160.0f, { { "Translation", V(side, 0.0f, up) } });
			s.Link(shape, "Curve", place, "Geometry");
			return Sweep(s, path, { place, "Geometry" }, x + 420.0f, y, true);
		}

		// A box of `size` (across, along, up) standing on the path each so many metres. `spacing`: a node with that number
		Flow Boxes(Sketch& s, Flow path, const glm::vec3& size, Flow spacing, float x, float y) {
			const ID points = s.Add("Geo.CurveToPoints", x, y, {}, { { "Mode", "Length" } });
			const ID box = s.Add("Geo.Cube", x, y + 260.0f, { { "Size", glm::vec4(size, 0.0f) } }), lift = s.Add("Geo.TransformGeometry", x + 200.0f, y + 260.0f, { { "Translation", V(0.0f, 0.0f, size.z * 0.5f) } });
			const ID place = s.Add("Geo.InstanceOnPoints", x + 420.0f, y);
			s.Link(path.Node, path.Output, points, "Curve");
			s.Link(spacing.Node, spacing.Output, points, "Length");
			s.Link(box, "Mesh", lift, "Geometry");
			s.Link(points, "Points", place, "Points");
			s.Link(points, "Rotation", place, "Rotation");
			s.Link(lift, "Geometry", place, "Instance");
			return { place, "Instances" };
		}

		void Road(NodeGraph& graph, bool onTerrain) {
			Sketch s(graph);
			s.PlaceInput(-340.0f, 0.0f);
			s.Parameter("Width", PinType::Float, N(4.0f), { 0.1f, 50.0f });
			const Flow path = Path(s, 1.0f);
			// Several points across, so that it follows the ground from side to side
			const ID line = s.Add("Geo.CurveLine", 200.0f, 300.0f, { { "Start", V(-0.5f, 0.0f, 0.0f) }, { "End", V(0.5f, 0.0f, 0.0f) } });
			const ID across = s.Add("Geo.ResampleCurve", 420.0f, 300.0f, { { "Count", N(7.0f) } });
			const ID width = s.Add("Geo.SetCurveRadius", 420.0f, 0.0f);
			s.Link(line, "Curve", across, "Curve");
			s.Link(path.Node, path.Output, width, "Curve");
			s.Link(s.In(), "Width", width, "Radius");
			Flow road = Sweep(s, { width, "Curve" }, { across, "Curve" }, 660.0f, 0.0f, false);
			if (onTerrain) road = OnGround(s, road, 900.0f, 0.05f);
			s.End({ road }, 1340.0f);
		}

		void Pipe(NodeGraph& graph, bool onTerrain) {
			Sketch s(graph);
			s.PlaceInput(-340.0f, 0.0f);
			s.Parameter("Radius", PinType::Float, N(0.15f), { 0.001f, 10.0f });
			Flow path = Path(s, 0.25f, false);
			if (onTerrain) path = OnGround(s, path, 240.0f, 0.15f);
			const ID circle = s.Add("Geo.CurveCircle", 660.0f, 260.0f, { { "Resolution", N(20.0f) } });
			s.Link(s.In(), "Radius", circle, "Radius");
			s.End({ Sweep(s, path, { circle, "Curve" }, 880.0f, 0.0f, true) }, 1120.0f);
		}

		void Fence(NodeGraph& graph, bool onTerrain) {
			Sketch s(graph);
			s.PlaceInput(-340.0f, 0.0f);
			s.Parameter("Spacing", PinType::Float, N(2.0f), { 0.1f, 50.0f });
			Flow path = Path(s, 0.5f);
			if (onTerrain) path = OnGround(s, path, 440.0f, 0.0f);
			s.End({ Boxes(s, path, { 0.1f, 0.1f, 1.15f }, { s.In(), "Spacing" }, 900.0f, -500.0f),
				Bar(s, path, 0.05f, 0.12f, 0.0f, 0.45f, 900.0f, 0.0f), Bar(s, path, 0.05f, 0.12f, 0.0f, 0.95f, 900.0f, 400.0f) }, 1560.0f);
		}

		void Rails(NodeGraph& graph, bool onTerrain) {
			Sketch s(graph);
			s.PlaceInput(-340.0f, 0.0f);
			s.Parameter("Sleeper Spacing", PinType::Float, N(0.65f), { 0.2f, 10.0f });
			Flow path = Path(s, 0.5f);
			if (onTerrain) path = OnGround(s, path, 440.0f, 0.02f);
			s.End({ Boxes(s, path, { 2.5f, 0.24f, 0.16f }, { s.In(), "Sleeper Spacing" }, 900.0f, -500.0f),
				Bar(s, path, 0.07f, 0.15f, -0.72f, 0.235f, 900.0f, 0.0f), Bar(s, path, 0.07f, 0.15f, 0.72f, 0.235f, 900.0f, 400.0f) }, 1560.0f);
		}

		void Fire(NodeGraph& graph, bool onTerrain) {
			Sketch s(graph);
			s.PlaceInput(-340.0f, 0.0f);
			s.Parameter("Amount", PinType::Float, N(500.0f), { 0.0f, 20000.0f });
			s.Parameter("Fuel", PinType::Float, N(1.0f), { 0.0f, 10.0f });
			Flow path = Path(s, 0.25f, false);
			if (onTerrain) path = OnGround(s, path, 240.0f, 0.1f);
			const ID emitter = s.Add("Geo.ParticleEmitter", 700.0f, 0.0f, { { "Max Particles", N(4000.0f) }, { "Lifetime", N(0.35f) }, { "Speed", N(0.5f) }, { "Spread", N(60.0f) }, { "Size", N(0.1f) } });
			const ID gas = s.Add("Geo.ParticleGas", 960.0f, 0.0f, { { "Radius", N(0.12f) } });
			s.Link(path.Node, path.Output, emitter, "Source");
			s.Link(s.In(), "Amount", emitter, "Rate");
			s.Link(emitter, "Particles", gas, "Particles");
			s.Link(s.In(), "Fuel", gas, "Fuel");
			s.End({ { gas, "Particles" } }, 1220.0f);
		}
	}

	const std::vector<CurveGraph>& CurveGraphs() {
		static const std::vector<CurveGraph> graphs = {
			{ "Road", "A strip along the curve, laid on the terrain", false, Road },
			{ "Fence", "Posts and two bars along the curve", false, Fence },
			{ "Pipe", "A tube along the curve: pipes, cables, handrails", false, Pipe },
			{ "Railway", "Two rails on their sleepers", false, Rails },
			{ "Line of Fire", "Fire along the curve, in a Gas Domain", true, Fire },
		};
		return graphs;
	}

}
