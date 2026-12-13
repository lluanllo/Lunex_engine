#include "stpch.h"
#include "MaterialGraphSampler.h"

#include "MaterialGraph.h"
#include "Graph/ImageSampler.h"
#include "Graph/MathOperations.h"
#include "Graph/Procedural.h"

#include <glm/gtc/constants.hpp>

#include <algorithm>
#include <cmath>
#include <set>
#include <unordered_map>

namespace Lunex::MaterialGraph {

	using namespace Graph;

	namespace {
		float Luma(const glm::vec4& c) { return c.r * 0.2126f + c.g * 0.7152f + c.b * 0.0722f; }

		std::string Prop(const Node& n, const char* key, const char* fallback = "") {
			auto it = n.Properties.find(key);
			return it != n.Properties.end() && !it->second.empty() ? it->second : fallback;
		}

		bool Toggle(const Node& n, const char* key, const char* fallback = "0") { return Prop(n, key, fallback) == "1"; }

		// material_graph/core.glsl: lnx_euler (Blender's XYZ Euler)
		glm::mat3 Euler(const glm::vec3& r) {
			const float cx = std::cos(r.x), sx = std::sin(r.x), cy = std::cos(r.y), sy = std::sin(r.y), cz = std::cos(r.z), sz = std::sin(r.z);
			const glm::mat3 Rx(1.0f, 0.0f, 0.0f, 0.0f, cx, sx, 0.0f, -sx, cx);
			const glm::mat3 Ry(cy, 0.0f, -sy, 0.0f, 1.0f, 0.0f, sy, 0.0f, cy);
			const glm::mat3 Rz(cz, sz, 0.0f, -sz, cz, 0.0f, 0.0f, 0.0f, 1.0f);
			return Rz * Ry * Rx;
		}

		glm::vec3 SafeDiv(const glm::vec3& a, const glm::vec3& b) {
			return { b.x != 0.0f ? a.x / b.x : 0.0f, b.y != 0.0f ? a.y / b.y : 0.0f, b.z != 0.0f ? a.z / b.z : 0.0f };
		}

		Procedural::VoronoiFeature Feature(const std::string& name) {
			if (name == "F2") return Procedural::VoronoiFeature::F2;
			if (name == "Smooth F1") return Procedural::VoronoiFeature::SmoothF1;
			if (name == "Distance to Edge") return Procedural::VoronoiFeature::DistanceToEdge;
			return Procedural::VoronoiFeature::F1;
		}

		Procedural::VoronoiMetric Metric(const std::string& name) {
			if (name == "Manhattan") return Procedural::VoronoiMetric::Manhattan;
			if (name == "Chebychev" || name == "Chebyshev") return Procedural::VoronoiMetric::Chebyshev;
			return Procedural::VoronoiMetric::Euclidean;
		}

		// The nodes this sampler computes (the others give their default)
		const std::set<std::string>& Supported() {
			static const std::set<std::string> types = {
				ValueNode, RGBNode, TexCoordNode, GeometryNode,
				NoiseTexture, VoronoiTexture, WaveTexture, CheckerTexture, GradientTexture, WhiteNoiseTexture, ImageTexture,
				MixNode, InvertNode, HueSatValNode, BrightContrast, GammaNode,
				MathNode, VectorMathNode, MapRangeNode, ClampNode, ColorRampNode, RGBToBW,
				SeparateColor, CombineColor, SeparateXYZ, CombineXYZ, MappingNode,
				MaterialOutput, MixShader, AddShader, RerouteType,
			};
			return types;
		}
	}

	struct GraphSampler::Context {
		const SamplePoint& Point;
		std::unordered_map<ID, Val> Done;   // by output pin
		std::set<ID> Visiting;              // cycle guard
	};

	GraphSampler::GraphSampler(const NodeGraph& graph) : m_Graph(graph) {
		const Node* output = FindOutput(m_Graph);
		const Pin* surface = output ? output->FindInput("Surface") : nullptr;
		if (!surface) return;
		auto [node, pin] = m_Graph.GetSource(surface->PinID);
		if (!node || !pin) return;
		m_Root = node;
		m_RootPin = pin;
		m_Valid = true;

		std::vector<ID> visited;
		CollectUnsupported(*node, visited);
		for (const Node& n : m_Graph.GetNodes()) {
			if (n.TypeName != ImageTexture) continue;
			const std::string path = Prop(n, "Path");
			if (!path.empty()) m_Images[n.NodeID] = ImageSampler::Load(path);
		}
	}

