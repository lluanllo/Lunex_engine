#include "stpch.h"
#include "StylePass.h"

#include "Renderer/FrameBuffer.h"
#include "Renderer/Shader.h"
#include "Renderer/Shaders/ShaderSource.h"
#include "Renderer/Style/StyleSource.h"
#include "Renderer/Texture.h"

#include <glad/glad.h>

namespace Lunex::StylePass {

	namespace {
		constexpr GLuint kValues = 12, kTextures = 20;   // bindings of StyleSource and opengl/style/post.glsl

		struct State {
			StyleFrame Frame;
			std::unordered_map<uint64_t, Ref<Shader>> Shaders;   // by the code of the user and the file it is in; null: it does not build
			GLuint Buffer = 0, Nearest = 0, White = 0;
			PostTexture Images[2], Copy;
		};
		State& S() { static State& s = *new State(); return s; }   // (leaked: its objects go with the context)

		void BindStage(const StyleStage& stage) {
			State& s = S();
			if (!s.Buffer) {
				glCreateBuffers(1, &s.Buffer);
				glNamedBufferData(s.Buffer, sizeof(StyleStage::Values), nullptr, GL_DYNAMIC_DRAW);
				glCreateTextures(GL_TEXTURE_2D, 1, &s.White);
				glTextureStorage2D(s.White, 1, GL_RGBA8, 1, 1);
				const uint32_t white = 0xFFFFFFFF;
				glTextureSubImage2D(s.White, 0, 0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, &white);
			}
			glNamedBufferData(s.Buffer, sizeof(StyleStage::Values), stage.Values.data(), GL_DYNAMIC_DRAW);
			glBindBufferBase(GL_UNIFORM_BUFFER, kValues, s.Buffer);
			for (int i = 0; i < ShaderCode::kMaxTextures; i++) glBindTextureUnit(kTextures + i, stage.Textures[i] ? stage.Textures[i]->GetRendererID() : s.White);
		}

		// The program of `file` with `code` in it
		const Ref<Shader>& Build(const char* file, const ShaderCode& code) {
			const auto [it, first] = S().Shaders.try_emplace(code.Hash ^ std::hash<std::string_view>{}(file));
			if (!first) return it->second;
			std::string source = ShaderSource::LoadFile(std::string("assets/shaders/") + file);
			if (!StyleSource::Insert(source, code, StyleSource::Api::OpenGL)) return it->second;
			const size_t line = source.find('\n', source.find("#version")) + 1;
			std::string vertex = source, fragment = source;
			vertex.insert(line, "#define VERTEX\n");
			fragment.insert(line, "#define FRAGMENT\n");
			Ref<Shader> shader = Shader::Create(code.Kind == ShaderKind::Lighting ? "StyleLighting" : "StylePost", vertex, fragment);
			if (shader && shader->IsValid()) it->second = shader;
			return it->second;
		}

		void DrawEffect(const PostPassContext& context, const StyleStage& stage, Shader& shader, uint32_t source) {
			State& s = S();
			if (!s.Nearest) {
				glCreateSamplers(1, &s.Nearest);
				glSamplerParameteri(s.Nearest, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
				glSamplerParameteri(s.Nearest, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
				glSamplerParameteri(s.Nearest, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
				glSamplerParameteri(s.Nearest, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
			}
			shader.Bind();
			BindStage(stage);
			glBindTextureUnit(0, source);
			glBindTextureUnit(1, context.Inputs->DepthTex);
			glBindTextureUnit(2, context.Inputs->NormalRoughnessTex);
			glBindSampler(1, s.Nearest);
			glBindSampler(2, s.Nearest);
			glViewport(0, 0, context.Width, context.Height);
			context.DrawFullscreen();
			glBindSampler(1, 0);
			glBindSampler(2, 0);
		}
	}

	void Begin(Scene* scene, const StyleView& view) {
		State& s = S();
		s.Frame = scene ? StyleOf(*scene) : StyleFrame();
		s.Frame.Look(view);
		if (s.Frame.Lighting.Code) BindStage(s.Frame.Lighting);
	}

	const ShaderCode* Lighting() { return S().Frame.Lighting.Code.get(); }

	const Ref<Shader>& LightingShader(const Ref<Shader>& engine) {
		const ShaderCode* code = Lighting();
		if (!code) return engine;
		const Ref<Shader>& mine = Build("opengl/deferred/lighting.glsl", *code);
		return mine ? mine : engine;
	}

	const Ref<Shader>& WaterShader(const Ref<Shader>& engine) {
		const ShaderCode* code = Lighting();
		if (!code) return engine;
		const Ref<Shader>& mine = Build("opengl/forward/water.glsl", *code);
		return mine ? mine : engine;
	}

	uint32_t BeforeToneMapping(const PostPassContext& context, uint32_t scene) {
		State& s = S();
		if (!s.Frame.Has(true)) return scene;
		int next = 0;
		glBindFramebuffer(GL_FRAMEBUFFER, context.Framebuffer);
		glDisable(GL_DEPTH_TEST);
		glDisable(GL_BLEND);
		for (const StyleStage& stage : s.Frame.Effects) {
			if (!stage.Code->Hdr) continue;
			const Ref<Shader>& shader = Build("opengl/style/post.glsl", *stage.Code);
			if (!shader) continue;
			PostTexture& to = s.Images[next];
			to.Ensure(context.ColorFormat, context.Width, context.Height);
			glNamedFramebufferTexture(context.Framebuffer, GL_COLOR_ATTACHMENT0, to.Id, 0);
			DrawEffect(context, stage, *shader, scene);
			scene = to.Id;
			next = 1 - next;
		}
		return scene;
	}

	void AfterToneMapping(const PostPassContext& context, const Framebuffer& target) {
		State& s = S();
		if (!s.Frame.Has(false)) return;
		const GLuint image = target.GetColorAttachmentRendererID(0);
		s.Copy.Ensure(context.ColorFormat, context.Width, context.Height);
		glDisable(GL_BLEND);
		for (const StyleStage& stage : s.Frame.Effects) {
			if (stage.Code->Hdr) continue;
			const Ref<Shader>& shader = Build("opengl/style/post.glsl", *stage.Code);
			if (!shader) continue;
			glCopyImageSubData(image, GL_TEXTURE_2D, 0, 0, 0, 0, s.Copy.Id, GL_TEXTURE_2D, 0, 0, 0, 0, context.Width, context.Height, 1);
			DrawEffect(context, stage, *shader, s.Copy.Id);
		}
	}

	void Shutdown() {
		State& s = S();
		for (PostTexture* t : { &s.Images[0], &s.Images[1], &s.Copy }) t->Release();
		if (s.Buffer) glDeleteBuffers(1, &s.Buffer);
		if (s.White) glDeleteTextures(1, &s.White);
		if (s.Nearest) glDeleteSamplers(1, &s.Nearest);
		s = {};
	}

}
