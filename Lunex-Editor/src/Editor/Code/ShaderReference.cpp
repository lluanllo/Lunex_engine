#include "stpch.h"
#include "ShaderReference.h"

#include <set>

namespace Lunex::ShaderReference {

	namespace {
		// What a shader can use
		struct Help { const char* Group; const char* Text; const char* About; const char* Write; int Kinds; };   // Kinds: 1 lighting, 2 post, 4 surface
		constexpr Help kHelp[] = {
			{ "What You Write", "light(s, l)", "What one light adds to a surface", "vec3 light(Surface s, LightRay l) {\n\treturn StandardLight(s, l);\n}\n", 1 },
			{ "What You Write", "ambient(s, around, reflected)", "What comes from everywhere else", "vec3 ambient(Surface s, vec3 around, vec3 reflected) {\n\treturn s.Color * (1.0 - s.Metallic) * around * s.Occlusion + reflected;\n}\n", 1 },
			{ "What You Write", "finish(s, color)", "The last word on the colour, after every light", "vec3 finish(Surface s, vec3 color) {\n\treturn color;\n}\n", 1 },
			{ "What You Write", "water(w)", "How water looks. Without it, the water of the engine under your light", "vec3 water(Water w) {\n\treturn StandardWater(w);\n}\n", 1 },
			{ "What You Write", "smoke(s)", "Smoke, fire and particles (Vulkan): their colour and how solid they are", "vec4 smoke(Smoke s) {\n\treturn vec4(s.Color, s.Opacity);\n}\n", 1 },
			{ "What You Write", "surface(m)", "What each point of a material is like", "void surface(inout Material m) {\n\tm.Color = vec3(0.8, 0.3, 0.2);\n}\n", 4 },
			{ "What You Write", "post(uv)", "The colour of the image at uv (0..1)", "vec3 post(vec2 uv) {\n\treturn SceneColor(uv);\n}\n", 2 },
			{ "Values For The Inspector", "Number", "With its range, its default and its help after //", "uniform float Amount : range(0, 1) = 0.5;  // what it does\n", 7 },
			{ "Values For The Inspector", "Colour", "Shown as a colour", "uniform vec3 Tint : color = vec3(1.0, 0.8, 0.6);\n", 7 },
			{ "Values For The Inspector", "Switch", "Shown as a box to tick", "uniform bool Enabled = true;\n", 7 },
			{ "Values For The Inspector", "Whole Number", "", "uniform int Count : range(1, 8) = 3;\n", 7 },
			{ "Values For The Inspector", "Texture", "An image: texture(Image, uv). Without \": color\" for data", "uniform sampler2D Image : color;\n", 7 },
			{ "Material m", "m.UV", "Where it is in its image", "m.UV", 4 },
			{ "Material m", "m.Position", "Where it is in the world", "m.Position", 4 },
			{ "Material m", "m.LocalPosition", "Where it is in the mesh: it moves with it", "m.LocalPosition", 4 },
			{ "Material m", "m.View", "Towards the camera", "m.View", 4 },
			{ "Material m", "m.Color", "To write: of its matter", "m.Color = ", 4 },
			{ "Material m", "m.Normal", "To write: which way it faces. Comes with that of the mesh", "m.Normal = ", 4 },
			{ "Material m", "m.Emission", "To write: light it gives off", "m.Emission = ", 4 },
			{ "Material m", "m.Metallic", "To write: 0..1", "m.Metallic = ", 4 },
			{ "Material m", "m.Roughness", "To write: 0 = mirror, 1 = matte", "m.Roughness = ", 4 },
			{ "Material m", "m.Alpha", "To write: 0 = there is nothing", "m.Alpha = ", 4 },
			{ "Material m", "m.Occlusion", "To write: 0 = in a crease", "m.Occlusion = ", 4 },
			{ "Surface s", "s.Position", "Where it is in the world", "s.Position", 1 },
			{ "Surface s", "s.Normal", "Which way it faces", "s.Normal", 1 },
			{ "Surface s", "s.View", "Towards the camera", "s.View", 1 },
			{ "Surface s", "s.Color", "Of its material", "s.Color", 1 },
			{ "Surface s", "s.Specular", "What it reflects seen from the front", "s.Specular", 1 },
			{ "Surface s", "s.Metallic", "0..1", "s.Metallic", 1 },
			{ "Surface s", "s.Roughness", "0 = mirror, 1 = matte", "s.Roughness", 1 },
			{ "Surface s", "s.Occlusion", "1 = open, 0 = in a crease", "s.Occlusion", 1 },
			{ "Surface s", "s.Pixel", "Of the image: for Lines and Dots", "s.Pixel", 1 },
			{ "LightRay l", "l.Direction", "Towards the light", "l.Direction", 1 },
			{ "LightRay l", "l.Color", "What a white surface that faces it gives back", "l.Color", 1 },
			{ "LightRay l", "l.Shadow", "0 = in the shadow, 1 = lit", "l.Shadow", 1 },
			{ "LightRay l", "l.Type", "SUN, POINT, SPOT or AREA", "l.Type == SUN", 1 },
			{ "LightRay l", "StandardLight(s, l)", "The light of the engine, to change or to add to", "StandardLight(s, l)", 1 },
			{ "Water w", "w.Position", "Where it is in the world", "w.Position", 1 },
			{ "Water w", "w.Normal", "Which way it faces, with its small waves", "w.Normal", 1 },
			{ "Water w", "w.Up", "And without them", "w.Up", 1 },
			{ "Water w", "w.View", "Towards the camera", "w.View", 1 },
			{ "Water w", "w.Color", "Of what floats in it", "w.Color", 1 },
			{ "Water w", "w.Lit", "What a white surface there gives back, with every light", "w.Lit", 1 },
			{ "Water w", "w.Behind", "What is seen through it", "w.Behind", 1 },
			{ "Water w", "w.Through", "How much of that gets here: 1 = clear or thin, 0 = deep", "w.Through", 1 },
			{ "Water w", "w.Reflected", "What it mirrors", "w.Reflected", 1 },
			{ "Water w", "w.Fresnel", "How much of a mirror it is seen from here", "w.Fresnel", 1 },
			{ "Water w", "w.Foam", "0 = none, 1 = nothing but foam", "w.Foam", 1 },
			{ "Water w", "w.FoamColor", "Its colour", "w.FoamColor", 1 },
			{ "Water w", "w.Depth", "Metres to the bottom", "w.Depth", 1 },
			{ "Water w", "w.At", "Metres across and along it", "w.At", 1 },
			{ "Water w", "w.Flow", "Metres per second across and along", "w.Flow", 1 },
			{ "Water w", "w.Pixel", "Of the image: for Lines and Dots", "w.Pixel", 1 },
			{ "Water w", "StandardWater(w)", "How the engine puts it together, to change or to add to", "StandardWater(w)", 1 },
			{ "Smoke s (of smoke)", "s.Position", "Where it is in the world", "s.Position", 1 },
			{ "Smoke s (of smoke)", "s.View", "Towards the camera", "s.View", 1 },
			{ "Smoke s (of smoke)", "s.Color", "Lit", "s.Color", 1 },
			{ "Smoke s (of smoke)", "s.Opacity", "0 = nothing, 1 = solid", "s.Opacity", 1 },
			{ "Smoke s (of smoke)", "s.Fire", "How much of it is light of its own: 1 = a flame, a spark", "s.Fire", 1 },
			{ "Smoke s (of smoke)", "s.Pixel", "Of the image: for Lines and Dots", "s.Pixel", 1 },
			{ "The Image", "SceneColor(uv)", "Its colour, before this effect", "SceneColor(uv)", 2 },
			{ "The Image", "SceneDepth(uv)", "Metres in front of the camera", "SceneDepth(uv)", 2 },
			{ "The Image", "SceneNormal(uv)", "Which way the surface faces", "SceneNormal(uv)", 2 },
			{ "The Image", "ScenePosition(uv)", "Where what is seen is in the world", "ScenePosition(uv)", 2 },
			{ "The Image", "Edge(uv, width)", "1 on the edge of things; width in pixels", "Edge(uv, 2.0)", 2 },
			{ "The Image", "IsSky(uv)", "Nothing but sky there", "IsSky(uv)", 2 },
			{ "Always There", "Time", "Seconds", "Time", 7 },
			{ "Always There", "Resolution", "Of the image, in pixels", "Resolution", 3 },
			{ "Always There", "PixelSize", "Of one pixel, in uv", "PixelSize", 3 },
			{ "Always There", "CameraPosition", "In the world", "CameraPosition", 7 },
			{ "Always There", "ViewProjection", "From the world to the image", "ViewProjection", 3 },
			{ "Tools", "Steps(x, count, soft)", "0..1 in flat tones", "Steps(x, 3.0, 0.05)", 7 },
			{ "Tools", "Lines(pixel, degrees, spacing, ink)", "Parallel lines: 1 on the ink", "Lines(s.Pixel, 45.0, 8.0, 0.3)", 1 },
			{ "Tools", "Lines(pixel, degrees, spacing, ink)", "Parallel lines: 1 on the ink", "Lines(uv * Resolution, 45.0, 8.0, 0.3)", 2 },
			{ "Tools", "Dots(pixel, degrees, spacing, ink)", "Printed dots: 1 on the ink", "Dots(s.Pixel, 30.0, 8.0, 0.3)", 1 },
			{ "Tools", "Dots(pixel, degrees, spacing, ink)", "Printed dots: 1 on the ink", "Dots(uv * Resolution, 30.0, 8.0, 0.3)", 2 },
			{ "Tools", "Luminance(color)", "How bright a colour is seen", "Luminance(color)", 7 },
			{ "Tools", "ToHsv(color)", "Hue, saturation and value, 0..1", "ToHsv(color)", 7 },
			{ "Tools", "FromHsv(hsv)", "And back", "FromHsv(hsv)", 7 },
			{ "Tools", "Noise(p)", "Smooth, 0..1", "Noise(p)", 7 },
			{ "Tools", "Fbm(p)", "Noise with detail, 0..1", "Fbm(p)", 7 },
			{ "Tools", "Random(p)", "The same for the same place, 0..1", "Random(p)", 7 },
			{ "Tools", "Rotate(p, degrees)", "", "Rotate(p, 45.0)", 7 },
		};

