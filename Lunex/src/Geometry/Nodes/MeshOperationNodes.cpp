#include "stpch.h"
#include "NodeDefinitions.h"
#include "NodeHelpers.h"
#include "Geometry/Operations/MeshOperations.h"

#include <sstream>

// Mesh: Subdivide Mesh, Subdivision Surface, Triangulate, Flip Faces, Extrude Mesh, Scale
// Elements, Mesh to Points, Points to Vertices

namespace Lunex::GeometryNodes {

	using namespace Graph;
	using namespace Graph::PinBuilders;
	using namespace Geo;
	using DT = DataType;
	using NodeHelpers::SelectionPin;
	namespace Ops = MeshOperations;

	namespace {
		Ops::Mask ToMask(const Array& bools) { return Values<DT::Bool>(bools); }

		template<typename Fn>
		void ModifyMeshes(ExecContext& c, Fn modify) {
			GeometrySet geometry = c.Geometry("Mesh");
			ForEachGeometry(geometry, [&](GeometrySet& g) { if (g.HasMesh()) modify(g); });
			c.Output("Mesh", std::move(geometry));
		}

		// Name of an attribute only this node writes (Top / Side of an extrusion)
		std::string Anonymous(ExecContext& c, const char* what) {
			std::ostringstream s;
			s << "." << what << "_" << reinterpret_cast<uintptr_t>(&c.Node());
			return s.str();
		}
	}

