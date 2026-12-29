#include "stpch.h"
#include "MaterialGraphCompiler.h"
#include "Renderer/Style/ShaderFiles.h"
#include "Renderer/PostProcess/StylePass.h"
#include "Renderer/Style/StyleSource.h"
#include "Renderer/Sky/DaySky.h"
#include "Renderer/Shaders/ShaderSource.h"
#include "Renderer/Textures/TextureDiskCache.h"
#include "Renderer/Textures/TextureLibrary.h"

#include "MaterialGraph.h"
#include "MaterialExpressionNodes.h"
#include "NodeTypes/WorldNodeTypes.h"
#include "Codegen/GlslGenerator.h"
#include "Renderer/Shader.h"
#include "Renderer/Texture.h"
#include "Renderer/UniformBuffer.h"
#include "Log/Log.h"
#include "Nature/Scan.h"
#include "Project/Project.h"

#include <stb_image.h>

#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

namespace Lunex::MaterialGraph {

	using namespace Graph;

	// The GLSL of the nodes: Codegen/GlslGenerator (walk of the graph) and Codegen/Nodes (one emitter per node type)
	using Codegen::GlslGenerator;
	using Codegen::T;

	namespace {

		uint64_t HashString(const std::string& s) {
			uint64_t h = 14695981039346656037ull;
			for (unsigned char c : s) { h ^= c; h *= 1099511628211ull; }
			return h;
		}
	}

	namespace {
		// Color of the light a surface lets through, from the shader closures feeding the output
		// (uniform approximation: linked colors count as white). Used for tinted shadows.
		glm::vec3 ShadowTintOf(const NodeGraph& graph, ID inputPin, int depth = 0) {
			if (depth > 16) return glm::vec3(0.0f);
			const Link* link = graph.GetLinkInto(inputPin);
			if (!link) return glm::vec3(0.0f);
			const Node* n = graph.FindPinOwner(link->FromPin);
			if (!n) return glm::vec3(0.0f);
			if (n->IsReroute()) return n->Inputs.empty() ? glm::vec3(0.0f) : ShadowTintOf(graph, n->Inputs[0].PinID, depth + 1);
			auto color = [&](const char* name) {
				const Pin* p = n->FindInput(name);
				if (!p) return glm::vec3(1.0f);
				return graph.GetLinkInto(p->PinID) ? glm::vec3(1.0f) : glm::clamp(glm::vec3(p->DefaultValue), glm::vec3(0.0f), glm::vec3(1.0f));
			};
			auto value = [&](const char* name, float fallback) {
				const Pin* p = n->FindInput(name);
				if (!p) return fallback;
				return graph.GetLinkInto(p->PinID) ? 0.5f : std::clamp(p->DefaultValue.x, 0.0f, 1.0f);
			};
			const std::string& t = n->TypeName;
			if (t == GlassBSDF || t == RefractionBSDF) return color("Color") * 0.92f;   // ~8% reflected at the surfaces
			if (t == TransparentBSDF) return color("Color");
			if (t == PrincipledBSDF) {
				const float transmission = value("Transmission Weight", 0.0f) * (1.0f - value("Metallic", 0.0f));
				const float alpha = value("Alpha", 1.0f);
				return color("Base Color") * transmission * 0.92f * alpha + glm::vec3(1.0f - alpha);
			}
			if (t == MixShader) {
				const Pin* a = n->Inputs.size() > 1 ? &n->Inputs[1] : nullptr;
				const Pin* b = n->Inputs.size() > 2 ? &n->Inputs[2] : nullptr;
				const float f = value("Fac", 0.5f);
				return glm::mix(a ? ShadowTintOf(graph, a->PinID, depth + 1) : glm::vec3(0.0f), b ? ShadowTintOf(graph, b->PinID, depth + 1) : glm::vec3(0.0f), f);
			}
			if (t == AddShader) {
				glm::vec3 sum(0.0f);
				for (const auto& p : n->Inputs) sum += ShadowTintOf(graph, p.PinID, depth + 1);
				return glm::min(sum, glm::vec3(1.0f));
			}
			return glm::vec3(0.0f);
		}
	}