	void GraphSampler::CollectUnsupported(const Node& node, std::vector<ID>& visited) {
		if (std::find(visited.begin(), visited.end(), node.NodeID) != visited.end()) return;
		visited.push_back(node.NodeID);
		// Shader nodes only lend their color input
		const bool shader = !node.Outputs.empty() && node.Outputs.front().Type == PinType::Shader;
		if (!shader && !Supported().count(node.TypeName)) m_Unsupported.push_back(node.Title.empty() ? node.TypeName : node.Title);
		for (const Pin& in : node.Inputs) {
			auto [src, pin] = m_Graph.GetSource(in.PinID);
			if (src) CollectUnsupported(*src, visited);
		}
	}

	// ------------------------------------------------------------------------
	// Values
	// ------------------------------------------------------------------------

	GraphSampler::VT GraphSampler::TypeOf(PinType type) {
		switch (type) {
			case PinType::Color:
			case PinType::Texture: return VT::Color;
			case PinType::Vec2:
			case PinType::Vec3: return VT::Vec3;
			default: return VT::Float;
		}
	}

	// GlslTypes.h Conv: Blender's implicit conversions between sockets
	glm::vec4 GraphSampler::Convert(const Val& value, VT to) {
		if (value.Type == to) return value.V;
		switch (to) {
			case VT::Float:
				return glm::vec4(value.Type == VT::Color ? Luma(value.V) : (value.V.x + value.V.y + value.V.z) / 3.0f);
			case VT::Vec3:
				return value.Type == VT::Float ? glm::vec4(glm::vec3(value.V.x), 0.0f) : glm::vec4(glm::vec3(value.V), 0.0f);
			default:
				return value.Type == VT::Float ? glm::vec4(glm::vec3(value.V.x), 1.0f) : glm::vec4(glm::vec3(value.V), 1.0f);
		}
	}

	GraphSampler::Val GraphSampler::Input(const Node& node, const char* name, Context& context, const Val* implicit) const {
		const Pin* pin = node.FindInput(name);
		if (!pin) return {};
		auto [src, srcPin] = m_Graph.GetSource(pin->PinID);
		if (src && srcPin) return Evaluate(*src, *srcPin, context);
		if (implicit) return *implicit;
		return { pin->DefaultValue, TypeOf(pin->Type) };
	}

	float GraphSampler::InF(const Node& node, const char* name, Context& context) const { return Convert(Input(node, name, context), VT::Float).x; }
	glm::vec3 GraphSampler::InV(const Node& node, const char* name, Context& context, const Val* implicit) const { return Convert(Input(node, name, context, implicit), VT::Vec3); }
	glm::vec4 GraphSampler::InC(const Node& node, const char* name, Context& context) const { return Convert(Input(node, name, context), VT::Color); }

	// ------------------------------------------------------------------------
	// Nodes
	// ------------------------------------------------------------------------

