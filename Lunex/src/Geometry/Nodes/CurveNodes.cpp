#include "stpch.h"
#include "NodeDefinitions.h"
#include "NodeHelpers.h"
#include "Geometry/Operations/CurveOperations.h"

// Curves: primitives (Line, Circle, Quadrilateral, Star, Spiral, Quadratic Bezier) and what is
// done with them (Resample, Trim, Reverse, Curve to Mesh, Curve to Points, Fill Curve, Set
// Radius / Tilt / Cyclic, Curve Length)

namespace Lunex::GeometryNodes {

	using namespace Graph;
	using namespace Graph::PinBuilders;
	using namespace Geo;
	using DT = DataType;
	using NodeHelpers::SelectionPin;

	namespace {
		void OutputCurve(ExecContext& c, Curves curves) {
			GeometrySet g;
			g.SetCurves(std::move(curves));
			c.Output("Curve", std::move(g));
		}

		// Runs `modify` on the curves of the input (and of its instances), keeping the rest
		template<typename Fn>
		void ModifyCurves(ExecContext& c, const char* input, const char* output, Fn modify) {
			GeometrySet geometry = c.Geometry(input);
			ForEachGeometry(geometry, [&](GeometrySet& g) { if (g.HasCurves()) modify(g); });
			c.Output(output, std::move(geometry));
		}
	}

