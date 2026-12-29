// Shaders written by the user (Renderer/Style/ShaderCode)
#include "../Suite.h"
#include "Renderer/Style/ShaderCode.h"

#include <algorithm>
#include <cstdio>
#include <string>

namespace Suite_ShaderCode {

	using namespace Lunex;

	static int g_Pass = 0, g_Fail = 0;
	static void Check(bool ok, const char* what) { if (ok) g_Pass++; else { g_Fail++; printf("FAIL %s\n", what); } }
	static bool Contains(const std::string& s, const std::string& what) { return s.find(what) != std::string::npos; }
	static int LineOf(const std::string& s, const std::string& what) {
		// as the compiler counts, with its #line
		int line = 1;
		size_t from = 0;
		while (from < s.size()) {
			const size_t end = std::min(s.find('\n', from), s.size());
			const std::string row = s.substr(from, end - from);
			if (Contains(row, what)) return line;
			line = row.rfind("#line ", 0) == 0 ? std::stoi(row.substr(6)) : line + 1;
			from = end + 1;
		}
		return 0;
	}

	static void Reads() {
		const std::string text =
			"// Cartoon\n"
			"shader lighting;\n"
			"uniform float Steps : range(1, 8) = 3;   // how many tones\n"
			"uniform vec3 Shade : color = vec3(0.2, .25, 1e-1);\r\n"
			"uniform vec2 Tile = vec2(2.0); uniform bool Rim = true;\n"
			"uniform sampler2D Paper;   /* grain */\n"
			"uniform int Count : range(-4, -2);\n"
			"#define TWICE(x) (x * 2.0 * Steps)\n"
			"struct Tone { float Steps; };\n"
			"const float F = 1.0;\n"
			"float Curve(float x) { return x * Steps; }\n"
			"vec3 light(Surface s, LightRay l) {\n"
			"	float Color = Curve(dot(s.Normal, l.Direction)) * F;\n"
			"	Tone t; t.Steps = 1.0;\n"
			"	return s.Color * Shade * TWICE(Color) * texture(Paper, s.Pixel).r;\n"
			"}\n";
		const ShaderCode c = ShaderCode::Read(text);
		for (const auto& e : c.Errors) printf("    %d: %s\n", e.Line, e.Text.c_str());
		Check(c.Valid() && c.Kind == ShaderKind::Lighting, "a lighting shader is read");
		Check(c.Values.size() == 6, "with its six values");
		const ShaderValue* steps = c.Find("Steps");
		Check(steps && steps->Default.x == 3.0f && steps->Range == glm::vec2(1, 8) && steps->Help == "how many tones" && steps->Line == 3, "range, default, help and line of a number");
		const ShaderValue* shade = c.Find("Shade");
		Check(shade && shade->Color && shade->Default == glm::vec4(0.2f, 0.25f, 0.1f, 0.0f) && shade->Slot == 1, "a colour");
		Check(c.Find("Tile")->Default == glm::vec4(2.0f) && c.Find("Rim")->Default.x == 1.0f && c.Find("Rim")->Line == 5, "vec2 of one number, bool, two in a line");
		Check(c.Find("Paper")->Kind == ShaderValue::Type::Texture && c.Find("Paper")->Slot == 0 && c.Find("Count")->Slot == 4 && c.Find("Count")->Default.x == -4.0f, "textures count apart; a range without 0 starts at its end");
		Check(c.Has("light") && c.Has("Curve") && !c.Has("ambient") && !c.Has("texture"), "its functions");
		const std::string g = c.Glsl();
		Check(Contains(g, "float my_Steps = LnxValues[16].x;") && Contains(g, "vec3 my_Shade = LnxValues[17].xyz;") && Contains(g, "bool my_Rim = LnxValues[19].x > 0.5;"), "values as variables");
		Check(Contains(g, "#define my_Paper LnxTexture0") && Contains(c.Glsl(false), "#define my_Paper LnxNoTexture"), "textures");
		Check(Contains(g, "vec3 my_light(Surface s, LightRay l)") && Contains(g, "s.Color * my_Shade") && Contains(g, "* my_F;"), "its names have the prefix, fields do not");
		Check(Contains(g, "struct my_Tone { float Steps; }") && Contains(g, "t.Steps = 1.0"), "nor those of its structs");
		Check(Contains(g, "#define TWICE(x) (x * 2.0 * my_Steps)"), "a macro of the user reaches the values");
		Check(LineOf(g, "return s.Color") == 50015, "lines are those of the file");
		Check(!Contains(g, "uniform") && !Contains(g, "Cartoon"), "declarations and comments are gone");
		Check(Contains(c.Defines(), "#define LNX_STYLE_LIGHT my_light\n") && !Contains(c.Defines(), "AMBIENT"), "what the renderer calls");

		std::string other = text;
		other.replace(other.find("= 3;"), 4, "= 5;");
		other.replace(other.find("Cartoon"), 7, "Comic!!");
		Check(ShaderCode::Read(other).Hash == c.Hash, "a default or a comment does not compile it again");
		other.replace(other.find("2.0 *"), 3, "3.0");
		Check(ShaderCode::Read(other).Hash != c.Hash, "code does");
	}

