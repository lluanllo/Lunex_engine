#include "stpch.h"
#include "ShaderCode.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <set>

namespace Lunex {

	namespace {
		constexpr int kFirstLine = 50000;     // lines of the user are numbered from here in what is compiled
		constexpr int kLastLine = 90000;

		bool IsStart(char c) { return std::isalpha(static_cast<unsigned char>(c)) || c == '_'; }
		bool IsWord(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; }

		struct Token { std::string Text; size_t At = 0; int Line = 1; };

		// Comments become spaces: same length, same lines
		std::string WithoutComments(const std::string& text) {
			std::string out = text;
			for (size_t i = 0; i + 1 < out.size(); i++) {
				if (out[i] == '/' && out[i + 1] == '/') { while (i < out.size() && out[i] != '\n') out[i++] = ' '; }
				else if (out[i] == '/' && out[i + 1] == '*') {
					while (i < out.size() && !(out[i] == '*' && i + 1 < out.size() && out[i + 1] == '/')) { if (out[i] != '\n') out[i] = ' '; i++; }
					if (i + 1 < out.size()) out[i] = out[i + 1] = ' ';
				}
			}
			return out;
		}

		// Words, numbers and single characters. Lines of the preprocessor are left out unless they are asked for
		std::vector<Token> Tokens(const std::string& code, bool directives = false) {
			std::vector<Token> out;
			int line = 1;
			bool starts = true;   // nothing yet on this line
			for (size_t i = 0; i < code.size();) {
				const char c = code[i];
				if (c == '\n') { line++; starts = true; i++; continue; }
				if (std::isspace(static_cast<unsigned char>(c))) { i++; continue; }
				if (c == '#' && starts) {
					if (directives) { i++; while (i < code.size() && (IsWord(code[i]) || code[i] == ' ')) { if (code[i] == ' ' && IsWord(code[i - 1])) break; i++; } starts = false; continue; }
					while (i < code.size() && code[i] != '\n') { if (code[i] == '\\' && i + 1 < code.size() && code[i + 1] == '\n') { line++; i++; } i++; }
					continue;
				}
				starts = false;
				size_t end = i + 1;
				if (IsStart(c)) { while (end < code.size() && IsWord(code[end])) end++; }
				else if (std::isdigit(static_cast<unsigned char>(c)) || (c == '.' && end < code.size() && std::isdigit(static_cast<unsigned char>(code[end])))) {
					while (end < code.size() && (IsWord(code[end]) || code[end] == '.' || ((code[end] == '+' || code[end] == '-') && (code[end - 1] == 'e' || code[end - 1] == 'E')))) end++;
				}
				out.push_back({ code.substr(i, end - i), i, line });
				i = end;
			}
			return out;
		}

		uint64_t HashOf(const std::string& s) {
			uint64_t h = 1469598103934665603ull;
			for (const unsigned char c : s) h = (h ^ c) * 1099511628211ull;
			return h;
		}

		const char* TypeWord(ShaderValue::Type t) {
			constexpr const char* names[] = { "float", "int", "bool", "vec2", "vec3", "vec4", "sampler2D" };
			return names[static_cast<int>(t)];
		}
		bool TypeOf(const std::string& word, ShaderValue::Type& out) {
			for (int i = 0; i < 7; i++) if (word == TypeWord(static_cast<ShaderValue::Type>(i))) { out = static_cast<ShaderValue::Type>(i); return true; }
			return false;
		}

		std::string Trimmed(std::string s) {
			const auto space = [](unsigned char c) { return std::isspace(c) != 0; };
			while (!s.empty() && space(s.back())) s.pop_back();
			size_t i = 0;
			while (i < s.size() && space(s[i])) i++;
			return s.substr(i);
		}

		// What a `//` says at the end of the line that `at` is on
		std::string HelpAfter(const std::string& text, size_t at) {
			const size_t eol = std::min(text.find('\n', at), text.size()), slashes = text.find("//", at);
			return slashes < eol ? Trimmed(text.substr(slashes + 2, eol - slashes - 2)) : std::string();
		}