	void RegisterCurveNodes(NodeDefinitions& defs) {
		const char* primitives = "Curve Primitives";
		const char* category = "Curve";

		// ---------------- Primitives ----------------
		auto& line = defs.Add("Geo.CurveLine", "Curve Line", primitives, kGeometryColor, 160.0f, [](Node& n) {
			n.Inputs = { V("Start"), V("End", glm::vec3(0.0f, 1.0f, 0.0f)), V("Direction", glm::vec3(0.0f, 1.0f, 0.0f)), F("Length", 1.0f) };
			n.Outputs = { Out("Curve", PinType::Geometry) };
			n.Properties["Mode"] = "Points";
		}, [](ExecContext& c) {
			const glm::vec3 start = c.Vector("Start");
			if (c.Prop("Mode", "Points") == "Direction") {
				const glm::vec3 d = c.Vector("Direction");
				const float l = glm::length(d);
				OutputCurve(c, CurveOperations::Line(start, start + (l > 0.0f ? d / l : glm::vec3(0.0f)) * c.Float("Length")));
			}
			else OutputCurve(c, CurveOperations::Line(start, c.Vector("End")));
		});
		line.Enums = { { "Mode", { "Points", "Direction" } } };
		line.PinVisible = [](const Node& n, const Pin& p) {
			const bool direction = Prop(n, "Mode", "Points") == "Direction";
			if (p.Name == "End") return !direction;
			if (p.Name == "Direction" || p.Name == "Length") return direction;
			return true;
		};

		defs.Add("Geo.CurveCircle", "Curve Circle", primitives, kGeometryColor, 150.0f, [](Node& n) {
			n.Inputs = { I("Resolution", 32, 3, 4096), F("Radius", 1.0f, 0.0f) };
			n.Outputs = { Out("Curve", PinType::Geometry) };
		}, [](ExecContext& c) { OutputCurve(c, CurveOperations::Circle(c.Int("Resolution"), c.Float("Radius"))); });

		defs.Add("Geo.Quadrilateral", "Quadrilateral", primitives, kGeometryColor, 150.0f, [](Node& n) {
			n.Inputs = { F("Width", 2.0f, 0.0f), F("Height", 2.0f, 0.0f) };
			n.Outputs = { Out("Curve", PinType::Geometry) };
		}, [](ExecContext& c) { OutputCurve(c, CurveOperations::Rectangle(c.Float("Width"), c.Float("Height"))); })
			.Description = "A rectangle on the ground plane (Height runs along Z): building footprints, plots";

		defs.Add("Geo.Star", "Star", primitives, kGeometryColor, 150.0f, [](Node& n) {
			n.Inputs = { I("Points", 8, 3, 256), F("Inner Radius", 1.0f, 0.0f), F("Outer Radius", 2.0f, 0.0f), F("Twist", 0.0f) };
			n.Outputs = { Out("Curve", PinType::Geometry) };
		}, [](ExecContext& c) { OutputCurve(c, CurveOperations::Star(c.Int("Points"), c.Float("Inner Radius"), c.Float("Outer Radius"), c.Float("Twist"))); });

		defs.Add("Geo.Spiral", "Spiral", primitives, kGeometryColor, 160.0f, [](Node& n) {
			n.Inputs = { I("Resolution", 32, 1, 1024), F("Rotations", 2.0f), F("Start Radius", 1.0f), F("End Radius", 2.0f), F("Height", 2.0f), B("Reverse", false) };
			n.Outputs = { Out("Curve", PinType::Geometry) };
		}, [](ExecContext& c) {
			OutputCurve(c, CurveOperations::Spiral(c.Int("Resolution"), c.Float("Rotations"), c.Float("Start Radius"), c.Float("End Radius"), c.Float("Height"), c.Bool("Reverse")));
		}).Description = "Rises along Y: stairs, springs, vines";

		defs.Add("Geo.QuadraticBezier", "Quadratic Bezier", primitives, kGeometryColor, 160.0f, [](Node& n) {
			n.Inputs = { I("Resolution", 16, 1, 1024), V("Start", glm::vec3(-1.0f, 0.0f, 0.0f)), V("Middle", glm::vec3(0.0f, 2.0f, 0.0f)), V("End", glm::vec3(1.0f, 0.0f, 0.0f)) };
			n.Outputs = { Out("Curve", PinType::Geometry) };
		}, [](ExecContext& c) {
			OutputCurve(c, CurveOperations::QuadraticBezier(c.Int("Resolution"), c.Vector("Start"), c.Vector("Middle"), c.Vector("End")));
		});

		// ---------------- Operations ----------------
		auto& resample = defs.Add("Geo.ResampleCurve", "Resample Curve", category, kGeometryColor, 160.0f, [](Node& n) {
			n.Inputs = { Implicit("Curve", PinType::Geometry), SelectionPin(), I("Count", 10, 1, 100000), F("Length", 0.1f, 0.001f) };
			n.Outputs = { Out("Curve", PinType::Geometry) };
			n.Properties["Mode"] = "Count";
		}, [](ExecContext& c) {
			const bool byLength = c.Prop("Mode", "Count") == "Length";
			ModifyCurves(c, "Curve", "Curve", [&](GeometrySet& g) {
				const Curves& curves = *g.CurvesData();
				const Array mask = NodeHelpers::Mask(c, g, Component::Curves, Domain::Curve);
				const Array counts = NodeHelpers::Evaluate(g, Component::Curves, Domain::Curve, c.Field("Count"), DT::Int);
				const Array lengths = NodeHelpers::Evaluate(g, Component::Curves, Domain::Curve, c.Field("Length"), DT::Float);
				const std::vector<float> total = curves.Lengths();
				std::vector<int> perCurve(curves.CurveCount(), 0);
				for (size_t k = 0; k < perCurve.size(); k++) {
					if (!Values<DT::Bool>(mask)[k]) continue;
					if (byLength) {
						const float step = std::max(Values<DT::Float>(lengths)[k], 0.001f);
						perCurve[k] = std::max(static_cast<int>(total[k] / step) + (curves.Cyclic(k) ? 0 : 1), 2);
					}
					else perCurve[k] = std::max(Values<DT::Int>(counts)[k], 1);
				}
				g.SetCurves(CurveOperations::Resample(curves, perCurve));
			});
		});
		resample.Enums = { { "Mode", { "Count", "Length" } } };
		resample.PinVisible = [](const Node& n, const Pin& p) {
			const bool byLength = Prop(n, "Mode", "Count") == "Length";
			if (p.Name == "Count") return !byLength;
			if (p.Name == "Length") return byLength;
			return true;
		};
		resample.Description = "Evenly spaced points along each curve";

		auto& trim = defs.Add("Geo.TrimCurve", "Trim Curve", category, kGeometryColor, 160.0f, [](Node& n) {
			n.Inputs = { Implicit("Curve", PinType::Geometry), SelectionPin(), Labeled(F("Start", 0.0f, 0.0f, 1.0f), "Start"), Labeled(F("End", 1.0f, 0.0f, 1.0f), "End"),
				Labeled(F("Start Length", 0.0f, 0.0f), "Start"), Labeled(F("End Length", 1.0f, 0.0f), "End") };
			n.Outputs = { Out("Curve", PinType::Geometry) };
			n.Properties["Mode"] = "Factor";
		}, [](ExecContext& c) {
			const bool factor = c.Prop("Mode", "Factor") == "Factor";
			ModifyCurves(c, "Curve", "Curve", [&](GeometrySet& g) {
				const Curves& curves = *g.CurvesData();
				const Array mask = NodeHelpers::Mask(c, g, Component::Curves, Domain::Curve);
				const Array from = NodeHelpers::Evaluate(g, Component::Curves, Domain::Curve, c.Field(factor ? "Start" : "Start Length"), DT::Float);
				const Array to = NodeHelpers::Evaluate(g, Component::Curves, Domain::Curve, c.Field(factor ? "End" : "End Length"), DT::Float);
				const std::vector<float> total = curves.Lengths();
				std::vector<float> start(curves.CurveCount()), end(curves.CurveCount());
				for (size_t k = 0; k < start.size(); k++) {
					if (!Values<DT::Bool>(mask)[k]) { start[k] = 0.0f; end[k] = total[k]; continue; }
					const float scale = factor ? total[k] : 1.0f;
					start[k] = Values<DT::Float>(from)[k] * scale;
					end[k] = Values<DT::Float>(to)[k] * scale;
				}
				g.SetCurves(CurveOperations::Trim(curves, start, end));
			});
		});
		trim.Enums = { { "Mode", { "Factor", "Length" } } };
		trim.PinVisible = [](const Node& n, const Pin& p) {
			const bool factor = Prop(n, "Mode", "Factor") == "Factor";
			if (p.Name == "Start" || p.Name == "End") return factor;
			if (p.Name == "Start Length" || p.Name == "End Length") return !factor;
			return true;
		};

		defs.Add("Geo.ReverseCurve", "Reverse Curve", category, kGeometryColor, 150.0f, [](Node& n) {
			n.Inputs = { Implicit("Curve", PinType::Geometry), SelectionPin() };
			n.Outputs = { Out("Curve", PinType::Geometry) };
		}, [](ExecContext& c) {
			ModifyCurves(c, "Curve", "Curve", [&](GeometrySet& g) {
				const std::vector<int> selected = NodeHelpers::Selected(c, g, Component::Curves, Domain::Curve);
				CurveOperations::Reverse(g.CurvesForWrite(), selected);
			});
		});

		defs.Add("Geo.CurveToMesh", "Curve to Mesh", category, kGeometryColor, 160.0f, [](Node& n) {
			n.Inputs = { Implicit("Curve", PinType::Geometry), Implicit("Profile Curve", PinType::Geometry), B("Fill Caps", false) };
			n.Outputs = { Out("Mesh", PinType::Geometry) };
		}, [](ExecContext& c) {
			const GeometrySet profileSet = Realize(c.Geometry("Profile Curve"));
			const Curves* profile = profileSet.CurvesData();
			const bool caps = c.Bool("Fill Caps");
			GeometrySet geometry = c.Geometry("Curve");
			ForEachGeometry(geometry, [&](GeometrySet& g) {
				if (!g.HasCurves()) return;
				GeoMesh mesh = CurveOperations::ToMesh(*g.CurvesData(), profile, caps);
				g.Remove(Component::Curves);
				GeometrySet part;
				part.SetMesh(std::move(mesh));
				Join(g, part);
			});
			c.Output("Mesh", std::move(geometry));
		}).Description = "Sweeps the profile (drawn on the ground plane) along the curves: pipes, roads, rails";

		auto& toPoints = defs.Add("Geo.CurveToPoints", "Curve to Points", category, kGeometryColor, 160.0f, [](Node& n) {
			n.Inputs = { Implicit("Curve", PinType::Geometry), I("Count", 10, 1, 100000), F("Length", 0.1f, 0.001f) };
			n.Outputs = { Out("Points", PinType::Geometry), Out("Tangent", PinType::Vec3), Out("Normal", PinType::Vec3), Out("Rotation", PinType::Vec3) };
			n.Properties["Mode"] = "Count";
		}, [](ExecContext& c) {
			const std::string mode = c.Prop("Mode", "Count");
			GeometrySet geometry = c.Geometry("Curve");
			ForEachGeometry(geometry, [&](GeometrySet& g) {
				if (!g.HasCurves()) return;
				Curves curves = *g.CurvesData();
				if (mode != "Evaluated") {
					const std::vector<float> total = curves.Lengths();
					std::vector<int> counts(curves.CurveCount());
					const Array cs = NodeHelpers::Evaluate(g, Component::Curves, Domain::Curve, c.Field("Count"), DT::Int);
					const Array ls = NodeHelpers::Evaluate(g, Component::Curves, Domain::Curve, c.Field("Length"), DT::Float);
					for (size_t k = 0; k < counts.size(); k++)
						counts[k] = mode == "Length" ? std::max(static_cast<int>(total[k] / std::max(Values<DT::Float>(ls)[k], 0.001f)) + (curves.Cyclic(k) ? 0 : 1), 1)
							: std::max(Values<DT::Int>(cs)[k], 1);
					curves = CurveOperations::Resample(curves, counts);
				}
				PointCloud points = CurveOperations::ToPoints(curves);
				g.Remove(Component::Curves);
				GeometrySet part;
				part.SetPoints(std::move(points));
				Join(g, part);
			});
			c.Output("Points", std::move(geometry));
			c.Output("Tangent", std::make_shared<InputField>(InputField::Kind::Named, DT::Vector, "tangent"));
			c.Output("Normal", std::make_shared<InputField>(InputField::Kind::Named, DT::Vector, "normal"));
			c.Output("Rotation", std::make_shared<InputField>(InputField::Kind::Named, DT::Vector, "rotation"));
		});
		toPoints.Enums = { { "Mode", { "Count", "Length", "Evaluated" } } };
		toPoints.PinVisible = [](const Node& n, const Pin& p) {
			const std::string mode = Prop(n, "Mode", "Count");
			if (p.Name == "Count") return mode == "Count";
			if (p.Name == "Length") return mode == "Length";
			return true;
		};
		toPoints.Description = "Points along the curves; Rotation turns instances so Y follows the curve and X its normal";

		auto& fill = defs.Add("Geo.FillCurve", "Fill Curve", category, kGeometryColor, 150.0f, [](Node& n) {
			n.Inputs = { Implicit("Curve", PinType::Geometry) };
			n.Outputs = { Out("Mesh", PinType::Geometry) };
			n.Properties["Mode"] = "N-Gons";
		}, [](ExecContext& c) {
			const bool triangles = c.Prop("Mode", "N-Gons") == "Triangles";
			GeometrySet geometry = c.Geometry("Curve");
			ForEachGeometry(geometry, [&](GeometrySet& g) {
				if (!g.HasCurves()) return;
				GeoMesh mesh = CurveOperations::Fill(*g.CurvesData(), triangles);
				g.Remove(Component::Curves);
				GeometrySet part;
				part.SetMesh(std::move(mesh));
				Join(g, part);
			});
			c.Output("Mesh", std::move(geometry));
		});
		fill.Enums = { { "Mode", { "N-Gons", "Triangles" } } };
		fill.Description = "A face inside each closed curve, facing up: floors, roofs, plots";

		// ---------------- Curve attributes ----------------
		auto setPointValue = [&](const char* type, const char* title, const char* attribute, Pin value, const char* description) {
			const std::string name = value.Name;
			const std::string attr = attribute;
			defs.Add(type, title, category, kGeometryColor, 150.0f, [value](Node& n) {
				n.Inputs = { Implicit("Curve", PinType::Geometry), SelectionPin(), value };
				n.Outputs = { Out("Curve", PinType::Geometry) };
			}, [name, attr](ExecContext& c) {
				ModifyCurves(c, "Curve", "Curve", [&](GeometrySet& g) {
					const Array mask = NodeHelpers::Mask(c, g, Component::Curves, Domain::Point);
					const Array values = NodeHelpers::Evaluate(g, Component::Curves, Domain::Point, c.Field(name.c_str()), DT::Float);
					Curves& curves = g.CurvesForWrite();
					NodeHelpers::SetMasked(curves.PointAttributes, attr, values, mask, curves.PointCount());
				});
			}).Description = description;
		};
		setPointValue("Geo.SetCurveRadius", "Set Curve Radius", "radius", F("Radius", 1.0f, 0.0f), "Thickness of Curve to Mesh at each point");
		setPointValue("Geo.SetCurveTilt", "Set Curve Tilt", "tilt", F("Tilt", 0.0f), "Turns the normal around the curve (radians)");

		auto& normal = defs.Add("Geo.SetCurveNormal", "Set Curve Normal", category, kGeometryColor, 170.0f, [](Node& n) {
			n.Inputs = { Implicit("Curve", PinType::Geometry), SelectionPin() };
			n.Outputs = { Out("Curve", PinType::Geometry) };
			n.Properties["Mode"] = "Upright";
		}, [](ExecContext& c) {
			const bool upright = c.Prop("Mode", "Upright") == "Upright";
			ModifyCurves(c, "Curve", "Curve", [&](GeometrySet& g) {
				const Array values = MakeArray(DT::Bool, g.CurvesData()->CurveCount()), on = FilledArray(Scalar::Bool(upright), g.CurvesData()->CurveCount());
				const Array mask = NodeHelpers::Mask(c, g, Component::Curves, Domain::Curve);
				NodeHelpers::SetMasked(g.CurvesForWrite().CurveAttributes, "upright", on, mask, SizeOf(values));
			});
		});
		normal.Enums = { { "Mode", { "Upright", "Minimum Twist" } } };
		normal.Description = "How what follows the curve is turned. Upright: level from side to side whatever the slope (roads, fences). Minimum Twist: turning as little as possible (cables)";

		defs.Add("Geo.SetSplineCyclic", "Set Spline Cyclic", category, kGeometryColor, 150.0f, [](Node& n) {
			n.Inputs = { Implicit("Geometry", PinType::Geometry), SelectionPin(), B("Cyclic", false) };
			n.Outputs = { Out("Geometry", PinType::Geometry) };
		}, [](ExecContext& c) {
			ModifyCurves(c, "Geometry", "Geometry", [&](GeometrySet& g) {
				const Array mask = NodeHelpers::Mask(c, g, Component::Curves, Domain::Curve);
				const Array values = NodeHelpers::Evaluate(g, Component::Curves, Domain::Curve, c.Field("Cyclic"), DT::Bool);
				Curves& curves = g.CurvesForWrite();
				NodeHelpers::SetMasked(curves.CurveAttributes, "cyclic", values, mask, curves.CurveCount());
			});
		});

		defs.Add("Geo.CurveLength", "Curve Length", category, kGeometryColor, 140.0f, [](Node& n) {
			n.Inputs = { Implicit("Curve", PinType::Geometry) };
			n.Outputs = { Out("Length", PinType::Float) };
		}, [](ExecContext& c) {
			const GeometrySet g = Realize(c.Geometry("Curve"));
			float total = 0.0f;
			if (g.CurvesData()) for (float l : g.CurvesData()->Lengths()) total += l;
			c.Output("Length", Constant(total));
		});
	}

}