	glm::vec3 AverageImageColor(const std::string& path, bool sRGB) {
		static std::unordered_map<std::string, glm::vec3> s_Cache;
		const std::string file = Project::ResolveAssetPath(path).string();
		const std::string key = file + (sRGB ? "|s" : "|l");
		auto it = s_Cache.find(key);
		if (it != s_Cache.end()) return it->second;
		glm::vec3 average(0.0f);
		int w = 0, h = 0, c = 0;
		if (stbi_is_hdr(file.c_str())) {
			// Linear light, above 1 too
			if (float* data = stbi_loadf(file.c_str(), &w, &h, &c, 4)) {
				const int sx = std::max(1, w / 64), sy = std::max(1, h / 64);
				int count = 0;
				for (int y = 0; y < h; y += sy)
					for (int x = 0; x < w; x += sx) {
						const float* p = data + (static_cast<size_t>(y) * w + x) * 4;
						average += glm::vec3(p[0], p[1], p[2]);
						count++;
					}
				if (count > 0) average /= static_cast<float>(count);
				stbi_image_free(data);
			}
			return s_Cache[key] = average;
		}
		// Up to ~64x64 samples are enough for an average
		const auto sample = [&](const uint8_t* data, int channels) {
			const int sx = std::max(1, w / 64), sy = std::max(1, h / 64);
			int count = 0;
			for (int y = 0; y < h; y += sy)
				for (int x = 0; x < w; x += sx) {
					const uint8_t* p = data + (static_cast<size_t>(y) * w + x) * channels;
					const glm::vec3 v = (channels < 3 ? glm::vec3(p[0]) : glm::vec3(p[0], p[1], p[2])) / 255.0f;
					average += sRGB ? glm::pow(v, glm::vec3(2.2f)) : v;
					count++;
				}
			if (count > 0) average /= static_cast<float>(count);
		};
		if (TextureDiskCache::IsStandIn(file)) {   // an exported game: only the prepared texture is there
			const Texture2D::DecodedImage image = Texture2D::DecodeFromFile(file);
			w = static_cast<int>(image.Width);
			h = static_cast<int>(image.Height);
			if (image.IsValid() && !image.HighDynamicRange) sample(image.Pixels.data(), static_cast<int>(image.Channels));
		}
		else if (stbi_uc* data = stbi_load(file.c_str(), &w, &h, &c, 4)) {
			sample(data, 4);
			stbi_image_free(data);
		}

		return s_Cache[key] = average;
	}

	namespace {
		using Overrides = std::unordered_map<std::string, glm::vec4>;

		// Set when the value being evaluated is not a constant (EvaluateEmission)
		thread_local bool t_Varies = false;