		// The declaration from tokens[i] ("uniform") to its ';'. Leaves i on the ';'
		void ReadUniform(const std::vector<Token>& t, size_t& i, const std::string& text, ShaderCode& code) {
			const int line = t[i].Line;
			const auto fail = [&](const std::string& why) {
				code.Errors.push_back({ line, why });
				while (i < t.size() && t[i].Text != ";") i++;
			};
			const auto word = [&](size_t k) -> const std::string& { static const std::string none; return k < t.size() ? t[k].Text : none; };
			const auto number = [&](size_t& k, float& out) {
				float sign = 1.0f;
				while (word(k) == "-" || word(k) == "+") { if (word(k) == "-") sign = -sign; k++; }
				if (word(k) == "true" || word(k) == "false") { out = word(k) == "true" ? 1.0f : 0.0f; k++; return true; }
				char* end = nullptr;
				out = sign * std::strtof(word(k).c_str(), &end);
				if (end == word(k).c_str()) return false;
				k++;
				return true;
			};
			ShaderValue v;
			v.Line = line;
			size_t k = i + 1;
			if (!TypeOf(word(k), v.Kind)) return fail("A uniform is float, int, bool, vec2, vec3, vec4 or sampler2D, not '" + word(k) + "'");
			k++;
			v.Name = word(k);
			if (v.Name.empty() || !IsStart(v.Name[0])) return fail("This uniform has no name");
			if (code.Find(v.Name)) return fail("There is already a uniform called " + v.Name);
			k++;
			while (word(k) == ":" || word(k) == ",") {
				const std::string hint = word(++k);
				k++;
				if (hint == "color") v.Color = true;
				else if (hint == "range") {
					if (word(k) != "(" || !number(++k, v.Range.x) || word(k) != "," || !number(++k, v.Range.y)) return fail("It is written range(0, 1)");
					if (word(k) == ",") { float step; if (!number(++k, step)) return fail("It is written range(0, 1)"); }
					if (word(k) != ")") return fail("It is written range(0, 1)");
					k++;
					if (v.Range.x > v.Range.y) std::swap(v.Range.x, v.Range.y);
				}
				else return fail("After the name goes ': color' or ': range(0, 1)', not '" + hint + "'");
			}
			if (word(k) == "=") {
				k++;
				if (v.Kind == ShaderValue::Type::Texture) return fail("A texture is chosen in the inspector: it has no value here");
				if (word(k) == TypeWord(v.Kind) && word(k + 1) == "(") {
					k += 2;
					int n = 0;
					while (word(k) != ")") {
						float f;
						if (n == 4 || !number(k, f)) return fail("The value of a uniform is made of numbers");
						v.Default[n++] = f;
						if (word(k) == ",") k++;
						else if (word(k) != ")") return fail("The value of a uniform is made of numbers");
					}
					k++;
					if (n == 1) v.Default = glm::vec4(v.Default.x);
				}
				else if (static_cast<int>(v.Kind) > static_cast<int>(ShaderValue::Type::Bool) || !number(k, v.Default.x)) return fail(std::string("Its value is written ") + TypeWord(v.Kind) + "(...)");
			}
			else if (v.Color) v.Default = glm::vec4(1.0f);
			else if (v.Range.x > 0.0f || v.Range.y < 0.0f) v.Default = glm::vec4(v.Range.x);
			if (word(k) != ";") return fail("A ';' is missing after " + v.Name);
			const bool texture = v.Kind == ShaderValue::Type::Texture;
			v.Slot = static_cast<int>(std::count_if(code.Values.begin(), code.Values.end(), [&](const ShaderValue& o) { return (o.Kind == ShaderValue::Type::Texture) == texture; }));
			if (v.Slot >= (texture ? ShaderCode::kMaxTextures : ShaderCode::kMaxValues))
				return fail(texture ? "A shader has 4 textures at most" : "A shader has 48 values at most");
			v.Help = HelpAfter(text, t[k].At);
			i = k;
			code.Values.push_back(std::move(v));
		}
	}

	bool ShaderCode::Has(const std::string& function) const { return std::find(m_Functions.begin(), m_Functions.end(), function) != m_Functions.end(); }

	const ShaderValue* ShaderCode::Find(const std::string& name) const {
		for (const ShaderValue& v : Values) if (v.Name == name) return &v;
		return nullptr;
	}

