#include "stpch.h"
#include "BlueprintExec.h"

#include "Assets/Materials/MaterialGraph.h"

#include <glm/gtc/constants.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtx/rotate_vector.hpp>

#include <algorithm>
#include <random>
#include <regex>

// Data nodes of the blueprints: the same math, vector, color and texture nodes as the materials,
// evaluated on the CPU, plus strings, variables and lists.

namespace Lunex::Blueprint::Detail {

	namespace {
		float Safe(float a, float b) { return b != 0.0f ? a / b : 0.0f; }
		float FloorMod(float a, float b) { return b != 0.0f ? a - b * std::floor(a / b) : 0.0f; }
		float SmoothMin(float a, float b, float c) {
			if (c == 0.0f) return std::min(a, b);
			const float h = std::max(c - std::abs(a - b), 0.0f) / c;
			return std::min(a, b) - h * h * h * c / 6.0f;
		}
		float Wrap(float v, float mx, float mn) { const float r = mx - mn; return r != 0.0f ? v - r * std::floor((v - mn) / r) : mn; }
		float PingPong(float a, float b) { return b != 0.0f ? std::abs(FloorMod(a - b, b * 2.0f) - b) : 0.0f; }

		const std::vector<std::string>& MathOps() {
			static const std::vector<std::string> ops = { "Add", "Subtract", "Multiply", "Divide", "Multiply Add", "Power", "Logarithm", "Square Root", "Inverse Square Root", "Absolute", "Exponent",
				"Minimum", "Maximum", "Less Than", "Greater Than", "Sign", "Compare", "Smooth Minimum", "Smooth Maximum", "Round", "Floor", "Ceil", "Truncate", "Fraction",
				"Modulo", "Floored Modulo", "Wrap", "Snap", "Ping-Pong", "Sine", "Cosine", "Tangent", "Arcsine", "Arccosine", "Arctangent", "Arctan2",
				"Hyperbolic Sine", "Hyperbolic Cosine", "Hyperbolic Tangent", "To Radians", "To Degrees", "Negate" };
			return ops;
		}
		int MathInputs(const std::string& op) {
			static const char* one[] = { "Square Root", "Inverse Square Root", "Absolute", "Exponent", "Sign", "Round", "Floor", "Ceil", "Truncate", "Fraction", "Sine", "Cosine", "Tangent",
				"Arcsine", "Arccosine", "Arctangent", "Hyperbolic Sine", "Hyperbolic Cosine", "Hyperbolic Tangent", "To Radians", "To Degrees", "Negate" };
			static const char* three[] = { "Multiply Add", "Compare", "Smooth Minimum", "Smooth Maximum", "Wrap" };
			for (const char* s : one) if (op == s) return 1;
			for (const char* s : three) if (op == s) return 3;
			return 2;
		}
		float Math(const std::string& op, float a, float b, float c) {
			if (op == "Add") return a + b;
			if (op == "Subtract") return a - b;
			if (op == "Multiply") return a * b;
			if (op == "Divide") return Safe(a, b);
			if (op == "Multiply Add") return a * b + c;
			if (op == "Power") { const float r = std::pow(a, b); return std::isfinite(r) ? r : 0.0f; }
			if (op == "Logarithm") return a > 0.0f && b > 0.0f && b != 1.0f ? std::log(a) / std::log(b) : 0.0f;
			if (op == "Square Root") return a > 0.0f ? std::sqrt(a) : 0.0f;
			if (op == "Inverse Square Root") return a > 0.0f ? 1.0f / std::sqrt(a) : 0.0f;
			if (op == "Absolute") return std::abs(a);
			if (op == "Exponent") return std::exp(a);
			if (op == "Minimum") return std::min(a, b);
			if (op == "Maximum") return std::max(a, b);
			if (op == "Less Than") return a < b ? 1.0f : 0.0f;
			if (op == "Greater Than") return a > b ? 1.0f : 0.0f;
			if (op == "Sign") return a > 0.0f ? 1.0f : a < 0.0f ? -1.0f : 0.0f;
			if (op == "Compare") return std::abs(a - b) <= std::max(c, 1e-5f) ? 1.0f : 0.0f;
			if (op == "Smooth Minimum") return SmoothMin(a, b, c);
			if (op == "Smooth Maximum") return -SmoothMin(-a, -b, c);
			if (op == "Round") return std::floor(a + 0.5f);
			if (op == "Floor") return std::floor(a);
			if (op == "Ceil") return std::ceil(a);
			if (op == "Truncate") return std::trunc(a);
			if (op == "Fraction") return a - std::floor(a);
			if (op == "Modulo") return b != 0.0f ? std::fmod(a, b) : 0.0f;
			if (op == "Floored Modulo") return FloorMod(a, b);
			if (op == "Wrap") return Wrap(a, b, c);
			if (op == "Snap") return std::floor(Safe(a, b)) * b;
			if (op == "Ping-Pong") return PingPong(a, b);
			if (op == "Sine") return std::sin(a);
			if (op == "Cosine") return std::cos(a);
			if (op == "Tangent") return std::tan(a);
			if (op == "Arcsine") return std::asin(std::clamp(a, -1.0f, 1.0f));
			if (op == "Arccosine") return std::acos(std::clamp(a, -1.0f, 1.0f));
			if (op == "Arctangent") return std::atan(a);
			if (op == "Arctan2") return std::atan2(a, b);
			if (op == "Hyperbolic Sine") return std::sinh(a);
			if (op == "Hyperbolic Cosine") return std::cosh(a);
			if (op == "Hyperbolic Tangent") return std::tanh(a);
			if (op == "To Radians") return glm::radians(a);
			if (op == "To Degrees") return glm::degrees(a);
			if (op == "Negate") return -a;
			return 0.0f;
		}

		glm::vec3 Normalized(const glm::vec3& v) { const float l = glm::length(v); return l > 1e-8f ? v / l : glm::vec3(0.0f); }

		// ---- Procedural textures ----
		uint32_t Hash(int x, int y, int z) {
			uint32_t h = static_cast<uint32_t>(x) * 374761393u + static_cast<uint32_t>(y) * 668265263u + static_cast<uint32_t>(z) * 2147483647u;
			h = (h ^ (h >> 13)) * 1274126177u;
			return h ^ (h >> 16);
		}
		float Hash01(int x, int y, int z) { return static_cast<float>(Hash(x, y, z) & 0xFFFFFF) / 16777215.0f; }
		float Grad(uint32_t h, float x, float y, float z) {
			const uint32_t k = h & 15;
			const float u = k < 8 ? x : y, v = k < 4 ? y : (k == 12 || k == 14 ? x : z);
			return ((k & 1) ? -u : u) + ((k & 2) ? -v : v);
		}
		float Perlin(const glm::vec3& p) {
			const glm::vec3 f = glm::floor(p), t = p - f;
			const int X = static_cast<int>(f.x), Y = static_cast<int>(f.y), Z = static_cast<int>(f.z);
			const glm::vec3 w = t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f);
			float v[2][2][2];
			for (int k = 0; k < 2; k++) for (int j = 0; j < 2; j++) for (int i = 0; i < 2; i++)
				v[k][j][i] = Grad(Hash(X + i, Y + j, Z + k), t.x - i, t.y - j, t.z - k);
			auto mix = [](float a, float b, float s) { return a + (b - a) * s; };
			return mix(mix(mix(v[0][0][0], v[0][0][1], w.x), mix(v[0][1][0], v[0][1][1], w.x), w.y), mix(mix(v[1][0][0], v[1][0][1], w.x), mix(v[1][1][0], v[1][1][1], w.x), w.y), w.z);
		}
		float Fbm(glm::vec3 p, float detail, float rough, float lacunarity) {
			float sum = 0.0f, amp = 1.0f, total = 0.0f;
			const int octaves = std::clamp(static_cast<int>(detail) + 1, 1, 16);
			for (int i = 0; i < octaves; i++) { sum += Perlin(p) * amp; total += amp; amp *= rough; p *= lacunarity; }
			return 0.5f + 0.5f * sum / total;
		}

