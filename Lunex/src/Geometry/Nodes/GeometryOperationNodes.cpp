#include "stpch.h"
#include "NodeDefinitions.h"
#include "NodeHelpers.h"
#include "TypedSockets.h"
#include "Geometry/Data/GeoMath.h"
#include "Geometry/Operations/MeshOperations.h"
#include "Geometry/Operations/MeshPrimitives.h"

#include <algorithm>

// Geometry: Join, Transform, Set Position, Delete / Separate, Bounding Box, Realize Instances,
// Separate Components, Merge by Distance, Geometry to Instance, Set ID; and the material and
// shading of faces (Set Material, Set Material Index, Material Selection, Set Shade Smooth)

namespace Lunex::GeometryNodes {

	using namespace Graph;
	using namespace Graph::PinBuilders;
	using namespace Geo;
	using DT = DataType;
	using NodeHelpers::SelectionPin;
	namespace Ops = MeshOperations;

	namespace {
		Ops::Mask ToMask(const Array& bools) { return Values<DT::Bool>(bools); }

		Ops::Mask Inverted(Ops::Mask m) {
			for (uint8_t& v : m) v = v ? 0 : 1;
			return m;
		}

		// Removes the elements selected on `domain` from every component that has it
		GeometrySet DeleteSelected(const GeometrySet& in, Domain domain, const FieldPtr& selection, bool invert) {
			GeometrySet out = in;
			auto mask = [&](Component component, Domain d) {
				Ops::Mask m = ToMask(EvaluateAs(selection, FieldContext::Of(in, component, d), DT::Bool));
				return invert ? Inverted(std::move(m)) : m;
			};
			switch (domain) {
				case Domain::Point:
					if (in.HasMesh()) out.SetMesh(Ops::DeletePoints(*in.Mesh(), mask(Component::Mesh, Domain::Point)));
					if (in.HasPoints()) out.SetPoints(Ops::DeletePoints(*in.Points(), mask(Component::Points, Domain::Point)));
					if (in.HasCurves()) out.SetCurves(Ops::DeletePoints(*in.CurvesData(), mask(Component::Curves, Domain::Point)));
					break;
				case Domain::Face:
				case Domain::Corner:
					if (in.HasMesh()) out.SetMesh(Ops::DeleteFaces(*in.Mesh(), mask(Component::Mesh, Domain::Face)));
					break;
				case Domain::Curve:
					if (in.HasCurves()) out.SetCurves(Ops::DeleteCurves(*in.CurvesData(), mask(Component::Curves, Domain::Curve)));
					break;
				case Domain::Instance:
					if (in.HasInstances()) out.SetInstances(Ops::DeleteInstances(*in.InstancesData(), mask(Component::Instances, Domain::Instance)));
					break;
			}
			return out;
		}

		const std::vector<std::string> kDeleteDomains = { "Point", "Face", "Spline", "Instance" };

		// Writes a per-face value of every mesh (and the meshes inside instances)
		template<typename Fn>
		void ModifyMeshes(ExecContext& c, Fn modify) {
			GeometrySet geometry = c.Geometry("Geometry");
			ForEachGeometry(geometry, [&](GeometrySet& g) { if (g.HasMesh()) modify(g); });
			c.Output("Geometry", std::move(geometry));
		}
	}