		// Value of a socket as a constant: follows Value / RGB / Blackbody / Math nodes.
		// Anything else counts as `fallback`.
		glm::vec4 ConstantOf(const NodeGraph& graph, const Pin& pin, const Overrides* overrides, const glm::vec4& fallback, int depth = 0) {
			const Link* link = graph.GetLinkInto(pin.PinID);
			if (!link) return pin.DefaultValue;
			if (depth > 16) { t_Varies = true; return fallback; }
			const Node* n = graph.FindPinOwner(link->FromPin);
			if (!n) return fallback;
			if (n->IsReroute()) return n->Inputs.empty() ? fallback : ConstantOf(graph, n->Inputs[0], overrides, fallback, depth + 1);
			const std::string& t = n->TypeName;
			if (t == ValueNode || t == RGBNode || t == ColorNode || t == FloatNode || t == WorldNodes::RGB) {
				auto name = n->Properties.find("Name");
				if (overrides && name != n->Properties.end() && !name->second.empty()) {
					auto o = overrides->find(name->second);
					if (o != overrides->end()) return o->second;
				}
				return n->Value;
			}
			if (t == WorldNodes::EnvironmentTexture) {
				auto path = n->Properties.find(WorldNodes::ImageProperty);
				if (path == n->Properties.end() || path->second.empty()) return glm::vec4(0.0f);
				t_Varies = true;
				const Pin* tint = n->FindInput("Tint");
				const glm::vec4 tintValue = tint ? ConstantOf(graph, *tint, overrides, glm::vec4(1.0f), depth + 1) : glm::vec4(1.0f);
				return glm::vec4(AverageImageColor(path->second, !stbi_is_hdr(Project::ResolveAssetPath(path->second).string().c_str())) * glm::vec3(tintValue), 1.0f);
			}
			if (t == WorldNodes::DaySky) {
				t_Varies = true;
				const Pin* sun = n->FindInput(WorldNodes::SunInput);
				const Pin* night = n->FindInput("Night Light");
				DaySkySettings sky;
				DaySkyState state;
				if (sun) { state.Sun = glm::normalize(glm::vec3(sun->DefaultValue) + glm::vec3(0.0f, 1e-6f, 0.0f)); sky.SunIntensity = sun->DefaultValue.w; }
				if (night) sky.NightLight = night->DefaultValue.x;
				return glm::vec4(DaySky::Average(sky, state), 1.0f);
			}
			if (t == ImageTexture || t == TextureNode) {
				auto path = n->Properties.find("Path");
				if (path == n->Properties.end() || path->second.empty()) return glm::vec4(0.0f);
				t_Varies = true;
				auto space = n->Properties.find("Color Space");
				return glm::vec4(AverageImageColor(path->second, space == n->Properties.end() || space->second != "Non-Color"), 1.0f);
			}
			if (t == NatureScanNode) {   // what it looks like on the whole
				const auto folder = n->Properties.find("Scan");
				const auto scan = folder == n->Properties.end() ? nullptr : Nature::OpenScan(folder->second, Project::ResolveAssetPath(folder->second));
				if (!scan) return fallback;
				t_Varies = true;
				const Pin* color = n->FindInput("Color");
				const Pin* tint = n->FindInput("Tint");
				const float much = tint ? glm::clamp(ConstantOf(graph, *tint, overrides, glm::vec4(0.0f), depth + 1).x, 0.0f, 1.0f) : 0.0f;
				return glm::vec4(glm::mix(scan->Mean, color ? glm::vec3(ConstantOf(graph, *color, overrides, glm::vec4(scan->Mean, 1.0f), depth + 1)) : scan->Mean, much), 1.0f);
			}
			if (t == BlackbodyNode) {
				const Pin* k = n->FindInput("Temperature");
				const float temp = std::clamp(k ? ConstantOf(graph, *k, overrides, glm::vec4(6500.0f), depth + 1).x : 6500.0f, 800.0f, 12000.0f) / 100.0f;
				glm::vec3 c;
				c.r = temp <= 66.0f ? 1.0f : std::clamp(1.29293618606f * std::pow(temp - 60.0f, -0.1332047592f), 0.0f, 1.0f);
				c.g = temp <= 66.0f ? std::clamp(0.39008157876f * std::log(temp) - 0.63184144378f, 0.0f, 1.0f) : std::clamp(1.12989086089f * std::pow(temp - 60.0f, -0.0755148492f), 0.0f, 1.0f);
				c.b = temp >= 66.0f ? 1.0f : (temp <= 19.0f ? 0.0f : std::clamp(0.54320678911f * std::log(temp - 10.0f) - 1.19625408914f, 0.0f, 1.0f));
				return glm::vec4(glm::pow(c, glm::vec3(2.2f)), 1.0f);
			}
			if (t == MathNode && n->Inputs.size() >= 2) {
				auto op = n->Properties.find("Operation");
				const float a = ConstantOf(graph, n->Inputs[0], overrides, fallback, depth + 1).x;
				const float b = ConstantOf(graph, n->Inputs[1], overrides, fallback, depth + 1).x;
				if (op == n->Properties.end() || op->second == "Add") return glm::vec4(a + b);
				if (op->second == "Multiply") return glm::vec4(a * b);
				if (op->second == "Subtract") return glm::vec4(a - b);
				if (op->second == "Divide") return glm::vec4(b != 0.0f ? a / b : 0.0f);
			}
			t_Varies = true;
			return fallback;
		}

