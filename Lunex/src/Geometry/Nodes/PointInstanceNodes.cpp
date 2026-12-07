#include "stpch.h"
#include "NodeDefinitions.h"
#include "NodeHelpers.h"
#include "Geometry/Data/GeoMath.h"
#include "Geometry/Operations/MeshOperations.h"

// Points and instances: Distribute Points on Faces, Points, Set Point Radius, Instance on Points,
// Instances to Points, Translate / Rotate / Scale Instances, Instance Rotation / Scale

namespace Lunex::GeometryNodes {

	using namespace Graph;
	using namespace Graph::PinBuilders;
	using namespace Geo;
	using DT = DataType;
	using NodeHelpers::SelectionPin;
	namespace Ops = MeshOperations;

	namespace {
		FieldPtr Named(const char* name, DT type) { return std::make_shared<InputField>(InputField::Kind::Named, type, name); }

		// Changes the transforms of the selected instances
		template<typename Fn>
		void ModifyInstances(ExecContext& c, Fn modify) {
			GeometrySet g = c.Geometry("Instances");
			if (g.HasInstances()) {
				const FieldContext ctx = FieldContext::Of(g, Component::Instances, Domain::Instance);
				const Array mask = EvaluateAs(c.Field("Selection"), ctx, DT::Bool);
				modify(g, ctx, Values<DT::Bool>(mask));
			}
			c.Output("Instances", std::move(g));
		}

		glm::vec3 ScaleOf(const glm::mat4& m) { return { glm::length(glm::vec3(m[0])), glm::length(glm::vec3(m[1])), glm::length(glm::vec3(m[2])) }; }
		glm::mat3 RotationOf(const glm::mat4& m) {
			const glm::vec3 s = ScaleOf(m);
			return glm::mat3(glm::vec3(m[0]) / std::max(s.x, 1e-12f), glm::vec3(m[1]) / std::max(s.y, 1e-12f), glm::vec3(m[2]) / std::max(s.z, 1e-12f));
		}
	}