		// ---- Color ----
		glm::vec3 ToHsv(const glm::vec3& c) {
			const float mx = std::max(c.r, std::max(c.g, c.b)), mn = std::min(c.r, std::min(c.g, c.b)), d = mx - mn;
			float h = 0.0f;
			if (d > 0.0f) {
				if (mx == c.r) h = FloorMod((c.g - c.b) / d, 6.0f);
				else if (mx == c.g) h = (c.b - c.r) / d + 2.0f;
				else h = (c.r - c.g) / d + 4.0f;
			}
			return { h / 6.0f, mx > 0.0f ? d / mx : 0.0f, mx };
		}
		glm::vec3 FromHsv(const glm::vec3& c) {
			const float h = FloorMod(c.x, 1.0f) * 6.0f, f = h - std::floor(h);
			const float p = c.z * (1 - c.y), q = c.z * (1 - c.y * f), t = c.z * (1 - c.y * (1 - f));
			switch (static_cast<int>(h)) {
				case 0: return { c.z, t, p }; case 1: return { q, c.z, p }; case 2: return { p, c.z, t };
				case 3: return { p, q, c.z }; case 4: return { t, p, c.z }; default: return { c.z, p, q };
			}
		}
		const std::vector<std::string>& BlendModes() {
			static const std::vector<std::string> m = { "Mix", "Darken", "Multiply", "Color Burn", "Lighten", "Screen", "Color Dodge", "Add", "Overlay", "Soft Light", "Linear Light",
				"Difference", "Exclusion", "Subtract", "Divide", "Hue", "Saturation", "Color", "Value" };
			return m;
		}
		glm::vec3 Blend(const std::string& m, const glm::vec3& a, const glm::vec3& b) {
			const glm::vec3 one(1.0f);
			glm::vec3 r = b;
			if (m == "Darken") r = glm::min(a, b);
			else if (m == "Multiply") r = a * b;
			else if (m == "Lighten") r = glm::max(a, b);
			else if (m == "Screen") r = one - (one - a) * (one - b);
			else if (m == "Add") r = a + b;
			else if (m == "Subtract") r = a - b;
			else if (m == "Difference") r = glm::abs(a - b);
			else if (m == "Exclusion") r = a + b - 2.0f * a * b;
			else if (m == "Linear Light") r = a + 2.0f * b - one;
			else if (m == "Soft Light") r = (one - a) * b * a + a * (one - (one - b) * (one - a));
			else if (m == "Hue" || m == "Saturation" || m == "Color" || m == "Value") {
				glm::vec3 ha = ToHsv(a); const glm::vec3 hb = ToHsv(b);
				if (m == "Hue") ha.x = hb.x; else if (m == "Saturation") ha.y = hb.y; else if (m == "Value") ha.z = hb.z; else { ha.x = hb.x; ha.y = hb.y; }
				r = FromHsv(ha);
			}
			else for (int i = 0; i < 3; i++) {
				if (m == "Color Burn") r[i] = b[i] > 0.0f ? 1.0f - std::min(1.0f, (1.0f - a[i]) / b[i]) : 0.0f;
				else if (m == "Color Dodge") r[i] = b[i] < 1.0f ? std::min(1.0f, a[i] / (1.0f - b[i])) : 1.0f;
				else if (m == "Divide") r[i] = Safe(a[i], b[i]);
				else if (m == "Overlay") r[i] = a[i] < 0.5f ? 2.0f * a[i] * b[i] : 1.0f - 2.0f * (1.0f - a[i]) * (1.0f - b[i]);
			}
			return r;
		}

		const std::vector<std::string>& VarTypes() { static const std::vector<std::string> t = { "Float", "Int", "Bool", "Vector", "Color", "String", "Entity" }; return t; }
		// Socket that a variable of this type uses (Get / Set Variable, lists)
		const char* SocketOf(const std::string& type) {
			if (type == "Vector") return "Vector";
			if (type == "Color") return "Color";
			if (type == "String") return "Text";
			if (type == "Entity") return "Entity";
			return "Value";
		}
		std::vector<Pin> TypedPins() {
			return { P("Value", PinType::Float), P("Vector", PinType::Vec3), P("Color", PinType::Color, glm::vec4(1.0f)), Str("Text"), P("Entity", PinType::Entity) };
		}
		bool TypedVisible(const Node& n, const Pin& p) {
			static const char* typed[] = { "Value", "Vector", "Color", "Text", "Entity" };
			for (const char* t : typed) if (p.Name == t) return p.Name == SocketOf(Prop(n, "Type", "Float"));
			return true;
		}
		void SetTyped(Exec& x, const Node& n, const Value& v) { for (const char* s : { "Value", "Vector", "Color", "Text", "Entity" }) x.Set(n, s, v); }
		Value GetTyped(Exec& x, const Node& n) { return x.In(n, SocketOf(Prop(n, "Type", "Float"))); }

