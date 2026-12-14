#include "stpch.h"
#include "Expression.h"

#include <cctype>
#include <cmath>
#include <cstdlib>
#include <limits>

namespace Lunex::Anim {

	namespace {
		constexpr double kPi = 3.14159265358979323846;

		enum Fn {
			FSin, FCos, FTan, FAsin, FAcos, FAtan, FAtan2, FSqrt, FExp, FLog, FLog10, FPow,
			FFloor, FCeil, FTrunc, FRound, FInt, FAbs, FFmod, FMin, FMax, FClamp, FLerp, FSmoothstep,
			FRadians, FDegrees, FHypot, FCopysign, FSign, FBool, FFloat, FSinh, FCosh, FTanh
		};
		struct FnInfo { const char* Name; Fn Id; int MinArgs, MaxArgs; };
		const FnInfo kFunctions[] = {
			{ "sin", FSin, 1, 1 }, { "cos", FCos, 1, 1 }, { "tan", FTan, 1, 1 },
			{ "asin", FAsin, 1, 1 }, { "acos", FAcos, 1, 1 }, { "atan", FAtan, 1, 1 }, { "atan2", FAtan2, 2, 2 },
			{ "sqrt", FSqrt, 1, 1 }, { "exp", FExp, 1, 1 }, { "log", FLog, 1, 2 }, { "log10", FLog10, 1, 1 },
			{ "pow", FPow, 2, 2 }, { "floor", FFloor, 1, 1 }, { "ceil", FCeil, 1, 1 }, { "trunc", FTrunc, 1, 1 },
			{ "round", FRound, 1, 1 }, { "int", FInt, 1, 1 }, { "abs", FAbs, 1, 1 }, { "fabs", FAbs, 1, 1 },
			{ "fmod", FFmod, 2, 2 }, { "min", FMin, 1, 64 }, { "max", FMax, 1, 64 }, { "clamp", FClamp, 1, 3 },
			{ "lerp", FLerp, 3, 3 }, { "smoothstep", FSmoothstep, 3, 3 }, { "radians", FRadians, 1, 1 },
			{ "degrees", FDegrees, 1, 1 }, { "hypot", FHypot, 2, 2 }, { "copysign", FCopysign, 2, 2 },
			{ "sign", FSign, 1, 1 }, { "bool", FBool, 1, 1 }, { "float", FFloat, 1, 1 },
			{ "sinh", FSinh, 1, 1 }, { "cosh", FCosh, 1, 1 }, { "tanh", FTanh, 1, 1 },
		};

		// Python's round(): halves to even
		double RoundHalfEven(double x) {
			const double r = std::round(x);
			if (std::fabs(x - std::trunc(x)) == 0.5) return 2.0 * std::round(x / 2.0);
			return r;
		}

		double PyMod(double a, double b, bool& ok) {
			if (b == 0.0) { ok = false; return 0.0; }
			double m = std::fmod(a, b);
			if (m != 0.0 && ((m < 0.0) != (b < 0.0))) m += b;
			return m;
		}
	}

	class ExpressionParser {
	public:
		ExpressionParser(Expression& e, const std::string& s, const std::vector<std::string>& vars)
			: m_E(e), m_S(s), m_Vars(vars) {}

		bool Parse() {
			Next();
			m_E.m_Root = ParseTernary();
			if (m_Failed) return false;
			if (m_Tok.Kind != Tok::End) return Fail("unexpected '" + m_Tok.Text + "'");
			return true;
		}

	private:
		enum class Tok { End, Number, Name, Op, LParen, RParen, Comma };
		struct Token { Tok Kind = Tok::End; std::string Text; double Value = 0.0; };

		bool Fail(const std::string& msg) {
			if (!m_Failed) m_E.m_Error = msg;
			m_Failed = true;
			return false;
		}