		glm::vec3 EmissionOf(const NodeGraph& graph, ID inputPin, const Overrides* overrides, int depth = 0) {
			if (depth > 16) return glm::vec3(0.0f);
			const Link* link = graph.GetLinkInto(inputPin);
			if (!link) return glm::vec3(0.0f);
			const Node* n = graph.FindPinOwner(link->FromPin);
			if (!n) return glm::vec3(0.0f);
			if (n->IsReroute()) return n->Inputs.empty() ? glm::vec3(0.0f) : EmissionOf(graph, n->Inputs[0].PinID, overrides, depth + 1);
			auto constant = [&](const char* name, const glm::vec4& fallback) {
				const Pin* p = n->FindInput(name);
				if (p && overrides && n->TypeName == PrincipledBSDF && !graph.GetLinkInto(p->PinID)) {
					auto o = overrides->find(name);
					if (o != overrides->end()) return o->second;
				}
				return p ? ConstantOf(graph, *p, overrides, fallback) : fallback;
			};
			const std::string& t = n->TypeName;
			// Color * strength; a zero on either side is an exact zero whatever the other one does
			auto product = [&](const char* color, const char* strength) {
				const bool before = t_Varies;
				t_Varies = false;
				const glm::vec3 c = glm::vec3(constant(color, glm::vec4(0.5f)));
				const bool colorVaries = t_Varies;
				t_Varies = false;
				const float s = std::max(constant(strength, glm::vec4(1.0f)).x, 0.0f);
				const bool strengthVaries = t_Varies;
				const bool zero = (!colorVaries && c.x + c.y + c.z <= 0.0f) || (!strengthVaries && s <= 0.0f);
				t_Varies = before || (!zero && (colorVaries || strengthVaries));
				return zero ? glm::vec3(0.0f) : c * s;
			};
			if (t == EmissionShader || t == WorldNodes::Background) return product("Color", "Strength");
			if (t == PrincipledBSDF) return product("Emission Color", "Emission Strength");
			if (t == MixShader) {
				const float f = std::clamp(constant("Fac", glm::vec4(0.5f)).x, 0.0f, 1.0f);
				const glm::vec3 a = n->Inputs.size() > 1 ? EmissionOf(graph, n->Inputs[1].PinID, overrides, depth + 1) : glm::vec3(0.0f);
				const glm::vec3 b = n->Inputs.size() > 2 ? EmissionOf(graph, n->Inputs[2].PinID, overrides, depth + 1) : glm::vec3(0.0f);
				return glm::mix(a, b, f);
			}
			if (t == AddShader) {
				glm::vec3 sum(0.0f);
				for (const auto& p : n->Inputs) sum += EmissionOf(graph, p.PinID, overrides, depth + 1);
				return sum;
			}
			if (t == OutputNode) return product("Emission", "Emission Strength");
			if (t == SpecularBSDF) return glm::vec3(constant("Emissive Color", glm::vec4(0.5f)));
			if (n->IsGroup()) t_Varies = true;
			return glm::vec3(0.0f);
		}

		// Any emission closure in the graph or its groups
		bool HasEmission(const NodeGraph& graph, int depth = 0) {
			for (const auto& n : graph.GetNodes()) {
				if (n.TypeName == EmissionShader) return true;
				if (n.TypeName == SpecularBSDF) {
					const Pin* c = n.FindInput("Emissive Color");
					if (c && (graph.GetLinkInto(c->PinID) || c->DefaultValue.x + c->DefaultValue.y + c->DefaultValue.z > 0.0f)) return true;
				}
				if (n.IsGroup() && n.Subgraph && depth < 16 && HasEmission(*n.Subgraph, depth + 1)) return true;
				const char* strengthName = n.TypeName == PrincipledBSDF || n.TypeName == OutputNode ? "Emission Strength" : nullptr;
				if (!strengthName) continue;
				const Pin* strength = n.FindInput(strengthName);
				if (strength && (graph.GetLinkInto(strength->PinID) || strength->DefaultValue.x > 0.0f)) return true;
			}
			return false;
		}
	}

	glm::vec3 EvaluateEmission(const NodeGraph& graph, const std::unordered_map<std::string, glm::vec4>* overrides, bool& exact) {
		t_Varies = false;
		exact = true;
		if (const Node* o = FindOutput(graph))
			if (const Pin* surface = o->FindInput("Surface")) {
				const glm::vec3 emission = glm::max(EmissionOf(graph, surface->PinID, overrides), glm::vec3(0.0f));
				exact = !t_Varies;
				return emission;
			}
		return glm::vec3(0.0f);
	}