	void RegisterPointInstanceNodes(NodeDefinitions& defs) {
		const char* points = "Point";
		const char* instances = "Instances";

		// ---------------- Points ----------------
		auto& distribute = defs.Add("Geo.DistributePointsOnFaces", "Distribute Points on Faces", points, kGeometryColor, 190.0f, [](Node& n) {
			n.Inputs = { Implicit("Mesh", PinType::Geometry), SelectionPin(), F("Distance Min", 0.0f, 0.0f), F("Density Max", 10.0f, 0.0f), F("Density", 10.0f, 0.0f),
				F("Density Factor", 1.0f, 0.0f, 1.0f), I("Seed", 0) };
			n.Outputs = { Out("Points", PinType::Geometry), Out("Normal", PinType::Vec3), Out("Rotation", PinType::Vec3) };
			n.Properties["Distribute Method"] = "Random";
		}, [](ExecContext& c) {
			const bool poisson = c.Prop("Distribute Method", "Random") == "Poisson Disk";
			const GeometrySet in = Realize(c.Geometry("Mesh"));
			GeometrySet out;
			if (in.HasMesh()) {
				Ops::DistributeSettings settings;
				settings.Seed = static_cast<uint32_t>(c.Int("Seed"));
				if (poisson) { settings.DistanceMin = std::max(c.Float("Distance Min"), 1e-4f); settings.DensityMax = c.Float("Density Max"); }
				const Array density = NodeHelpers::Evaluate(in, Component::Mesh, Domain::Point, c.Field(poisson ? "Density Factor" : "Density"), DT::Float);
				std::vector<float> d = Values<DT::Float>(density);
				if (poisson) for (float& v : d) v *= settings.DensityMax;   // the factor scales the maximum
				const Ops::Mask mask = Values<DT::Bool>(NodeHelpers::Mask(c, in, Component::Mesh, Domain::Face));
				out.SetPoints(Ops::DistributeOnFaces(*in.Mesh(), mask, d, settings));
			}
			c.Output("Points", std::move(out));
			c.Output("Normal", Named("normal", DT::Vector));
			c.Output("Rotation", Named("rotation", DT::Vector));
		});
		distribute.Enums = { { "Distribute Method", { "Random", "Poisson Disk" } } };
		distribute.PinVisible = [](const Node& n, const Pin& p) {
			const bool poisson = Prop(n, "Distribute Method", "Random") == "Poisson Disk";
			if (p.Name == "Distance Min" || p.Name == "Density Max" || p.Name == "Density Factor") return poisson;
			if (p.Name == "Density") return !poisson;
			return true;
		};
		distribute.Description = "Scatters points over the faces (Density per square unit): grass, trees, rocks. Rotation stands Y on the surface";

		defs.Add("Geo.Points", "Points", points, kGeometryColor, 150.0f, [](Node& n) {
			n.Inputs = { I("Count", 1, 0, 10000000), V("Position"), F("Radius", 0.1f, 0.0f) };
			n.Outputs = { Out("Points", PinType::Geometry) };
		}, [](ExecContext& c) {
			PointCloud cloud;
			cloud.Positions.assign(static_cast<size_t>(std::max(c.Int("Count"), 0)), glm::vec3(0.0f));
			GeometrySet g;
			g.SetPoints(cloud);
			const Array positions = NodeHelpers::Evaluate(g, Component::Points, Domain::Point, c.Field("Position"), DT::Vector);
			const Array radius = NodeHelpers::Evaluate(g, Component::Points, Domain::Point, c.Field("Radius"), DT::Float);
			cloud.Positions = Values<DT::Vector>(positions);
			cloud.Attributes.Set("radius", radius);
			g.SetPoints(std::move(cloud));
			c.Output("Points", std::move(g));
		}).Description = "Count points; Position can use the Index (rows, grids, spirals)";

		defs.Add("Geo.SetPointRadius", "Set Point Radius", points, kGeometryColor, 150.0f, [](Node& n) {
			n.Inputs = { Implicit("Points", PinType::Geometry), SelectionPin(), F("Radius", 0.05f, 0.0f) };
			n.Outputs = { Out("Points", PinType::Geometry) };
		}, [](ExecContext& c) {
			GeometrySet g = c.Geometry("Points");
			if (g.HasPoints()) {
				const Array values = NodeHelpers::Evaluate(g, Component::Points, Domain::Point, c.Field("Radius"), DT::Float);
				const Array mask = NodeHelpers::Mask(c, g, Component::Points, Domain::Point);
				PointCloud& cloud = g.PointsForWrite();
				NodeHelpers::SetMasked(cloud.Attributes, "radius", values, mask, cloud.Count());
			}
			c.Output("Points", std::move(g));
		});

		// ---------------- Instances ----------------
		defs.Add("Geo.InstanceOnPoints", "Instance on Points", instances, kGeometryColor, 180.0f, [](Node& n) {
			n.Inputs = { Implicit("Points", PinType::Geometry), SelectionPin(), Implicit("Instance", PinType::Geometry), B("Pick Instance", false),
				Implicit("Instance Index", PinType::Int), V("Rotation"), V("Scale", glm::vec3(1.0f)) };
			n.Outputs = { Out("Instances", PinType::Geometry) };
		}, [](ExecContext& c) {
			const GeometrySet in = c.Geometry("Points");
			const GeometrySet instance = c.Geometry("Instance");
			const bool pick = c.Bool("Pick Instance");
			Instances result;
			// Choices: the instances of the Instance input (Pick Instance), or all of it as one
			std::vector<int> choices;
			std::vector<glm::mat4> choiceTransforms;
			if (pick && instance.HasInstances()) {
				const Instances& source = *instance.InstancesData();
				for (size_t k = 0; k < source.Count(); k++) {
					choices.push_back(result.AddSource(source.Sources[static_cast<size_t>(source.References[k])]));
					choiceTransforms.push_back(source.Transforms[k]);
				}
			}
			else if (!instance.Empty()) {
				choices.push_back(result.AddSource(std::make_shared<const GeometrySet>(instance)));
				choiceTransforms.push_back(glm::mat4(1.0f));
			}
			const FieldPtr index = c.FieldOr("Instance Index", IDField());
			auto place = [&](Component component) {
				const FieldContext ctx = FieldContext::Of(in, component, Domain::Point);
				if (ctx.Size == 0 || choices.empty()) return;
				const Array mask = EvaluateAs(c.Field("Selection"), ctx, DT::Bool);
				const Array positions = EvaluateAs(PositionField(), ctx, DT::Vector);
				const Array rotation = EvaluateAs(c.Field("Rotation"), ctx, DT::Vector);
				const Array scale = EvaluateAs(c.Field("Scale"), ctx, DT::Vector);
				const Array picked = EvaluateAs(index, ctx, DT::Int);
				std::vector<int> kept;
				for (size_t i = 0; i < ctx.Size; i++) {
					if (!Values<DT::Bool>(mask)[i]) continue;
					const int count = static_cast<int>(choices.size());
					const int k = pick ? ((Values<DT::Int>(picked)[i] % count) + count) % count : 0;
					result.Transforms.push_back(GeoMath::Compose(Values<DT::Vector>(positions)[i], Values<DT::Vector>(rotation)[i], Values<DT::Vector>(scale)[i]) * choiceTransforms[k]);
					result.References.push_back(choices[k]);
					kept.push_back(static_cast<int>(i));
				}
				// The point attributes go with the instances (colors, ids...)
				const AttributeSet* attributes = component == Component::Mesh ? &in.Mesh()->PointAttributes
					: component == Component::Points ? &in.Points()->Attributes : &in.CurvesData()->PointAttributes;
				result.Attributes.Append(attributes->Gather(kept), result.Count() - kept.size(), kept.size());
			};
			if (in.HasMesh()) place(Component::Mesh);
			if (in.HasPoints()) place(Component::Points);
			if (in.HasCurves()) place(Component::Curves);
			result.Attributes.Remove("radius");
			result.Attributes.Remove("rotation");
			result.Attributes.Remove("normal");
			result.Attributes.Remove("tangent");
			result.Attributes.Resize(result.Count());
			GeometrySet out;
			out.SetInstances(std::move(result));
			c.Output("Instances", std::move(out));
		}).Description = "A copy of Instance on every point (cheap: shared, drawn many times)";

		defs.Add("Geo.InstancesToPoints", "Instances to Points", instances, kGeometryColor, 170.0f, [](Node& n) {
			n.Inputs = { Implicit("Instances", PinType::Geometry), SelectionPin(), Implicit("Position", PinType::Vec3), F("Radius", 0.05f, 0.0f) };
			n.Outputs = { Out("Points", PinType::Geometry) };
		}, [](ExecContext& c) {
			const GeometrySet in = c.Geometry("Instances");
			GeometrySet out;
			if (in.HasInstances()) {
				const FieldContext ctx = FieldContext::Of(in, Component::Instances, Domain::Instance);
				const Array mask = EvaluateAs(c.Field("Selection"), ctx, DT::Bool);
				const Array positions = EvaluateAs(c.FieldOr("Position", PositionField()), ctx, DT::Vector);
				const Array radius = EvaluateAs(c.Field("Radius"), ctx, DT::Float);
				std::vector<int> kept;
				for (size_t i = 0; i < ctx.Size; i++) if (Values<DT::Bool>(mask)[i]) kept.push_back(static_cast<int>(i));
				PointCloud cloud;
				for (int i : kept) cloud.Positions.push_back(Values<DT::Vector>(positions)[i]);
				cloud.Attributes = in.InstancesData()->Attributes.Gather(kept);
				cloud.Attributes.Set("radius", Gather(radius, kept));
				out.SetPoints(std::move(cloud));
			}
			c.Output("Points", std::move(out));
		});

		defs.Add("Geo.TranslateInstances", "Translate Instances", instances, kGeometryColor, 170.0f, [](Node& n) {
			n.Inputs = { Implicit("Instances", PinType::Geometry), SelectionPin(), V("Translation"), B("Local Space", true) };
			n.Outputs = { Out("Instances", PinType::Geometry) };
		}, [](ExecContext& c) {
			const bool local = c.Bool("Local Space");
			const FieldPtr translation = c.Field("Translation");
			ModifyInstances(c, [&](GeometrySet& g, const FieldContext& ctx, const std::vector<uint8_t>& mask) {
				const Array t = EvaluateAs(translation, ctx, DT::Vector);
				for (size_t i = 0; i < mask.size(); i++) {
					if (!mask[i]) continue;
					glm::mat4& m = g.InstancesForWrite().Transforms[i];
					const glm::vec3 d = Values<DT::Vector>(t)[i];
					m[3] += glm::vec4(local ? glm::mat3(m) * d : d, 0.0f);
				}
			});
		});

		defs.Add("Geo.RotateInstances", "Rotate Instances", instances, kGeometryColor, 170.0f, [](Node& n) {
			n.Inputs = { Implicit("Instances", PinType::Geometry), SelectionPin(), V("Rotation"), V("Pivot Point"), B("Local Space", true) };
			n.Outputs = { Out("Instances", PinType::Geometry) };
		}, [](ExecContext& c) {
			const bool local = c.Bool("Local Space");
			const FieldPtr rotation = c.Field("Rotation"), pivot = c.Field("Pivot Point");
			ModifyInstances(c, [&](GeometrySet& g, const FieldContext& ctx, const std::vector<uint8_t>& mask) {
				const Array r = EvaluateAs(rotation, ctx, DT::Vector), p = EvaluateAs(pivot, ctx, DT::Vector);
				for (size_t i = 0; i < mask.size(); i++) {
					if (!mask[i]) continue;
					glm::mat4& m = g.InstancesForWrite().Transforms[i];
					const glm::mat4 turn(GeoMath::EulerToMatrix(Values<DT::Vector>(r)[i]));
					const glm::vec3 pv = Values<DT::Vector>(p)[i];
					if (local) m = m * glm::translate(glm::mat4(1.0f), pv) * turn * glm::translate(glm::mat4(1.0f), -pv);
					else m = glm::translate(glm::mat4(1.0f), pv) * turn * glm::translate(glm::mat4(1.0f), -pv) * m;
				}
			});
		});

		defs.Add("Geo.ScaleInstances", "Scale Instances", instances, kGeometryColor, 170.0f, [](Node& n) {
			n.Inputs = { Implicit("Instances", PinType::Geometry), SelectionPin(), V("Scale", glm::vec3(1.0f)), V("Center"), B("Local Space", true) };
			n.Outputs = { Out("Instances", PinType::Geometry) };
		}, [](ExecContext& c) {
			const bool local = c.Bool("Local Space");
			const FieldPtr scale = c.Field("Scale"), center = c.Field("Center");
			ModifyInstances(c, [&](GeometrySet& g, const FieldContext& ctx, const std::vector<uint8_t>& mask) {
				const Array s = EvaluateAs(scale, ctx, DT::Vector), p = EvaluateAs(center, ctx, DT::Vector);
				for (size_t i = 0; i < mask.size(); i++) {
					if (!mask[i]) continue;
					glm::mat4& m = g.InstancesForWrite().Transforms[i];
					const glm::vec3 cv = Values<DT::Vector>(p)[i];
					const glm::mat4 scaling = glm::translate(glm::mat4(1.0f), cv) * glm::scale(glm::mat4(1.0f), Values<DT::Vector>(s)[i]) * glm::translate(glm::mat4(1.0f), -cv);
					m = local ? m * scaling : scaling * m;
				}
			});
		});

		auto transformInput = [&](const char* type, const char* title, const char* output, bool rotation) {
			defs.Add(type, title, "Input", kInputColor, 150.0f, [output](Node& n) { n.Outputs = { Out(output, PinType::Vec3) }; },
				[output, rotation](ExecContext& c) {
					c.Output(output, std::make_shared<ContextField>(DT::Vector, [rotation](const FieldContext& ctx) -> Array {
						if (ctx.Owner != Component::Instances || !ctx.Geometry->InstancesData()) return MakeArray(DT::Vector, ctx.Size);
						std::vector<glm::vec3> values;
						for (const glm::mat4& m : ctx.Geometry->InstancesData()->Transforms)
							values.push_back(rotation ? GeoMath::MatrixToEuler(RotationOf(m)) : ScaleOf(m));
						return values;
					}));
				});
		};
		transformInput("Geo.InstanceRotation", "Instance Rotation", "Rotation", true);
		transformInput("Geo.InstanceScale", "Instance Scale", "Scale", false);
	}

}
