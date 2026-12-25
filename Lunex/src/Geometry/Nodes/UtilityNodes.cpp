#include "stpch.h"
#include "NodeDefinitions.h"
#include "Geometry/Data/GeoMath.h"
#include "TypedSockets.h"
#include "Geometry/Evaluation/ExecContext.h"
#include "Graph/MathOperations.h"
#include "Graph/Procedural.h"
#include "Graph/RampCurve.h"

#include <algorithm>
#include <type_traits>

// Utilities: Math, Vector Math, Boolean Math, Compare, Map Range, Clamp, Mix, Combine / Separate
// XYZ and Color, Random Value, Switch, Float to Integer, Vector Rotate, Align Euler to Vector,
// Sample Index, Evaluate on Domain, Accumulate Field. All of them work on fields: per element.

namespace Lunex::GeometryNodes {

	using namespace Graph;
	using namespace Graph::PinBuilders;
	using namespace Geo;
	using DT = DataType;
	namespace TS = TypedSockets;

	namespace {
		const std::vector<TS::SocketType>& Types(std::initializer_list<const char*> names) {
			static std::map<std::string, std::vector<TS::SocketType>> cache;
			std::string key;
			for (const char* n : names) key += std::string(n) + "|";
			auto it = cache.find(key);
			if (it != cache.end()) return it->second;
			std::vector<TS::SocketType> types;
			for (const char* n : names) types.push_back(TS::Find(n));
			return cache[key] = types;
		}

		// out[i] = mask[i] ? b[i] : a[i], on arrays of one type
		void Pick(const Array& mask, const Array& a, const Array& b, Array& out, size_t n) {
			const auto& m = Values<DT::Bool>(mask);
			std::visit([&](auto& o) {
				using V = std::decay_t<decltype(o)>;
				const auto& va = std::get<V>(a);
				const auto& vb = std::get<V>(b);
				for (size_t i = 0; i < n; i++) o[i] = m[i] ? vb[i] : va[i];
			}, out);
		}

		// out[i] = source[index[i]] (clamped, or the zero value outside)
		void Lookup(const Array& source, const std::vector<int32_t>& index, Array& out, size_t n, bool clamp) {
			std::visit([&](auto& o) {
				using V = std::decay_t<decltype(o)>;
				const auto& src = std::get<V>(source);
				const int count = static_cast<int>(src.size());
				for (size_t i = 0; i < n; i++) {
					int k = index[i];
					if (clamp) k = std::clamp(k, 0, count - 1);
					o[i] = (k >= 0 && k < count) ? src[k] : typename V::value_type{};
				}
			}, out);
		}

		bool CompareValues(const std::string& op, float a, float b, float epsilon) {
			if (op == "Less Than") return a < b;
			if (op == "Less Than or Equal") return a <= b;
			if (op == "Greater Than" || op == "Brighter") return a > b;
			if (op == "Greater Than or Equal") return a >= b;
			if (op == "Equal") return std::abs(a - b) <= epsilon;
			if (op == "Not Equal") return std::abs(a - b) > epsilon;
			if (op == "Darker") return a < b;
			return false;
		}

		float Luminance(const glm::vec4& c) { return 0.2126f * c.r + 0.7152f * c.g + 0.0722f * c.b; }

		glm::vec3 RotateAround(const glm::vec3& v, const glm::vec3& axis, float angle) {
			const float l = glm::length(axis);
			if (l < 1e-8f) return v;
			const glm::vec3 k = axis / l;
			const float c = std::cos(angle), s = std::sin(angle);
			return v * c + glm::cross(k, v) * s + k * glm::dot(k, v) * (1.0f - c);
		}

		int AxisIndex(const std::string& axis) { return axis == "X" ? 0 : axis == "Z" ? 2 : 1; }

		// Which component a domain belongs to (Point: the first one the geometry has)
		Component OwnerOf(const GeometrySet& g, Domain domain) {
			switch (domain) {
				case Domain::Face: case Domain::Corner: return Component::Mesh;
				case Domain::Curve: return Component::Curves;
				case Domain::Instance: return Component::Instances;
				default:
					if (g.HasMesh()) return Component::Mesh;
					if (g.HasPoints()) return Component::Points;
					return Component::Curves;
			}
		}
	}