	// Whether lnx_evaluate_graph ends up calling dFdx / dFdy / fwidth, through any library function
	static bool UsesDerivatives(const std::string& code) {
		struct Function { std::string Name; std::string Body; bool Uses = false; };
		std::vector<Function> functions;
		std::istringstream in(code);
		std::string line;
		bool inside = false;
		auto isName = [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; };
		while (std::getline(in, line)) {
			const bool starts = !line.empty() && (std::isalpha(static_cast<unsigned char>(line[0])) || line[0] == '_');
			const size_t open = line.find('('), brace = line.find('{');
			if (starts && open != std::string::npos && brace != std::string::npos) {
				size_t end = open;
				while (end > 0 && line[end - 1] == ' ') end--;
				size_t begin = end;
				while (begin > 0 && isName(line[begin - 1])) begin--;
				functions.push_back({ line.substr(begin, end - begin), line.substr(brace) });
				inside = true;
			}
			else if (inside) { functions.back().Body += ' '; functions.back().Body += line; }
			if (!line.empty() && line[0] == '}') inside = false;
		}
		auto calls = [&](const std::string& body, const std::string& name) {
			for (size_t p = body.find(name); p != std::string::npos; p = body.find(name, p + 1)) {
				if (p > 0 && isName(body[p - 1])) continue;
				const size_t e = p + name.size();
				if (e < body.size() && isName(body[e])) continue;
				return true;
			}
			return false;
		};
		for (auto& f : functions) f.Uses = calls(f.Body, "dFdx") || calls(f.Body, "dFdy") || calls(f.Body, "fwidth");
		for (bool changed = true; changed;) {
			changed = false;
			for (auto& f : functions) {
				if (f.Uses) continue;
				for (const auto& g : functions) if (g.Uses && calls(f.Body, g.Name)) { f.Uses = changed = true; break; }
			}
		}
		for (const auto& f : functions) if (f.Name == "lnx_evaluate_graph") return f.Uses;
		return true;
	}

	// (apart from the library: the materials without these nodes keep their code, and what was compiled of it)
	static std::string NatureLibrary(const std::string& body) {
		return body.find("lnx_nature_") != std::string::npos ? ShaderSource::Load("material_graph/nature.glsl") : std::string();
	}

	CompiledGraph Compile(const NodeGraph& graph) {
		CompiledGraph out;
		GlslGenerator gen(graph, out);
		const std::string surface = gen.Surface();

		// Render path: sorted transparent pass for transmission / blended alpha, forward for Shader to RGB
		std::string method = "Auto";
		if (const Node* o = FindOutput(graph)) {
			auto it = o->Properties.find("Render Method");
			if (it != o->Properties.end() && !it->second.empty()) method = it->second;
		}
		out.Blended = gen.Transmission || method == "Blended" || (method == "Auto" && gen.PartialAlpha);
		out.Forward = out.Blended || gen.ShaderToRGB;
		if (gen.Transmission) {
			if (const Node* o = FindOutput(graph))
				if (const Pin* surfacePin = o->FindInput("Surface")) {
					// Only a volume: the boundary itself casts nothing
					const bool invisible = !graph.GetLinkInto(surfacePin->PinID);
					out.ShadowTint = invisible ? glm::vec3(1.0f) : ShadowTintOf(graph, surfacePin->PinID);
				}
		}

		// Any emission closure in the graph (its strength may be changed per instance)
		out.Emissive |= HasEmission(graph);   // (a shader file says it while it is generated)
		out.UsesAlpha = gen.PartialAlpha || gen.CutAlpha;
		out.Transmissive = gen.Transmission;
		out.Straight = gen.Body().find(".Refract = 0.0") != std::string::npos || !out.Functions.empty();
		out.UsesTime = gen.Body().find("u_GraphParams[0]") != std::string::npos;

		{
			const std::string& body = gen.Body();
			auto count = [&](const std::string& what) { int n = 0; for (size_t p = body.find(what); p != std::string::npos; p = body.find(what, p + 1)) n++; return n; };
			out.AlphaByUV = out.UsesAlpha && count("LNX_NORMAL") == count(".Normal = normalize(LNX_NORMAL)");
			for (const char* other : { "LNX_POS", "LNX_OBJPOS", "LNX_VIEW", "LNX_CAMERA", "LNX_MODEL", "LNX_OBJECT_ID", "lnx_light_path", "gl_FragCoord", "gl_FrontFacing", "lnx_view_dir", "lnx_fresnel", "lnx_layer_weight", "lnx_ao", "lnx_bevel", "lnx_raycast", "lnx_light", "u_GraphParams[0]" })
				if (count(other) > 0) out.AlphaByUV = false;
			if (!out.Functions.empty()) out.AlphaByUV = false;   // (the code of the user may look at anything)
		}

		std::string code;
		code.reserve(32 * 1024);
		code += ShaderSource::Load("material_graph/library.glsl");
		code += GetExpressionLibrary();
		code += NatureLibrary(gen.Body());
		code += out.Functions;
		code += "\nLnxBSDF lnx_evaluate_graph() {\n";
		code += gen.Body();
		code += "\treturn " + surface + ";\n}\n";
		out.Code = std::move(code);
		out.CodeHash = HashString(out.Code);
		out.UsesDerivatives = UsesDerivatives(out.Code);
		return out;
	}

