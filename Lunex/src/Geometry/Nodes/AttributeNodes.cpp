#include "stpch.h"
#include "NodeDefinitions.h"
#include "NodeHelpers.h"
#include "TypedSockets.h"

#include <algorithm>
#include <cmath>
#include <sstream>

// Attributes: Store / Remove Named Attribute, Named Attribute, Capture Attribute, Attribute
// Statistic, Domain Size

namespace Lunex::GeometryNodes {

	using namespace Graph;
	using namespace Graph::PinBuilders;
	using namespace Geo;
	using DT = DataType;
	using NodeHelpers::SelectionPin;
	namespace TS = TypedSockets;

	namespace {
		// The attribute sets of a geometry that live on `domain`, with their owner and size
		struct Target {
			Component Owner;
			AttributeSet* Set;
			size_t Size;
		};
		std::vector<Target> Targets(GeometrySet& g, Domain domain) {
			std::vector<Target> out;
			switch (domain) {
				case Domain::Point:
					if (g.HasMesh()) { GeoMesh& m = g.MeshForWrite(); out.push_back({ Component::Mesh, &m.PointAttributes, m.PointCount() }); }
					if (g.HasPoints()) { PointCloud& p = g.PointsForWrite(); out.push_back({ Component::Points, &p.Attributes, p.Count() }); }
					if (g.HasCurves()) { Curves& c = g.CurvesForWrite(); out.push_back({ Component::Curves, &c.PointAttributes, c.PointCount() }); }
					break;
				case Domain::Face:
					if (g.HasMesh()) { GeoMesh& m = g.MeshForWrite(); out.push_back({ Component::Mesh, &m.FaceAttributes, m.FaceCount() }); }
					break;
				case Domain::Corner:
					if (g.HasMesh()) { GeoMesh& m = g.MeshForWrite(); out.push_back({ Component::Mesh, &m.CornerAttributes, m.CornerCount() }); }
					break;
				case Domain::Curve:
					if (g.HasCurves()) { Curves& c = g.CurvesForWrite(); out.push_back({ Component::Curves, &c.CurveAttributes, c.CurveCount() }); }
					break;
				case Domain::Instance:
					if (g.HasInstances()) { Instances& i = g.InstancesForWrite(); out.push_back({ Component::Instances, &i.Attributes, i.Count() }); }
					break;
			}
			return out;
		}

		// The components of a geometry that have `domain`, in the order Targets lists them
		std::vector<Component> Owners(const GeometrySet& g, Domain domain) {
			std::vector<Component> owners;
			switch (domain) {
				case Domain::Point:
					if (g.HasMesh()) owners.push_back(Component::Mesh);
					if (g.HasPoints()) owners.push_back(Component::Points);
					if (g.HasCurves()) owners.push_back(Component::Curves);
					break;
				case Domain::Face: case Domain::Corner: if (g.HasMesh()) owners.push_back(Component::Mesh); break;
				case Domain::Curve: if (g.HasCurves()) owners.push_back(Component::Curves); break;
				case Domain::Instance: if (g.HasInstances()) owners.push_back(Component::Instances); break;
			}
			return owners;
		}

		// Evaluates `value` (and the selection) on every component first, then writes: the fields
		// read the geometry as it was
		void Store(ExecContext& c, GeometrySet& g, const std::string& name, Domain domain, const FieldPtr& value, DT type, bool useSelection) {
			std::vector<std::pair<Array, Array>> computed;
			for (Component owner : Owners(g, domain)) {
				Array values = NodeHelpers::Evaluate(g, owner, domain, value, type);
				Array mask = useSelection ? NodeHelpers::Mask(c, g, owner, domain) : FilledArray(Scalar::Bool(true), SizeOf(values));
				computed.push_back({ std::move(values), std::move(mask) });
			}
			const std::vector<Target> targets = Targets(g, domain);
			for (size_t i = 0; i < targets.size() && i < computed.size(); i++) {
				// The same name on another domain of the component would shadow this one: remove it
				for (Domain other : { Domain::Point, Domain::Face, Domain::Corner, Domain::Curve, Domain::Instance })
					if (other != domain)
						for (const Target& t : Targets(g, other)) if (t.Owner == targets[i].Owner) t.Set->Remove(name);
				NodeHelpers::SetMasked(*targets[i].Set, name, computed[i].first, computed[i].second, targets[i].Size);
			}
		}

		std::string Anonymous(ExecContext& c, const char* what) {
			std::ostringstream s;
			s << "." << what << "_" << reinterpret_cast<uintptr_t>(&c.Node());
			return s.str();
		}
	}