		constexpr const char* kKeywords[] = { "shader", "lighting", "post", "surface", "hdr", "uniform", "const", "in", "out", "inout", "struct", "range", "color", "true", "false" };
		constexpr const char* kFlow[] = { "if", "else", "for", "while", "do", "return", "break", "continue", "discard", "switch", "case", "default" };
		constexpr const char* kTypes[] = { "void", "float", "int", "uint", "bool", "vec2", "vec3", "vec4", "ivec2", "ivec3", "ivec4", "uvec2", "uvec3", "uvec4", "mat2", "mat3", "mat4", "sampler2D", "Surface", "LightRay", "Water", "Smoke", "Material" };
		constexpr const char* kFunctions[] = { "light", "ambient", "finish", "water", "smoke", "abs", "sign", "floor", "ceil", "round", "fract", "mod", "min", "max", "clamp", "mix", "step", "smoothstep", "length", "distance", "dot", "cross", "normalize",
			"reflect", "refract", "pow", "exp", "log", "exp2", "log2", "sqrt", "sin", "cos", "tan", "asin", "acos", "atan", "radians", "degrees", "texture", "textureLod", "textureSize", "dFdx", "dFdy", "fwidth" };
		constexpr const char* kConstants[] = { "SUN", "POINT", "SPOT", "AREA", "PI", "Time", "Resolution", "PixelSize", "CameraPosition", "ViewProjection" };