	GraphSampler::Val GraphSampler::Evaluate(const Node& n, const Pin& output, Context& c) const {
		auto done = c.Done.find(output.PinID);
		if (done != c.Done.end()) return done->second;
		if (!c.Visiting.insert(n.NodeID).second) return {};   // a cycle: nothing

		const std::string& t = n.TypeName;
		const std::string& out = output.Name;
		const SamplePoint& P = c.Point;
		const Val object{ glm::vec4(P.Object, 0.0f), VT::Vec3 };
		auto F = [](float v) { return Val{ glm::vec4(v), VT::Float }; };
		auto V = [](const glm::vec3& v) { return Val{ glm::vec4(v, 0.0f), VT::Vec3 }; };
		auto C = [](const glm::vec4& v) { return Val{ v, VT::Color }; };
		Val r;

		if (t == ValueNode) r = F(n.Value.x);
		else if (t == RGBNode) r = C(n.Value);
		else if (t == TexCoordNode) {
			if (out == "Generated") r = V(P.Generated);
			else if (out == "UV") r = V(glm::vec3(P.UV, 0.0f));
			else if (out == "Normal") r = V(glm::vec3(0.0f, 1.0f, 0.0f));
			else r = V(P.Object);
		}
		else if (t == GeometryNode) {
			if (out == "Position") r = V(P.Object);
			else if (out == "Normal" || out == "True Normal") r = V(glm::vec3(0.0f, 1.0f, 0.0f));
			else r = F(0.0f);
		}
		else if (t == NoiseTexture) {
			const glm::vec3 p = InV(n, "Vector", c, &object) * InF(n, "Scale", c);
			const auto s = Procedural::Noise(p, InF(n, "Detail", c), InF(n, "Roughness", c), InF(n, "Lacunarity", c), InF(n, "Distortion", c));
			r = out == "Color" ? C(glm::vec4(s.Color, 1.0f)) : F(s.Fac);
		}
		else if (t == VoronoiTexture) {
			const float scale = InF(n, "Scale", c);
			const auto s = Procedural::Voronoi(InV(n, "Vector", c, &object) * scale, InF(n, "Randomness", c),
				Feature(Prop(n, "Feature", "F1")), Metric(Prop(n, "Distance", "Euclidean")), InF(n, "Smoothness", c));
			if (out == "Color") r = C(glm::vec4(s.Color, 1.0f));
			else if (out == "Position") r = V(scale != 0.0f ? s.Position / scale : s.Position);
			else if (out == "Distance") r = F(s.Distance);
			else r = F(0.0f);
		}
		else if (t == WaveTexture) {
			const float w = Procedural::Wave(InV(n, "Vector", c, &object) * InF(n, "Scale", c), Prop(n, "Type", "Bands") == "Rings",
				Prop(n, "Direction", "X"), Prop(n, "Profile", "Sine"), InF(n, "Distortion", c), InF(n, "Detail", c),
				InF(n, "Detail Scale", c), InF(n, "Detail Roughness", c), InF(n, "Phase Offset", c));
			r = out == "Color" ? C(glm::vec4(glm::vec3(w), 1.0f)) : F(w);
		}
		else if (t == CheckerTexture) {
			const float f = Procedural::Checker(InV(n, "Vector", c, &object) * InF(n, "Scale", c));
			r = out == "Color" ? C(f > 0.5f ? InC(n, "Color1", c) : InC(n, "Color2", c)) : F(f);
		}
		else if (t == GradientTexture) {
			const float f = std::clamp(Procedural::Gradient(Prop(n, "Type", "Linear"), InV(n, "Vector", c, &object)), 0.0f, 1.0f);
			r = out == "Color" ? C(glm::vec4(glm::vec3(f), 1.0f)) : F(f);
		}
		else if (t == WhiteNoiseTexture) {
			const glm::vec3 p = InV(n, "Vector", c, &object);
			r = out == "Color" ? C(glm::vec4(Procedural::WhiteNoiseColor(p), 1.0f)) : F(Procedural::WhiteNoise(p));
		}
		else if (t == ImageTexture) {
			const Val uv{ glm::vec4(P.UV, 0.0f, 0.0f), VT::Vec3 };
			auto it = m_Images.find(n.NodeID);
			glm::vec4 color(1.0f, 0.0f, 1.0f, 1.0f);   // missing image: magenta, like the shader
			if (it != m_Images.end() && it->second) {
				const std::string ext = Prop(n, "Extension", "Repeat");
				const auto extension = ext == "Extend" ? ImageSampler::Extension::Extend : ext == "Clip" ? ImageSampler::Extension::Clip :
					ext == "Mirror" ? ImageSampler::Extension::Mirror : ImageSampler::Extension::Repeat;
				const auto interpolation = Prop(n, "Interpolation", "Linear") == "Closest" ? ImageSampler::Interpolation::Closest : ImageSampler::Interpolation::Linear;
				color = ImageSampler::Sample(*it->second, glm::vec2(InV(n, "Vector", c, &uv)), interpolation, extension);
			}
			r = out == "Alpha" ? F(color.a) : C(color);
		}
		else if (t == MixNode) {
			const std::string type = Prop(n, "Data Type", "Color");
			const float f = std::clamp(InF(n, "Factor", c), 0.0f, 1.0f);
			const bool clampResult = Toggle(n, "Clamp Result");
			Val mixed;
			if (type == "Float") {
				float v = glm::mix(InF(n, "A Float", c), InF(n, "B Float", c), f);
				if (clampResult) v = std::clamp(v, 0.0f, 1.0f);
				mixed = F(v);
			}
			else if (type == "Vector") mixed = V(glm::mix(InV(n, "A Vector", c), InV(n, "B Vector", c), f));
			else {
				const glm::vec4 a = InC(n, "A", c), b = InC(n, "B", c);
				glm::vec3 v = glm::mix(glm::vec3(a), Procedural::Blend(Prop(n, "Blending", "Mix"), glm::vec3(a), glm::vec3(b)), f);
				if (clampResult) v = glm::clamp(v, 0.0f, 1.0f);
				mixed = C(glm::vec4(v, a.a));
			}
			r = { Convert(mixed, out == "Result Float" ? VT::Float : out == "Result Vector" ? VT::Vec3 : VT::Color),
				out == "Result Float" ? VT::Float : out == "Result Vector" ? VT::Vec3 : VT::Color };
		}
		else if (t == InvertNode) {
			const glm::vec4 col = InC(n, "Color", c);
			r = C(glm::vec4(glm::mix(glm::vec3(col), 1.0f - glm::vec3(col), InF(n, "Fac", c)), col.a));
		}
		else if (t == HueSatValNode) {
			const glm::vec4 col = InC(n, "Color", c);
			glm::vec3 hsv = Procedural::RgbToHsv(glm::vec3(col));
			hsv.x = glm::fract(hsv.x + InF(n, "Hue", c) - 0.5f);
			hsv.y = std::clamp(hsv.y * InF(n, "Saturation", c), 0.0f, 1.0f);
			hsv.z *= InF(n, "Value", c);
			r = C(glm::vec4(glm::mix(glm::vec3(col), Procedural::HsvToRgb(hsv), InF(n, "Fac", c)), col.a));
		}
		else if (t == BrightContrast) {
			const glm::vec4 col = InC(n, "Color", c);
			const float contrast = InF(n, "Contrast", c);
			r = C(glm::vec4(glm::max((1.0f + contrast) * glm::vec3(col) + (InF(n, "Bright", c) - contrast * 0.5f), glm::vec3(0.0f)), col.a));
		}
		else if (t == GammaNode) {
			const glm::vec4 col = InC(n, "Color", c);
			r = C(glm::vec4(glm::pow(glm::max(glm::vec3(col), glm::vec3(0.0f)), glm::vec3(InF(n, "Gamma", c))), col.a));
		}
		else if (t == MathNode) {
			float v = MathOperations::EvaluateMath(std::max(MathOperations::MathIndex(Prop(n, "Operation", "Add")), 0), InF(n, "A", c), InF(n, "B", c), InF(n, "C", c));
			if (Toggle(n, "Clamp")) v = std::clamp(v, 0.0f, 1.0f);
			r = F(v);
		}
		else if (t == VectorMathNode) {
			const int op = std::max(MathOperations::VectorMathIndex(Prop(n, "Operation", "Add")), 0);
			const glm::vec3 a = InV(n, "A", c), b = InV(n, "B", c);
			if (out == "Value") r = F(MathOperations::EvaluateVectorMathValue(op, a, b));
			else r = V(MathOperations::EvaluateVectorMath(op, a, b, InV(n, "C", c), InF(n, "Scale", c)));
		}
		else if (t == MapRangeNode) {
			static const char* kInterp[] = { "Linear", "Stepped Linear", "Smooth Step", "Smoother Step" };
			const std::string interp = Prop(n, "Interpolation", "Linear");
			int index = 0;
			for (int i = 0; i < 4; i++) if (interp == kInterp[i]) index = i;
			r = F(MathOperations::MapRange(InF(n, "Value", c), InF(n, "From Min", c), InF(n, "From Max", c), InF(n, "To Min", c), InF(n, "To Max", c),
				InF(n, "Steps", c), index, Toggle(n, "Clamp", "1")));
		}
		else if (t == ClampNode) {
			const float mn = InF(n, "Min", c), mx = InF(n, "Max", c), v = InF(n, "Value", c);
			r = F(Prop(n, "Clamp Type", "Min Max") == "Range" ? std::clamp(v, std::min(mn, mx), std::max(mn, mx)) : std::min(std::max(v, mn), mx));
		}
		else if (t == ColorRampNode) {
			const auto stops = ParseRamp(Prop(n, "Stops"));
			const std::string interp = Prop(n, "Interpolation", "Linear");
			const float x = std::clamp(InF(n, "Fac", c), 0.0f, 1.0f);
			glm::vec4 col = stops.empty() ? glm::vec4(x, x, x, 1.0f) : stops.front().Color;
			for (size_t i = 1; i < stops.size(); i++) {
				float w;
				if (interp == "Constant") w = x >= stops[i].Position ? 1.0f : 0.0f;
				else {
					w = std::clamp((x - stops[i - 1].Position) / std::max(stops[i].Position - stops[i - 1].Position, 1e-5f), 0.0f, 1.0f);
					if (interp == "Ease") w = w * w * (3.0f - 2.0f * w);
				}
				col = glm::mix(col, stops[i].Color, w);
			}
			r = out == "Alpha" ? F(col.a) : C(col);
		}
		else if (t == RGBToBW) r = F(Luma(InC(n, "Color", c)));
		else if (t == SeparateColor) {
			glm::vec4 col = InC(n, "Color", c);
			if (Prop(n, "Mode", "RGB") == "HSV") col = glm::vec4(Procedural::RgbToHsv(glm::vec3(col)), col.a);
			r = F(out == "Red" ? col.r : out == "Green" ? col.g : out == "Blue" ? col.b : col.a);
		}
		else if (t == CombineColor) {
			glm::vec3 rgb(InF(n, "Red", c), InF(n, "Green", c), InF(n, "Blue", c));
			if (Prop(n, "Mode", "RGB") == "HSV") rgb = Procedural::HsvToRgb(rgb);
			r = C(glm::vec4(rgb, 1.0f));
		}
		else if (t == SeparateXYZ) {
			const glm::vec3 v = InV(n, "Vector", c);
			r = F(out == "X" ? v.x : out == "Y" ? v.y : v.z);
		}
		else if (t == CombineXYZ) r = V(glm::vec3(InF(n, "X", c), InF(n, "Y", c), InF(n, "Z", c)));
		else if (t == MappingNode) {
			const Val uv{ glm::vec4(P.UV, 0.0f, 0.0f), VT::Vec3 };
			const glm::vec3 v = InV(n, "Vector", c, &uv), loc = InV(n, "Location", c), sc = InV(n, "Scale", c);
			const glm::mat3 R = Euler(InV(n, "Rotation", c));
			const std::string type = Prop(n, "Type", "Point");
			if (type == "Texture") r = V(SafeDiv(glm::transpose(R) * (v - loc), sc));
			else if (type == "Vector") r = V(R * (v * sc));
			else if (type == "Normal") r = V(glm::normalize(R * SafeDiv(v, sc)));
			else r = V(R * (v * sc) + loc);
		}
		else {
			// Not computed here: the default of the output
			r = { output.DefaultValue, TypeOf(output.Type) };
		}

		c.Visiting.erase(n.NodeID);
		c.Done[output.PinID] = r;
		return r;
	}