	void RegisterUtilityNodes(NodeDefinitions& defs) {
		const std::vector<std::string>& domains = TS::DomainNames();

		// ---------------- Math ----------------
		auto& math = defs.Add("Geo.Math", "Math", "Utilities", kUtilityColor, 150.0f, [](Node& n) {
			n.Inputs = { Labeled(F("A", 0.5f), "Value"), Labeled(F("B", 0.5f), "Value"), Labeled(F("C", 0.5f), "Value") };
			n.Outputs = { Out("Value", PinType::Float) };
			n.Properties["Operation"] = "Add";
			n.Properties["Clamp"] = "0";
		}, [](ExecContext& c) {
			const int op = MathOperations::MathIndex(c.Prop("Operation", "Add"));
			const bool clamp = c.Toggle("Clamp");
			c.Output("Value", Map3<DT::Float, DT::Float, DT::Float, DT::Float>(c.Field("A"), c.Field("B"), c.Field("C"), [op, clamp](float a, float b, float x) {
				const float r = MathOperations::EvaluateMath(op, a, b, x);
				return clamp ? std::clamp(r, 0.0f, 1.0f) : r;
			}));
		});
		math.Enums = { { "Operation", MathOperations::MathList() } };
		math.Toggles = { "Clamp" };
		math.PinVisible = MathOperations::MathPinVisible;

		auto& vmath = defs.Add("Geo.VectorMath", "Vector Math", "Utilities", kVectorColor, 160.0f, [](Node& n) {
			n.Inputs = { V("A"), V("B"), V("C"), F("Scale", 1.0f) };
			n.Outputs = { Out("Vector", PinType::Vec3), Out("Value", PinType::Float) };
			n.Properties["Operation"] = "Add";
		}, [](ExecContext& c) {
			const std::string name = c.Prop("Operation", "Add");
			const int op = MathOperations::VectorMathIndex(name);
			if (MathOperations::VectorMathGivesValue(name)) {
				c.Output("Value", Map2<DT::Float, DT::Vector, DT::Vector>(c.Field("A"), c.Field("B"), [op](const glm::vec3& a, const glm::vec3& b) {
					return MathOperations::EvaluateVectorMathValue(op, a, b);
				}));
				return;
			}
			c.Output("Vector", MakeFunction(DT::Vector, { c.Field("A"), c.Field("B"), c.Field("C"), c.Field("Scale") }, { DT::Vector, DT::Vector, DT::Vector, DT::Float },
				[op](const std::vector<Array>& in, Array& out, size_t n) {
					const auto& a = Values<DT::Vector>(in[0]);
					const auto& b = Values<DT::Vector>(in[1]);
					const auto& x = Values<DT::Vector>(in[2]);
					const auto& s = Values<DT::Float>(in[3]);
					auto& o = Values<DT::Vector>(out);
					for (size_t i = 0; i < n; i++) o[i] = MathOperations::EvaluateVectorMath(op, a[i], b[i], x[i], s[i]);
				}));
		});
		vmath.Enums = { { "Operation", MathOperations::VectorMathList() } };
		vmath.PinVisible = MathOperations::VectorMathPinVisible;

		auto& boolean = defs.Add("Geo.BooleanMath", "Boolean Math", "Utilities", kUtilityColor, 150.0f, [](Node& n) {
			n.Inputs = { B("A", false), B("B", false) };
			n.Outputs = { Out("Boolean", PinType::Bool) };
			n.Properties["Operation"] = "And";
		}, [](ExecContext& c) {
			const std::string op = c.Prop("Operation", "And");
			c.Output("Boolean", Map2<DT::Bool, DT::Bool, DT::Bool>(c.Field("A"), c.Field("B"), [op](uint8_t x, uint8_t y) -> uint8_t {
				const bool a = x != 0, b = y != 0;
				if (op == "Or") return a || b;
				if (op == "Not") return !a;
				if (op == "Not And") return !(a && b);
				if (op == "Nor") return !(a || b);
				if (op == "Equal") return a == b;
				if (op == "Not Equal") return a != b;
				if (op == "Imply") return !a || b;
				if (op == "Subtract") return a && !b;
				return a && b;
			}));
		});
		boolean.Enums = { { "Operation", { "And", "Or", "Not", "Not And", "Nor", "Equal", "Not Equal", "Imply", "Subtract" } } };
		boolean.PinVisible = [](const Node& n, const Pin& p) { return p.Name != "B" || Prop(n, "Operation", "And") != "Not"; };

		// ---------------- Compare ----------------
		auto& compare = defs.Add("Geo.Compare", "Compare", "Utilities", kUtilityColor, 160.0f, [](Node& n) {
			const auto& types = Types({ "Float", "Integer", "Vector", "Color" });
			TS::AddInputs(n.Inputs, "A", types);
			TS::AddInputs(n.Inputs, "B", types);
			n.Inputs.push_back(F("C", 0.9f));
			n.Inputs.push_back(F("Angle", 0.0873f));
			n.Inputs.push_back(F("Epsilon", 0.001f, 0.0f));
			n.Outputs = { Out("Result", PinType::Bool) };
			n.Properties["Data Type"] = "Float";
			n.Properties["Operation"] = "Greater Than";
			n.Properties["Mode"] = "Element-Wise";
		}, [](ExecContext& c) {
			const std::string type = c.Prop("Data Type", "Float"), op = c.Prop("Operation", "Greater Than"), mode = c.Prop("Mode", "Element-Wise");
			const FieldPtr eps = c.Field("Epsilon");
			if (type == "Integer") {
				c.Output("Result", Map2<DT::Bool, DT::Int, DT::Int>(c.Field("A Integer"), c.Field("B Integer"), [op](int32_t a, int32_t b) -> uint8_t {
					return CompareValues(op, static_cast<float>(a), static_cast<float>(b), 0.5f);
				}));
			}
			else if (type == "Vector") {
				c.Output("Result", MakeFunction(DT::Bool, { c.Field("A Vector"), c.Field("B Vector"), c.Field("C"), c.Field("Angle"), eps },
					{ DT::Vector, DT::Vector, DT::Float, DT::Float, DT::Float }, [op, mode](const std::vector<Array>& in, Array& out, size_t n) {
						const auto& a = Values<DT::Vector>(in[0]);
						const auto& b = Values<DT::Vector>(in[1]);
						const auto& cc = Values<DT::Float>(in[2]);
						const auto& angle = Values<DT::Float>(in[3]);
						const auto& e = Values<DT::Float>(in[4]);
						auto& o = Values<DT::Bool>(out);
						for (size_t i = 0; i < n; i++) {
							bool r;
							if (mode == "Length") r = CompareValues(op, glm::length(a[i]), glm::length(b[i]), e[i]);
							else if (mode == "Average") r = CompareValues(op, (a[i].x + a[i].y + a[i].z) / 3.0f, (b[i].x + b[i].y + b[i].z) / 3.0f, e[i]);
							else if (mode == "Dot Product") r = CompareValues(op, glm::dot(a[i], b[i]), cc[i], e[i]);
							else if (mode == "Direction") {
								const float la = glm::length(a[i]), lb = glm::length(b[i]);
								const float between = la > 0.0f && lb > 0.0f ? std::acos(std::clamp(glm::dot(a[i], b[i]) / (la * lb), -1.0f, 1.0f)) : 0.0f;
								r = CompareValues(op, between, angle[i], e[i]);
							}
							else r = CompareValues(op, a[i].x, b[i].x, e[i]) && CompareValues(op, a[i].y, b[i].y, e[i]) && CompareValues(op, a[i].z, b[i].z, e[i]);
							o[i] = r;
						}
					}));
			}
			else if (type == "Color") {
				c.Output("Result", Map3<DT::Bool, DT::Color, DT::Color, DT::Float>(c.Field("A Color"), c.Field("B Color"), eps, [op](const glm::vec4& a, const glm::vec4& b, float e) -> uint8_t {
					if (op == "Equal" || op == "Not Equal") {
						const bool equal = std::abs(a.r - b.r) <= e && std::abs(a.g - b.g) <= e && std::abs(a.b - b.b) <= e;
						return op == "Equal" ? equal : !equal;
					}
					return CompareValues(op, Luminance(a), Luminance(b), e);
				}));
			}
			else {
				c.Output("Result", Map3<DT::Bool, DT::Float, DT::Float, DT::Float>(c.Field("A Float"), c.Field("B Float"), eps, [op](float a, float b, float e) -> uint8_t {
					return CompareValues(op, a, b, e);
				}));
			}
		});
		compare.Enums = {
			{ "Data Type", { "Float", "Integer", "Vector", "Color" } },
			{ "Operation", { "Less Than", "Less Than or Equal", "Greater Than", "Greater Than or Equal", "Equal", "Not Equal", "Brighter", "Darker" } },
			{ "Mode", { "Element-Wise", "Length", "Average", "Dot Product", "Direction" } },
		};
		compare.PinVisible = [](const Node& n, const Pin& p) {
			const std::string type = Prop(n, "Data Type", "Float"), op = Prop(n, "Operation", "Greater Than"), mode = Prop(n, "Mode", "Element-Wise");
			if (p.Name == "C") return type == "Vector" && mode == "Dot Product";
			if (p.Name == "Angle") return type == "Vector" && mode == "Direction";
			if (p.Name == "Epsilon") return (op == "Equal" || op == "Not Equal") && type != "Integer";
			return TS::Visible(n, p);
		};
		compare.Description = "True where A and B compare as the operation says (Mode: how vectors compare)";

		// ---------------- Map Range / Clamp ----------------
		auto& mapRange = defs.Add("Geo.MapRange", "Map Range", "Utilities", kUtilityColor, 160.0f, [](Node& n) {
			n.Inputs = { F("Value", 1.0f), F("From Min", 0.0f), F("From Max", 1.0f), F("To Min", 0.0f), F("To Max", 1.0f), F("Steps", 4.0f),
				Labeled(V("Vector Vector"), "Vector"), Labeled(V("From Min Vector"), "From Min"), Labeled(V("From Max Vector", glm::vec3(1.0f)), "From Max"),
				Labeled(V("To Min Vector"), "To Min"), Labeled(V("To Max Vector", glm::vec3(1.0f)), "To Max"), Labeled(V("Steps Vector", glm::vec3(4.0f)), "Steps") };
			n.Outputs = { Out("Result", PinType::Float), Labeled(Out("Vector", PinType::Vec3), "Vector") };
			n.Properties["Data Type"] = "Float";
			n.Properties["Interpolation"] = "Linear";
			n.Properties["Clamp"] = "1";
		}, [](ExecContext& c) {
			const std::string interp = c.Prop("Interpolation", "Linear");
			const int mode = interp == "Stepped Linear" ? 1 : interp == "Smooth Step" ? 2 : interp == "Smoother Step" ? 3 : 0;
			const bool clamp = c.Toggle("Clamp");
			if (c.Prop("Data Type", "Float") == "Vector") {
				c.Output("Vector", MakeFunction(DT::Vector, { c.Field("Vector Vector"), c.Field("From Min Vector"), c.Field("From Max Vector"), c.Field("To Min Vector"), c.Field("To Max Vector"), c.Field("Steps Vector") },
					{ DT::Vector, DT::Vector, DT::Vector, DT::Vector, DT::Vector, DT::Vector }, [mode, clamp](const std::vector<Array>& in, Array& out, size_t n) {
						auto& o = Values<DT::Vector>(out);
						for (size_t i = 0; i < n; i++)
							for (int k = 0; k < 3; k++)
								o[i][k] = MathOperations::MapRange(Values<DT::Vector>(in[0])[i][k], Values<DT::Vector>(in[1])[i][k], Values<DT::Vector>(in[2])[i][k],
									Values<DT::Vector>(in[3])[i][k], Values<DT::Vector>(in[4])[i][k], Values<DT::Vector>(in[5])[i][k], mode, clamp);
					}));
				return;
			}
			c.Output("Result", MakeFunction(DT::Float, { c.Field("Value"), c.Field("From Min"), c.Field("From Max"), c.Field("To Min"), c.Field("To Max"), c.Field("Steps") },
				{ DT::Float, DT::Float, DT::Float, DT::Float, DT::Float, DT::Float }, [mode, clamp](const std::vector<Array>& in, Array& out, size_t n) {
					auto& o = Values<DT::Float>(out);
					for (size_t i = 0; i < n; i++)
						o[i] = MathOperations::MapRange(Values<DT::Float>(in[0])[i], Values<DT::Float>(in[1])[i], Values<DT::Float>(in[2])[i],
							Values<DT::Float>(in[3])[i], Values<DT::Float>(in[4])[i], Values<DT::Float>(in[5])[i], mode, clamp);
				}));
		});
		mapRange.Enums = { { "Data Type", { "Float", "Vector" } }, { "Interpolation", { "Linear", "Stepped Linear", "Smooth Step", "Smoother Step" } } };
		mapRange.Toggles = { "Clamp" };
		mapRange.PinVisible = [](const Node& n, const Pin& p) {
			const bool vector = Prop(n, "Data Type", "Float") == "Vector";
			const bool isVector = p.Name.size() > 7 && p.Name.compare(p.Name.size() - 7, 7, " Vector") == 0;
			if (p.Kind == PinKind::Output) return (p.Name == "Vector") == vector;
			if (isVector != vector) return false;
			if (p.Name.rfind("Steps", 0) == 0) return Prop(n, "Interpolation", "Linear") == "Stepped Linear";
			return true;
		};

		auto& clampNode = defs.Add("Geo.Clamp", "Clamp", "Utilities", kUtilityColor, 150.0f, [](Node& n) {
			n.Inputs = { F("Value", 1.0f), F("Min", 0.0f), F("Max", 1.0f) };
			n.Outputs = { Out("Result", PinType::Float) };
			n.Properties["Clamp Type"] = "Min Max";
		}, [](ExecContext& c) {
			const bool range = c.Prop("Clamp Type", "Min Max") == "Range";
			c.Output("Result", Map3<DT::Float, DT::Float, DT::Float, DT::Float>(c.Field("Value"), c.Field("Min"), c.Field("Max"), [range](float v, float lo, float hi) {
				if (range && lo > hi) std::swap(lo, hi);
				return std::min(std::max(v, lo), hi);
			}));
		});
		clampNode.Enums = { { "Clamp Type", { "Min Max", "Range" } } };

		// ---------------- Mix ----------------
		auto& mix = defs.Add("Geo.Mix", "Mix", "Utilities", kUtilityColor, 160.0f, [](Node& n) {
			const auto& types = Types({ "Float", "Vector", "Color" });
			n.Inputs = { F("Factor", 0.5f, 0.0f, 1.0f) };
			TS::AddInputs(n.Inputs, "A", types, glm::vec4(0.5f, 0.5f, 0.5f, 1.0f));
			TS::AddInputs(n.Inputs, "B", types, glm::vec4(0.5f, 0.5f, 0.5f, 1.0f));
			TS::AddOutputs(n.Outputs, "Result", types);
			n.Properties["Data Type"] = "Float";
			n.Properties["Blending"] = "Mix";
			n.Properties["Clamp Factor"] = "1";
			n.Properties["Clamp Result"] = "0";
		}, [](ExecContext& c) {
			const std::string type = c.Prop("Data Type", "Float");
			const bool clampFactor = c.Toggle("Clamp Factor"), clampResult = c.Toggle("Clamp Result");
			auto factor = [clampFactor](float t) { return clampFactor ? std::clamp(t, 0.0f, 1.0f) : t; };
			if (type == "Vector") {
				c.Output("Result Vector", Map3<DT::Vector, DT::Float, DT::Vector, DT::Vector>(c.Field("Factor"), c.Field("A Vector"), c.Field("B Vector"),
					[factor](float t, const glm::vec3& a, const glm::vec3& b) { return glm::mix(a, b, factor(t)); }));
			}
			else if (type == "Color") {
				const std::string blend = c.Prop("Blending", "Mix");
				c.Output("Result Color", Map3<DT::Color, DT::Float, DT::Color, DT::Color>(c.Field("Factor"), c.Field("A Color"), c.Field("B Color"),
					[factor, blend, clampResult](float t, const glm::vec4& a, const glm::vec4& b) {
						const float f = factor(t);
						glm::vec3 rgb = glm::mix(glm::vec3(a), Procedural::Blend(blend, glm::vec3(a), glm::vec3(b)), f);
						if (clampResult) rgb = glm::clamp(rgb, 0.0f, 1.0f);
						return glm::vec4(rgb, glm::mix(a.a, b.a, f));
					}));
			}
			else {
				c.Output("Result Float", Map3<DT::Float, DT::Float, DT::Float, DT::Float>(c.Field("Factor"), c.Field("A Float"), c.Field("B Float"),
					[factor](float t, float a, float b) { return a + (b - a) * factor(t); }));
			}
		});
		mix.Enums = { { "Data Type", { "Float", "Vector", "Color" } }, { "Blending", Procedural::BlendModes() } };
		mix.Toggles = { "Clamp Factor", "Clamp Result" };
		mix.PinVisible = [](const Node& n, const Pin& p) { return TS::Visible(n, p); };

		// ---------------- Combine / Separate ----------------
		defs.Add("Geo.CombineXYZ", "Combine XYZ", "Utilities", kVectorColor, 140.0f, [](Node& n) {
			n.Inputs = { F("X", 0.0f), F("Y", 0.0f), F("Z", 0.0f) };
			n.Outputs = { Out("Vector", PinType::Vec3) };
		}, [](ExecContext& c) {
			c.Output("Vector", Map3<DT::Vector, DT::Float, DT::Float, DT::Float>(c.Field("X"), c.Field("Y"), c.Field("Z"), [](float x, float y, float z) { return glm::vec3(x, y, z); }));
		});
		defs.Add("Geo.SeparateXYZ", "Separate XYZ", "Utilities", kVectorColor, 140.0f, [](Node& n) {
			n.Inputs = { V("Vector") };
			n.Outputs = { Out("X", PinType::Float), Out("Y", PinType::Float), Out("Z", PinType::Float) };
		}, [](ExecContext& c) {
			const FieldPtr v = c.Field("Vector");
			for (int k = 0; k < 3; k++) {
				const char* name = k == 0 ? "X" : k == 1 ? "Y" : "Z";
				if (c.OutputUsed(name)) c.Output(name, Map1<DT::Float, DT::Vector>(v, [k](const glm::vec3& x) { return x[k]; }));
			}
		});
		auto& combineColor = defs.Add("Geo.CombineColor", "Combine Color", "Utilities", kUtilityColor, 150.0f, [](Node& n) {
			n.Inputs = { F("Red", 0.0f, 0.0f, 1.0f), F("Green", 0.0f, 0.0f, 1.0f), F("Blue", 0.0f, 0.0f, 1.0f), F("Alpha", 1.0f, 0.0f, 1.0f) };
			n.Outputs = { Out("Color", PinType::Color) };
			n.Properties["Mode"] = "RGB";
		}, [](ExecContext& c) {
			const bool hsv = c.Prop("Mode", "RGB") == "HSV";
			c.Output("Color", MakeFunction(DT::Color, { c.Field("Red"), c.Field("Green"), c.Field("Blue"), c.Field("Alpha") }, { DT::Float, DT::Float, DT::Float, DT::Float },
				[hsv](const std::vector<Array>& in, Array& out, size_t n) {
					auto& o = Values<DT::Color>(out);
					for (size_t i = 0; i < n; i++) {
						const glm::vec3 v(Values<DT::Float>(in[0])[i], Values<DT::Float>(in[1])[i], Values<DT::Float>(in[2])[i]);
						o[i] = glm::vec4(hsv ? Procedural::HsvToRgb(v) : v, Values<DT::Float>(in[3])[i]);
					}
				}));
		});
		combineColor.Enums = { { "Mode", { "RGB", "HSV" } } };
		auto& separateColor = defs.Add("Geo.SeparateColor", "Separate Color", "Utilities", kUtilityColor, 150.0f, [](Node& n) {
			n.Inputs = { C("Color", glm::vec4(0.8f, 0.8f, 0.8f, 1.0f)) };
			n.Outputs = { Out("Red", PinType::Float), Out("Green", PinType::Float), Out("Blue", PinType::Float), Out("Alpha", PinType::Float) };
			n.Properties["Mode"] = "RGB";
		}, [](ExecContext& c) {
			const bool hsv = c.Prop("Mode", "RGB") == "HSV";
			const FieldPtr color = c.Field("Color");
			const char* names[] = { "Red", "Green", "Blue", "Alpha" };
			for (int k = 0; k < 4; k++) {
				if (!c.OutputUsed(names[k])) continue;
				c.Output(names[k], Map1<DT::Float, DT::Color>(color, [k, hsv](const glm::vec4& x) {
					if (k == 3) return x.a;
					return hsv ? Procedural::RgbToHsv(glm::vec3(x))[k] : x[k];
				}));
			}
		});
		separateColor.Enums = { { "Mode", { "RGB", "HSV" } } };

		// ---------------- Random Value ----------------
		auto& ramp = defs.Add("Geo.ColorRamp", "Color Ramp", "Utilities", kUtilityColor, 240.0f, [](Node& n) {
			n.Inputs = { F("Factor", 0.5f, 0.0f, 1.0f) };
			n.Outputs = { Out("Color", PinType::Color), Out("Alpha", PinType::Float) };
			n.Properties["Stops"] = "0:0,0,0,1;1:1,1,1,1";
			n.Properties["Interpolation"] = "Linear";
		}, [](ExecContext& c) {
			const std::vector<RampStop> stops = ParseRamp(c.Prop("Stops"));
			const std::string interpolation = c.Prop("Interpolation", "Linear");
			const FieldPtr color = Map1<DT::Color, DT::Float>(c.Field("Factor"), [stops, interpolation](float x) { return EvaluateRamp(stops, interpolation, x); });
			c.Output("Color", color);
			c.Output("Alpha", Map1<DT::Float, DT::Color>(color, [](const glm::vec4& v) { return v.a; }));
		});
		ramp.Enums = { { "Interpolation", { "Linear", "Ease", "Constant" } } };

		defs.Add("Geo.FloatCurve", "Float Curve", "Utilities", kUtilityColor, 240.0f, [](Node& n) {
			n.Inputs = { F("Factor", 1.0f, 0.0f, 1.0f), F("Value", 1.0f) };
			n.Outputs = { Out("Value", PinType::Float) };
			n.Properties["Curve V"] = "0,0;1,1";
			n.Properties["Channel"] = "V";
		}, [](ExecContext& c) {
			const std::vector<CurvePoint> points = ParseCurve(c.Prop("Curve V"));
			c.Output("Value", Map2<DT::Float, DT::Float, DT::Float>(c.Field("Factor"), c.Field("Value"),
				[points](float factor, float x) { return glm::mix(x, EvaluateCurve(points, x), glm::clamp(factor, 0.0f, 1.0f)); }));
		});

		auto& random = defs.Add("Geo.RandomValue", "Random Value", "Utilities", kUtilityColor, 160.0f, [](Node& n) {
			n.Inputs = {
				Labeled(F("Min Float", 0.0f), "Min"), Labeled(F("Max Float", 1.0f), "Max"),
				Labeled(I("Min Integer", 0), "Min"), Labeled(I("Max Integer", 100), "Max"),
				Labeled(V("Min Vector"), "Min"), Labeled(V("Max Vector", glm::vec3(1.0f)), "Max"),
				Labeled(F("Probability Boolean", 0.5f, 0.0f, 1.0f), "Probability"),
				Implicit("ID", PinType::Int), I("Seed", 0),
			};
			TS::AddOutputs(n.Outputs, "Value", Types({ "Float", "Integer", "Vector", "Boolean" }));
			n.Properties["Data Type"] = "Float";
		}, [](ExecContext& c) {
			const std::string type = c.Prop("Data Type", "Float");
			const FieldPtr id = c.FieldOr("ID", IDField()), seed = c.Field("Seed");
			auto hashes = [](const std::vector<Array>& in, size_t i, uint32_t salt) {
				return GeoMath::HashFloat(static_cast<uint32_t>(Values<DT::Int>(in[0])[i]), static_cast<uint32_t>(Values<DT::Int>(in[1])[i]), salt);
			};
			if (type == "Integer") {
				c.Output("Value Integer", MakeFunction(DT::Int, { id, seed, c.Field("Min Integer"), c.Field("Max Integer") }, { DT::Int, DT::Int, DT::Int, DT::Int },
					[hashes](const std::vector<Array>& in, Array& out, size_t n) {
						auto& o = Values<DT::Int>(out);
						for (size_t i = 0; i < n; i++) {
							const int lo = Values<DT::Int>(in[2])[i], hi = Values<DT::Int>(in[3])[i];
							o[i] = hi <= lo ? lo : std::min(hi, lo + static_cast<int>(std::floor(hashes(in, i, 0) * static_cast<float>(hi - lo + 1))));
						}
					}));
			}
			else if (type == "Vector") {
				c.Output("Value Vector", MakeFunction(DT::Vector, { id, seed, c.Field("Min Vector"), c.Field("Max Vector") }, { DT::Int, DT::Int, DT::Vector, DT::Vector },
					[hashes](const std::vector<Array>& in, Array& out, size_t n) {
						auto& o = Values<DT::Vector>(out);
						for (size_t i = 0; i < n; i++) {
							const glm::vec3 r(hashes(in, i, 1), hashes(in, i, 2), hashes(in, i, 3));
							o[i] = glm::mix(Values<DT::Vector>(in[2])[i], Values<DT::Vector>(in[3])[i], r);
						}
					}));
			}
			else if (type == "Boolean") {
				c.Output("Value Boolean", MakeFunction(DT::Bool, { id, seed, c.Field("Probability Boolean") }, { DT::Int, DT::Int, DT::Float },
					[hashes](const std::vector<Array>& in, Array& out, size_t n) {
						auto& o = Values<DT::Bool>(out);
						for (size_t i = 0; i < n; i++) o[i] = hashes(in, i, 4) < Values<DT::Float>(in[2])[i];
					}));
			}
			else {
				c.Output("Value Float", MakeFunction(DT::Float, { id, seed, c.Field("Min Float"), c.Field("Max Float") }, { DT::Int, DT::Int, DT::Float, DT::Float },
					[hashes](const std::vector<Array>& in, Array& out, size_t n) {
						auto& o = Values<DT::Float>(out);
						for (size_t i = 0; i < n; i++) {
							const float lo = Values<DT::Float>(in[2])[i], hi = Values<DT::Float>(in[3])[i];
							o[i] = lo + (hi - lo) * hashes(in, i, 0);
						}
					}));
			}
		});
		random.Enums = { { "Data Type", { "Float", "Integer", "Vector", "Boolean" } } };
		random.PinVisible = [](const Node& n, const Pin& p) { return TS::Visible(n, p); };
		random.Description = "A random value per element, the same on every evaluation for the same ID and seed";

		// ---------------- Switch ----------------
		auto& switchNode = defs.Add("Geo.Switch", "Switch", "Utilities", kUtilityColor, 160.0f, [](Node& n) {
			n.Inputs = { B("Switch", false) };
			TS::AddInputs(n.Inputs, "False", TS::AllTypes());
			TS::AddInputs(n.Inputs, "True", TS::AllTypes());
			TS::AddOutputs(n.Outputs, "Output", TS::AllTypes());
			n.Properties["Type"] = "Geometry";
		}, [](ExecContext& c) {
			const TS::SocketType& type = TS::Find(c.Prop("Type", "Geometry"));
			const std::string output = TS::Typed("Output", type), off = TS::Typed("False", type), on = TS::Typed("True", type);
			const FieldPtr selector = c.Field("Switch");
			if (!TS::IsField(type) || selector->IsConstant()) {
				c.Output(output.c_str(), c.Value((EvaluateSingle(selector).AsBool() ? on : off).c_str()));
				return;
			}
			c.Output(output.c_str(), MakeFunction(type.Data, { selector, c.Field(off.c_str()), c.Field(on.c_str()) }, { DT::Bool, type.Data, type.Data },
				[](const std::vector<Array>& in, Array& out, size_t n) { Pick(in[0], in[1], in[2], out, n); }));
		});
		switchNode.Enums = { { "Type", TS::Names(TS::AllTypes()) } };
		switchNode.PinVisible = [](const Node& n, const Pin& p) { return TS::Visible(n, p, "Type", "Geometry"); };
		switchNode.Description = "Passes True or False on (per element for fields)";

		// ---------------- Conversions and rotations ----------------
		auto& toInt = defs.Add("Geo.FloatToInteger", "Float to Integer", "Utilities", kUtilityColor, 150.0f, [](Node& n) {
			n.Inputs = { F("Float", 0.0f) };
			n.Outputs = { Out("Integer", PinType::Int) };
			n.Properties["Rounding Mode"] = "Round";
		}, [](ExecContext& c) {
			const std::string mode = c.Prop("Rounding Mode", "Round");
			c.Output("Integer", Map1<DT::Int, DT::Float>(c.Field("Float"), [mode](float v) {
				if (mode == "Floor") return static_cast<int32_t>(std::floor(v));
				if (mode == "Ceiling") return static_cast<int32_t>(std::ceil(v));
				if (mode == "Truncate") return static_cast<int32_t>(std::trunc(v));
				return static_cast<int32_t>(std::round(v));
			}));
		});
		toInt.Enums = { { "Rounding Mode", { "Round", "Floor", "Ceiling", "Truncate" } } };

		auto& rotate = defs.Add("Geo.VectorRotate", "Vector Rotate", "Utilities", kVectorColor, 160.0f, [](Node& n) {
			n.Inputs = { V("Vector"), V("Center"), V("Axis", glm::vec3(0.0f, 1.0f, 0.0f)), F("Angle", 0.0f), V("Rotation") };
			n.Outputs = { Out("Vector", PinType::Vec3) };
			n.Properties["Type"] = "Axis Angle";
			n.Properties["Invert"] = "0";
		}, [](ExecContext& c) {
			const std::string type = c.Prop("Type", "Axis Angle");
			const float sign = c.Toggle("Invert") ? -1.0f : 1.0f;
			c.Output("Vector", MakeFunction(DT::Vector, { c.Field("Vector"), c.Field("Center"), c.Field("Axis"), c.Field("Angle"), c.Field("Rotation") },
				{ DT::Vector, DT::Vector, DT::Vector, DT::Float, DT::Vector }, [type, sign](const std::vector<Array>& in, Array& out, size_t n) {
					auto& o = Values<DT::Vector>(out);
					for (size_t i = 0; i < n; i++) {
						const glm::vec3 center = Values<DT::Vector>(in[1])[i];
						const glm::vec3 v = Values<DT::Vector>(in[0])[i] - center;
						const float angle = Values<DT::Float>(in[3])[i] * sign;
						glm::vec3 r;
						if (type == "Euler XYZ") {
							const glm::mat3 m = GeoMath::EulerToMatrix(Values<DT::Vector>(in[4])[i]);
							r = sign > 0.0f ? m * v : glm::transpose(m) * v;
						}
						else if (type == "X Axis") r = RotateAround(v, { 1, 0, 0 }, angle);
						else if (type == "Y Axis") r = RotateAround(v, { 0, 1, 0 }, angle);
						else if (type == "Z Axis") r = RotateAround(v, { 0, 0, 1 }, angle);
						else r = RotateAround(v, Values<DT::Vector>(in[2])[i], angle);
						o[i] = r + center;
					}
				}));
		});
		rotate.Enums = { { "Type", { "Axis Angle", "X Axis", "Y Axis", "Z Axis", "Euler XYZ" } } };
		rotate.Toggles = { "Invert" };
		rotate.PinVisible = [](const Node& n, const Pin& p) {
			const std::string type = Prop(n, "Type", "Axis Angle");
			if (p.Name == "Axis") return type == "Axis Angle";
			if (p.Name == "Angle") return type != "Euler XYZ";
			if (p.Name == "Rotation") return type == "Euler XYZ";
			return true;
		};

		auto& align = defs.Add("Geo.AlignEulerToVector", "Align Euler to Vector", "Utilities", kVectorColor, 180.0f, [](Node& n) {
			n.Inputs = { V("Rotation"), F("Factor", 1.0f, 0.0f, 1.0f), V("Vector", glm::vec3(0.0f, 1.0f, 0.0f)) };
			n.Outputs = { Out("Rotation", PinType::Vec3) };
			n.Properties["Axis"] = "Y";
			n.Properties["Pivot Axis"] = "Auto";
		}, [](ExecContext& c) {
			const int axis = AxisIndex(c.Prop("Axis", "Y"));
			const std::string pivotName = c.Prop("Pivot Axis", "Auto");
			const int pivot = pivotName == "Auto" ? -1 : AxisIndex(pivotName);
			c.Output("Rotation", Map3<DT::Vector, DT::Vector, DT::Float, DT::Vector>(c.Field("Rotation"), c.Field("Factor"), c.Field("Vector"),
				[axis, pivot](const glm::vec3& euler, float factor, const glm::vec3& vector) {
					const float length = glm::length(vector);
					if (length < 1e-8f) return euler;
					const glm::vec3 target = vector / length;
					const glm::mat3 m = GeoMath::EulerToMatrix(euler);
					const glm::vec3 current = glm::normalize(m[axis]);
					glm::vec3 rotationAxis;
					float angle;
					if (pivot < 0) {
						rotationAxis = glm::cross(current, target);
						const float d = std::clamp(glm::dot(current, target), -1.0f, 1.0f);
						angle = std::acos(d);
						if (glm::length(rotationAxis) < 1e-6f) {
							if (d > 0.0f) return euler;
							rotationAxis = glm::normalize(m[(axis + 1) % 3]);   // opposite: turn half way round another axis
						}
					}
					else {
						rotationAxis = glm::normalize(m[pivot]);
						const glm::vec3 a = current - rotationAxis * glm::dot(current, rotationAxis);
						const glm::vec3 b = target - rotationAxis * glm::dot(target, rotationAxis);
						if (glm::length(a) < 1e-6f || glm::length(b) < 1e-6f) return euler;
						angle = std::atan2(glm::dot(glm::cross(a, b), rotationAxis), glm::dot(a, b));
					}
					const glm::vec3 k = glm::normalize(rotationAxis);
					glm::mat3 turn;
					for (int col = 0; col < 3; col++) turn[col] = RotateAround(glm::vec3(col == 0, col == 1, col == 2), k, angle * factor);
					return GeoMath::MatrixToEuler(turn * m);
				}));
		});
		align.Enums = { { "Axis", { "X", "Y", "Z" } }, { "Pivot Axis", { "Auto", "X", "Y", "Z" } } };
		align.Description = "Turns a rotation so one of its axes points along the vector (instances along normals)";

		// ---------------- Fields across elements ----------------
		auto& sample = defs.Add("Geo.SampleIndex", "Sample Index", "Utilities", kAttributeColor, 170.0f, [](Node& n) {
			n.Inputs = { Implicit("Geometry", PinType::Geometry) };
			TS::AddInputs(n.Inputs, "Value", TS::FieldTypes());
			n.Inputs.push_back(I("Index", 0));
			TS::AddOutputs(n.Outputs, "Value", TS::FieldTypes());
			n.Properties["Data Type"] = "Float";
			n.Properties["Domain"] = "Point";
			n.Properties["Clamp"] = "0";
		}, [](ExecContext& c) {
			const TS::SocketType& type = TS::Find(c.Prop("Data Type", "Float"));
			const Domain domain = TS::DomainFromName(c.Prop("Domain", "Point"));
			const GeometrySet geometry = c.Geometry("Geometry");
			const FieldContext source = FieldContext::Of(geometry, OwnerOf(geometry, domain), domain);
			auto values = std::make_shared<Array>(EvaluateAs(c.Field(TS::Typed("Value", type).c_str()), source, type.Data));
			const bool clamp = c.Toggle("Clamp");
			c.Output(TS::Typed("Value", type).c_str(), MakeFunction(type.Data, { c.Field("Index") }, { DT::Int }, [values, clamp](const std::vector<Array>& in, Array& out, size_t n) {
				Lookup(*values, Values<DT::Int>(in[0]), out, n, clamp && SizeOf(*values) > 0);
			}));
		});
		sample.Enums = { { "Data Type", TS::Names(TS::FieldTypes()) }, { "Domain", domains } };
		sample.Toggles = { "Clamp" };
		sample.PinVisible = [](const Node& n, const Pin& p) { return TS::Visible(n, p); };
		sample.Description = "The value of the field at one element (by index) of another geometry";

		auto& onDomain = defs.Add("Geo.EvaluateOnDomain", "Evaluate on Domain", "Utilities", kAttributeColor, 170.0f, [](Node& n) {
			TS::AddInputs(n.Inputs, "Value", TS::FieldTypes());
			TS::AddOutputs(n.Outputs, "Value", TS::FieldTypes());
			n.Properties["Data Type"] = "Float";
			n.Properties["Domain"] = "Point";
		}, [](ExecContext& c) {
			const TS::SocketType& type = TS::Find(c.Prop("Data Type", "Float"));
			const std::string name = TS::Typed("Value", type);
			c.Output(name.c_str(), std::make_shared<DomainField>(c.Field(name.c_str()), TS::DomainFromName(c.Prop("Domain", "Point"))));
		});
		onDomain.Enums = { { "Data Type", TS::Names(TS::FieldTypes()) }, { "Domain", domains } };
		onDomain.PinVisible = [](const Node& n, const Pin& p) { return TS::Visible(n, p); };
		onDomain.Description = "Computes the field on another domain (faces, points...) and brings it back averaged or copied";

		auto& accumulate = defs.Add("Geo.AccumulateField", "Accumulate Field", "Utilities", kAttributeColor, 170.0f, [](Node& n) {
			const auto& types = Types({ "Float", "Integer", "Vector" });
			TS::AddInputs(n.Inputs, "Value", types, glm::vec4(1.0f));
			n.Inputs.push_back(Implicit("Group ID", PinType::Int));
			TS::AddOutputs(n.Outputs, "Leading", types);
			TS::AddOutputs(n.Outputs, "Trailing", types);
			TS::AddOutputs(n.Outputs, "Total", types);
			n.Properties["Data Type"] = "Float";
			n.Properties["Domain"] = "Point";
		}, [](ExecContext& c) {
			const TS::SocketType& type = TS::Find(c.Prop("Data Type", "Float"));
			const Domain domain = TS::DomainFromName(c.Prop("Domain", "Point"));
			const FieldPtr value = c.Field(TS::Typed("Value", type).c_str());
			const FieldPtr group = c.FieldOr("Group ID", Constant(Scalar::Int(0)));
			// 0 leading (running sum including the element), 1 trailing (before it), 2 total of its group.
			// Summed as vectors: floats and integers splat and come back unchanged
			auto make = [&](int what) -> FieldPtr {
				auto sums = std::make_shared<ContextField>(type.Data, [value, group, what](const FieldContext& ctx) -> Array {
					const Array v = EvaluateAs(value, ctx, DT::Vector);
					const Array g = EvaluateAs(group, ctx, DT::Int);
					const auto& vv = Values<DT::Vector>(v);
					const auto& gg = Values<DT::Int>(g);
					std::map<int32_t, glm::vec3> running, totals;
					if (what == 2) for (size_t i = 0; i < vv.size(); i++) totals.try_emplace(gg[i], glm::vec3(0.0f)).first->second += vv[i];
					std::vector<glm::vec3> result(vv.size());
					for (size_t i = 0; i < vv.size(); i++) {
						glm::vec3& sum = running.try_emplace(gg[i], glm::vec3(0.0f)).first->second;
						if (what == 1) result[i] = sum;
						sum += vv[i];
						if (what == 0) result[i] = sum;
						if (what == 2) result[i] = totals[gg[i]];
					}
					return result;
				});
				return std::make_shared<DomainField>(sums, domain);
			};
			if (c.OutputUsed(TS::Typed("Leading", type).c_str())) c.Output(TS::Typed("Leading", type).c_str(), make(0));
			if (c.OutputUsed(TS::Typed("Trailing", type).c_str())) c.Output(TS::Typed("Trailing", type).c_str(), make(1));
			if (c.OutputUsed(TS::Typed("Total", type).c_str())) c.Output(TS::Typed("Total", type).c_str(), make(2));
		});
		accumulate.Enums = { { "Data Type", { "Float", "Integer", "Vector" } }, { "Domain", domains } };
		accumulate.PinVisible = [](const Node& n, const Pin& p) { return TS::Visible(n, p); };
		accumulate.Description = "Running total of the values, per group (stacking floors, offsets along a list)";
	}

}