		void Next() {
			while (m_Pos < m_S.size() && std::isspace((unsigned char)m_S[m_Pos])) m_Pos++;
			m_Tok = {};
			if (m_Pos >= m_S.size()) return;
			const char c = m_S[m_Pos];
			if (std::isdigit((unsigned char)c) || (c == '.' && m_Pos + 1 < m_S.size() && std::isdigit((unsigned char)m_S[m_Pos + 1]))) {
				char* end = nullptr;
				m_Tok.Value = std::strtod(m_S.c_str() + m_Pos, &end);
				m_Tok.Kind = Tok::Number;
				m_Pos = end - m_S.c_str();
				return;
			}
			if (std::isalpha((unsigned char)c) || c == '_') {
				size_t st = m_Pos;
				while (m_Pos < m_S.size() && (std::isalnum((unsigned char)m_S[m_Pos]) || m_S[m_Pos] == '_' || m_S[m_Pos] == '.')) m_Pos++;
				m_Tok.Kind = Tok::Name;
				m_Tok.Text = m_S.substr(st, m_Pos - st);
				// math.sin and friends
				if (m_Tok.Text.rfind("math.", 0) == 0) m_Tok.Text = m_Tok.Text.substr(5);
				return;
			}
			if (c == '(') { m_Tok.Kind = Tok::LParen; m_Pos++; return; }
			if (c == ')') { m_Tok.Kind = Tok::RParen; m_Pos++; return; }
			if (c == ',') { m_Tok.Kind = Tok::Comma; m_Pos++; return; }
			static const char* ops[] = { "**", "//", "<=", ">=", "==", "!=", "+", "-", "*", "/", "%", "<", ">" };
			for (const char* op : ops) {
				const size_t n = std::strlen(op);
				if (m_S.compare(m_Pos, n, op) == 0) {
					m_Tok.Kind = Tok::Op;
					m_Tok.Text = op;
					m_Pos += n;
					return;
				}
			}
			m_Tok.Kind = Tok::Op;
			m_Tok.Text = std::string(1, c);
			m_Pos++;
			Fail(std::string("unexpected character '") + c + "'");
		}

		bool IsOp(const char* op) const { return m_Tok.Kind == Tok::Op && m_Tok.Text == op; }
		bool IsName(const char* n) const { return m_Tok.Kind == Tok::Name && m_Tok.Text == n; }

		int Add(Expression::Node n) {
			m_E.m_Nodes.push_back(std::move(n));
			return int(m_E.m_Nodes.size()) - 1;
		}
		int Binary(Expression::Op op, int a, int b) {
			Expression::Node n; n.Kind = op; n.A = a; n.B = b;
			return Add(std::move(n));
		}