	void RegisterAttributeNodes(NodeDefinitions& defs) {
		const char* category = "Attribute";
		const std::vector<std::string>& domains = TS::DomainNames();

		auto& store = defs.Add("Geo.StoreNamedAttribute", "Store Named Attribute", category, kAttributeColor, 180.0f, [](Node& n) {
			n.Inputs = { Implicit("Geometry", PinType::Geometry), SelectionPin(), In("Name", PinType::String) };
			TS::AddInputs(n.Inputs, "Value", TS::FieldTypes());
			n.Outputs = { Out("Geometry", PinType::Geometry) };
			n.Properties["Data Type"] = "Float";
			n.Properties["Domain"] = "Point";
		}, [](ExecContext& c) {
			const std::string name = c.Text("Name");
			const TS::SocketType& type = TS::Find(c.Prop("Data Type", "Float"));
			const Domain domain = TS::DomainFromName(c.Prop("Domain", "Point"));
			GeometrySet geometry = c.Geometry("Geometry");
			if (name.empty()) { c.Output("Geometry", std::move(geometry)); return; }
			const FieldPtr value = c.Field(TS::Typed("Value", type).c_str());
			ForEachGeometry(geometry, [&](GeometrySet& g) { Store(c, g, name, domain, value, type.Data, true); });
			c.Output("Geometry", std::move(geometry));
		});
		store.Enums = { { "Data Type", TS::Names(TS::FieldTypes()) }, { "Domain", domains } };
		store.PinVisible = [](const Node& n, const Pin& p) { return TS::Visible(n, p); };
		store.Description = "Saves the field under a name (uv_map on Face Corner: texture coordinates; color: vertex color)";

		auto& named = defs.Add("Geo.NamedAttribute", "Named Attribute", category, kAttributeColor, 170.0f, [](Node& n) {
			n.Inputs = { In("Name", PinType::String) };
			TS::AddOutputs(n.Outputs, "Attribute", TS::FieldTypes());
			n.Outputs.push_back(Out("Exists", PinType::Bool));
			n.Properties["Data Type"] = "Float";
		}, [](ExecContext& c) {
			const std::string name = c.Text("Name");
			const TS::SocketType& type = TS::Find(c.Prop("Data Type", "Float"));
			c.Output(TS::Typed("Attribute", type).c_str(), std::make_shared<InputField>(InputField::Kind::Named, type.Data, name));
			c.Output("Exists", std::make_shared<ContextField>(DT::Bool, [name](const FieldContext& ctx) -> Array {
				Array unused;
				return FilledArray(Scalar::Bool(ctx.ReadAttribute(name, unused)), ctx.Size);
			}));
		});
		named.Enums = { { "Data Type", TS::Names(TS::FieldTypes()) } };
		named.PinVisible = [](const Node& n, const Pin& p) { return TS::Visible(n, p); };

		defs.Add("Geo.RemoveNamedAttribute", "Remove Named Attribute", category, kAttributeColor, 180.0f, [](Node& n) {
			n.Inputs = { Implicit("Geometry", PinType::Geometry), In("Name", PinType::String) };
			n.Outputs = { Out("Geometry", PinType::Geometry) };
		}, [](ExecContext& c) {
			const std::string name = c.Text("Name");
			GeometrySet geometry = c.Geometry("Geometry");
			ForEachGeometry(geometry, [&](GeometrySet& g) {
				for (Domain d : { Domain::Point, Domain::Face, Domain::Corner, Domain::Curve, Domain::Instance })
					for (const Target& t : Targets(g, d)) t.Set->Remove(name);
			});
			c.Output("Geometry", std::move(geometry));
		});

		auto& capture = defs.Add("Geo.CaptureAttribute", "Capture Attribute", category, kAttributeColor, 170.0f, [](Node& n) {
			n.Inputs = { Implicit("Geometry", PinType::Geometry) };
			TS::AddInputs(n.Inputs, "Value", TS::FieldTypes());
			n.Outputs = { Out("Geometry", PinType::Geometry) };
			TS::AddOutputs(n.Outputs, "Attribute", TS::FieldTypes());
			n.Properties["Data Type"] = "Float";
			n.Properties["Domain"] = "Point";
		}, [](ExecContext& c) {
			const TS::SocketType& type = TS::Find(c.Prop("Data Type", "Float"));
			const Domain domain = TS::DomainFromName(c.Prop("Domain", "Point"));
			const std::string name = Anonymous(c, "capture");
			GeometrySet geometry = c.Geometry("Geometry");
			const FieldPtr value = c.Field(TS::Typed("Value", type).c_str());
			ForEachGeometry(geometry, [&](GeometrySet& g) { Store(c, g, name, domain, value, type.Data, false); });
			c.Output("Geometry", std::move(geometry));
			c.Output(TS::Typed("Attribute", type).c_str(), std::make_shared<InputField>(InputField::Kind::Named, type.Data, name));
		});
		capture.Enums = { { "Data Type", TS::Names(TS::FieldTypes()) }, { "Domain", domains } };
		capture.PinVisible = [](const Node& n, const Pin& p) { return TS::Visible(n, p); };
		capture.Description = "Keeps the field's values with the geometry here, so later nodes read them as they were";

		auto& statistic = defs.Add("Geo.AttributeStatistic", "Attribute Statistic", category, kAttributeColor, 180.0f, [](Node& n) {
			const auto types = std::vector<TS::SocketType>{ TS::Find("Float"), TS::Find("Vector") };
			n.Inputs = { Implicit("Geometry", PinType::Geometry), SelectionPin() };
			TS::AddInputs(n.Inputs, "Attribute", types);
			for (const char* output : { "Mean", "Median", "Sum", "Min", "Max", "Range", "Standard Deviation", "Variance" })
				TS::AddOutputs(n.Outputs, output, types);
			n.Properties["Data Type"] = "Float";
			n.Properties["Domain"] = "Point";
		}, [](ExecContext& c) {
			const bool vector = c.Prop("Data Type", "Float") == "Vector";
			const Domain domain = TS::DomainFromName(c.Prop("Domain", "Point"));
			const GeometrySet g = c.Geometry("Geometry");
			const FieldPtr value = c.Field(vector ? "Attribute Vector" : "Attribute Float");
			std::vector<glm::vec3> values;
			for (Component owner : Owners(g, domain)) {
				const Array v = NodeHelpers::Evaluate(g, owner, domain, value, DT::Vector);
				const Array m = NodeHelpers::Mask(c, g, owner, domain);
				for (size_t i = 0; i < SizeOf(v); i++) if (Values<DT::Bool>(m)[i]) values.push_back(Values<DT::Vector>(v)[i]);
			}
			glm::vec3 sum(0.0f), lo(0.0f), hi(0.0f), median(0.0f), variance(0.0f);
			if (!values.empty()) {
				lo = hi = values[0];
				for (const glm::vec3& v : values) { sum += v; lo = glm::min(lo, v); hi = glm::max(hi, v); }
				const glm::vec3 mean = sum / static_cast<float>(values.size());
				for (const glm::vec3& v : values) variance += (v - mean) * (v - mean);
				variance /= static_cast<float>(values.size());
				for (int k = 0; k < 3; k++) {
					std::vector<float> axis;
					for (const glm::vec3& v : values) axis.push_back(v[k]);
					std::nth_element(axis.begin(), axis.begin() + axis.size() / 2, axis.end());
					median[k] = axis[axis.size() / 2];
				}
			}
			const glm::vec3 mean = values.empty() ? glm::vec3(0.0f) : sum / static_cast<float>(values.size());
			auto out = [&](const char* name, const glm::vec3& v) {
				if (vector) c.Output((std::string(name) + " Vector").c_str(), Constant(v));
				else c.Output((std::string(name) + " Float").c_str(), Constant(v.x));
			};
			out("Mean", mean); out("Median", median); out("Sum", sum); out("Min", lo); out("Max", hi); out("Range", hi - lo);
			out("Standard Deviation", glm::sqrt(variance)); out("Variance", variance);
		});
		statistic.Enums = { { "Data Type", { "Float", "Vector" } }, { "Domain", domains } };
		statistic.PinVisible = [](const Node& n, const Pin& p) { return TS::Visible(n, p); };

		auto& domainSize = defs.Add("Geo.DomainSize", "Domain Size", category, kAttributeColor, 160.0f, [](Node& n) {
			n.Inputs = { Implicit("Geometry", PinType::Geometry) };
			n.Outputs = { Out("Point Count", PinType::Int), Out("Face Count", PinType::Int), Out("Face Corner Count", PinType::Int),
				Out("Spline Count", PinType::Int), Out("Instance Count", PinType::Int) };
			n.Properties["Component"] = "Mesh";
		}, [](ExecContext& c) {
			const GeometrySet g = c.Geometry("Geometry");
			const std::string component = c.Prop("Component", "Mesh");
			auto count = [](size_t n) { return Constant(Scalar::Int(static_cast<int>(n))); };
			if (component == "Point Cloud") c.Output("Point Count", count(g.Points() ? g.Points()->Count() : 0));
			else if (component == "Curve") {
				c.Output("Point Count", count(g.CurvesData() ? g.CurvesData()->PointCount() : 0));
				c.Output("Spline Count", count(g.CurvesData() ? g.CurvesData()->CurveCount() : 0));
			}
			else if (component == "Instances") c.Output("Instance Count", count(g.InstancesData() ? g.InstancesData()->Count() : 0));
			else {
				c.Output("Point Count", count(g.Mesh() ? g.Mesh()->PointCount() : 0));
				c.Output("Face Count", count(g.Mesh() ? g.Mesh()->FaceCount() : 0));
				c.Output("Face Corner Count", count(g.Mesh() ? g.Mesh()->CornerCount() : 0));
			}
		});
		domainSize.Enums = { { "Component", { "Mesh", "Point Cloud", "Curve", "Instances" } } };
		domainSize.PinVisible = [](const Node& n, const Pin& p) {
			const std::string component = Prop(n, "Component", "Mesh");
			if (p.Name == "Point Count") return component != "Instances";
			if (p.Name == "Face Count" || p.Name == "Face Corner Count") return component == "Mesh";
			if (p.Name == "Spline Count") return component == "Curve";
			if (p.Name == "Instance Count") return component == "Instances";
			return true;
		};
	}

}