		float Ease(const std::string& e, float t) {
			if (e == "Smooth") return t * t * (3.0f - 2.0f * t);
			if (e == "Ease In") return t * t;
			if (e == "Ease Out") return 1.0f - (1.0f - t) * (1.0f - t);
			if (e == "Ease In Out") return t < 0.5f ? 2.0f * t * t : 1.0f - 2.0f * (1.0f - t) * (1.0f - t);
			if (e == "Cubic") return t < 0.5f ? 4.0f * t * t * t : 1.0f - std::pow(-2.0f * t + 2.0f, 3.0f) * 0.5f;
			if (e == "Elastic") return t <= 0.0f ? 0.0f : t >= 1.0f ? 1.0f : std::pow(2.0f, -10.0f * t) * std::sin((t * 10.0f - 0.75f) * 2.0944f) + 1.0f;
			if (e == "Bounce") {
				const float n = 7.5625f, d = 2.75f;
				if (t < 1 / d) return n * t * t;
				if (t < 2 / d) { t -= 1.5f / d; return n * t * t + 0.75f; }
				if (t < 2.5f / d) { t -= 2.25f / d; return n * t * t + 0.9375f; }
				t -= 2.625f / d;
				return n * t * t + 0.984375f;
			}
			return t;
		}
		const std::vector<std::string>& Eases() { static const std::vector<std::string> e = { "Linear", "Smooth", "Ease In", "Ease Out", "Ease In Out", "Cubic", "Elastic", "Bounce" }; return e; }
	}

	void RegisterMathNodes(NodeRegistry& r) {
		auto def = [&](const char* type, const char* title, const char* category, float width, std::function<void(Node&)> build, RunFn run) -> NodeTypeInfo& {
			return Define(r, type, title, category, width, std::move(build), std::move(run));
		};
		using Pins = std::vector<Pin>;

		// ---------------- Math ----------------
		{
			auto& m = def("BP.Math", "Math", "Math", 160.0f,
				[](Node& n) { n.Inputs = { PF("A"), PF("B"), PF("C") }; n.Outputs = { P("Result", PinType::Float) }; n.Properties["Operation"] = "Add"; },
				[](Exec& x, const Node& n, const std::string&) {
					const std::string op = Prop(n, "Operation", "Add");
					float v = Math(op, x.F(n, "A"), x.F(n, "B"), x.F(n, "C"));
					if (Prop(n, "Clamp") == "1") v = std::clamp(v, 0.0f, 1.0f);
					x.SetF(n, "Result", v);
				});
			m.Enums = { { "Operation", MathOps() } };
			m.Toggles = { "Clamp" };
			m.PinVisible = [](const Node& n, const Pin& p) {
				const int used = MathInputs(Prop(n, "Operation", "Add"));
				return p.Name == "B" ? used >= 2 : p.Name == "C" ? used >= 3 : true;
			};
		}
		{
			auto& m = def("BP.MapRange", "Map Range", "Math", 170.0f,
				[](Node& n) { n.Inputs = { PF("Value", 0.5f), PF("From Min"), PF("From Max", 1.0f), PF("To Min"), PF("To Max", 1.0f), PF("Steps", 4.0f) }; n.Outputs = { P("Result", PinType::Float) }; n.Properties["Interpolation"] = "Linear"; n.Properties["Clamp"] = "1"; },
				[](Exec& x, const Node& n, const std::string&) {
					float t = Safe(x.F(n, "Value") - x.F(n, "From Min"), x.F(n, "From Max") - x.F(n, "From Min"));
					const std::string mode = Prop(n, "Interpolation", "Linear");
					if (mode == "Stepped") { const float s = x.F(n, "Steps"); t = s > 0.0f ? std::floor(t * (s + 1.0f)) / s : 0.0f; }
					if (mode != "Linear" || Prop(n, "Clamp") == "1") t = std::clamp(t, 0.0f, 1.0f);
					if (mode == "Smooth") t = t * t * (3.0f - 2.0f * t);
					else if (mode == "Smoother") t = t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f);
					x.SetF(n, "Result", x.F(n, "To Min") + (x.F(n, "To Max") - x.F(n, "To Min")) * t);
				});
			m.Enums = { { "Interpolation", { "Linear", "Stepped", "Smooth", "Smoother" } } };
			m.Toggles = { "Clamp" };
			m.PinVisible = [](const Node& n, const Pin& p) { return p.Name != "Steps" || Prop(n, "Interpolation") == "Stepped"; };
		}
		def("BP.Clamp", "Clamp", "Math", 140.0f, [](Node& n) { n.Inputs = { PF("Value"), PF("Min"), PF("Max", 1.0f) }; n.Outputs = { P("Result", PinType::Float) }; },
			[](Exec& x, const Node& n, const std::string&) { const float a = x.F(n, "Min"), b = x.F(n, "Max"); x.SetF(n, "Result", std::clamp(x.F(n, "Value"), std::min(a, b), std::max(a, b))); });
		def("BP.SmoothStep", "Smooth Step", "Math", 140.0f, [](Node& n) { n.Inputs = { PF("Min"), PF("Max", 1.0f), PF("Value", 0.5f) }; n.Outputs = { P("Result", PinType::Float) }; },
			[](Exec& x, const Node& n, const std::string&) { const float t = std::clamp(Safe(x.F(n, "Value") - x.F(n, "Min"), x.F(n, "Max") - x.F(n, "Min")), 0.0f, 1.0f); x.SetF(n, "Result", t * t * (3.0f - 2.0f * t)); });
		def("BP.Step", "Step", "Math", 130.0f, [](Node& n) { n.Inputs = { PF("Edge", 0.5f), PF("Value") }; n.Outputs = { P("Result", PinType::Float) }; },
			[](Exec& x, const Node& n, const std::string&) { x.SetF(n, "Result", x.F(n, "Value") >= x.F(n, "Edge") ? 1.0f : 0.0f); });
		def("BP.InverseLerp", "Inverse Lerp", "Math", 140.0f, [](Node& n) { n.Inputs = { PF("A"), PF("B", 1.0f), PF("Value", 0.5f) }; n.Outputs = { P("T", PinType::Float) }; },
			[](Exec& x, const Node& n, const std::string&) { x.SetF(n, "T", Safe(x.F(n, "Value") - x.F(n, "A"), x.F(n, "B") - x.F(n, "A"))); });
		def("BP.MoveTowards", "Move Towards", "Math", 150.0f, [](Node& n) { n.Inputs = { PF("Current"), PF("Target", 1.0f), PF("Max Delta", 0.1f) }; n.Outputs = { P("Result", PinType::Float) }; },
			[](Exec& x, const Node& n, const std::string&) { const float c = x.F(n, "Current"), t = x.F(n, "Target"), d = std::abs(x.F(n, "Max Delta")); x.SetF(n, "Result", std::abs(t - c) <= d ? t : c + (t > c ? d : -d)); });
		def("BP.Damp", "Damp", "Math", 150.0f, [](Node& n) { n.Inputs = { PF("Current"), PF("Target", 1.0f), PF("Speed", 5.0f) }; n.Outputs = { P("Result", PinType::Float) }; },
			[](Exec& x, const Node& n, const std::string&) { x.SetF(n, "Result", glm::mix(x.F(n, "Current"), x.F(n, "Target"), 1.0f - std::exp(-x.F(n, "Speed") * x.DeltaTime))); })
			.Description = "Follows Target smoothly, the same at any frame rate";
		{
			auto& m = def("BP.Ease", "Ease", "Math", 150.0f, [](Node& n) { n.Inputs = { PF("T", 0.5f, 0.0f, 1.0f) }; n.Outputs = { P("Result", PinType::Float) }; n.Properties["Curve"] = "Smooth"; },
				[](Exec& x, const Node& n, const std::string&) { x.SetF(n, "Result", Ease(Prop(n, "Curve", "Smooth"), std::clamp(x.F(n, "T"), 0.0f, 1.0f))); });
			m.Enums = { { "Curve", Eases() } };
		}
		def("BP.FloatCurve", "Float Curve", "Math", 230.0f, [](Node& n) { n.Inputs = { PF("Value", 0.5f, 0.0f, 1.0f) }; n.Outputs = { P("Result", PinType::Float) }; },
			[](Exec& x, const Node& n, const std::string&) {
				x.SetF(n, "Result", MaterialGraph::EvaluateCurve(MaterialGraph::ParseCurve(Prop(n, "Curve V")), std::clamp(x.F(n, "Value"), 0.0f, 1.0f)));
			});
		def("BP.Oscillate", "Oscillate", "Math", 150.0f, [](Node& n) { n.Inputs = { PF("Min", -1.0f), PF("Max", 1.0f), PF("Period", 2.0f) }; n.Outputs = { P("Value", PinType::Float) }; },
			[](Exec& x, const Node& n, const std::string&) {
				const float t = x.Inst.Variables["__time"].V.x;
				x.SetF(n, "Value", glm::mix(x.F(n, "Min"), x.F(n, "Max"), 0.5f + 0.5f * std::sin(t * glm::two_pi<float>() / std::max(std::abs(x.F(n, "Period")), 1e-4f))));
			}).Description = "Sine wave between Min and Max (Period in seconds)";
		{
			auto& m = def("BP.SwitchValue", "Select", "Math", 160.0f, [](Node& n) {
				n.Inputs = { P("Condition", PinType::Bool) };
				for (const char* side : { "True", "False" }) {
					for (Pin p : TypedPins()) { p.Label = side; p.Name = std::string(side) + " " + p.Name; n.Inputs.push_back(p); }
				}
				n.Outputs = TypedPins();
				n.Properties["Type"] = "Float";
			}, [](Exec& x, const Node& n, const std::string&) {
				const std::string name = std::string(x.B(n, "Condition") ? "True " : "False ") + SocketOf(Prop(n, "Type", "Float"));
				SetTyped(x, n, x.In(n, name.c_str()));
			});
			m.Enums = { { "Type", VarTypes() } };
			m.PinVisible = [](const Node& n, const Pin& p) {
				if (p.Name == "Condition") return true;
				const std::string socket = SocketOf(Prop(n, "Type", "Float"));
				return p.Name == socket || p.Name == "True " + socket || p.Name == "False " + socket;
			};
		}

		// ---------------- Vector ----------------
		{
			static const std::vector<std::string> ops = { "Add", "Subtract", "Multiply", "Divide", "Multiply Add", "Cross", "Project", "Reflect", "Refract", "Faceforward", "Dot", "Distance", "Length",
				"Scale", "Normalize", "Absolute", "Minimum", "Maximum", "Floor", "Ceil", "Fraction", "Modulo", "Wrap", "Snap", "Sine", "Cosine", "Tangent", "Lerp", "Move Towards", "Angle", "Negate" };
			auto& m = def("BP.VectorMath", "Vector Math", "Vector", 170.0f,
				[](Node& n) { n.Inputs = { P("A", PinType::Vec3), P("B", PinType::Vec3), P("C", PinType::Vec3), PF("Scale", 1.0f) }; n.Outputs = { P("Vector", PinType::Vec3), P("Value", PinType::Float) }; n.Properties["Operation"] = "Add"; },
				[](Exec& x, const Node& n, const std::string&) {
					const glm::vec3 a = x.V3(n, "A"), b = x.V3(n, "B"), c = x.V3(n, "C");
					const float s = x.F(n, "Scale");
					const std::string op = Prop(n, "Operation", "Add");
					glm::vec3 v(0.0f);
					float f = 0.0f;
					if (op == "Add") v = a + b; else if (op == "Subtract") v = a - b; else if (op == "Multiply") v = a * b;
					else if (op == "Divide") v = { Safe(a.x, b.x), Safe(a.y, b.y), Safe(a.z, b.z) };
					else if (op == "Multiply Add") v = a * b + c;
					else if (op == "Cross") v = glm::cross(a, b);
					else if (op == "Project") { const float d = glm::dot(b, b); v = d > 0.0f ? b * (glm::dot(a, b) / d) : glm::vec3(0.0f); }
					else if (op == "Reflect") v = glm::reflect(a, Normalized(b));
					else if (op == "Refract") v = glm::refract(Normalized(a), Normalized(b), s);
					else if (op == "Faceforward") v = glm::dot(c, b) < 0.0f ? a : -a;
					else if (op == "Dot") f = glm::dot(a, b); else if (op == "Distance") f = glm::distance(a, b); else if (op == "Length") f = glm::length(a);
					else if (op == "Scale") v = a * s; else if (op == "Normalize") v = Normalized(a); else if (op == "Absolute") v = glm::abs(a);
					else if (op == "Minimum") v = glm::min(a, b); else if (op == "Maximum") v = glm::max(a, b);
					else if (op == "Floor") v = glm::floor(a); else if (op == "Ceil") v = glm::ceil(a); else if (op == "Fraction") v = a - glm::floor(a);
					else if (op == "Modulo") v = { b.x != 0 ? std::fmod(a.x, b.x) : 0, b.y != 0 ? std::fmod(a.y, b.y) : 0, b.z != 0 ? std::fmod(a.z, b.z) : 0 };
					else if (op == "Wrap") v = { Wrap(a.x, b.x, c.x), Wrap(a.y, b.y, c.y), Wrap(a.z, b.z, c.z) };
					else if (op == "Snap") v = { std::floor(Safe(a.x, b.x)) * b.x, std::floor(Safe(a.y, b.y)) * b.y, std::floor(Safe(a.z, b.z)) * b.z };
					else if (op == "Sine") v = glm::sin(a); else if (op == "Cosine") v = glm::cos(a); else if (op == "Tangent") v = glm::tan(a);
					else if (op == "Lerp") v = glm::mix(a, b, s);
					else if (op == "Move Towards") { const glm::vec3 d = b - a; const float l = glm::length(d); v = l <= s || l < 1e-6f ? b : a + d * (s / l); }
					else if (op == "Angle") f = glm::degrees(std::acos(std::clamp(glm::dot(Normalized(a), Normalized(b)), -1.0f, 1.0f)));
					else if (op == "Negate") v = -a;
					x.SetV(n, "Vector", v);
					x.SetF(n, "Value", f);
				});
			m.Enums = { { "Operation", ops } };
			m.PinVisible = [](const Node& n, const Pin& p) {
				const std::string op = Prop(n, "Operation", "Add");
				auto in = [&](std::initializer_list<const char*> list) { for (const char* s : list) if (op == s) return true; return false; };
				const bool scalar = in({ "Dot", "Distance", "Length", "Angle" });
				if (p.Kind == PinKind::Output || p.Name == "Value") return p.Name == "Value" ? scalar : !scalar;
				if (p.Name == "B") return !in({ "Length", "Scale", "Normalize", "Absolute", "Floor", "Ceil", "Fraction", "Sine", "Cosine", "Tangent", "Negate" });
				if (p.Name == "C") return in({ "Multiply Add", "Faceforward", "Wrap" });
				if (p.Name == "Scale") return in({ "Scale", "Refract", "Lerp", "Move Towards" });
				return true;
			};
		}
		def("BP.VectorRotate", "Vector Rotate", "Vector", 160.0f, [](Node& n) { n.Inputs = { P("Vector", PinType::Vec3), P("Center", PinType::Vec3), P("Axis", PinType::Vec3, glm::vec4(0, 1, 0, 0)), PF("Angle", 90.0f) }; n.Outputs = { P("Result", PinType::Vec3) }; },
			[](Exec& x, const Node& n, const std::string&) {
				const glm::vec3 axis = Normalized(x.V3(n, "Axis")), c = x.V3(n, "Center"), v = x.V3(n, "Vector") - c;
				x.SetV(n, "Result", glm::length(axis) > 0.0f ? glm::rotate(v, glm::radians(x.F(n, "Angle")), axis) + c : v + c);
			});
		def("BP.Mapping", "Mapping", "Vector", 170.0f, [](Node& n) { n.Inputs = { P("Vector", PinType::Vec3), P("Location", PinType::Vec3), P("Rotation", PinType::Vec3), P("Scale", PinType::Vec3, glm::vec4(1.0f)) }; n.Outputs = { P("Result", PinType::Vec3) }; },
			[](Exec& x, const Node& n, const std::string&) { x.SetV(n, "Result", glm::quat(glm::radians(x.V3(n, "Rotation"))) * (x.V3(n, "Vector") * x.V3(n, "Scale")) + x.V3(n, "Location")); });
		def("BP.DirectionOf", "Rotation To Direction", "Vector", 180.0f, [](Node& n) { n.Inputs = { P("Rotation", PinType::Vec3) }; n.Outputs = { P("Forward", PinType::Vec3), P("Right", PinType::Vec3), P("Up", PinType::Vec3) }; },
			[](Exec& x, const Node& n, const std::string&) {
				const glm::quat q(glm::radians(x.V3(n, "Rotation")));
				x.SetV(n, "Forward", q * glm::vec3(0, 0, -1)); x.SetV(n, "Right", q * glm::vec3(1, 0, 0)); x.SetV(n, "Up", q * glm::vec3(0, 1, 0));
			});
		def("BP.LookRotation", "Direction To Rotation", "Vector", 180.0f, [](Node& n) { n.Inputs = { P("Direction", PinType::Vec3, glm::vec4(0, 0, -1, 0)) }; n.Outputs = { P("Rotation", PinType::Vec3) }; },
			[](Exec& x, const Node& n, const std::string&) {
				const glm::vec3 d = Normalized(x.V3(n, "Direction"));
				x.SetV(n, "Rotation", glm::degrees(glm::vec3(std::asin(std::clamp(d.y, -1.0f, 1.0f)), std::atan2(-d.x, -d.z), 0.0f)));
			});

		// ---------------- Color ----------------
		def("BP.Color", "Color", "Color", 140.0f, [](Node& n) { n.Inputs = { P("Color", PinType::Color, glm::vec4(1.0f)) }; n.Outputs = { P("Out", PinType::Color) }; },
			[](Exec& x, const Node& n, const std::string&) { x.SetC(n, "Out", x.C(n, "Color")); });
		{
			auto& m = def("BP.Mix", "Mix", "Color", 170.0f, [](Node& n) {
				n.Inputs = { PF("Factor", 0.5f, 0.0f, 1.0f), PF("A"), PF("B", 1.0f), P("A Vector", PinType::Vec3), P("B Vector", PinType::Vec3, glm::vec4(1.0f)), P("A Color", PinType::Color, glm::vec4(1.0f)), P("B Color", PinType::Color, glm::vec4(0, 0, 0, 1)) };
				n.Outputs = { P("Result", PinType::Float), P("Vector", PinType::Vec3), P("Color", PinType::Color) };
				n.Properties["Type"] = "Float"; n.Properties["Blend"] = "Mix"; n.Properties["Clamp"] = "1";
			}, [](Exec& x, const Node& n, const std::string&) {
				float t = x.F(n, "Factor");
				if (Prop(n, "Clamp") == "1") t = std::clamp(t, 0.0f, 1.0f);
				const std::string type = Prop(n, "Type", "Float");
				if (type == "Float") x.SetF(n, "Result", glm::mix(x.F(n, "A"), x.F(n, "B"), t));
				else if (type == "Vector") x.SetV(n, "Vector", glm::mix(x.V3(n, "A Vector"), x.V3(n, "B Vector"), t));
				else {
					const glm::vec4 a = x.C(n, "A Color"), b = x.C(n, "B Color");
					x.SetC(n, "Color", glm::vec4(glm::mix(glm::vec3(a), Blend(Prop(n, "Blend", "Mix"), glm::vec3(a), glm::vec3(b)), t), glm::mix(a.a, b.a, t)));
				}
			});
			m.Enums = { { "Type", { "Float", "Vector", "Color" } }, { "Blend", BlendModes() } };
			m.Toggles = { "Clamp" };
			m.PinVisible = [](const Node& n, const Pin& p) {
				const std::string type = Prop(n, "Type", "Float");
				if (p.Name == "Factor") return true;
				if (type == "Float") return p.Name == "A" || p.Name == "B" || p.Name == "Result";
				if (type == "Vector") return p.Name == "A Vector" || p.Name == "B Vector" || p.Name == "Vector";
				return p.Name == "A Color" || p.Name == "B Color" || p.Name == "Color";
			};
		}
		def("BP.ColorRamp", "Color Ramp", "Color", 230.0f, [](Node& n) { n.Inputs = { PF("Fac", 0.5f, 0.0f, 1.0f) }; n.Outputs = { P("Color", PinType::Color), P("Alpha", PinType::Float) }; n.Properties["Interpolation"] = "Linear"; },
			[](Exec& x, const Node& n, const std::string&) {
				const auto stops = MaterialGraph::ParseRamp(Prop(n, "Stops"));
				const float t = std::clamp(x.F(n, "Fac"), 0.0f, 1.0f);
				glm::vec4 c = stops.empty() ? glm::vec4(t, t, t, 1.0f) : stops.front().Color;
				const std::string mode = Prop(n, "Interpolation", "Linear");
				for (size_t i = 0; i + 1 < stops.size(); i++) {
					if (t < stops[i].Position) break;
					float f = std::clamp(Safe(t - stops[i].Position, stops[i + 1].Position - stops[i].Position), 0.0f, 1.0f);
					if (mode == "Constant") f = t >= stops[i + 1].Position ? 1.0f : 0.0f;
					else if (mode == "Ease") f = f * f * (3.0f - 2.0f * f);
					c = glm::mix(stops[i].Color, stops[i + 1].Color, f);
				}
				x.SetC(n, "Color", c);
				x.SetF(n, "Alpha", c.a);
			}).Enums = { { "Interpolation", { "Linear", "Ease", "Constant" } } };
		def("BP.HueSaturation", "Hue / Saturation", "Color", 170.0f, [](Node& n) { n.Inputs = { P("Color", PinType::Color, glm::vec4(1.0f)), PF("Hue", 0.5f, 0.0f, 1.0f), PF("Saturation", 1.0f), PF("Value", 1.0f) }; n.Outputs = { P("Result", PinType::Color) }; },
			[](Exec& x, const Node& n, const std::string&) {
				const glm::vec4 c = x.C(n, "Color");
				glm::vec3 h = ToHsv(glm::vec3(c));
				x.SetC(n, "Result", glm::vec4(FromHsv({ h.x + x.F(n, "Hue") - 0.5f, std::clamp(h.y * x.F(n, "Saturation"), 0.0f, 1.0f), h.z * x.F(n, "Value") }), c.a));
			});
		def("BP.InvertColor", "Invert Color", "Color", 150.0f, [](Node& n) { n.Inputs = { PF("Fac", 1.0f, 0.0f, 1.0f), P("Color", PinType::Color, glm::vec4(1.0f)) }; n.Outputs = { P("Result", PinType::Color) }; },
			[](Exec& x, const Node& n, const std::string&) { const glm::vec4 c = x.C(n, "Color"); x.SetC(n, "Result", glm::vec4(glm::mix(glm::vec3(c), 1.0f - glm::vec3(c), x.F(n, "Fac")), c.a)); });
		def("BP.BrightContrast", "Brightness / Contrast", "Color", 170.0f, [](Node& n) { n.Inputs = { P("Color", PinType::Color, glm::vec4(1.0f)), PF("Bright"), PF("Contrast") }; n.Outputs = { P("Result", PinType::Color) }; },
			[](Exec& x, const Node& n, const std::string&) { const glm::vec4 c = x.C(n, "Color"); const float k = x.F(n, "Contrast"); x.SetC(n, "Result", glm::vec4(glm::max((1.0f + k) * glm::vec3(c) + x.F(n, "Bright") - k * 0.5f, glm::vec3(0.0f)), c.a)); });
		def("BP.Gamma", "Gamma", "Color", 140.0f, [](Node& n) { n.Inputs = { P("Color", PinType::Color, glm::vec4(1.0f)), PF("Gamma", 1.0f) }; n.Outputs = { P("Result", PinType::Color) }; },
			[](Exec& x, const Node& n, const std::string&) { const glm::vec4 c = x.C(n, "Color"); x.SetC(n, "Result", glm::vec4(glm::pow(glm::max(glm::vec3(c), glm::vec3(0.0f)), glm::vec3(x.F(n, "Gamma"))), c.a)); });
		def("BP.Luminance", "RGB to BW", "Color", 140.0f, [](Node& n) { n.Inputs = { P("Color", PinType::Color, glm::vec4(1.0f)) }; n.Outputs = { P("Value", PinType::Float) }; },
			[](Exec& x, const Node& n, const std::string&) { x.SetF(n, "Value", glm::dot(glm::vec3(x.C(n, "Color")), glm::vec3(0.2126f, 0.7152f, 0.0722f))); });
		for (const bool combine : { true, false }) {
			auto& m = def(combine ? "BP.CombineColor" : "BP.SeparateColor", combine ? "Combine Color" : "Separate Color", "Color", 150.0f,
				[combine](Node& n) {
					Pins parts = { PF("Red"), PF("Green"), PF("Blue"), PF("Alpha", 1.0f) };
					if (combine) { n.Inputs = parts; n.Outputs = { P("Color", PinType::Color) }; }
					else { n.Inputs = { P("Color", PinType::Color, glm::vec4(1.0f)) }; n.Outputs = parts; }
					n.Properties["Mode"] = "RGB";
				},
				[combine](Exec& x, const Node& n, const std::string&) {
					const bool hsv = Prop(n, "Mode", "RGB") == "HSV";
					if (combine) { const glm::vec3 c(x.F(n, "Red"), x.F(n, "Green"), x.F(n, "Blue")); x.SetC(n, "Color", glm::vec4(hsv ? FromHsv(c) : c, x.F(n, "Alpha"))); }
					else { const glm::vec4 c = x.C(n, "Color"); const glm::vec3 v = hsv ? ToHsv(glm::vec3(c)) : glm::vec3(c); x.SetF(n, "Red", v.x); x.SetF(n, "Green", v.y); x.SetF(n, "Blue", v.z); x.SetF(n, "Alpha", c.a); }
				});
			m.Enums = { { "Mode", { "RGB", "HSV" } } };
		}
		def("BP.Blackbody", "Blackbody", "Color", 150.0f, [](Node& n) { n.Inputs = { PF("Temperature", 6500.0f) }; n.Outputs = { P("Color", PinType::Color) }; },
			[](Exec& x, const Node& n, const std::string&) {
				const float t = std::clamp(x.F(n, "Temperature"), 1000.0f, 12000.0f) / 100.0f;
				glm::vec3 c;
				c.r = t <= 66 ? 1.0f : std::clamp(1.2929362f * std::pow(t - 60, -0.1332048f), 0.0f, 1.0f);
				c.g = t <= 66 ? std::clamp(0.3900816f * std::log(t) - 0.6318414f, 0.0f, 1.0f) : std::clamp(1.1298909f * std::pow(t - 60, -0.0755148f), 0.0f, 1.0f);
				c.b = t >= 66 ? 1.0f : t <= 19 ? 0.0f : std::clamp(0.5432068f * std::log(t - 10) - 1.1962541f, 0.0f, 1.0f);
				x.SetC(n, "Color", glm::vec4(glm::pow(c, glm::vec3(2.2f)), 1.0f));
			});

		// ---------------- Texture ----------------
		def("BP.Noise", "Noise", "Texture", 160.0f, [](Node& n) { n.Inputs = { P("Vector", PinType::Vec3), PF("Scale", 1.0f), PF("Detail", 2.0f, 0.0f, 15.0f), PF("Roughness", 0.5f, 0.0f, 1.0f), PF("Lacunarity", 2.0f) }; n.Outputs = { P("Fac", PinType::Float), P("Color", PinType::Color) }; },
			[](Exec& x, const Node& n, const std::string&) {
				const glm::vec3 p = x.V3(n, "Vector") * x.F(n, "Scale");
				const float d = x.F(n, "Detail"), k = x.F(n, "Roughness"), l = x.F(n, "Lacunarity"), f = Fbm(p, d, k, l);
				x.SetF(n, "Fac", f);
				x.SetC(n, "Color", glm::vec4(f, Fbm(p + 37.1f, d, k, l), Fbm(p + 91.7f, d, k, l), 1.0f));
			}).Description = "Smooth noise: camera shakes, wandering, flicker (plug Time into Vector)";
		def("BP.WhiteNoise", "White Noise", "Texture", 150.0f, [](Node& n) { n.Inputs = { P("Vector", PinType::Vec3) }; n.Outputs = { P("Value", PinType::Float), P("Color", PinType::Color) }; },
			[](Exec& x, const Node& n, const std::string&) {
				const glm::vec3 v = x.V3(n, "Vector") * 1000.0f;
				const int a = static_cast<int>(std::floor(v.x)), b = static_cast<int>(std::floor(v.y)), c = static_cast<int>(std::floor(v.z));
				x.SetF(n, "Value", Hash01(a, b, c));
				x.SetC(n, "Color", glm::vec4(Hash01(a, b, c), Hash01(a + 17, b, c), Hash01(a, b + 41, c), 1.0f));
			});
		def("BP.Voronoi", "Voronoi", "Texture", 160.0f, [](Node& n) { n.Inputs = { P("Vector", PinType::Vec3), PF("Scale", 1.0f), PF("Randomness", 1.0f, 0.0f, 1.0f) }; n.Outputs = { P("Distance", PinType::Float), P("Color", PinType::Color), P("Position", PinType::Vec3) }; },
			[](Exec& x, const Node& n, const std::string&) {
				const float scale = x.F(n, "Scale"), rnd = x.F(n, "Randomness");
				const glm::vec3 p = x.V3(n, "Vector") * scale, f = glm::floor(p);
				float best = 1e9f;
				glm::vec3 at(0.0f), cell(0.0f);
				for (int k = -1; k <= 1; k++) for (int j = -1; j <= 1; j++) for (int i = -1; i <= 1; i++) {
					const glm::vec3 c = f + glm::vec3(i, j, k);
					const int a = static_cast<int>(c.x), b = static_cast<int>(c.y), d = static_cast<int>(c.z);
					const glm::vec3 q = c + glm::vec3(Hash01(a, b, d), Hash01(a + 17, b, d), Hash01(a, b + 41, d)) * rnd;
					const float dist = glm::distance(p, q);
					if (dist < best) { best = dist; at = q; cell = { Hash01(a, b, d + 7), Hash01(a + 5, b, d), Hash01(a, b + 9, d) }; }
				}
				x.SetF(n, "Distance", best);
				x.SetC(n, "Color", glm::vec4(cell, 1.0f));
				x.SetV(n, "Position", scale != 0.0f ? at / scale : at);
			});
		def("BP.Wave", "Wave", "Texture", 150.0f, [](Node& n) { n.Inputs = { PF("Value"), PF("Scale", 1.0f), PF("Phase") }; n.Outputs = { P("Fac", PinType::Float) }; n.Properties["Profile"] = "Sine"; },
			[](Exec& x, const Node& n, const std::string&) {
				const float t = x.F(n, "Value") * x.F(n, "Scale") + x.F(n, "Phase"), k = t - std::floor(t);
				const std::string p = Prop(n, "Profile", "Sine");
				x.SetF(n, "Fac", p == "Saw" ? k : p == "Triangle" ? std::abs(k * 2.0f - 1.0f) : p == "Square" ? (k < 0.5f ? 1.0f : 0.0f) : 0.5f + 0.5f * std::sin(t * glm::two_pi<float>()));
			}).Enums = { { "Profile", { "Sine", "Saw", "Triangle", "Square" } } };
		def("BP.RandomVector", "Random In Sphere", "Texture", 160.0f, [](Node& n) { n.Inputs = { PF("Radius", 1.0f) }; n.Outputs = { P("Vector", PinType::Vec3) }; },
			[](Exec& x, const Node& n, const std::string&) {
				static std::mt19937 rng{ std::random_device{}() };
				std::uniform_real_distribution<float> d(-1.0f, 1.0f);
				glm::vec3 v;
				do v = { d(rng), d(rng), d(rng) }; while (glm::dot(v, v) > 1.0f);
				x.SetV(n, "Vector", v * x.F(n, "Radius"));
			});

		// ---------------- Text ----------------
		def("BP.String", "Text", "Text", 180.0f, [](Node& n) { n.Inputs = { Str("Text") }; n.Outputs = { P("Out", PinType::String) }; },
			[](Exec& x, const Node& n, const std::string&) { x.SetS(n, "Out", x.S(n, "Text")); });
		def("BP.ToString", "Number To Text", "Text", 170.0f, [](Node& n) { n.Inputs = { PF("Value"), P("Decimals", PinType::Int, glm::vec4(2.0f)) }; n.Outputs = { P("Text", PinType::String) }; },
			[](Exec& x, const Node& n, const std::string&) { char b[64]; snprintf(b, sizeof(b), "%.*f", std::clamp(x.I(n, "Decimals"), 0, 10), x.F(n, "Value")); x.SetS(n, "Text", b); });
		def("BP.VectorToString", "Vector To Text", "Text", 160.0f, [](Node& n) { n.Inputs = { P("Vector", PinType::Vec3) }; n.Outputs = { P("Text", PinType::String) }; },
			[](Exec& x, const Node& n, const std::string&) { Value v = x.In(n, "Vector"); x.SetS(n, "Text", FormatValue(PinType::Vec3, v)); });
		def("BP.ToNumber", "Text To Number", "Text", 160.0f, [](Node& n) { n.Inputs = { Str("Text", "0") }; n.Outputs = { P("Value", PinType::Float) }; },
			[](Exec& x, const Node& n, const std::string&) { x.SetF(n, "Value", static_cast<float>(std::atof(x.S(n, "Text").c_str()))); });
		def("BP.AppendString", "Join Text", "Text", 160.0f, [](Node& n) { n.Inputs = { Str("A"), Str("B"), Str("C") }; n.Outputs = { P("Text", PinType::String) }; },
			[](Exec& x, const Node& n, const std::string&) { x.SetS(n, "Text", x.S(n, "A") + x.S(n, "B") + x.S(n, "C")); });
		def("BP.FormatString", "Format Text", "Text", 200.0f, [](Node& n) { n.Inputs = { Str("Format", "Score: {0}"), PF("0"), PF("1"), Str("Text") }; n.Outputs = { P("Result", PinType::String) }; },
			[](Exec& x, const Node& n, const std::string&) {
				std::string s = x.S(n, "Format");
				auto put = [&](const char* key, const std::string& value) { for (size_t at = 0; (at = s.find(key, at)) != std::string::npos; at += value.size()) s.replace(at, strlen(key), value); };
				char b[64];
				snprintf(b, sizeof(b), "%g", x.F(n, "0")); put("{0}", b);
				snprintf(b, sizeof(b), "%g", x.F(n, "1")); put("{1}", b);
				put("{text}", x.S(n, "Text"));
				x.SetS(n, "Result", s);
			}).Description = "{0}, {1} and {text} are replaced by the inputs";
		def("BP.StringEquals", "Text Equals", "Text", 150.0f, [](Node& n) { n.Inputs = { Str("A"), Str("B") }; n.Outputs = { P("Equal", PinType::Bool), P("Contains", PinType::Bool) }; },
			[](Exec& x, const Node& n, const std::string&) { const std::string a = x.S(n, "A"), b = x.S(n, "B"); x.SetB(n, "Equal", a == b); x.SetB(n, "Contains", a.find(b) != std::string::npos); });
		def("BP.StringLength", "Text Length", "Text", 150.0f, [](Node& n) { n.Inputs = { Str("Text") }; n.Outputs = { P("Length", PinType::Int) }; },
			[](Exec& x, const Node& n, const std::string&) { x.SetF(n, "Length", static_cast<float>(x.S(n, "Text").size())); });
		def("BP.Substring", "Part Of Text", "Text", 160.0f, [](Node& n) { n.Inputs = { Str("Text"), P("Start", PinType::Int), P("Length", PinType::Int, glm::vec4(4.0f)) }; n.Outputs = { P("Part", PinType::String) }; },
			[](Exec& x, const Node& n, const std::string&) { const std::string s = x.S(n, "Text"); const size_t a = std::min<size_t>(std::max(x.I(n, "Start"), 0), s.size()); x.SetS(n, "Part", s.substr(a, std::max(x.I(n, "Length"), 0))); });

		// ---------------- Variables ----------------
		{
			auto& get = def("BP.GetVariable", "Get Variable", "Variables", 170.0f, [](Node& n) { n.Outputs = TypedPins(); n.Properties["Name"] = "Speed"; n.Properties["Type"] = "Float"; },
				[](Exec& x, const Node& n, const std::string&) { SetTyped(x, n, x.Inst.Variables[Prop(n, "Name")]); });
			get.Description = "Reads a blueprint variable (one value per entity)";
			get.Enums = { { "Type", VarTypes() } };
			get.PinVisible = TypedVisible;
			auto& set = def("BP.SetVariable", "Set Variable", "Variables", 170.0f,
				[](Node& n) { n.Inputs = { FlowIn() }; for (auto& p : TypedPins()) n.Inputs.push_back(p); n.Outputs = { FlowOut() }; n.Properties["Name"] = "Speed"; n.Properties["Type"] = "Float"; },
				[](Exec& x, const Node& n, const std::string&) { x.Inst.Variables[Prop(n, "Name")] = GetTyped(x, n); x.Then(n); });
			set.Enums = { { "Type", VarTypes() } };
			set.PinVisible = TypedVisible;
			// Older blueprints
			auto& old = def("BP.SetVectorVariable", "Set Vector Variable", "Variables", 180.0f,
				[](Node& n) { n.Inputs = { FlowIn(), P("Value", PinType::Vec3) }; n.Outputs = { FlowOut() }; n.Properties["Name"] = "Direction"; },
				[](Exec& x, const Node& n, const std::string&) { x.Inst.Variables[Prop(n, "Name")].V = glm::vec4(x.V3(n, "Value"), 0.0f); x.Then(n); });
			old.HiddenInMenu = true;
			def("BP.Increment", "Increment Variable", "Variables", 180.0f, [](Node& n) { n.Inputs = { FlowIn(), PF("By", 1.0f) }; n.Outputs = { FlowOut(), P("Value", PinType::Float) }; n.Properties["Name"] = "Count"; },
				[](Exec& x, const Node& n, const std::string&) { Value& v = x.Inst.Variables[Prop(n, "Name")]; v.V = glm::vec4(v.V.x + x.F(n, "By")); x.SetF(n, "Value", v.V.x); x.Then(n); });
			def("BP.ToggleVariable", "Toggle Variable", "Variables", 170.0f, [](Node& n) { n.Inputs = { FlowIn() }; n.Outputs = { FlowOut(), P("Value", PinType::Bool) }; n.Properties["Name"] = "On"; },
				[](Exec& x, const Node& n, const std::string&) { Value& v = x.Inst.Variables[Prop(n, "Name")]; v.V = glm::vec4(v.V.x != 0.0f ? 0.0f : 1.0f); x.SetB(n, "Value", v.V.x != 0.0f); x.Then(n); });
		}

		// ---------------- Lists ----------------
		{
			auto typed = [&](NodeTypeInfo& info) { info.Enums = { { "Type", VarTypes() } }; info.PinVisible = TypedVisible; };
			auto named = [](Node& n) { n.Properties["Name"] = "List"; n.Properties["Type"] = "Float"; };
			typed(def("BP.ListAdd", "List Add", "Lists", 170.0f, [named](Node& n) { n.Inputs = { FlowIn() }; for (auto& p : TypedPins()) n.Inputs.push_back(p); n.Outputs = { FlowOut() }; named(n); },
				[](Exec& x, const Node& n, const std::string&) { x.Inst.Lists[Prop(n, "Name")].push_back(GetTyped(x, n)); x.Then(n); }));
			typed(def("BP.ListSet", "List Set", "Lists", 170.0f, [named](Node& n) { n.Inputs = { FlowIn(), P("Index", PinType::Int) }; for (auto& p : TypedPins()) n.Inputs.push_back(p); n.Outputs = { FlowOut() }; named(n); },
				[](Exec& x, const Node& n, const std::string&) { auto& l = x.Inst.Lists[Prop(n, "Name")]; const int i = x.I(n, "Index"); if (i >= 0 && i < static_cast<int>(l.size())) l[i] = GetTyped(x, n); x.Then(n); }));
			typed(def("BP.ListGet", "List Get", "Lists", 170.0f, [named](Node& n) { n.Inputs = { P("Index", PinType::Int) }; n.Outputs = TypedPins(); n.Outputs.push_back(P("Valid", PinType::Bool)); named(n); },
				[](Exec& x, const Node& n, const std::string&) { auto& l = x.Inst.Lists[Prop(n, "Name")]; const int i = x.I(n, "Index"); const bool ok = i >= 0 && i < static_cast<int>(l.size()); SetTyped(x, n, ok ? l[i] : Value{}); x.SetB(n, "Valid", ok); }));
			typed(def("BP.ListForEach", "For Each In List", "Lists", 180.0f, [named](Node& n) { n.Inputs = { FlowIn() }; n.Outputs = { FlowOut("Loop Body") }; for (auto& p : TypedPins()) n.Outputs.push_back(p); n.Outputs.push_back(P("Index", PinType::Int)); n.Outputs.push_back(FlowOut("Completed")); named(n); },
				[](Exec& x, const Node& n, const std::string&) {
					const auto list = x.Inst.Lists[Prop(n, "Name")];
					x.Break = false;
					for (size_t i = 0; i < list.size() && x.Budget > 0 && !x.Break; i++) { SetTyped(x, n, list[i]); x.SetF(n, "Index", static_cast<float>(i)); x.Then(n, "Loop Body"); }
					x.Break = false;
					x.Then(n, "Completed");
				}));
			def("BP.ListLength", "List Length", "Lists", 160.0f, [](Node& n) { n.Outputs = { P("Length", PinType::Int) }; n.Properties["Name"] = "List"; },
				[](Exec& x, const Node& n, const std::string&) { x.SetF(n, "Length", static_cast<float>(x.Inst.Lists[Prop(n, "Name")].size())); });
			def("BP.ListRemove", "List Remove At", "Lists", 160.0f, [](Node& n) { n.Inputs = { FlowIn(), P("Index", PinType::Int) }; n.Outputs = { FlowOut() }; n.Properties["Name"] = "List"; },
				[](Exec& x, const Node& n, const std::string&) { auto& l = x.Inst.Lists[Prop(n, "Name")]; const int i = x.I(n, "Index"); if (i >= 0 && i < static_cast<int>(l.size())) l.erase(l.begin() + i); x.Then(n); });
			def("BP.ListClear", "List Clear", "Lists", 150.0f, [](Node& n) { n.Inputs = { FlowIn() }; n.Outputs = { FlowOut() }; n.Properties["Name"] = "List"; },
				[](Exec& x, const Node& n, const std::string&) { x.Inst.Lists[Prop(n, "Name")].clear(); x.Then(n); });
		}

		// ---------------- Tween ----------------
		{
			auto& t = def("BP.Tween", "Tween", "Flow", 190.0f, [](Node& n) {
				n.Inputs = { FlowIn(), FlowIn("Stop"), PF("From"), PF("To", 1.0f), P("From Vector", PinType::Vec3), P("To Vector", PinType::Vec3, glm::vec4(1.0f)), P("From Color", PinType::Color, glm::vec4(1.0f)), P("To Color", PinType::Color, glm::vec4(0, 0, 0, 1)), PF("Duration", 1.0f) };
				n.Outputs = { FlowOut("Update"), P("Value", PinType::Float), P("Vector", PinType::Vec3), P("Color", PinType::Color), P("Progress", PinType::Float), FlowOut("Completed") };
				n.Properties["Type"] = "Float"; n.Properties["Curve"] = "Smooth"; n.Properties["Repeat"] = "Once";
			}, [](Exec& x, const Node& n, const std::string& entered) {
				const std::string type = Prop(n, "Type", "Float");
				if (entered == "Stop") { x.Inst.Tweens.erase(n.NodeID); return; }
				if (entered != "__tick") {
					Instance::TweenState s;
					const std::string suffix = type == "Float" ? "" : " " + type;
					s.From = x.In(n, ("From" + suffix).c_str());
					s.To = x.In(n, ("To" + suffix).c_str());
					x.Inst.Tweens[n.NodeID] = s;
					return;
				}
				auto it = x.Inst.Tweens.find(n.NodeID);
				if (it == x.Inst.Tweens.end()) return;
				const float duration = std::max(x.F(n, "Duration"), 1e-4f);
				it->second.Elapsed += x.DeltaTime;
				const std::string repeat = Prop(n, "Repeat", "Once");
				float u = it->second.Elapsed / duration;
				const bool done = repeat == "Once" && u >= 1.0f;
				if (repeat == "Loop") u -= std::floor(u);
				else if (repeat == "Ping-Pong") u = PingPong(u, 1.0f);
				u = std::clamp(u, 0.0f, 1.0f);
				Value v;
				v.V = glm::mix(it->second.From.V, it->second.To.V, Ease(Prop(n, "Curve", "Smooth"), u));
				if (done) x.Inst.Tweens.erase(it);
				x.Set(n, "Value", v); x.Set(n, "Vector", v); x.Set(n, "Color", v);
				x.SetF(n, "Progress", u);
				x.Then(n, "Update");
				if (done) x.Then(n, "Completed");
			});
			t.Description = "Goes from one value to another over time; Update runs every frame";
			t.Enums = { { "Type", { "Float", "Vector", "Color" } }, { "Curve", Eases() }, { "Repeat", { "Once", "Loop", "Ping-Pong" } } };
			t.PinVisible = [](const Node& n, const Pin& p) {
				const std::string type = Prop(n, "Type", "Float");
				if (p.Name == "From" || p.Name == "To" || p.Name == "Value") return type == "Float";
				if (p.Name == "From Vector" || p.Name == "To Vector" || p.Name == "Vector") return type == "Vector";
				if (p.Name == "From Color" || p.Name == "To Color" || p.Name == "Color") return type == "Color";
				return true;
			};
		}
	}

}
