#pragma once

/**
 * @file MaterialGraphCompiler.h
 * @brief Material node graph -> GLSL, plus the GPU runtime that renders with it.
 *
 * The generated code defines `LnxBSDF lnx_evaluate_graph()` and is injected into the
 * deferred geometry shader and the forward Mesh3D shader (LNX_MATERIAL_GRAPH variant).
 *
 *  - Constants (unlinked socket values, Value/RGB nodes, ramp stops) are read from the
 *    GraphParams UBO (binding 11): u_GraphParams[0].x = time, then one vec4 per param.
 *    Editing a value only refreshes the UBO.
 *  - Structure (nodes, links, operations) determines the code; the GL program is rebuilt
 *    only when the code hash changes.
 *  - Image textures are bound to sampler units 0-7 and 12-15 (the classic material maps
 *    and detail normals are unused by graph materials).
 */

#include "Core/Core.h"
#include "Graph/NodeGraph.h"

#include <glm/glm.hpp>

#include <string>
#include <unordered_map>
#include <vector>

namespace Lunex {

	class Shader;
	class Texture2D;
	class UniformBuffer;

	class ShaderFile;
	namespace MaterialGraph {

		inline constexpr int kMaxGraphParams = 512;      // vec4 slots incl. slot 0 (time)
		inline constexpr int kMaxGraphTextures = 12;
		inline constexpr uint32_t kGraphParamsBinding = 11;

		// Where a parameter's value comes from
		struct ParamRef {
			Graph::ID Node = 0;
			Graph::ID Pin = 0;        // 0 = Node::Value
			int RampStop = -1;        // >= 0: color ramp stop (or curve point when Curve is set)
			bool RampPosition = false;
			std::string Curve;        // curve property key ("Curve R"...): value = (x, y, tangent, 0)
		};

		struct CompiledGraph {
			std::string Code;                                   // GLSL helpers + lnx_evaluate_graph()
			std::string Functions;                              // user functions (Custom GLSL nodes), emitted before the graph
			uint64_t CodeHash = 0;
			std::vector<ParamRef> Params;                       // index i -> u_GraphParams[i + 1]
			std::unordered_map<std::string, int> NamedParams;   // Value/RGB node Name -> param index
			std::vector<std::string> TexturePaths;              // texture i -> sampler slot SlotForTexture(i)
			std::vector<uint8_t> TextureColors;                 // texture i is an sRGB color image (TextureLibrary color)
			std::vector<std::string> Errors;
			std::vector<std::pair<Ref<ShaderFile>, uint32_t>> ShaderFiles;   // of the user, and the version that is in the code
			bool Forward = false;    // rendered after lighting (transparent pass / Shader to RGB), not in the G-Buffer
			bool Blended = false;    // sorted, alpha blended, with screen-space refraction
			// Light that passes through the surface (glass, transmission, transparent BSDF): the object
			// casts a tinted shadow of this color instead of an opaque one. Zero = opaque caster.
			glm::vec3 ShadowTint{ 0.0f };
			bool Emissive = false;   // some closure of the surface may emit light
			// For the path tracer
			bool UsesAlpha = false;        // alpha below 1 somewhere
			bool AlphaByUV = false;        // nothing in the graph depends on where the surface is or who looks: the alpha is the same for the same UV
		bool Straight = false;         // light may go through without refraction (Transparent BSDF, volumes without surface)
		bool Transmissive = false;     // transmission / glass / transparent / volume closures
			bool UsesDerivatives = false;  // bump, true normal, anti-aliased patterns...
			bool UsesTime = false;         // animated
			bool CastsTintedShadow() const { return ShadowTint.x + ShadowTint.y + ShadowTint.z > 0.003f; }
			bool IsValid() const { return Errors.empty() && !Code.empty(); }
			// Code for a fragment stage of the raster renderers: with relief, the graph also runs at the pixels next to
			// this one (shift_begin.glsl). It goes after the LNX_ inputs and lnx_light, and before the main()
			std::string ScreenCode() const;
		};