	std::string CompiledGraph::ScreenCode() const {
		return UsesDerivatives ? ShaderSource::Load("material_graph/shift_begin.glsl") + Code + ShaderSource::Load("material_graph/shift_end.glsl") : Code;
	}

	CompiledGraph CompilePreviews(const NodeGraph& graph, std::vector<ID>& order) {
		CompiledGraph out;
		GlslGenerator gen(graph, out);
		order.clear();
		std::string select;
		for (const auto& n : graph.GetNodes()) {
			if (n.Outputs.empty() || n.IsReroute() || n.TypeName == MaterialOutput || n.TypeName == OutputNode || n.TypeName == GroupOutputType) continue;
			const std::string expr = gen.PreviewExpr(n);
			select += "\tif (target == " + std::to_string(order.size()) + ") return " + expr + ";\n";
			order.push_back(n.NodeID);
		}
		std::string code;
		code.reserve(32 * 1024);
		code += ShaderSource::Load("material_graph/library.glsl");
		code += GetExpressionLibrary();
		code += NatureLibrary(gen.Body());
		code += out.Functions;
		code += "\nvec4 lnx_preview(int target) {\n";
		code += gen.Body();
		code += select;
		code += "\treturn vec4(0.0, 0.0, 0.0, 1.0);\n}\n";
		out.Code = std::move(code);
		out.CodeHash = HashString(out.Code);
		return out;
	}

	glm::vec4 EvaluateParam(const NodeGraph& graph, const ParamRef& ref) {
		const Node* node = graph.FindNodeDeep(ref.Node);
		if (!node) return glm::vec4(0.0f);
		if (!ref.Curve.empty()) {
			auto it = node->Properties.find(ref.Curve);
			const auto points = ParseCurve(it != node->Properties.end() ? it->second : "");
			const auto tangents = CurveTangents(points);
			if (ref.RampStop >= 0 && ref.RampStop < static_cast<int>(points.size()))
				return glm::vec4(points[ref.RampStop].X, points[ref.RampStop].Y, tangents[ref.RampStop], 0.0f);
			return glm::vec4(0.0f);
		}
		if (ref.RampStop >= 0) {
			auto it = node->Properties.find("Stops");
			const auto stops = ParseRamp(it != node->Properties.end() ? it->second : "");
			if (ref.RampStop < static_cast<int>(stops.size()))
				return ref.RampPosition ? glm::vec4(stops[ref.RampStop].Position) : stops[ref.RampStop].Color;
			return glm::vec4(0.0f);
		}
		if (ref.Pin == 0) return node->Value;
		if (const Pin* pin = graph.FindPinDeep(ref.Pin)) return pin->DefaultValue;
		return glm::vec4(0.0f);
	}

	uint32_t SlotForTexture(int index) {
		return index < 8 ? static_cast<uint32_t>(index) : static_cast<uint32_t>(12 + (index - 8));
	}

	// ============================================================================
	// SHADER SOURCE
	// ============================================================================

	std::string BuildShaderSource(const std::string& templatePath, const std::string& graphCode, const char* stageDefine, const char* extraDefine) {
		std::string src = ShaderSource::LoadFile(templatePath);
		if (src.empty()) {
			LNX_LOG_ERROR("MaterialGraph: shader template not found: {0}", templatePath);
			return {};
		}

		const std::string marker = "// @LNX_GRAPH_CODE@";
		const size_t at = src.find(marker);
		if (at == std::string::npos) {
			LNX_LOG_ERROR("MaterialGraph: template {0} has no graph code marker", templatePath);
			return {};
		}
		src.replace(at, marker.size(), graphCode);

		const size_t version = src.find("#version");
		const size_t eol = version == std::string::npos ? 0 : src.find('\n', version) + 1;
		std::string defines = std::string("#define ") + stageDefine + "\n#define LNX_MATERIAL_GRAPH\n";
		if (extraDefine && *extraDefine) defines += std::string("#define ") + extraDefine + "\n";
		src.insert(eol, defines);
		return src;
	}

	// ============================================================================
	// RUNTIME
	// ============================================================================