	ShaderCode ShaderCode::Read(const std::string& source) {
		ShaderCode out;
		std::string text = source;
		std::erase(text, '\r');
		std::string body = WithoutComments(text);
		const std::vector<Token> t = Tokens(body);
		const auto blank = [&](size_t from, size_t to) { for (size_t i = from; i < to && i < body.size(); i++) if (body[i] != '\n') body[i] = ' '; };

		// What it is
		size_t first = 0;
		bool told = false;
		if (!t.empty() && t[0].Text == "shader") {
			size_t k = 1;
			std::vector<std::string> words;
			while (k < t.size() && t[k].Text != ";" && t[k].Line == t[0].Line) words.push_back(t[k++].Text);
			told = !words.empty() && k < t.size() && t[k].Text == ";";
			if (told && words[0] == "surface") { out.Kind = ShaderKind::Surface; out.Cutout = words.size() > 1 && words[1] == "cutout"; }
			else if (told && words[0] == "lighting") out.Kind = ShaderKind::Lighting;
			else if (told && words[0] == "post") { out.Kind = ShaderKind::Post; out.Hdr = words.size() > 1 && words[1] == "hdr"; }
			else told = false;
			if (told) { blank(0, t[k].At + 1); first = k + 1; }
		}
		if (!told) out.Errors.push_back({ t.empty() ? 1 : t[0].Line, "It starts by saying what it is: shader surface; shader surface cutout; shader lighting; shader post; or shader post hdr;" });

		// Uniforms go out; what is declared outside of the functions is remembered
		std::set<std::string> names;
		int depth = 0, parens = 0;
		bool inStruct = false;
		std::vector<bool> fieldOf(t.size(), false);   // inside of a struct: its fields keep their name
		for (size_t i = first; i < t.size(); i++) {
			const std::string& w = t[i].Text;
			fieldOf[i] = inStruct && depth > 0;
			if (w == "{") depth++;
			else if (w == "}") { if (--depth == 0) inStruct = false; if (depth < 0) { out.Errors.push_back({ t[i].Line, "There is a '}' too many" }); break; } }
			else if (w == "(") parens++;
			else if (w == ")") parens--;
			else if (depth == 0 && parens == 0 && w == "uniform") {
				const size_t from = t[i].At;
				ReadUniform(t, i, text, out);
				blank(from, i < t.size() ? t[i].At + 1 : body.size());
			}
			else if (depth == 0 && parens == 0 && w == "struct" && i + 1 < t.size()) { inStruct = true; names.insert(t[i + 1].Text); }
			else if (depth == 0 && parens == 0 && IsStart(w[0]) && i > first && i + 1 < t.size()) {
				const std::string& before = t[i - 1].Text;
				const std::string& after = t[i + 1].Text;
				const bool declared = IsStart(before[0]) || before == "]" || before == "}";
				if (declared && after == "(") { names.insert(w); if (!out.Has(w)) out.m_Functions.push_back(w); }
				else if (declared && (after == "=" || after == ";" || after == "[" || after == ",")) names.insert(w);
			}
		}
		if (depth > 0) out.Errors.push_back({ t.back().Line, "A '}' is missing: something that opens is not closed" });
		for (const ShaderValue& v : out.Values) names.insert(v.Name);

		// Names with prefix: words that are not the field of something
		const std::vector<Token> left = Tokens(body, true);
		std::string renamed;
		renamed.reserve(body.size() + 256);
		size_t at = 0;
		size_t k = 0;   // the same token among the first ones (the uniforms are gone)
		for (size_t i = 0; i < left.size(); i++) {
			while (k < t.size() && t[k].At < left[i].At) k++;
			const bool field = (i > 0 && left[i - 1].Text == ".") || (k < t.size() && t[k].At == left[i].At && fieldOf[k]);
			renamed.append(body, at, left[i].At - at);
			if (!field && names.count(left[i].Text)) renamed += kPrefix;
			renamed += left[i].Text;
			at = left[i].At + left[i].Text.size();
		}
		renamed.append(body, at, std::string::npos);
		out.m_Body = std::move(renamed);

		if (told && out.Errors.empty()) {
			if (out.Kind == ShaderKind::Lighting && !out.Has("light") && !out.Has("ambient") && !out.Has("finish") && !out.Has("water") && !out.Has("smoke"))
				out.Errors.push_back({ 1, "It has none of the functions of a lighting shader: vec3 light(Surface s, LightRay l), vec3 ambient(Surface s, vec3 around, vec3 reflected), vec3 finish(Surface s, vec3 color), vec3 water(Water w) or vec4 smoke(Smoke s)" });
			if (out.Kind == ShaderKind::Post && !out.Has("post")) out.Errors.push_back({ 1, "Its function is missing: vec3 post(vec2 uv)" });
			if (out.Kind == ShaderKind::Surface && !out.Has("surface")) out.Errors.push_back({ 1, "Its function is missing: void surface(inout Material m)" });
		}
		out.Hash = HashOf(std::to_string(static_cast<int>(out.Kind)) + (out.Hdr ? "h" : "") + (out.Cutout ? "c" : "") + out.Glsl());
		return out;
	}

	bool ShaderCode::Uses(const std::string& word) const {
		const auto tokens = Tokens(m_Body, true);
		return std::any_of(tokens.begin(), tokens.end(), [&](const Token& t) { return t.Text == word; });
	}

