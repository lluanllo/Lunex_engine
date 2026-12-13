#include "stpch.h"
#include "MathOperations.h"

#include <algorithm>
#include <cmath>

namespace Lunex::Graph::MathOperations {

	namespace {
		std::string Prop(const Node& n, const char* key, const char* fallback) {
			auto it = n.Properties.find(key);
			return it != n.Properties.end() && !it->second.empty() ? it->second : fallback;
		}

		int IndexIn(const std::vector<std::string>& list, const std::string& op) {
			auto it = std::find(list.begin(), list.end(), op);
			return it == list.end() ? -1 : static_cast<int>(it - list.begin());
		}

		float SafeDiv(float a, float b) { return b != 0.0f ? a / b : 0.0f; }
		float SmoothMin(float a, float b, float c) {
			if (c != 0.0f) { const float h = std::max(c - std::abs(a - b), 0.0f) / c; return std::min(a, b) - h * h * h * c * (1.0f / 6.0f); }
			return std::min(a, b);
		}
		float Fract(float a) { return a - std::floor(a); }
	}

	const std::vector<std::string>& MathList() {
		static const std::vector<std::string> list = { "Add", "Subtract", "Multiply", "Divide", "Multiply Add", "Power", "Logarithm",
			"Square Root", "Inverse Square Root", "Absolute", "Exponent", "Minimum", "Maximum", "Less Than", "Greater Than",
			"Sign", "Compare", "Smooth Minimum", "Smooth Maximum", "Round", "Floor", "Ceil", "Truncate", "Fraction",
			"Truncated Modulo", "Floored Modulo", "Wrap", "Snap", "Ping-Pong", "Sine", "Cosine", "Tangent", "Arcsine",
			"Arccosine", "Arctangent", "Arctan2", "Hyperbolic Sine", "Hyperbolic Cosine", "Hyperbolic Tangent",
			"To Radians", "To Degrees" };
		return list;
	}

	int MathIndex(const std::string& op) { return IndexIn(MathList(), op); }

	bool IsUnaryMath(const std::string& op) {
		static const char* unary[] = { "Square Root", "Inverse Square Root", "Absolute", "Exponent", "Sign", "Round", "Floor",
			"Ceil", "Truncate", "Fraction", "Sine", "Cosine", "Tangent", "Arcsine", "Arccosine", "Arctangent",
			"Hyperbolic Sine", "Hyperbolic Cosine", "Hyperbolic Tangent", "To Radians", "To Degrees" };
		for (const char* u : unary) if (op == u) return true;
		return false;
	}

	bool MathUsesC(const std::string& op) {
		return op == "Multiply Add" || op == "Compare" || op == "Smooth Minimum" || op == "Smooth Maximum" || op == "Wrap";
	}

	bool MathPinVisible(const Node& n, const Pin& p) {
		const std::string op = Prop(n, "Operation", "Add");
		if (p.Name == "B") return !IsUnaryMath(op);
		if (p.Name == "C") return MathUsesC(op);
		return true;
	}

	float EvaluateMath(int op, float a, float b, float c) {
		switch (op) {
			case 0: return a + b;
			case 1: return a - b;
			case 2: return a * b;
			case 3: return SafeDiv(a, b);
			case 4: return a * b + c;
			case 5: {
				float r = 0.0f;
				if (a >= 0.0f) r = std::pow(a, b);
				else if (std::floor(b) == b) r = std::fmod(std::abs(b), 2.0f) == 0.0f ? std::pow(-a, b) : -std::pow(-a, b);
				return std::isfinite(r) ? r : 0.0f;
			}
			case 6: return (a > 0.0f && b > 0.0f && b != 1.0f) ? std::log(a) / std::log(b) : 0.0f;
			case 7: return a > 0.0f ? std::sqrt(a) : 0.0f;
			case 8: return a > 0.0f ? 1.0f / std::sqrt(a) : 0.0f;
			case 9: return std::abs(a);
			case 10: return std::exp(a);
			case 11: return std::min(a, b);
			case 12: return std::max(a, b);
			case 13: return a < b ? 1.0f : 0.0f;
			case 14: return a > b ? 1.0f : 0.0f;
			case 15: return a > 0.0f ? 1.0f : a < 0.0f ? -1.0f : 0.0f;
			case 16: return std::abs(a - b) <= std::max(c, 1e-5f) ? 1.0f : 0.0f;
			case 17: return SmoothMin(a, b, c);
			case 18: return -SmoothMin(-a, -b, c);
			case 19: return std::floor(a + 0.5f);
			case 20: return std::floor(a);
			case 21: return std::ceil(a);
			case 22: return std::trunc(a);
			case 23: return Fract(a);
			case 24: return b != 0.0f ? a - b * std::trunc(a / b) : 0.0f;
			case 25: return b != 0.0f ? a - b * std::floor(a / b) : 0.0f;
			case 26: { const float range = b - c; return range != 0.0f ? a - range * std::floor((a - c) / range) : c; }
			case 27: return b != 0.0f ? std::floor(a / b) * b : 0.0f;
			case 28: return b != 0.0f ? std::abs(Fract((a - b) / (b * 2.0f)) * b * 2.0f - b) : 0.0f;
			case 29: return std::sin(a);
			case 30: return std::cos(a);
			case 31: return std::tan(a);
			case 32: return std::asin(std::clamp(a, -1.0f, 1.0f));
			case 33: return std::acos(std::clamp(a, -1.0f, 1.0f));
			case 34: return std::atan(a);
			case 35: return std::atan2(a, b);
			case 36: return std::sinh(a);
			case 37: return std::cosh(a);
			case 38: return std::tanh(a);
			case 39: return a * 0.017453292f;
			case 40: return a * 57.29578f;
		}
		return 0.0f;
	}

