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
		text += code.Glsl() + ShaderSource::Load("shared/style/end.glsl");
		source.replace(at, std::string(kMark).size(), text);
		return true;
	}

	std::vector<ShaderMessage> Compile(const ShaderCode& code) {
		if (code.Kind == ShaderKind::Surface) return {};
		const bool lighting = code.Kind == ShaderKind::Lighting;
		std::string source = ShaderSource::Load(lighting ? "vulkan/raster/scene/lighting.frag" : "vulkan/raster/style/post.frag");
		if (!Insert(source, code, Api::Vulkan)) return { { 0, "The shaders of the engine are not there" } };
		std::vector<uint32_t> spirv;
		std::string log;
		if (GlslCompiler::ToSpirv(source, GlslCompiler::Stage::Fragment, lighting ? "lighting.frag" : "post.frag", {}, spirv, log)) return {};
		return ShaderCode::ReadLog(log);
	}

}
