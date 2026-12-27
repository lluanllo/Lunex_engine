#include "stpch.h"
#include "StyleSource.h"

#include "Renderer/Shaders/GlslCompiler.h"
#include "Renderer/Shaders/ShaderSource.h"

namespace Lunex::StyleSource {

	namespace {
		constexpr const char* kMark = "// @LNX_STYLE@";

		// What the code reads, where each renderer binds it (the Post ones declare theirs)
		std::string Declarations(Api api) {
			if (api == Api::Vulkan) {
				std::string s = "layout(set = 0, binding = 23) uniform LnxStyle { vec4 LnxValues[64]; };\n#define LNX_SMITH V_Smith\n";
				for (int i = 0; i < ShaderCode::kMaxTextures; i++) s += "layout(set = 0, binding = " + std::to_string(24 + i) + ") uniform sampler2D LnxTexture" + std::to_string(i) + ";\n";
				return s;
			}
			std::string s = "layout(std140, binding = 12) uniform LnxStyle { vec4 LnxValues[64]; };\n#define LNX_SMITH V_SmithGGXCorrelated\n";
			for (int i = 0; i < ShaderCode::kMaxTextures; i++) s += "layout(binding = " + std::to_string(20 + i) + ") uniform sampler2D LnxTexture" + std::to_string(i) + ";\n";
			return s;
		}
	}

	bool Insert(std::string& source, const ShaderCode& code, Api api) {
		const size_t at = source.find(kMark);
		if (at == std::string::npos) return false;
		std::string text;
		if (code.Kind == ShaderKind::Lighting) text = Declarations(api) + ShaderSource::Load("shared/style/lighting.glsl") + "\n" + code.Defines();
		if (code.Kind == ShaderKind::Surface) text = ShaderSource::Load("shared/style/surface.glsl") + "\n" + code.SurfaceGlsl(ShaderCode::kPrefix, { "LnxTexture0", "LnxTexture1", "LnxTexture2", "LnxTexture3" });
		else text += code.Glsl();
		text += ShaderSource::Load("shared/style/end.glsl");
		source.replace(at, std::string(kMark).size(), text);
		return true;
	}

	std::vector<ShaderMessage> Compile(const ShaderCode& code) {
		const bool lighting = code.Kind == ShaderKind::Lighting;
		const char* host = lighting ? "vulkan/raster/scene/lighting.frag" : code.Kind == ShaderKind::Post ? "vulkan/raster/style/post.frag" : "shared/style/surface_check.frag";
		std::string source = ShaderSource::Load(host);
		if (!Insert(source, code, Api::Vulkan)) return { { 0, "The shaders of the engine are not there" } };
		// (that shader does not call these two: are they as they should be?)
		if (code.Has("water") || code.Has("smoke")) {
			source += "\nvoid LnxCheck() {\n";
			if (code.Has("water")) source += "	Water w; vec3 a = LNX_STYLE_WATER(w);\n";
			if (code.Has("smoke")) source += "	Smoke s; vec4 b = LNX_STYLE_SMOKE(s);\n";
			source += "}\n";
		}
		std::vector<uint32_t> spirv;
		std::string log;
		if (GlslCompiler::ToSpirv(source, GlslCompiler::Stage::Fragment, std::filesystem::path(host).filename().string().c_str(), {}, spirv, log)) return {};
		std::vector<ShaderMessage> errors = ShaderCode::ReadLog(log);
		// (the engine calls it and it is not what it expects: say what that is)
		constexpr const char* kCalled[][2] = { { "light", "vec3 light(Surface s, LightRay l)" }, { "ambient", "vec3 ambient(Surface s, vec3 around, vec3 reflected)" },
			{ "finish", "vec3 finish(Surface s, vec3 color)" }, { "water", "vec3 water(Water w)" }, { "smoke", "vec4 smoke(Smoke s)" }, { "post", "vec3 post(vec2 uv)" } };
		for (ShaderMessage& e : errors)
			for (const auto& [name, whole] : kCalled)
				if (e.Line == 0 && e.Text.find("'" + std::string(name) + "' : no matching") != std::string::npos) e.Text = std::string("It has to be written like this: ") + whole;
		return errors;
	}

}
