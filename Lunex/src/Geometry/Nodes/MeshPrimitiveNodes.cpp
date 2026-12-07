#include "stpch.h"
#include "NodeDefinitions.h"
#include "Geometry/Evaluation/ExecContext.h"
#include "Geometry/Operations/MeshPrimitives.h"

// Mesh primitives: Grid, Cube, UV Sphere, Ico Sphere, Cylinder, Cone, Mesh Circle, Mesh Line

namespace Lunex::GeometryNodes {

	using namespace Graph;
	using namespace Graph::PinBuilders;
	using namespace Geo;

	namespace {
		void OutputMesh(ExecContext& c, GeoMesh mesh) {
			GeometrySet geometry;
			geometry.SetMesh(std::move(mesh));
			c.Output("Mesh", std::move(geometry));
		}

		MeshPrimitives::Fill FillOf(const std::string& name) {
			if (name == "N-Gon") return MeshPrimitives::Fill::NGon;
			if (name == "Triangle Fan") return MeshPrimitives::Fill::TriangleFan;
			return MeshPrimitives::Fill::None;
		}

		const std::vector<std::string> kFills = { "None", "N-Gon", "Triangle Fan" };
	}

	void RegisterMeshPrimitiveNodes(NodeDefinitions& defs) {
		const char* category = "Mesh Primitives";

		defs.Add("Geo.Grid", "Grid", category, kGeometryColor, 150.0f, [](Node& n) {
			n.Inputs = { F("Size X", 1.0f, 0.0f), F("Size Y", 1.0f, 0.0f), I("Vertices X", 3, 2, 1000), I("Vertices Y", 3, 2, 1000) };
			n.Outputs = { Out("Mesh", PinType::Geometry) };
		}, [](ExecContext& c) {
			OutputMesh(c, MeshPrimitives::Grid(c.Float("Size X"), c.Float("Size Y"), c.Int("Vertices X"), c.Int("Vertices Y")));
		}).Description = "A flat grid on the ground plane (Size Y runs along -Z)";

		defs.Add("Geo.Cube", "Cube", category, kGeometryColor, 150.0f, [](Node& n) {
			n.Inputs = { V("Size", glm::vec3(1.0f)), I("Vertices X", 2, 2, 1000), I("Vertices Y", 2, 2, 1000), I("Vertices Z", 2, 2, 1000) };
			n.Outputs = { Out("Mesh", PinType::Geometry) };
		}, [](ExecContext& c) {
			OutputMesh(c, MeshPrimitives::Cube(c.Vector("Size"), c.Int("Vertices X"), c.Int("Vertices Y"), c.Int("Vertices Z")));
		});

		defs.Add("Geo.UVSphere", "UV Sphere", category, kGeometryColor, 150.0f, [](Node& n) {
			n.Inputs = { I("Segments", 32, 3, 1024), I("Rings", 16, 2, 1024), F("Radius", 1.0f, 0.0f) };
			n.Outputs = { Out("Mesh", PinType::Geometry) };
		}, [](ExecContext& c) {
			OutputMesh(c, MeshPrimitives::UVSphere(c.Float("Radius"), c.Int("Segments"), c.Int("Rings")));
		});

		defs.Add("Geo.IcoSphere", "Ico Sphere", category, kGeometryColor, 150.0f, [](Node& n) {
			n.Inputs = { F("Radius", 1.0f, 0.0f), I("Subdivisions", 1, 1, 8) };
			n.Outputs = { Out("Mesh", PinType::Geometry) };
		}, [](ExecContext& c) {
			OutputMesh(c, MeshPrimitives::IcoSphere(c.Float("Radius"), c.Int("Subdivisions")));
		});

		auto& cylinder = defs.Add("Geo.Cylinder", "Cylinder", category, kGeometryColor, 160.0f, [](Node& n) {
			n.Inputs = { I("Vertices", 32, 3, 512), I("Side Segments", 1, 1, 512), F("Radius", 1.0f, 0.0f), F("Depth", 2.0f, 0.0f) };
			n.Outputs = { Out("Mesh", PinType::Geometry) };
			n.Properties["Fill Type"] = "N-Gon";
		}, [](ExecContext& c) {
			const float r = c.Float("Radius");
			OutputMesh(c, MeshPrimitives::Cone(c.Int("Vertices"), c.Int("Side Segments"), r, r, c.Float("Depth"), FillOf(c.Prop("Fill Type", "N-Gon"))));
		});
		cylinder.Enums = { { "Fill Type", kFills } };

		auto& cone = defs.Add("Geo.Cone", "Cone", category, kGeometryColor, 160.0f, [](Node& n) {
			n.Inputs = { I("Vertices", 32, 3, 512), I("Side Segments", 1, 1, 512), F("Radius Top", 0.0f, 0.0f), F("Radius Bottom", 1.0f, 0.0f), F("Depth", 2.0f, 0.0f) };
			n.Outputs = { Out("Mesh", PinType::Geometry) };
			n.Properties["Fill Type"] = "N-Gon";
		}, [](ExecContext& c) {
			OutputMesh(c, MeshPrimitives::Cone(c.Int("Vertices"), c.Int("Side Segments"), c.Float("Radius Top"), c.Float("Radius Bottom"), c.Float("Depth"),
				FillOf(c.Prop("Fill Type", "N-Gon"))));
		});
		cone.Enums = { { "Fill Type", kFills } };

		auto& circle = defs.Add("Geo.MeshCircle", "Mesh Circle", category, kGeometryColor, 150.0f, [](Node& n) {
			n.Inputs = { I("Vertices", 32, 3, 4096), F("Radius", 1.0f, 0.0f) };
			n.Outputs = { Out("Mesh", PinType::Geometry) };
			n.Properties["Fill Type"] = "None";
		}, [](ExecContext& c) {
			OutputMesh(c, MeshPrimitives::Circle(c.Int("Vertices"), c.Float("Radius"), FillOf(c.Prop("Fill Type", "None"))));
		});
		circle.Enums = { { "Fill Type", kFills } };
		circle.Description = "A circle on the ground plane (unfilled: only its points)";

		auto& line = defs.Add("Geo.MeshLine", "Mesh Line", category, kGeometryColor, 170.0f, [](Node& n) {
			n.Inputs = { I("Count", 10, 1, 100000), F("Resolution", 1.0f, 0.001f), V("Start Location"), V("Offset", glm::vec3(0.0f, 1.0f, 0.0f)), V("End Location", glm::vec3(0.0f, 1.0f, 0.0f)) };
			n.Outputs = { Out("Mesh", PinType::Geometry) };
			n.Properties["Mode"] = "Offset";
			n.Properties["Count Mode"] = "Total";
		}, [](ExecContext& c) {
			const glm::vec3 start = c.Vector("Start Location");
			if (c.Prop("Mode", "Offset") == "End Points") {
				const glm::vec3 end = c.Vector("End Location");
				int count = c.Int("Count");
				if (c.Prop("Count Mode", "Total") == "Resolution") {
					const float resolution = std::max(c.Float("Resolution"), 0.001f);
					count = static_cast<int>(glm::distance(start, end) / resolution) + 1;
				}
				count = std::max(count, 1);
				OutputMesh(c, MeshPrimitives::Line(count, start, count > 1 ? (end - start) / static_cast<float>(count - 1) : glm::vec3(0.0f)));
				return;
			}
			OutputMesh(c, MeshPrimitives::Line(c.Int("Count"), start, c.Vector("Offset")));
		});
		line.Enums = { { "Mode", { "Offset", "End Points" } }, { "Count Mode", { "Total", "Resolution" } } };
		line.PinVisible = [](const Node& n, const Pin& p) {
			const bool endPoints = Prop(n, "Mode", "Offset") == "End Points";
			const bool resolution = endPoints && Prop(n, "Count Mode", "Total") == "Resolution";
			if (p.Name == "Count") return !resolution;
			if (p.Name == "Resolution") return resolution;
			if (p.Name == "Offset") return !endPoints;
			if (p.Name == "End Location") return endPoints;
			return true;
		};
		line.Description = "Points in a row (no edges are stored: use it to place instances)";
	}

}