	std::string ShaderCode::Glsl(bool textures) const {
		std::string s;
		constexpr const char* read[] = { ".x", "", "", ".xy", ".xyz", "" };
		for (const ShaderValue& v : Values) {
			const std::string name = kPrefix + v.Name;
			if (v.Kind == ShaderValue::Type::Texture) {
				s += "#define " + name + " " + (textures ? "LnxTexture" + std::to_string(v.Slot) : std::string("LnxNoTexture")) + "\n";
				continue;
			}
			const std::string at = "LnxValues[" + std::to_string(kFirstValue + v.Slot) + "]";
			s += std::string(TypeWord(v.Kind)) + " " + name + " = ";
			if (v.Kind == ShaderValue::Type::Int) s += "int(floor(" + at + ".x + 0.5));\n";
			else if (v.Kind == ShaderValue::Type::Bool) s += at + ".x > 0.5;\n";
			else s += at + read[static_cast<int>(v.Kind)] + ";\n";
		}
		return s + "#line " + std::to_string(kFirstLine + 1) + "\n" + m_Body + "\n#line " + std::to_string(kLastLine) + "\n";
	}

	std::string ShaderCode::SurfaceGlsl(const std::string& prefix, const std::vector<std::string>& textures) const {
		std::string s;
		for (const ShaderValue& v : Values) {
			if (v.Kind != ShaderValue::Type::Texture) s += std::string(TypeWord(v.Kind)) + " " + kPrefix + v.Name + ";\n";
			else s += std::string("#define ") + kPrefix + v.Name + " " + (v.Slot < static_cast<int>(textures.size()) ? textures[v.Slot] : std::string("LnxNoTexture")) + "\n";
		}
		s += "#line " + std::to_string(kFirstLine + 1) + "\n" + m_Body + "\n#line " + std::to_string(kLastLine) + "\n";
		// (each use of it has names of its own)
		std::string out;
		out.reserve(s.size() + 512);
		const std::string mine = kPrefix;
		for (size_t p = 0; p < s.size();) {
			if (s.compare(p, mine.size(), mine) == 0 && (p == 0 || !IsWord(s[p - 1]))) { out += prefix; p += mine.size(); }
			else out += s[p++];
		}
		return out;
	}

	std::string ShaderCode::Defines() const {
		std::string s;
		if (Kind != ShaderKind::Lighting) return s;
		s += "#define LNX_STYLE\n";
		if (Has("light")) s += "#define LNX_STYLE_LIGHT my_light\n";
		if (Has("ambient")) s += "#define LNX_STYLE_AMBIENT my_ambient\n";
		if (Has("finish")) s += "#define LNX_STYLE_FINISH my_finish\n";
		if (Has("water")) s += "#define LNX_STYLE_WATER my_water\n";
		if (Has("smoke")) s += "#define LNX_STYLE_SMOKE my_smoke\n";
		return s;
	}

	std::vector<ShaderMessage> ShaderCode::ReadLog(const std::string& log) {
		std::vector<ShaderMessage> out;
		std::string rest;   // what is said of the engine's lines
		size_t from = 0;
		while (from < log.size()) {
			const size_t end = std::min(log.find('\n', from), log.size());
			std::string row = Trimmed(log.substr(from, end - from));
			from = end + 1;
			const size_t error = row.find("error:");
			if (error == std::string::npos) continue;
			// name:line: error: text
			int line = 0;
			for (size_t i = error; i-- > 0;) if (std::isdigit(static_cast<unsigned char>(row[i]))) {
				size_t b = i;
				while (b > 0 && std::isdigit(static_cast<unsigned char>(row[b - 1]))) b--;
				line = std::atoi(row.substr(b, i - b + 1).c_str());
				break;
			}
			std::string said = Trimmed(row.substr(error + 6));
			// (the prefix: "my_", or "my12_" in a material)
			for (size_t p = 0; (p = said.find("my", p)) != std::string::npos;) {
				size_t end = p + 2;
				while (end < said.size() && std::isdigit(static_cast<unsigned char>(said[end]))) end++;
				if ((p == 0 || !IsWord(said[p - 1])) && end < said.size() && said[end] == '_') said.erase(p, end + 1 - p);
				else p++;
			}
			// (the tools: LnxSteps is Steps for whoever wrote it)
			for (size_t p = 0; (p = said.find("Lnx", p)) != std::string::npos; p++)
				if ((p == 0 || !IsWord(said[p - 1])) && p + 3 < said.size() && std::isupper(static_cast<unsigned char>(said[p + 3]))) said.erase(p, 3);
			if (line > kFirstLine && line < kLastLine) {
				const bool twice = std::any_of(out.begin(), out.end(), [&](const ShaderMessage& m) { return m.Line == line - kFirstLine && m.Text == said; });
				if (!twice) out.push_back({ line - kFirstLine, said });
			}
			else if (rest.empty()) rest = said;
		}
		if (out.empty() && !log.empty()) out.push_back({ 0, rest.empty() ? Trimmed(log.substr(0, 400)) : rest });
		return out;
	}

}