	const std::vector<std::string>& VectorMathList() {
		static const std::vector<std::string> list = { "Add", "Subtract", "Multiply", "Divide", "Multiply Add", "Cross Product", "Project", "Reflect",
			"Dot Product", "Distance", "Length", "Scale", "Normalize", "Absolute", "Minimum", "Maximum", "Floor", "Ceil",
			"Fraction", "Modulo", "Snap", "Sine", "Cosine", "Tangent" };
		return list;
	}

	int VectorMathIndex(const std::string& op) { return IndexIn(VectorMathList(), op); }

	bool VectorMathGivesValue(const std::string& op) { return op == "Dot Product" || op == "Distance" || op == "Length"; }

	bool VectorMathPinVisible(const Node& n, const Pin& p) {
		const std::string op = Prop(n, "Operation", "Add");
		const bool unary = op == "Length" || op == "Normalize" || op == "Absolute" || op == "Floor" || op == "Ceil" ||
			op == "Fraction" || op == "Sine" || op == "Cosine" || op == "Tangent" || op == "Scale";
		if (p.Name == "A") return true;
		if (p.Name == "B") return !unary;
		if (p.Name == "C") return op == "Multiply Add";
		if (p.Name == "Scale") return op == "Scale";
		if (p.Name == "Value") return VectorMathGivesValue(op);
		if (p.Name == "Vector") return !VectorMathGivesValue(op);
		return true;
	}

	glm::vec3 EvaluateVectorMath(int op, const glm::vec3& a, const glm::vec3& b, const glm::vec3& c, float s) {
		auto per = [](const glm::vec3& x, float (*f)(float)) { return glm::vec3(f(x.x), f(x.y), f(x.z)); };
		switch (op) {
			case 0: return a + b;
			case 1: return a - b;
			case 2: return a * b;
			case 3: return { SafeDiv(a.x, b.x), SafeDiv(a.y, b.y), SafeDiv(a.z, b.z) };
			case 4: return a * b + c;
			case 5: return glm::cross(a, b);
			case 6: { const float l = glm::dot(b, b); return l != 0.0f ? b * (glm::dot(a, b) / l) : glm::vec3(0.0f); }
			case 7: { const float l = glm::length(b); return l != 0.0f ? glm::reflect(a, b / l) : a; }
			case 11: return a * s;
			case 12: { const float l = glm::length(a); return l != 0.0f ? a / l : glm::vec3(0.0f); }
			case 13: return glm::abs(a);
			case 14: return glm::min(a, b);
			case 15: return glm::max(a, b);
			case 16: return glm::floor(a);
			case 17: return glm::ceil(a);
			case 18: return a - glm::floor(a);
			case 19: return { b.x != 0.0f ? std::fmod(a.x, b.x) : 0.0f, b.y != 0.0f ? std::fmod(a.y, b.y) : 0.0f, b.z != 0.0f ? std::fmod(a.z, b.z) : 0.0f };
			case 20: return glm::vec3(b.x != 0.0f ? std::floor(a.x / b.x) * b.x : 0.0f, b.y != 0.0f ? std::floor(a.y / b.y) * b.y : 0.0f, b.z != 0.0f ? std::floor(a.z / b.z) * b.z : 0.0f);
			case 21: return per(a, [](float x) { return std::sin(x); });
			case 22: return per(a, [](float x) { return std::cos(x); });
			case 23: return per(a, [](float x) { return std::tan(x); });
		}
		return glm::vec3(0.0f);
	}

	float EvaluateVectorMathValue(int op, const glm::vec3& a, const glm::vec3& b) {
		if (op == 8) return glm::dot(a, b);
		if (op == 9) return glm::distance(a, b);
		if (op == 10) return glm::length(a);
		return 0.0f;
	}

	float MapRange(float v, float fromMin, float fromMax, float toMin, float toMax, float steps, int interpolation, bool clampResult) {
		float t = fromMax != fromMin ? (v - fromMin) / (fromMax - fromMin) : 0.0f;
		if (interpolation == 1) t = steps > 0.0f ? std::floor(t * (steps + 1.0f)) / steps : 0.0f;
		else if (interpolation == 2) { t = std::clamp(t, 0.0f, 1.0f); t = t * t * (3.0f - 2.0f * t); }
		else if (interpolation == 3) { t = std::clamp(t, 0.0f, 1.0f); t = t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f); }
		float r = toMin + t * (toMax - toMin);
		if (clampResult && interpolation < 2) r = std::clamp(r, std::min(toMin, toMax), std::max(toMin, toMax));
		return r;
	}

}