		int ParseTernary() {
			const int value = ParseOr();
			if (IsName("if")) {
				Next();
				const int cond = ParseOr();
				if (!IsName("else")) { Fail("expected 'else'"); return value; }
				Next();
				const int other = ParseTernary();
				Expression::Node n; n.Kind = Expression::Op::Ternary; n.A = cond; n.B = value; n.C = other;
				return Add(std::move(n));
			}
			return value;
		}
		int ParseOr() {
			int a = ParseAnd();
			while (IsName("or")) { Next(); a = Binary(Expression::Op::Or, a, ParseAnd()); }
			return a;
		}
		int ParseAnd() {
			int a = ParseNot();
			while (IsName("and")) { Next(); a = Binary(Expression::Op::And, a, ParseNot()); }
			return a;
		}
		int ParseNot() {
			if (IsName("not")) {
				Next();
				Expression::Node n; n.Kind = Expression::Op::Not; n.A = ParseNot();
				return Add(std::move(n));
			}
			return ParseCompare();
		}
		bool CompareOp(Expression::Op& op) const {
			if (m_Tok.Kind != Tok::Op) return false;
			const std::string& t = m_Tok.Text;
			if (t == "<") op = Expression::Op::Lt;
			else if (t == "<=") op = Expression::Op::Le;
			else if (t == ">") op = Expression::Op::Gt;
			else if (t == ">=") op = Expression::Op::Ge;
			else if (t == "==") op = Expression::Op::Eq;
			else if (t == "!=") op = Expression::Op::Ne;
			else return false;
			return true;
		}
		int ParseCompare() {
			const int first = ParseArith();
			Expression::Op op;
			if (!CompareOp(op)) return first;
			Expression::Node chain; chain.Kind = Expression::Op::ChainCompare;
			chain.Args.push_back(first);
			while (CompareOp(op)) {
				Next();
				chain.Ops.push_back(op);
				chain.Args.push_back(ParseArith());
			}
			if (chain.Ops.size() == 1) return Binary(chain.Ops[0], chain.Args[0], chain.Args[1]);
			return Add(std::move(chain));
		}
		int ParseArith() {
			int a = ParseTerm();
			while (IsOp("+") || IsOp("-")) {
				const bool add = IsOp("+");
				Next();
				a = Binary(add ? Expression::Op::Add : Expression::Op::Sub, a, ParseTerm());
			}
			return a;
		}
		int ParseTerm() {
			int a = ParseUnary();
			while (IsOp("*") || IsOp("/") || IsOp("//") || IsOp("%")) {
				const Expression::Op op = IsOp("*") ? Expression::Op::Mul : IsOp("/") ? Expression::Op::Div : IsOp("//") ? Expression::Op::FloorDiv : Expression::Op::Mod;
				Next();
				a = Binary(op, a, ParseUnary());
			}
			return a;
		}
		int ParseUnary() {
			if (IsOp("-") || IsOp("+")) {
				const bool neg = IsOp("-");
				Next();
				Expression::Node n; n.Kind = neg ? Expression::Op::Neg : Expression::Op::Pos; n.A = ParseUnary();
				return Add(std::move(n));
			}
			return ParsePower();
		}
		int ParsePower() {
			const int base = ParseAtom();
			if (IsOp("**")) {
				Next();
				return Binary(Expression::Op::Pow, base, ParseUnary());   // right-assoc, binds tighter than unary on the left
			}
			return base;
		}
		int ParseAtom() {
			if (m_Failed) return 0;
			if (m_Tok.Kind == Tok::Number) {
				Expression::Node n; n.Value = m_Tok.Value;
				Next();
				return Add(std::move(n));
			}
			if (m_Tok.Kind == Tok::LParen) {
				Next();
				const int e = ParseTernary();
				if (m_Tok.Kind != Tok::RParen) { Fail("expected ')'"); return e; }
				Next();
				return e;
			}
			if (m_Tok.Kind == Tok::Name) {
				const std::string name = m_Tok.Text;
				Next();
				if (m_Tok.Kind == Tok::LParen) {
					Next();
					Expression::Node call; call.Kind = Expression::Op::Call;
					const FnInfo* fn = nullptr;
					for (const FnInfo& f : kFunctions) if (name == f.Name) fn = &f;
					if (!fn) { Fail("unknown function '" + name + "'"); return 0; }
					call.Index = fn->Id;
					if (m_Tok.Kind != Tok::RParen) {
						for (;;) {
							call.Args.push_back(ParseTernary());
							if (m_Tok.Kind == Tok::Comma) { Next(); continue; }
							break;
						}
					}
					if (m_Tok.Kind != Tok::RParen) { Fail("expected ')' after arguments of " + name); return 0; }
					Next();
					if (int(call.Args.size()) < fn->MinArgs || int(call.Args.size()) > fn->MaxArgs) { Fail("wrong number of arguments for " + name); return 0; }
					return Add(std::move(call));
				}
				for (size_t i = 0; i < m_Vars.size(); i++)
					if (m_Vars[i] == name) { Expression::Node n; n.Kind = Expression::Op::Var; n.Index = int(i); return Add(std::move(n)); }
				Expression::Node n;
				if (name == "pi") n.Value = kPi;
				else if (name == "e") n.Value = 2.71828182845904523536;
				else if (name == "True") n.Value = 1.0;
				else if (name == "False") n.Value = 0.0;
				else if (name == "tau") n.Value = 2.0 * kPi;
				else if (name == "inf") n.Value = std::numeric_limits<double>::infinity();
				else { Fail("unknown name '" + name + "'"); return 0; }
				return Add(std::move(n));
			}
			Fail(m_Tok.Kind == Tok::End ? "unexpected end" : "unexpected '" + m_Tok.Text + "'");
			return 0;
		}