	static void Kinds() {
		const ShaderCode over = ShaderCode::Read("shader lighting;\nvec3 water(Water w) { return StandardWater(w); }\nvec4 smoke(Smoke s) { return vec4(s.Color, s.Opacity); }");
		Check(over.Valid() && Contains(over.Defines(), "#define LNX_STYLE_WATER my_water\n") && Contains(over.Defines(), "#define LNX_STYLE_SMOKE my_smoke\n") && !Contains(over.Defines(), "_LIGHT"), "a lighting shader of water and smoke alone");
		const ShaderCode hdr = ShaderCode::Read("shader post hdr;\nvec3 post(vec2 uv) { return SceneColor(uv); }");
		Check(hdr.Valid() && hdr.Kind == ShaderKind::Post && hdr.Hdr && hdr.Defines().empty(), "post, before tone mapping");
		Check(!ShaderCode::Read("shader post;\nvec3 post(vec2 uv) { return SceneColor(uv); }").Hdr, "and after it");
		const ShaderCode cut = ShaderCode::Read("shader surface cutout;\nvoid surface(inout Material m) { m.Alpha = 0.0; }");
		Check(cut.Valid() && cut.Kind == ShaderKind::Surface && cut.Cutout, "a surface with holes");
		Check(cut.Uses("Alpha") && !cut.Uses("Emission"), "and what it writes");
		Check(!ShaderCode::Read("shader surface;\nvoid surface(inout Material m) { m.Alpha = 0.0; }").Cutout, "or one that lets light through");
		const ShaderCode surface = ShaderCode::Read("shader surface;\nuniform float Glow = 1;\nuniform sampler2D Map;\nvoid surface(inout Material m) { m.Emission = vec3(Glow) * texture(Map, UV).rgb; }");
		const std::string g = surface.SurfaceGlsl("my12_", { "u_GraphTex3" });
		Check(surface.Valid() && Contains(g, "float my12_Glow;") && Contains(g, "#define my12_Map u_GraphTex3") && Contains(g, "void my12_surface(inout Material m)") && Contains(g, "vec3(my12_Glow)") && !Contains(g, "my_"), "a surface, with names for each use");
	}

	static void Wrong() {
		const auto first = [](const std::string& text) { const ShaderCode c = ShaderCode::Read(text); return c.Errors.empty() ? ShaderMessage{ -1, "" } : c.Errors.front(); };
		Check(first("").Line == 1 && first("vec3 post(vec2 uv) { return vec3(1); }").Line == 1, "it has to say what it is");
		Check(first("shader lighting;\nfloat f() { return 1.0; }").Text.find("light(") != std::string::npos, "and have its function");
		Check(first("shader post;\n\nuniform mat4 M;\nvec3 post(vec2 uv) { return vec3(1); }").Line == 3, "a type that a uniform cannot be");
		Check(first("shader post;\nuniform float A = 1;\nuniform float A = 2;\nvec3 post(vec2 uv) { return vec3(1); }").Line == 3, "twice the same name");
		Check(first("shader post;\nuniform float A : rango(0, 1);\nvec3 post(vec2 uv) { return vec3(1); }").Line == 2, "a hint that there is not");
		Check(first("shader post;\nuniform float A = sin(1);\nvec3 post(vec2 uv) { return vec3(1); }").Line == 2, "a value that is not a number");
		Check(first("shader post;\nvec3 post(vec2 uv) {\n return vec3(1);\n").Line >= 1, "a brace that is not closed");
		Check(first("shader post;\n}\n").Line == 2, "one too many");
		for (const char* cut : { "shader", "shader post", "shader post;\nuniform", "shader post;\nuniform float", "shader post;\nuniform float A", "shader post;\nuniform float A : range(", "shader post;\nuniform vec3 A = vec3(1,", "/*", "#define", "#", "\"", "uniform float A : range(1,2" })
			Check(!ShaderCode::Read(cut).Valid(), "cut short, it is an error and nothing else");
		std::string many = "shader post;\nvec3 post(vec2 uv) { return vec3(1); }\n";
		for (int i = 0; i < 5; i++) many += "uniform sampler2D T" + std::to_string(i) + ";\n";
		Check(first(many).Line == 7, "five textures");
	}

	static void Log() {
		const auto m = ShaderCode::ReadLog("style.frag:50012: error: 'my_Stepz' : undeclared identifier\nstyle.frag:50012: error: 'my_Stepz' : undeclared identifier\nstyle.frag:50020: error: 'my12_Tone' : no such field\nstyle.frag:300: error: '' : compilation terminated\n3 errors generated.\n");
		Check(m.size() == 2 && m[0].Line == 12 && m[0].Text == "'Stepz' : undeclared identifier" && m[1].Line == 20 && m[1].Text == "'Tone' : no such field", "errors on the lines of the file, with the names the user gave");
		const auto engine = ShaderCode::ReadLog("style.frag:300: error: 'x' : redefinition\n");
		Check(engine.size() == 1 && engine[0].Line == 0, "one that is not on a line of it");
		Check(ShaderCode::ReadLog("").empty(), "nothing when there is nothing");
	}

	static int Run() {
		g_Pass = g_Fail = 0;
		Reads(); Kinds(); Wrong(); Log();
		printf("ShaderCode: %d passed, %d failed\n", g_Pass, g_Fail);
		return g_Fail;
	}
	static LunexTests::Registrar s_Registrar("ShaderCode", Run);

}