		template<size_t N>
		std::string Any(const char* const (&words)[N], const std::set<std::string>& more = {}) {
			std::string all;
			for (const char* w : words) all += (all.empty() ? "" : "|") + std::string(w);
			for (const std::string& w : more) all += "|" + w;
			return all;
		}

		// The functions of the engine that the table names
		std::set<std::string> Functions() {
			std::set<std::string> names;
			for (const Help& h : kHelp) {
				const std::string text = h.Text;
				const size_t open = text.find('(');
				if (open != std::string::npos && std::isupper(static_cast<unsigned char>(text[0]))) names.insert(text.substr(0, open));
			}
			return names;
		}

		std::string Rule(const char* scope, const std::string& match) { return std::string("    { \"name\": \"") + scope + "\", \"match\": \"" + match + "\" }"; }
	}

	std::string Text() {
		std::string text =
			"// What a shader of Lunex (.lushader) can use. Made by the editor: it is written again, changes here are lost\n"
			"//\n"
			"// The first line says what it is for:\n"
			"//   shader lighting;   how the light looks on everything (Render Style)\n"
			"//   shader post;       an effect over the finished image (Render Style)\n"
			"//   shader surface;    a material (the Shader File node, or Make Material on the file)\n"
			"//\n"
			"// Save the file and the editor shows it at once. What is wrong is told in its Console, and by Build here\n"
			"// (Ctrl+Shift+B) in the Error List.\n";
		const char* group = nullptr;
		std::set<std::string> told;
		for (const Help& h : kHelp) {
			if (!told.insert(std::string(h.Group) + h.Text).second) continue;
			if (!group || std::string_view(group) != h.Group) { group = h.Group; text += std::string("\n// ---- ") + group + " ----\n"; }
			std::string where;
			if (h.Kinds != 7) { if (h.Kinds & 1) where += "lighting "; if (h.Kinds & 2) where += "post "; if (h.Kinds & 4) where += "surface "; where = "  [" + where.substr(0, where.size() - 1) + "]"; }
			const std::string write = h.Write;
			if (write.find('\n') != std::string::npos) {
				text += "\n// " + std::string(h.Text) + (*h.About ? ": " + std::string(h.About) : "") + where + "\n" + write;
				continue;
			}
			std::string name = h.Text;
			if (name.size() < 38) name.resize(38, ' ');
			text += name + " // " + h.About + where + "\n";
		}
		return text;
	}