	bool GraphRuntime::IsStale() const {
		return std::any_of(m_Compiled.ShaderFiles.begin(), m_Compiled.ShaderFiles.end(), [](const auto& f) { return f.first->Version() != f.second; });
	}

	void GraphRuntime::Update(const NodeGraph& graph) {
		CompiledGraph compiled = Compile(graph);
		if (!compiled.Errors.empty()) {
			for (const auto& e : compiled.Errors) LNX_LOG_WARN("Material graph: {0}", e);
		}
		const bool codeChanged = compiled.CodeHash != m_Compiled.CodeHash;
		const bool texturesChanged = compiled.TexturePaths != m_Compiled.TexturePaths || compiled.TextureColors != m_Compiled.TextureColors;
		m_Compiled = std::move(compiled);
		if (codeChanged) {
			for (int i = 0; i < kModes; i++) { m_Shaders[i].reset(); m_Tried[i] = false; }
			m_ShaderFailed = false;
		}
		if (texturesChanged) m_Textures.clear();
		if (codeChanged || texturesChanged) m_Prepared = false;
		m_ParamsVersion = 0;   // force a params refresh
	}

	Ref<Shader> GraphRuntime::GetOrCreateShader(Mode mode) {
		const int m = static_cast<int>(mode);
		// What lights itself has the light of the user in it (Renderer/Style)
		const ShaderCode* style = mode == Mode::ForwardHDR ? StylePass::Lighting() : nullptr;
		if (mode == Mode::ForwardHDR && m_Style != (style ? style->Hash : 0)) {
			m_Style = style ? style->Hash : 0;
			m_Shaders[m].reset();
			m_Tried[m] = false;
		}
		Ref<Shader>& shader = m_Shaders[m];
		if (shader || m_Tried[m]) return shader;
		m_Tried[m] = true;

		const bool shadow = mode == Mode::Shadow || mode == Mode::PointShadow;
		const char* tmpl = shadow ? "assets/shaders/opengl/shadow/cutout.glsl" : mode == Mode::Deferred ? "assets/shaders/opengl/deferred/geometry.glsl" : "assets/shaders/opengl/forward/mesh.glsl";
		const char* extra = mode == Mode::ForwardHDR ? "LNX_FORWARD_HDR" : mode == Mode::PointShadow ? "LNX_POINT" : nullptr;
		const std::string vs = BuildShaderSource(tmpl, m_Compiled.ScreenCode(), "VERTEX", extra);
		std::string fs = BuildShaderSource(tmpl, m_Compiled.ScreenCode(), "FRAGMENT", extra);
		if (style && !fs.empty()) StyleSource::Insert(fs, *style, StyleSource::Api::OpenGL);
		if (vs.empty() || fs.empty()) { m_ShaderFailed = true; return nullptr; }

		// Materials whose graphs give the same code share the program: only their parameters and textures differ.
		// The materials hold it; leaked, like every static that knows of GL objects
		static auto& s_Programs = *new std::unordered_map<std::string, std::weak_ptr<Shader>>();
		const std::string key = std::to_string(m) + vs + fs;
		if (auto it = s_Programs.find(key); it != s_Programs.end() && (shader = it->second.lock())) return shader;

		static const char* suffix[kModes] = { "D", "F", "H", "S", "P" };
		char name[64];
		snprintf(name, sizeof(name), "MaterialGraph_%016llx_%s", static_cast<unsigned long long>(m_Compiled.CodeHash), suffix[m]);
		shader = Shader::Create(name, vs, fs);
		if (!shader || !shader->IsValid()) {
			LNX_LOG_ERROR("Material graph shader failed to compile ({0}); source saved to Cache/FailedMaterialShader.glsl", suffix[m]);
			std::error_code ec;
			std::filesystem::create_directories("Cache", ec);
			std::ofstream("Cache/FailedMaterialShader.glsl") << fs;
			shader.reset();
			m_ShaderFailed = true;
		}
		else s_Programs[key] = shader;
		return shader;
	}

	std::chrono::steady_clock::time_point GraphClockStart() {
		static const auto s_Start = std::chrono::steady_clock::now();
		return s_Start;
	}

	float GraphTime() {
		return std::chrono::duration<float>(std::chrono::steady_clock::now() - GraphClockStart()).count();
	}