		CompiledGraph Compile(const Graph::NodeGraph& graph);
		// Light the surface emits, as one color. `exact` is false when it depends on images, masks,
		// groups... and has to be baked instead (see MaterialEmission).
		glm::vec3 EvaluateEmission(const Graph::NodeGraph& graph, const std::unordered_map<std::string, glm::vec4>* overrides, bool& exact);
		// Average linear color of an image file (cached; black when it cannot be read)
		glm::vec3 AverageImageColor(const std::string& path, bool sRGB);
		// Every node of `graph` in one function: `vec4 lnx_preview(int target)`, target = index in `order`
		CompiledGraph CompilePreviews(const Graph::NodeGraph& graph, std::vector<Graph::ID>& order);
		uint32_t SlotForTexture(int index);
		// Seconds on the clock of the graphs (u_GraphParams[0].x, what the Time node reads)
		float GraphTime();
		// Current value of a parameter (socket default, Value/RGB node, ramp stop, curve point)
		glm::vec4 EvaluateParam(const Graph::NodeGraph& graph, const ParamRef& ref);

		// GPU side of a graph material: GL programs (deferred + forward), textures and params
		class GraphRuntime {
		public:
			// (Shadow, PointShadow: only the depth, with the holes that the alpha makes: opengl/shadow/cutout.glsl)
			enum class Mode { Deferred = 0, Forward = 1, ForwardHDR = 2, Shadow = 3, PointShadow = 4 };
			static constexpr int kModes = 5;
			// OpenGL: compiles the program and loads the textures the deferred renderer will ask for, before the
			// material is seen for the first time (once; nothing to do afterwards)
			void Prepare();
			// Re-generate code; keeps the GL programs when the code did not change
			void Update(const Graph::NodeGraph& graph);
			const CompiledGraph& GetCompiled() const { return m_Compiled; }
			// A shader file it uses has changed: it has to be updated
			bool IsStale() const;

			// Binds program + params + textures. Returns the program to draw with, or null
			// (graph invalid / shader failed) so the caller falls back to the classic path.
			Ref<Shader> Bind(bool deferred, const Graph::NodeGraph& graph,
				const std::unordered_map<std::string, glm::vec4>* overrides = nullptr);
			Ref<Shader> Bind(Mode mode, const Graph::NodeGraph& graph,
				const std::unordered_map<std::string, glm::vec4>* overrides = nullptr);
			// Backend-neutral data for one draw: params (slot 0 = time, then one vec4 per param,
			// instance overrides applied) and the image textures (null = missing). Used by the
			// Vulkan renderer, which builds its own pipelines from GetCompiled().Code.
			void GatherData(const Graph::NodeGraph& graph, const std::unordered_map<std::string, glm::vec4>* overrides,
				std::vector<glm::vec4>& outParams, std::vector<Ref<Texture2D>>& outTextures);
			// The images of the graph as they were last loaded (null = missing)
			const std::vector<Ref<Texture2D>>& GetTextures() const { return m_Textures; }
			bool IsForward() const { return m_Compiled.IsValid() && m_Compiled.Forward; }
			bool IsBlended() const { return m_Compiled.IsValid() && m_Compiled.Blended; }
			// Leaves, fences, what dissolves: its shadow has to look at the material
			bool HasHoles() const { return m_Compiled.IsValid() && m_Compiled.UsesAlpha && !m_Compiled.Forward; }

			bool HasShaderError() const { return m_ShaderFailed; }

		private:
			Ref<Shader> GetOrCreateShader(Mode mode);
			void RefreshParams(const Graph::NodeGraph& graph);
			void RefreshTextures();

			CompiledGraph m_Compiled;
			Ref<Shader> m_Shaders[kModes];
			bool m_Tried[kModes] = {};
			bool m_ShaderFailed = false, m_Prepared = false;
			std::vector<Ref<Texture2D>> m_Textures;
			std::vector<glm::vec4> m_Params;
			uint64_t m_ParamsVersion = 0;
			uint64_t m_Style = 0;          // of the light in the ForwardHDR program
		};

		// Source of the shader templates (relative to the editor working directory)
		std::string BuildShaderSource(const std::string& templatePath, const std::string& graphCode, const char* stageDefine, const char* extraDefine = nullptr);

	}

} // namespace Lunex