	std::string Grammar() {
		std::string text = "{\n  \"name\": \"Lunex Shader\",\n  \"scopeName\": \"source.lushader\",\n  \"fileTypes\": [ \"lushader\" ],\n  \"patterns\": [\n";
		const std::string rules[] = {
			Rule("comment.line.double-slash.lushader", "//.*$"),
			"    { \"name\": \"comment.block.lushader\", \"begin\": \"/\\\\*\", \"end\": \"\\\\*/\" }",
			Rule("meta.preprocessor.lushader", "^\\\\s*#.*$"),
			Rule("constant.numeric.lushader", "\\\\b(0[xX][0-9a-fA-F]+|[0-9]+\\\\.?[0-9]*([eE][-+]?[0-9]+)?)[fFuU]?\\\\b"),
			Rule("keyword.control.lushader", "\\\\b(" + Any(kFlow) + ")\\\\b"),
			Rule("storage.type.lushader", "\\\\b(" + Any(kTypes) + ")\\\\b"),
			Rule("keyword.other.lushader", "\\\\b(" + Any(kKeywords) + ")\\\\b"),
			Rule("support.function.lushader", "\\\\b(" + Any(kFunctions, Functions()) + ")(?=\\\\s*\\\\()"),
			Rule("support.constant.lushader", "\\\\b(" + Any(kConstants) + ")\\\\b"),
			Rule("entity.name.function.lushader", "\\\\b[A-Za-z_][A-Za-z0-9_]*(?=\\\\s*\\\\()"),
		};
		for (size_t i = 0; i < std::size(rules); i++) text += rules[i] + (i + 1 < std::size(rules) ? ",\n" : "\n");
		return text + "  ]\n}\n";
	}

}