	glm::vec4 GraphSampler::ShaderColor(const Node& node, Context& context, int depth) const {
		if (depth > 16) return glm::vec4(1.0f);
		auto shaderInput = [&](const char* name) -> const Node* {
			const Pin* pin = node.FindInput(name);
			return pin ? m_Graph.GetSource(pin->PinID).first : nullptr;
		};
		if (node.TypeName == MixShader) {
			const Node* a = shaderInput("Shader A");
			const Node* b = shaderInput("Shader B");
			const glm::vec4 ca = a ? ShaderColor(*a, context, depth + 1) : glm::vec4(0.0f, 0.0f, 0.0f, 1.0f);
			const glm::vec4 cb = b ? ShaderColor(*b, context, depth + 1) : glm::vec4(0.0f, 0.0f, 0.0f, 1.0f);
			return glm::mix(ca, cb, std::clamp(InF(node, "Fac", context), 0.0f, 1.0f));
		}
		if (node.TypeName == AddShader) {
			const Node* a = shaderInput("Shader A");
			const Node* b = shaderInput("Shader B");
			return (a ? ShaderColor(*a, context, depth + 1) : glm::vec4(0.0f)) + (b ? ShaderColor(*b, context, depth + 1) : glm::vec4(0.0f));
		}
		if (node.FindInput("Base Color")) return InC(node, "Base Color", context);
		if (node.FindInput("Color")) return InC(node, "Color", context);
		return glm::vec4(1.0f);
	}

	glm::vec4 GraphSampler::Sample(const SamplePoint& point) const {
		if (!m_Valid) return glm::vec4(0.0f);
		Context context{ point };
		if (m_RootPin->Type == PinType::Shader) return ShaderColor(*m_Root, context, 0);
		return Convert(Evaluate(*m_Root, *m_RootPin, context), VT::Color);
	}

	float GraphSampler::SampleValue(const SamplePoint& point) const {
		return Luma(Sample(point));
	}

}