	void RegisterMeshOperationNodes(NodeDefinitions& defs) {
		const char* category = "Mesh";

		defs.Add("Geo.SubdivideMesh", "Subdivide Mesh", category, kGeometryColor, 150.0f, [](Node& n) {
			n.Inputs = { Implicit("Mesh", PinType::Geometry), I("Level", 1, 0, 6) };
			n.Outputs = { Out("Mesh", PinType::Geometry) };
		}, [](ExecContext& c) {
			const int level = c.Int("Level");
			ModifyMeshes(c, [&](GeometrySet& g) { g.SetMesh(Ops::Subdivide(*g.Mesh(), level, false)); });
		}).Description = "Splits every face into quads, keeping the shape";

		defs.Add("Geo.SubdivisionSurface", "Subdivision Surface", category, kGeometryColor, 160.0f, [](Node& n) {
			n.Inputs = { Implicit("Mesh", PinType::Geometry), I("Level", 1, 0, 6) };
			n.Outputs = { Out("Mesh", PinType::Geometry) };
		}, [](ExecContext& c) {
			const int level = c.Int("Level");
			ModifyMeshes(c, [&](GeometrySet& g) { g.SetMesh(Ops::Subdivide(*g.Mesh(), level, true)); });
		}).Description = "Smooths the mesh (Catmull-Clark): organic shapes, trunks, rocks";

		defs.Add("Geo.Triangulate", "Triangulate", category, kGeometryColor, 150.0f, [](Node& n) {
			n.Inputs = { Implicit("Mesh", PinType::Geometry), SelectionPin() };
			n.Outputs = { Out("Mesh", PinType::Geometry) };
		}, [](ExecContext& c) {
			ModifyMeshes(c, [&](GeometrySet& g) { g.SetMesh(Ops::Triangulate(*g.Mesh(), ToMask(NodeHelpers::Mask(c, g, Component::Mesh, Domain::Face)))); });
		});

		defs.Add("Geo.Decimate", "Decimate", category, kGeometryColor, 150.0f, [](Node& n) {
			n.Inputs = { Implicit("Mesh", PinType::Geometry), F("Ratio", 0.5f, 0.0f, 1.0f) };
			n.Outputs = { Out("Mesh", PinType::Geometry) };
		}, [](ExecContext& c) {
			const float ratio = c.Float("Ratio");
			ModifyMeshes(c, [&](GeometrySet& g) { g.SetMesh(Ops::Decimate(*g.Mesh(), ratio)); });
		}).Description = "Fewer triangles where they matter least (Ratio: the fraction kept): lighter terrains and scans";

		defs.Add("Geo.FlipFaces", "Flip Faces", category, kGeometryColor, 140.0f, [](Node& n) {
			n.Inputs = { Implicit("Mesh", PinType::Geometry), SelectionPin() };
			n.Outputs = { Out("Mesh", PinType::Geometry) };
		}, [](ExecContext& c) {
			ModifyMeshes(c, [&](GeometrySet& g) {
				const Ops::Mask mask = ToMask(NodeHelpers::Mask(c, g, Component::Mesh, Domain::Face));
				Ops::FlipFaces(g.MeshForWrite(), mask);
			});
		});

		defs.Add("Geo.ExtrudeMesh", "Extrude Mesh", category, kGeometryColor, 160.0f, [](Node& n) {
			n.Inputs = { Implicit("Mesh", PinType::Geometry), SelectionPin(), Implicit("Offset", PinType::Vec3), F("Offset Scale", 1.0f), B("Individual", true) };
			n.Outputs = { Out("Mesh", PinType::Geometry), Out("Top", PinType::Bool), Out("Side", PinType::Bool) };
		}, [](ExecContext& c) {
			const std::string top = Anonymous(c, "top"), side = Anonymous(c, "side");
			const bool individual = c.Bool("Individual");
			const FieldPtr offset = c.FieldOr("Offset", NormalField()), scale = c.Field("Offset Scale");
			ModifyMeshes(c, [&](GeometrySet& g) {
				const Ops::Mask mask = ToMask(NodeHelpers::Mask(c, g, Component::Mesh, Domain::Face));
				const Array o = NodeHelpers::Evaluate(g, Component::Mesh, Domain::Face, offset, DT::Vector);
				const Array s = NodeHelpers::Evaluate(g, Component::Mesh, Domain::Face, scale, DT::Float);
				std::vector<glm::vec3> offsets(mask.size());
				for (size_t f = 0; f < offsets.size(); f++) offsets[f] = Values<DT::Vector>(o)[f] * Values<DT::Float>(s)[f];
				Ops::ExtrudeResult result = Ops::ExtrudeFaces(*g.Mesh(), mask, offsets, individual);
				result.Mesh.FaceAttributes.Set(top, std::move(result.Top));
				result.Mesh.FaceAttributes.Set(side, std::move(result.Side));
				g.SetMesh(std::move(result.Mesh));
			});
			c.Output("Top", std::make_shared<InputField>(InputField::Kind::Named, DT::Bool, top));
			c.Output("Side", std::make_shared<InputField>(InputField::Kind::Named, DT::Bool, side));
		}).Description = "Pushes the selected faces out along their normals and builds walls: floors of a building, insets";

		defs.Add("Geo.ScaleElements", "Scale Elements", category, kGeometryColor, 160.0f, [](Node& n) {
			n.Inputs = { Implicit("Geometry", PinType::Geometry), SelectionPin(), F("Scale", 1.0f), Implicit("Center", PinType::Vec3) };
			n.Outputs = { Out("Geometry", PinType::Geometry) };
		}, [](ExecContext& c) {
			GeometrySet geometry = c.Geometry("Geometry");
			const FieldPtr center = c.FieldOr("Center", PositionField()), scale = c.Field("Scale");
			ForEachGeometry(geometry, [&](GeometrySet& g) {
				if (!g.HasMesh()) return;
				const Ops::Mask mask = ToMask(NodeHelpers::Mask(c, g, Component::Mesh, Domain::Face));
				const Array s = NodeHelpers::Evaluate(g, Component::Mesh, Domain::Face, scale, DT::Float);
				const Array p = NodeHelpers::Evaluate(g, Component::Mesh, Domain::Face, center, DT::Vector);
				Ops::ScaleFaces(g.MeshForWrite(), mask, Values<DT::Float>(s), Values<DT::Vector>(p));
			});
			c.Output("Geometry", std::move(geometry));
		}).Description = "Scales each group of connected selected faces around its center: windows, panels";

		auto& toPoints = defs.Add("Geo.MeshToPoints", "Mesh to Points", category, kGeometryColor, 160.0f, [](Node& n) {
			n.Inputs = { Implicit("Mesh", PinType::Geometry), SelectionPin(), Implicit("Position", PinType::Vec3), F("Radius", 0.05f, 0.0f) };
			n.Outputs = { Out("Points", PinType::Geometry) };
			n.Properties["Mode"] = "Vertices";
		}, [](ExecContext& c) {
			const std::string mode = c.Prop("Mode", "Vertices");
			const Domain domain = mode == "Faces" ? Domain::Face : mode == "Corners" ? Domain::Corner : Domain::Point;
			const GeometrySet in = Realize(c.Geometry("Mesh"));
			GeometrySet out;
			if (in.HasMesh()) {
				const Ops::Mask mask = ToMask(NodeHelpers::Mask(c, in, Component::Mesh, domain));
				PointCloud cloud = Ops::ToPoints(*in.Mesh(), domain, mask);
				const Array position = NodeHelpers::Evaluate(in, Component::Mesh, domain, c.FieldOr("Position", PositionField()), DT::Vector);
				const Array radius = NodeHelpers::Evaluate(in, Component::Mesh, domain, c.Field("Radius"), DT::Float);
				std::vector<float> radii;
				size_t k = 0;
				for (size_t i = 0; i < mask.size(); i++) {
					if (!mask[i]) continue;
					cloud.Positions[k++] = Values<DT::Vector>(position)[i];
					radii.push_back(Values<DT::Float>(radius)[i]);
				}
				cloud.Attributes.Set("radius", std::move(radii));
				out.SetPoints(std::move(cloud));
			}
			c.Output("Points", std::move(out));
		});
		toPoints.Enums = { { "Mode", { "Vertices", "Faces", "Corners" } } };

		defs.Add("Geo.PointsToVertices", "Points to Vertices", category, kGeometryColor, 160.0f, [](Node& n) {
			n.Inputs = { Implicit("Points", PinType::Geometry), SelectionPin() };
			n.Outputs = { Out("Mesh", PinType::Geometry) };
		}, [](ExecContext& c) {
			const GeometrySet in = c.Geometry("Points");
			GeometrySet out;
			if (in.HasPoints()) {
				Ops::Mask unselected = ToMask(NodeHelpers::Mask(c, in, Component::Points, Domain::Point));
				for (uint8_t& v : unselected) v = v ? 0 : 1;
				out.SetMesh(Ops::FromPoints(Ops::DeletePoints(*in.Points(), unselected)));
			}
			c.Output("Mesh", std::move(out));
		});
	}

}
