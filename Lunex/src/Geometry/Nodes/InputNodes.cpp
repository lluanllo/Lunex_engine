#include "stpch.h"
#include "NodeDefinitions.h"
#include "Geometry/Data/GeoMath.h"
#include "Geometry/Evaluation/ExecContext.h"

// Inputs: constants (Value, Integer, Boolean, Vector, Color, String, Material), Scene Time,
// Object Info; and the field inputs (Position, Normal, Index, ID, Radius, Face Area, Spline
// Parameter, Curve Tangent)

namespace Lunex::GeometryNodes {

	using namespace Graph;
	using namespace Graph::PinBuilders;
	using namespace Geo;

	void RegisterIONodes(NodeDefinitions& defs) {
		// A constant: the input socket keeps the value (linking it passes another value through)
		auto constant = [&](const char* type, const char* title, Pin pin) {
			PinType outType = pin.Type;
			const std::string name = pin.Name;
			defs.Add(type, title, "Input", kInputColor, 150.0f, [pin, outType, name](Node& n) {
				n.Inputs = { pin };
				n.Outputs = { Out(name.c_str(), outType) };
			}, [name](ExecContext& c) { c.Output(name.c_str(), c.Value(name.c_str())); });
		};
		constant("Geo.Value", "Value", F("Value", 0.5f));
		constant("Geo.Integer", "Integer", I("Integer", 1));
		constant("Geo.Boolean", "Boolean", B("Boolean", true));
		constant("Geo.Vector", "Vector", V("Vector"));
		constant("Geo.Color", "Color", C("Color", glm::vec4(0.8f, 0.8f, 0.8f, 1.0f)));
		constant("Geo.String", "String", In("String", PinType::String));
		constant("Geo.Material", "Material", In("Material", PinType::Material));

		defs.Add("Geo.SceneTime", "Scene Time", "Input", kInputColor, 140.0f, [](Node& n) {
			n.Outputs = { Out("Seconds", PinType::Float), Out("Frame", PinType::Float) };
		}, [](ExecContext& c) {
			const float t = c.Time();
			c.Output("Seconds", Constant(t));
			c.Output("Frame", Constant(t * 24.0f));
		}).Description = "The scene time: the graph is evaluated again while it plays";

		defs.Add("Geo.ObjectInfo", "Object Info", "Input", kInputColor, 170.0f, [](Node& n) {
			n.Inputs = { In("Object", PinType::String), B("As Instance", false) };
			n.Outputs = { Out("Location", PinType::Vec3), Out("Rotation", PinType::Vec3), Out("Scale", PinType::Vec3), Out("Geometry", PinType::Geometry) };
			n.Properties["Transform Space"] = "Original";
		}, [](ExecContext& c) {
			GeometrySet geometry;
			glm::mat4 transform(1.0f);
			const std::string name = c.Text("Object");
			const auto& get = c.Settings().ObjectGeometry;
			if (name.empty() || !get || !get(name, geometry, transform)) {
				if (!name.empty()) c.Error("No entity named '" + name + "' with a mesh");
				c.Output("Geometry", GeometrySet{});
				return;
			}
			glm::vec3 scale(glm::length(glm::vec3(transform[0])), glm::length(glm::vec3(transform[1])), glm::length(glm::vec3(transform[2])));
			const glm::mat3 rotation(glm::vec3(transform[0]) / scale.x, glm::vec3(transform[1]) / scale.y, glm::vec3(transform[2]) / scale.z);
			c.Output("Location", Constant(glm::vec3(transform[3])));
			c.Output("Rotation", Constant(GeoMath::MatrixToEuler(rotation)));
			c.Output("Scale", Constant(scale));
			if (c.Prop("Transform Space", "Original") == "Relative") Transform(geometry, transform);
			if (c.Bool("As Instance")) {
				Instances instances;
				instances.Transforms.push_back(glm::mat4(1.0f));
				instances.References.push_back(instances.AddSource(std::make_shared<GeometrySet>(std::move(geometry))));
				GeometrySet out;
				out.SetInstances(std::move(instances));
				c.Output("Geometry", std::move(out));
			}
			else c.Output("Geometry", std::move(geometry));
		}).Enums = { { "Transform Space", { "Original", "Relative" } } };

		defs.Add("Geo.Nature", "Nature", "Input", kInputColor, 180.0f, [](Node& n) {
			n.Inputs = { In("Recipe", PinType::String), I("Variation", 0, 0, 9999), F("Size", 1.0f, 0.01f, 100.0f), F("Detail", 1.0f, 0.1f, 4.0f), B("As Instance", false) };
			n.Outputs = { Out("Geometry", PinType::Geometry) };
		}, [](ExecContext& c) {
			GeometrySet geometry;
			const std::string recipe = c.Text("Recipe");
			const auto& make = c.Settings().Nature;
			if (recipe.empty() || !make || !make(recipe, c.Int("Variation"), c.Float("Size"), c.Float("Detail"), geometry)) {
				if (!recipe.empty()) c.Error("Nature could not be made: " + recipe);
				c.Output("Geometry", GeometrySet{});
				return;
			}
			if (c.Bool("As Instance")) {
				Instances instances;
				instances.Transforms.push_back(glm::mat4(1.0f));
				instances.References.push_back(instances.AddSource(std::make_shared<GeometrySet>(std::move(geometry))));
				geometry = GeometrySet{};
				geometry.SetInstances(std::move(instances));
			}
			c.Output("Geometry", std::move(geometry));
		}).Description = "A plant, a rock or a crystal made in the Nature panel, with its materials. As Instance: to put it on points";
	}