	void GraphRuntime::RefreshParams(const NodeGraph& graph) {
		// Refresh only when the graph changed
		if (m_ParamsVersion != graph.GetVersion() || m_Params.empty()) {
			m_Params.assign(kMaxGraphParams, glm::vec4(0.0f));
			for (size_t i = 0; i < m_Compiled.Params.size() && i + 1 < kMaxGraphParams; i++)
				m_Params[i + 1] = EvaluateParam(graph, m_Compiled.Params[i]);
			m_ParamsVersion = graph.GetVersion();
		}
	}

	void GraphRuntime::RefreshTextures() {
		if (m_Textures.size() == m_Compiled.TexturePaths.size()) return;
		m_Textures = TextureLibrary::Load(m_Compiled.TexturePaths, m_Compiled.TextureColors);
		for (auto& texture : m_Textures)
			if (!texture->IsLoaded()) texture = nullptr;
	}

	void GraphRuntime::Prepare() {
		if (m_Prepared || !m_Compiled.IsValid()) return;
		m_Prepared = true;
		GetOrCreateShader(IsForward() ? Mode::ForwardHDR : Mode::Deferred);
		if (HasHoles()) GetOrCreateShader(Mode::Shadow);
		RefreshTextures();
	}

	void GraphRuntime::GatherData(const NodeGraph& graph, const std::unordered_map<std::string, glm::vec4>* overrides,
		std::vector<glm::vec4>& outParams, std::vector<Ref<Texture2D>>& outTextures) {
		RefreshParams(graph);
		RefreshTextures();
		const size_t used = std::min<size_t>(m_Compiled.Params.size() + 1, kMaxGraphParams);
		outParams.assign(m_Params.begin(), m_Params.begin() + used);
		if (overrides) {
			for (const auto& [name, value] : *overrides) {
				auto it = m_Compiled.NamedParams.find(name);
				if (it != m_Compiled.NamedParams.end() && it->second < static_cast<int>(used)) outParams[it->second] = value;
			}
		}
		outParams[0] = glm::vec4(GraphTime(), 0.0f, 0.0f, 0.0f);
		outTextures = m_Textures;
	}

	Ref<Shader> GraphRuntime::Bind(bool deferred, const NodeGraph& graph, const std::unordered_map<std::string, glm::vec4>* overrides) {
		return Bind(deferred ? Mode::Deferred : Mode::Forward, graph, overrides);
	}

	Ref<Shader> GraphRuntime::Bind(Mode mode, const NodeGraph& graph, const std::unordered_map<std::string, glm::vec4>* overrides) {
		if (!m_Compiled.IsValid()) return nullptr;
		Ref<Shader> shader = GetOrCreateShader(mode);
		if (!shader) return nullptr;

		RefreshParams(graph);
		static const auto s_Start = GraphClockStart();
		// GL-owning statics are leaked on purpose: destroying them after the context is gone crashes at exit
		static Ref<UniformBuffer>& s_ParamsUBO = *new Ref<UniformBuffer>(UniformBuffer::Create(sizeof(glm::vec4) * kMaxGraphParams, kGraphParamsBinding));

		const float time = std::chrono::duration<float>(std::chrono::steady_clock::now() - s_Start).count();
		if (overrides && !overrides->empty()) {
			std::vector<glm::vec4> params = m_Params;
			for (const auto& [name, value] : *overrides) {
				auto it = m_Compiled.NamedParams.find(name);
				if (it != m_Compiled.NamedParams.end() && it->second < kMaxGraphParams) params[it->second] = value;
			}
			params[0] = glm::vec4(time, 0.0f, 0.0f, 0.0f);
			s_ParamsUBO->SetData(params.data(), sizeof(glm::vec4) * kMaxGraphParams);
		}
		else {
			m_Params[0] = glm::vec4(time, 0.0f, 0.0f, 0.0f);
			s_ParamsUBO->SetData(m_Params.data(), sizeof(glm::vec4) * kMaxGraphParams);
		}

		shader->Bind();

		RefreshTextures();
		static Ref<Texture2D>& s_White = *new Ref<Texture2D>([] {
			auto t = Texture2D::Create(1, 1);
			uint32_t white = 0xFFFFFFFF;
			t->SetData(&white, sizeof(white));
			return t;
		}());
		for (size_t i = 0; i < m_Textures.size(); i++)
			(m_Textures[i] ? m_Textures[i] : s_White)->Bind(SlotForTexture(static_cast<int>(i)));

		return shader;
	}

} // namespace Lunex::MaterialGraph