		Expression& m_E;
		const std::string& m_S;
		const std::vector<std::string>& m_Vars;
		size_t m_Pos = 0;
		Token m_Tok;
		bool m_Failed = false;
	};

	bool Expression::Compile(const std::string& source, const std::vector<std::string>& variables) {
		m_Nodes.clear();
		m_Error.clear();
		m_Source = source;
		ExpressionParser p(*this, source, variables);
		if (!p.Parse()) { m_Nodes.clear(); m_Root = -1; return false; }
		return true;
	}

	double Expression::Evaluate(const double* values, size_t count, bool* okOut) const {
		bool ok = true;
		double r = m_Root >= 0 ? Eval(m_Root, values, count, ok) : 0.0;
		if (!std::isfinite(r) && ok && !std::isinf(r)) ok = false;
		if (okOut) *okOut = ok;
		return ok ? r : 0.0;
	}

	double Expression::Eval(int i, const double* v, size_t count, bool& ok) const {
		const Node& n = m_Nodes[i];
		auto E = [&](int k) { return Eval(k, v, count, ok); };
		switch (n.Kind) {
		case Op::Const: return n.Value;
		case Op::Var: return size_t(n.Index) < count ? v[n.Index] : 0.0;
		case Op::Neg: return -E(n.A);
		case Op::Pos: return E(n.A);
		case Op::Not: return E(n.A) == 0.0 ? 1.0 : 0.0;
		case Op::Add: return E(n.A) + E(n.B);
		case Op::Sub: return E(n.A) - E(n.B);
		case Op::Mul: return E(n.A) * E(n.B);
		case Op::Div: { const double a = E(n.A), b = E(n.B); if (b == 0.0) { ok = false; return 0.0; } return a / b; }
		case Op::FloorDiv: { const double a = E(n.A), b = E(n.B); if (b == 0.0) { ok = false; return 0.0; } return std::floor(a / b); }
		case Op::Mod: { const double a = E(n.A), b = E(n.B); return PyMod(a, b, ok); }
		case Op::Pow: {
			const double a = E(n.A), b = E(n.B);
			if (a == 0.0 && b < 0.0) { ok = false; return 0.0; }
			if (a < 0.0 && b != std::floor(b)) { ok = false; return 0.0; }   // Python gives a complex number
			return std::pow(a, b);
		}
		case Op::Lt: return E(n.A) < E(n.B) ? 1.0 : 0.0;
		case Op::Le: return E(n.A) <= E(n.B) ? 1.0 : 0.0;
		case Op::Gt: return E(n.A) > E(n.B) ? 1.0 : 0.0;
		case Op::Ge: return E(n.A) >= E(n.B) ? 1.0 : 0.0;
		case Op::Eq: return E(n.A) == E(n.B) ? 1.0 : 0.0;
		case Op::Ne: return E(n.A) != E(n.B) ? 1.0 : 0.0;
		case Op::And: { const double a = E(n.A); return a == 0.0 ? a : E(n.B); }
		case Op::Or: { const double a = E(n.A); return a != 0.0 ? a : E(n.B); }
		case Op::Ternary: return E(n.A) != 0.0 ? E(n.B) : E(n.C);
		case Op::ChainCompare: {
			double left = E(n.Args[0]);
			for (size_t k = 0; k < n.Ops.size(); k++) {
				const double right = E(n.Args[k + 1]);
				bool r = false;
				switch (n.Ops[k]) {
				case Op::Lt: r = left < right; break;
				case Op::Le: r = left <= right; break;
				case Op::Gt: r = left > right; break;
				case Op::Ge: r = left >= right; break;
				case Op::Eq: r = left == right; break;
				default: r = left != right; break;
				}
				if (!r) return 0.0;
				left = right;
			}
			return 1.0;
		}
		case Op::Call: {
			double a[64];
			const size_t na = n.Args.size();
			for (size_t k = 0; k < na && k < 64; k++) a[k] = E(n.Args[k]);
			auto domain = [&](bool good) { if (!good) ok = false; return good; };
			switch (Fn(n.Index)) {
			case FSin: return std::sin(a[0]);
			case FCos: return std::cos(a[0]);
			case FTan: return std::tan(a[0]);
			case FAsin: return domain(a[0] >= -1.0 && a[0] <= 1.0) ? std::asin(a[0]) : 0.0;
			case FAcos: return domain(a[0] >= -1.0 && a[0] <= 1.0) ? std::acos(a[0]) : 0.0;
			case FAtan: return std::atan(a[0]);
			case FAtan2: return std::atan2(a[0], a[1]);
			case FSqrt: return domain(a[0] >= 0.0) ? std::sqrt(a[0]) : 0.0;
			case FExp: return std::exp(a[0]);
			case FLog:
				if (!domain(a[0] > 0.0)) return 0.0;
				if (na == 2) return domain(a[1] > 0.0 && a[1] != 1.0) ? std::log(a[0]) / std::log(a[1]) : 0.0;
				return std::log(a[0]);
			case FLog10: return domain(a[0] > 0.0) ? std::log10(a[0]) : 0.0;
			case FPow:
				if (a[0] == 0.0 && a[1] < 0.0) { ok = false; return 0.0; }
				if (a[0] < 0.0 && a[1] != std::floor(a[1])) { ok = false; return 0.0; }
				return std::pow(a[0], a[1]);
			case FFloor: return std::floor(a[0]);
			case FCeil: return std::ceil(a[0]);
			case FTrunc: case FInt: return std::trunc(a[0]);
			case FRound: return RoundHalfEven(a[0]);
			case FAbs: return std::fabs(a[0]);
			case FFmod: return domain(a[1] != 0.0) ? std::fmod(a[0], a[1]) : 0.0;
			case FMin: { double m = a[0]; for (size_t k = 1; k < na; k++) m = a[k] < m ? a[k] : m; return m; }
			case FMax: { double m = a[0]; for (size_t k = 1; k < na; k++) m = a[k] > m ? a[k] : m; return m; }
			case FClamp: {
				const double lo = na >= 2 ? a[1] : 0.0, hi = na >= 3 ? a[2] : 1.0;
				return a[0] < lo ? lo : a[0] > hi ? hi : a[0];
			}
			case FLerp: return a[0] + (a[1] - a[0]) * a[2];
			case FSmoothstep: {
				if (a[1] == a[0]) return a[2] < a[0] ? 0.0 : 1.0;
				double t = (a[2] - a[0]) / (a[1] - a[0]);
				t = t < 0.0 ? 0.0 : t > 1.0 ? 1.0 : t;
				return t * t * (3.0 - 2.0 * t);
			}
			case FRadians: return a[0] * kPi / 180.0;
			case FDegrees: return a[0] * 180.0 / kPi;
			case FHypot: return std::hypot(a[0], a[1]);
			case FCopysign: return std::copysign(a[0], a[1]);
			case FSign: return a[0] > 0.0 ? 1.0 : a[0] < 0.0 ? -1.0 : 0.0;
			case FBool: return a[0] != 0.0 ? 1.0 : 0.0;
			case FFloat: return a[0];
			case FSinh: return std::sinh(a[0]);
			case FCosh: return std::cosh(a[0]);
			case FTanh: return std::tanh(a[0]);
			}
			return 0.0;
		}
		}
		return 0.0;
	}
}