	void RegisterFieldInputNodes(NodeDefinitions& defs) {
		auto input = [&](const char* type, const char* title, const char* output, PinType pinType, FieldPtr field, const char* description) {
			defs.Add(type, title, "Input", kInputColor, 130.0f, [output, pinType](Node& n) { n.Outputs = { Out(output, pinType) }; },
				[output, field](ExecContext& c) { c.Output(output, field); }).Description = description;
		};
		input("Geo.Position", "Position", "Position", PinType::Vec3, PositionField(), "Position of each element (faces: their center)");
		input("Geo.Normal", "Normal", "Normal", PinType::Vec3, NormalField(), "Direction each element faces");
		input("Geo.Index", "Index", "Index", PinType::Int, IndexField(), "Number of each element, from 0");
		input("Geo.ID", "ID", "ID", PinType::Int, IDField(), "Stable identity of each element (the \"id\" attribute, else the index)");
		input("Geo.Radius", "Radius", "Radius", PinType::Float, std::make_shared<InputField>(InputField::Kind::Radius, DataType::Float), "Radius of points and curve points");

		input("Geo.FaceArea", "Face Area", "Area", PinType::Float, std::make_shared<ContextField>(DataType::Float, [](const FieldContext& c) -> Array {
			if (c.Owner != Component::Mesh || !c.Geometry->Mesh()) return MakeArray(DataType::Float, c.Size);
			const Array areas = c.Geometry->Mesh()->FaceAreas();
			return c.Geometry->Mesh()->Adapt(areas, Domain::Face, c.On);
		}), "Area of each face");

		input("Geo.CurveTangent", "Curve Tangent", "Tangent", PinType::Vec3, std::make_shared<ContextField>(DataType::Vector, [](const FieldContext& c) -> Array {
			if (c.Owner != Component::Curves || !c.Geometry->CurvesData()) return MakeArray(DataType::Vector, c.Size);
			return c.Geometry->CurvesData()->Adapt(c.Geometry->CurvesData()->Tangents(), Domain::Point, c.On);
		}), "Direction along the curve at each point");

		// Spline Parameter: how far along its curve each point is
		defs.Add("Geo.SplineParameter", "Spline Parameter", "Input", kInputColor, 150.0f, [](Node& n) {
			n.Outputs = { Out("Factor", PinType::Float), Out("Length", PinType::Float), Out("Index", PinType::Int) };
		}, [](ExecContext& c) {
			auto along = [](int what) {
				return std::make_shared<ContextField>(what == 2 ? DataType::Int : DataType::Float, [what](const FieldContext& ctx) -> Array {
					const Curves* curves = ctx.Owner == Component::Curves ? ctx.Geometry->CurvesData() : nullptr;
					if (!curves || ctx.On != Domain::Point) return MakeArray(DataType::Float, ctx.Size);
					std::vector<float> values(curves->PointCount(), 0.0f);
					const std::vector<float> totals = what == 0 ? curves->Lengths() : std::vector<float>();
					for (size_t k = 0; k < curves->CurveCount(); k++) {
						const int start = curves->CurveStart(k), n = curves->CurveSize(k);
						float length = 0.0f;
						for (int i = 0; i < n; i++) {
							if (i > 0) length += glm::distance(curves->Positions[start + i - 1], curves->Positions[start + i]);
							values[start + i] = what == 2 ? static_cast<float>(i) : length;
						}
						if (what == 0) {
							const float total = totals[k];
							for (int i = 0; i < n; i++) values[start + i] = total > 0.0f ? values[start + i] / total : 0.0f;
						}
					}
					return values;
				});
			};
			c.Output("Factor", along(0));
			c.Output("Length", along(1));
			c.Output("Index", along(2));
		}).Description = "Factor (0 to 1) and length along each curve, and the point's number in it";
	}

}