	void RegisterGeometryOperationNodes(NodeDefinitions& defs) {
		const char* category = "Geometry";

		defs.Add("Geo.JoinGeometry", "Join Geometry", category, kGeometryColor, 150.0f, [](Node& n) {
			n.Inputs = { Multi(In("Geometry", PinType::Geometry)) };
			n.Outputs = { Out("Geometry", PinType::Geometry) };
		}, [](ExecContext& c) {
			GeometrySet out;
			for (const GeometrySet& g : c.Geometries("Geometry")) Join(out, g);
			c.Output("Geometry", std::move(out));
		}).Description = "Everything linked into one geometry";

		defs.Add("Geo.TransformGeometry", "Transform Geometry", category, kGeometryColor, 170.0f, [](Node& n) {
			n.Inputs = { Implicit("Geometry", PinType::Geometry), V("Translation"), V("Rotation"), V("Scale", glm::vec3(1.0f)) };
			n.Outputs = { Out("Geometry", PinType::Geometry) };
		}, [](ExecContext& c) {
			GeometrySet g = c.Geometry("Geometry");
			Transform(g, GeoMath::Compose(c.Vector("Translation"), c.Vector("Rotation"), c.Vector("Scale")));
			c.Output("Geometry", std::move(g));
		}).Description = "Moves, turns (radians) and scales the whole geometry";

		defs.Add("Geo.SetPosition", "Set Position", category, kGeometryColor, 160.0f, [](Node& n) {
			n.Inputs = { Implicit("Geometry", PinType::Geometry), SelectionPin(), Implicit("Position", PinType::Vec3), V("Offset") };
			n.Outputs = { Out("Geometry", PinType::Geometry) };
		}, [](ExecContext& c) {
			const GeometrySet in = c.Geometry("Geometry");
			GeometrySet out = in;
			const FieldPtr position = c.FieldOr("Position", PositionField()), offset = c.Field("Offset"), selection = c.Field("Selection");
			auto moved = [&](Component component, Domain domain) {
				const FieldContext ctx = FieldContext::Of(in, component, domain);
				const Array p = EvaluateAs(position, ctx, DT::Vector), o = EvaluateAs(offset, ctx, DT::Vector), s = EvaluateAs(selection, ctx, DT::Bool);
				std::vector<glm::vec3> result = Values<DT::Vector>(EvaluateAs(PositionField(), ctx, DT::Vector));
				for (size_t i = 0; i < result.size(); i++)
					if (Values<DT::Bool>(s)[i]) result[i] = Values<DT::Vector>(p)[i] + Values<DT::Vector>(o)[i];
				return result;
			};
			if (in.HasMesh()) out.MeshForWrite().Positions = moved(Component::Mesh, Domain::Point);
			if (in.HasPoints()) out.PointsForWrite().Positions = moved(Component::Points, Domain::Point);
			if (in.HasCurves()) out.CurvesForWrite().Positions = moved(Component::Curves, Domain::Point);
			if (in.HasInstances()) {
				const std::vector<glm::vec3> p = moved(Component::Instances, Domain::Instance);
				auto& transforms = out.InstancesForWrite().Transforms;
				for (size_t i = 0; i < transforms.size(); i++) transforms[i][3] = glm::vec4(p[i], 1.0f);
			}
			c.Output("Geometry", std::move(out));
		}).Description = "Moves points (vertices, curve points, instances) to Position + Offset";

		auto& del = defs.Add("Geo.DeleteGeometry", "Delete Geometry", category, kGeometryColor, 160.0f, [](Node& n) {
			n.Inputs = { Implicit("Geometry", PinType::Geometry), SelectionPin() };
			n.Outputs = { Out("Geometry", PinType::Geometry) };
			n.Properties["Domain"] = "Point";
		}, [](ExecContext& c) {
			const Domain domain = TypedSockets::DomainFromName(c.Prop("Domain", "Point"));
			GeometrySet geometry = c.Geometry("Geometry");
			const FieldPtr selection = c.Field("Selection");
			ForEachGeometry(geometry, [&](GeometrySet& g) { g = DeleteSelected(g, domain, selection, false); });
			c.Output("Geometry", std::move(geometry));
		});
		del.Enums = { { "Domain", kDeleteDomains } };
		del.Description = "Removes the selected elements (faces also take the points only they used)";

		auto& separate = defs.Add("Geo.SeparateGeometry", "Separate Geometry", category, kGeometryColor, 160.0f, [](Node& n) {
			n.Inputs = { Implicit("Geometry", PinType::Geometry), SelectionPin() };
			n.Outputs = { Out("Selection", PinType::Geometry), Out("Inverted", PinType::Geometry) };
			n.Properties["Domain"] = "Point";
		}, [](ExecContext& c) {
			const Domain domain = TypedSockets::DomainFromName(c.Prop("Domain", "Point"));
			const GeometrySet in = c.Geometry("Geometry");
			const FieldPtr selection = c.Field("Selection");
			if (c.OutputUsed("Selection")) c.Output("Selection", DeleteSelected(in, domain, selection, true));
			if (c.OutputUsed("Inverted")) c.Output("Inverted", DeleteSelected(in, domain, selection, false));
		});
		separate.Enums = { { "Domain", kDeleteDomains } };

		defs.Add("Geo.BoundingBox", "Bounding Box", category, kGeometryColor, 150.0f, [](Node& n) {
			n.Inputs = { Implicit("Geometry", PinType::Geometry) };
			n.Outputs = { Out("Bounding Box", PinType::Geometry), Out("Min", PinType::Vec3), Out("Max", PinType::Vec3) };
		}, [](ExecContext& c) {
			const GeometrySet g = Realize(c.Geometry("Geometry"));
			glm::vec3 lo(1e30f), hi(-1e30f);
			auto add = [&](const std::vector<glm::vec3>& points) { for (const glm::vec3& p : points) { lo = glm::min(lo, p); hi = glm::max(hi, p); } };
			if (g.Mesh()) add(g.Mesh()->Positions);
			if (g.Points()) add(g.Points()->Positions);
			if (g.CurvesData()) add(g.CurvesData()->Positions);
			if (lo.x > hi.x) { lo = hi = glm::vec3(0.0f); }
			c.Output("Min", Constant(lo));
			c.Output("Max", Constant(hi));
			if (c.OutputUsed("Bounding Box")) {
				GeoMesh box = MeshPrimitives::Cube(hi - lo, 2, 2, 2);
				for (glm::vec3& p : box.Positions) p += (lo + hi) * 0.5f;
				GeometrySet out;
				out.SetMesh(std::move(box));
				c.Output("Bounding Box", std::move(out));
			}
		});

		defs.Add("Geo.RealizeInstances", "Realize Instances", category, kGeometryColor, 160.0f, [](Node& n) {
			n.Inputs = { Implicit("Geometry", PinType::Geometry) };
			n.Outputs = { Out("Geometry", PinType::Geometry) };
		}, [](ExecContext& c) { c.Output("Geometry", Realize(c.Geometry("Geometry"))); })
			.Description = "Instances become real geometry (needed before editing what they show)";

		defs.Add("Geo.SeparateComponents", "Separate Components", category, kGeometryColor, 170.0f, [](Node& n) {
			n.Inputs = { Implicit("Geometry", PinType::Geometry) };
			n.Outputs = { Out("Mesh", PinType::Geometry), Out("Point Cloud", PinType::Geometry), Out("Curve", PinType::Geometry), Out("Instances", PinType::Geometry) };
		}, [](ExecContext& c) {
			const GeometrySet g = c.Geometry("Geometry");
			c.Output("Mesh", g.Only(Component::Mesh));
			c.Output("Point Cloud", g.Only(Component::Points));
			c.Output("Curve", g.Only(Component::Curves));
			c.Output("Instances", g.Only(Component::Instances));
		});

		defs.Add("Geo.MergeByDistance", "Merge by Distance", category, kGeometryColor, 160.0f, [](Node& n) {
			n.Inputs = { Implicit("Geometry", PinType::Geometry), SelectionPin(), F("Distance", 0.001f, 0.0f) };
			n.Outputs = { Out("Geometry", PinType::Geometry) };
		}, [](ExecContext& c) {
			const float distance = c.Float("Distance");
			GeometrySet geometry = c.Geometry("Geometry");
			ForEachGeometry(geometry, [&](GeometrySet& g) {
				if (g.HasMesh()) g.SetMesh(Ops::MergeByDistance(*g.Mesh(), distance, ToMask(NodeHelpers::Mask(c, g, Component::Mesh, Domain::Point))));
				if (g.HasPoints()) g.SetPoints(Ops::MergeByDistance(*g.Points(), distance, ToMask(NodeHelpers::Mask(c, g, Component::Points, Domain::Point))));
			});
			c.Output("Geometry", std::move(geometry));
		});

		defs.Add("Geo.GeometryToInstance", "Geometry to Instance", category, kGeometryColor, 170.0f, [](Node& n) {
			n.Inputs = { Multi(In("Geometry", PinType::Geometry)) };
			n.Outputs = { Out("Instances", PinType::Geometry) };
		}, [](ExecContext& c) {
			Instances instances;
			for (GeometrySet& g : c.Geometries("Geometry")) {
				instances.Transforms.push_back(glm::mat4(1.0f));
				instances.References.push_back(instances.AddSource(std::make_shared<const GeometrySet>(std::move(g))));
			}
			instances.Attributes.Resize(instances.Count());
			GeometrySet out;
			out.SetInstances(std::move(instances));
			c.Output("Instances", std::move(out));
		}).Description = "One instance per input: choices for Instance on Points > Pick Instance";

		defs.Add("Geo.SetID", "Set ID", category, kGeometryColor, 140.0f, [](Node& n) {
			n.Inputs = { Implicit("Geometry", PinType::Geometry), SelectionPin(), Implicit("ID", PinType::Int) };
			n.Outputs = { Out("Geometry", PinType::Geometry) };
		}, [](ExecContext& c) {
			const GeometrySet in = c.Geometry("Geometry");
			GeometrySet out = in;
			const FieldPtr id = c.FieldOr("ID", IndexField());
			auto write = [&](Component component, Domain domain, AttributeSet& set, size_t size) {
				NodeHelpers::SetMasked(set, "id", NodeHelpers::Evaluate(in, component, domain, id, DT::Int), NodeHelpers::Mask(c, in, component, domain), size);
			};
			if (in.HasMesh()) write(Component::Mesh, Domain::Point, out.MeshForWrite().PointAttributes, in.Mesh()->PointCount());
			if (in.HasPoints()) write(Component::Points, Domain::Point, out.PointsForWrite().Attributes, in.Points()->Count());
			if (in.HasCurves()) write(Component::Curves, Domain::Point, out.CurvesForWrite().PointAttributes, in.CurvesData()->PointCount());
			if (in.HasInstances()) write(Component::Instances, Domain::Instance, out.InstancesForWrite().Attributes, in.InstancesData()->Count());
			c.Output("Geometry", std::move(out));
		}).Description = "The identity random values are based on (keeps them when elements are added or removed)";

		// ---------------- Material and shading ----------------
		const char* material = "Material";
		defs.Add("Geo.SetMaterial", "Set Material", material, kGeometryColor, 170.0f, [](Node& n) {
			n.Inputs = { Implicit("Geometry", PinType::Geometry), SelectionPin(), In("Material", PinType::Material) };
			n.Outputs = { Out("Geometry", PinType::Geometry) };
		}, [](ExecContext& c) {
			const std::string path = c.Text("Material");
			ModifyMeshes(c, [&](GeometrySet& g) {
				const Array mask = NodeHelpers::Mask(c, g, Component::Mesh, Domain::Face);
				GeoMesh& mesh = g.MeshForWrite();
				if (mesh.Materials.empty()) mesh.Materials.push_back("");   // slot 0: the faces not selected keep the default material
				auto it = std::find(mesh.Materials.begin(), mesh.Materials.end(), path);
				if (it == mesh.Materials.end()) { mesh.Materials.push_back(path); it = mesh.Materials.end() - 1; }
				const int slot = static_cast<int>(it - mesh.Materials.begin());
				NodeHelpers::SetMasked(mesh.FaceAttributes, "material_index", FilledArray(Scalar::Int(slot), mesh.FaceCount()), mask, mesh.FaceCount());
			});
		}).Description = "The material of the selected faces (drop a .lumat on the socket)";

		defs.Add("Geo.SetMaterialIndex", "Set Material Index", material, kGeometryColor, 170.0f, [](Node& n) {
			n.Inputs = { Implicit("Geometry", PinType::Geometry), SelectionPin(), I("Material Index", 0, 0) };
			n.Outputs = { Out("Geometry", PinType::Geometry) };
		}, [](ExecContext& c) {
			ModifyMeshes(c, [&](GeometrySet& g) {
				const Array values = NodeHelpers::Evaluate(g, Component::Mesh, Domain::Face, c.Field("Material Index"), DT::Int);
				const Array mask = NodeHelpers::Mask(c, g, Component::Mesh, Domain::Face);
				GeoMesh& mesh = g.MeshForWrite();
				NodeHelpers::SetMasked(mesh.FaceAttributes, "material_index", values, mask, mesh.FaceCount());
			});
		});

		defs.Add("Geo.MaterialSelection", "Material Selection", material, kGeometryColor, 160.0f, [](Node& n) {
			n.Inputs = { In("Material", PinType::Material) };
			n.Outputs = { Out("Selection", PinType::Bool) };
		}, [](ExecContext& c) {
			const std::string path = c.Text("Material");
			c.Output("Selection", std::make_shared<ContextField>(DT::Bool, [path](const FieldContext& ctx) -> Array {
				const GeoMesh* mesh = ctx.Owner == Component::Mesh ? ctx.Geometry->Mesh() : nullptr;
				if (!mesh) return MakeArray(DT::Bool, ctx.Size);
				std::vector<uint8_t> selected(mesh->FaceCount(), 0);
				const Array* index = mesh->FaceAttributes.Find("material_index");
				const Array indices = index ? Convert(*index, DT::Int) : MakeArray(DT::Int, mesh->FaceCount());
				for (size_t f = 0; f < selected.size(); f++) {
					const int slot = Values<DT::Int>(indices)[f];
					const std::string slotPath = slot >= 0 && slot < static_cast<int>(mesh->Materials.size()) ? mesh->Materials[slot] : std::string();
					selected[f] = slotPath == path;
				}
				return mesh->Adapt(selected, Domain::Face, ctx.On);
			}));
		});

		defs.Add("Geo.SetShadeSmooth", "Set Shade Smooth", material, kGeometryColor, 160.0f, [](Node& n) {
			n.Inputs = { Implicit("Geometry", PinType::Geometry), SelectionPin(), B("Shade Smooth", true) };
			n.Outputs = { Out("Geometry", PinType::Geometry) };
		}, [](ExecContext& c) {
			ModifyMeshes(c, [&](GeometrySet& g) {
				const Array values = NodeHelpers::Evaluate(g, Component::Mesh, Domain::Face, c.Field("Shade Smooth"), DT::Bool);
				const Array mask = NodeHelpers::Mask(c, g, Component::Mesh, Domain::Face);
				GeoMesh& mesh = g.MeshForWrite();
				NodeHelpers::SetMasked(mesh.FaceAttributes, "smooth", values, mask, mesh.FaceCount());
				// Its shading is the one asked for here, not the one the model came with
				for (const auto& [name, type] : { std::pair{ "normal_group", DT::Float }, std::pair{ "normal_offset", DT::Vector } })
					if (mesh.CornerAttributes.Has(name))
						NodeHelpers::SetMasked(mesh.CornerAttributes, name, MakeArray(type, mesh.CornerCount()), mesh.Adapt(mask, Domain::Face, Domain::Corner), mesh.CornerCount());
			});
		});
	}

}
