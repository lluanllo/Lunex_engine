#pragma once

/**
 * @file Expression.h
 * @brief The small Python-like language of driver expressions, compiled once and evaluated
 * quickly every frame. It covers what Blender drivers use without Python: numbers, variables,
 * + - * / // % **, comparisons (chained), and / or / not, "a if cond else b", and the math
 * functions (sin, cos, tan, asin, acos, atan, atan2, sqrt, exp, log, log10, pow, floor, ceil,
 * trunc, round, int, abs, fmod, min, max, clamp, lerp, smoothstep, radians, degrees, hypot,
 * copysign, sign) plus pi, e, True and False. Results follow Python's semantics.
 */

#include <cstdint>
#include <string>
#include <vector>

namespace Lunex::Anim {

	class Expression {
	public:
		// Compiles `source`; variable names are looked up in `variables` (by index at
		// evaluation). Returns false with Error() set when it doesn't parse.
		bool Compile(const std::string& source, const std::vector<std::string>& variables);

		// Evaluates with the variables' values in the order given to Compile. `ok` is false on
		// a math error (division by zero, domain errors), like Python raising.
		double Evaluate(const double* values, size_t count, bool* ok = nullptr) const;

		bool IsValid() const { return !m_Nodes.empty(); }
		const std::string& Error() const { return m_Error; }
		const std::string& Source() const { return m_Source; }

		// True for a plain variable name or number (no evaluation work needed)
		bool IsTrivial() const { return m_Nodes.size() == 1; }

	public:
		enum class Op : uint8_t {
			Const, Var,
			Neg, Pos, Not,
			Add, Sub, Mul, Div, FloorDiv, Mod, Pow,
			Lt, Le, Gt, Ge, Eq, Ne,
			And, Or, Ternary, ChainCompare,
			Call
		};
		struct Node {
			Op Kind = Op::Const;
			double Value = 0.0;    // Const
			int Index = 0;         // Var index / function id
			int A = -1, B = -1, C = -1;
			std::vector<int> Args; // Call and ChainCompare operands
			std::vector<Op> Ops;   // ChainCompare operators
		};

	private:
		double Eval(int node, const double* values, size_t count, bool& ok) const;

		std::vector<Node> m_Nodes;
		int m_Root = -1;
		std::string m_Error, m_Source;
		friend class ExpressionParser;
	};
}
