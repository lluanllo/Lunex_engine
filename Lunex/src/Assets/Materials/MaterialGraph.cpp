#include "stpch.h"
#include "MaterialGraph.h"

#include "MaterialAsset.h"
#include "MaterialExpressionNodes.h"
#include "NodeTypes/NodeTypes.h"
#include "NodeTypes/NodeTypeHelpers.h"
#include "NodeTypes/WorldNodeTypes.h"
#include "Renderer/Texture.h"
#include "Renderer/Textures/TextureLibrary.h"

#include <filesystem>
#include <algorithm>
#include <cmath>
#include <sstream>
#include <unordered_map>

namespace Lunex::MaterialGraph {

	using namespace Graph;
	using NodeTypes::Prop;

	std::string GuessColorSpace(const std::string& path) {
		// HDR files store linear light
		std::string ext = std::filesystem::path(path).extension().string();
		for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
		if (ext == ".hdr" || ext == ".exr") return "Linear Rec.709";
		std::string stem = std::filesystem::path(path).stem().string();
		for (char& c : stem) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
		for (char& c : stem) if (c == '-' || c == '.' || c == ' ') c = '_';
		std::vector<std::string> tokens;
		std::stringstream ss(stem);
		for (std::string t; std::getline(ss, t, '_');) if (!t.empty()) tokens.push_back(t);
		static const char* data[] = { "normal", "nor", "nrm", "norm", "nrml", "normalgl", "normaldx", "rough", "roughness", "rgh",
			"metal", "metallic", "metalness", "mtl", "ao", "occlusion", "ambientocclusion", "height", "disp", "displacement", "bump",
			"orm", "arm", "rma", "mra", "mask", "gloss", "glossiness", "spec", "specular", "opacity", "alpha", "data", "packed", "id" };
		for (const auto& t : tokens)
			for (const char* d : data) if (t == d) return "Non-Color";
		return "sRGB";
	}

	// ============================================================================
	// REGISTRY
	// ============================================================================

	const Node* FindOutput(const NodeGraph& graph) {
		if (const Node* material = graph.FindNodeByType(MaterialOutput)) return material;
		return graph.FindNodeByType(WorldNodes::Output);
	}

	const NodeRegistry& GetRegistry() {
		static NodeRegistry registry = [] {
			NodeRegistry r;
			NodeTypes::NodeTypeRegistrar reg(r);
			NodeTypes::RegisterOutputNodeTypes(reg);
			NodeTypes::RegisterShaderNodeTypes(reg);
			NodeTypes::RegisterInputNodeTypes(reg);
			NodeTypes::RegisterTextureNodeTypes(reg);
			NodeTypes::RegisterColorNodeTypes(reg);
			NodeTypes::RegisterVectorNodeTypes(reg);
			NodeTypes::RegisterConverterNodeTypes(reg);
			RegisterExpressionNodes(r);
			NodeTypes::RegisterLegacyNodeTypes(reg);
			return r;
		}();
		return registry;
	}

	// ============================================================================
	// COLOR RAMP
	// ============================================================================

	std::vector<CurvePoint> ParseCurve(const std::string& text) {
		std::vector<CurvePoint> points;
		std::stringstream ss(text);
		std::string item;
		while (std::getline(ss, item, ';')) {
			const size_t comma = item.find(',');
			if (comma == std::string::npos) continue;
			CurvePoint pt;
			pt.X = static_cast<float>(std::atof(item.substr(0, comma).c_str()));
			pt.Y = static_cast<float>(std::atof(item.substr(comma + 1).c_str()));
			points.push_back(pt);
		}
		std::sort(points.begin(), points.end(), [](const CurvePoint& a, const CurvePoint& b) { return a.X < b.X; });
		if (points.empty()) points = { { 0.0f, 0.0f }, { 1.0f, 1.0f } };
		if (points.size() == 1) points.push_back({ points[0].X + 1.0f, points[0].Y });
		return points;
	}

	std::string WriteCurve(const std::vector<CurvePoint>& points) {
		std::ostringstream ss;
		for (size_t i = 0; i < points.size(); i++) {
			if (i) ss << ';';
			ss << points[i].X << ',' << points[i].Y;
		}
		return ss.str();
	}

	std::vector<float> CurveTangents(const std::vector<CurvePoint>& p) {
		const size_t n = p.size();
		std::vector<float> m(n, 0.0f);
		if (n < 2) return m;
		std::vector<float> d(n - 1);
		for (size_t i = 0; i + 1 < n; i++) d[i] = (p[i + 1].Y - p[i].Y) / std::max(p[i + 1].X - p[i].X, 1e-6f);
		m[0] = d[0];
		m[n - 1] = d[n - 2];
		for (size_t i = 1; i + 1 < n; i++) m[i] = (d[i - 1] * d[i] <= 0.0f) ? 0.0f : (d[i - 1] + d[i]) * 0.5f;
		// Fritsch-Carlson: no overshoot
		for (size_t i = 0; i + 1 < n; i++) {
			if (std::abs(d[i]) < 1e-7f) { m[i] = m[i + 1] = 0.0f; continue; }
			const float a = m[i] / d[i], b = m[i + 1] / d[i], h = a * a + b * b;
			if (h > 9.0f) { const float t = 3.0f / std::sqrt(h); m[i] = t * a * d[i]; m[i + 1] = t * b * d[i]; }
		}
		return m;
	}

	float EvaluateCurve(const std::vector<CurvePoint>& p, float x) {
		if (p.empty()) return x;
		if (x <= p.front().X) return p.front().Y;
		if (x >= p.back().X) return p.back().Y;
		const std::vector<float> m = CurveTangents(p);
		for (size_t i = 0; i + 1 < p.size(); i++) {
			if (x > p[i + 1].X) continue;
			const float h = std::max(p[i + 1].X - p[i].X, 1e-6f), t = (x - p[i].X) / h;
			const float t2 = t * t, t3 = t2 * t;
			return (2 * t3 - 3 * t2 + 1) * p[i].Y + (t3 - 2 * t2 + t) * h * m[i] + (-2 * t3 + 3 * t2) * p[i + 1].Y + (t3 - t2) * h * m[i + 1];
		}
		return p.back().Y;
	}

	std::vector<RampStop> ParseRamp(const std::string& text) {
		std::vector<RampStop> stops;
		std::stringstream ss(text);
		std::string item;
		while (std::getline(ss, item, ';')) {
			RampStop s;
			if (std::sscanf(item.c_str(), "%f:%f,%f,%f,%f", &s.Position, &s.Color.r, &s.Color.g, &s.Color.b, &s.Color.a) == 5)
				stops.push_back(s);
		}
		if (stops.empty()) stops = { { 0.0f, glm::vec4(0, 0, 0, 1) }, { 1.0f, glm::vec4(1.0f) } };
		std::sort(stops.begin(), stops.end(), [](const RampStop& a, const RampStop& b) { return a.Position < b.Position; });
		return stops;
	}

	std::string WriteRamp(const std::vector<RampStop>& stops) {
		std::string out;
		char buf[96];
		for (const auto& s : stops) {
			snprintf(buf, sizeof(buf), "%s%.4f:%.4f,%.4f,%.4f,%.4f", out.empty() ? "" : ";", s.Position, s.Color.r, s.Color.g, s.Color.b, s.Color.a);
			out += buf;
		}
		return out;
	}

	// ============================================================================
	// MATERIAL -> GRAPH (migration from the slider workflow)
	// ============================================================================

	std::shared_ptr<NodeGraph> CreateFromMaterial(const MaterialAsset& m) {
		auto graph = std::make_shared<NodeGraph>(&GetRegistry());
		const ID outID = graph->AddNode(MaterialOutput, { 760.0f, 0.0f })->NodeID;
		const ID bsdfID = graph->AddNode(PrincipledBSDF, { 440.0f, 0.0f })->NodeID;
		auto bsdfIn = [&](const char* name) { return graph->FindNode(bsdfID)->FindInput(name); };
		graph->Connect(graph->FindNode(bsdfID)->FindOutput("BSDF")->PinID, graph->FindNode(outID)->FindInput("Surface")->PinID);

		bsdfIn("Base Color")->DefaultValue = m.GetAlbedo();
		bsdfIn("Metallic")->DefaultValue = glm::vec4(m.GetMetallic());
		bsdfIn("Roughness")->DefaultValue = glm::vec4(m.GetRoughness());
		bsdfIn("Specular")->DefaultValue = glm::vec4(m.GetSpecular());
		bsdfIn("Emission Color")->DefaultValue = glm::vec4(m.GetEmissionColor(), 1.0f);
		bsdfIn("Emission Strength")->DefaultValue = glm::vec4(m.GetEmissionIntensity());
		bsdfIn("Subsurface Color")->DefaultValue = glm::vec4(m.GetSubsurfaceColor(), 1.0f);
		bsdfIn("Subsurface Weight")->DefaultValue = glm::vec4(m.GetSubsurfaceAmount());

		float y = 0.0f;
		auto addImage = [&](const std::string& path, bool color = false) -> ID {
			Node* t = graph->AddNode(ImageTexture, { -20.0f, y });
			t->Properties["Path"] = path;
			t->Properties["Color Space"] = color ? "sRGB" : "Non-Color";
			y += 230.0f;
			return t->NodeID;
		};
		auto link = [&](ID from, const char* outName, ID to, const char* inName) {
			graph->Connect(graph->FindNode(from)->FindOutput(outName)->PinID, graph->FindNode(to)->FindInput(inName)->PinID);
		};
		// Scalar = texture channel * multiplier (Math node only when the multiplier matters)
		auto linkScalar = [&](ID tex, const char* channel, const char* inName, float multiplier) {
			ID src = tex; const char* srcOut = channel;
			if (std::string(channel) != "Color" && std::string(channel) != "Alpha") {
				Node* sepNode = graph->AddNode(SeparateColor, { 200.0f, graph->FindNode(tex)->Position.y });
				const ID sep = sepNode->NodeID;
				link(tex, "Color", sep, "Color");
				src = sep;
			}
			if (std::abs(multiplier - 1.0f) > 1e-4f) {
				Node* mul = graph->AddNode(MathNode, { 300.0f, graph->FindNode(tex)->Position.y + 110.0f });
				mul->Properties["Operation"] = "Multiply";
				mul->FindInput("B")->DefaultValue = glm::vec4(multiplier);
				const ID mulID = mul->NodeID;
				link(src, srcOut, mulID, "A");
				link(mulID, "Value", bsdfID, inName);
			}
			else {
				link(src, srcOut, bsdfID, inName);
			}
		};
		static const char* kChannel[] = { "Red", "Green", "Blue", "Alpha", "Red" };

		if (m.HasAlbedoMap()) {
			const ID tex = addImage(m.GetAlbedoPath(), true);
			if (glm::vec3(m.GetAlbedo()) != glm::vec3(1.0f)) {
				Node* mixNode = graph->AddNode(MixNode, { 220.0f, graph->FindNode(tex)->Position.y });
				mixNode->Properties["Blending"] = "Multiply";
				mixNode->FindInput("Factor")->DefaultValue = glm::vec4(1.0f);
				mixNode->FindInput("B")->DefaultValue = m.GetAlbedo();
				const ID mixID = mixNode->NodeID;
				link(tex, "Color", mixID, "A");
				link(mixID, "Result", bsdfID, "Base Color");
			}
			else {
				link(tex, "Color", bsdfID, "Base Color");
			}
		}
		if (m.HasNormalMap()) {
			const ID tex = addImage(m.GetNormalPath());
			Node* nm = graph->AddNode(NormalMapNode, { 220.0f, graph->FindNode(tex)->Position.y });
			nm->FindInput("Strength")->DefaultValue = glm::vec4(m.GetNormalIntensity());
			const ID nmID = nm->NodeID;
			link(tex, "Color", nmID, "Color");
			link(nmID, "Normal", bsdfID, "Normal");
		}
		if (m.HasLayeredTexture()) {
			const auto& cfg = m.GetLayeredTextureConfig();
			const ID tex = addImage(cfg.Path);   // packed channels: Non-Color
			if (cfg.UseForMetallic) linkScalar(tex, kChannel[(int)cfg.MetallicChannel], "Metallic", m.GetMetallicMultiplier());
			if (cfg.UseForRoughness) linkScalar(tex, kChannel[(int)cfg.RoughnessChannel], "Roughness", m.GetRoughnessMultiplier());
			if (cfg.UseForAO) linkScalar(tex, kChannel[(int)cfg.AOChannel], "Ambient Occlusion", m.GetAOMultiplier());
		}
		if (m.HasMetallicMap()) linkScalar(addImage(m.GetMetallicPath()), "Red", "Metallic", m.GetMetallicMultiplier());
		if (m.HasRoughnessMap()) linkScalar(addImage(m.GetRoughnessPath()), "Red", "Roughness", m.GetRoughnessMultiplier());
		if (m.HasSpecularMap()) linkScalar(addImage(m.GetSpecularPath()), "Red", "Specular", m.GetSpecularMultiplier());
		if (m.HasAOMap()) linkScalar(addImage(m.GetAOPath()), "Red", "Ambient Occlusion", m.GetAOMultiplier());
		if (m.HasEmissionMap()) link(addImage(m.GetEmissionPath(), true), "Color", bsdfID, "Emission Color");

		// Detail normals: combined with the main one
		for (const auto& detail : m.GetDetailNormalMaps()) {
			if (detail.Path.empty()) continue;
			const ID tex = addImage(detail.Path);
			const ID mapID = graph->AddNode(MappingNode, { -260.0f, graph->FindNode(tex)->Position.y })->NodeID;
			graph->FindNode(mapID)->FindInput("Scale")->DefaultValue = glm::vec4(detail.TilingX, detail.TilingY, 1.0f, 0.0f);
			const ID tcID = graph->AddNode(TexCoordNode, { -440.0f, graph->FindNode(tex)->Position.y })->NodeID;
			link(tcID, "UV", mapID, "Vector");
			link(mapID, "Vector", tex, "Vector");
			const ID nmID = graph->AddNode(NormalMapNode, { 220.0f, graph->FindNode(tex)->Position.y })->NodeID;
			graph->FindNode(nmID)->FindInput("Strength")->DefaultValue = glm::vec4(detail.Intensity);
			link(tex, "Color", nmID, "Color");
			auto [src, srcPin] = graph->GetSource(bsdfIn("Normal")->PinID);
			if (src && srcPin) {
				const ID from = srcPin->PinID;
				const ID blendID = graph->AddNode("Expr.BlendNormals", { 380.0f, graph->FindNode(tex)->Position.y })->NodeID;
				graph->Connect(from, graph->FindNode(blendID)->FindInput("A")->PinID);
				link(nmID, "Normal", blendID, "B");
				link(blendID, "Normal", bsdfID, "Normal");
			}
			else link(nmID, "Normal", bsdfID, "Normal");
		}

		// Tiling / offset shared by every image: one Texture Coordinate + Mapping
		if (m.GetUVTiling() != glm::vec2(1.0f) || m.GetUVOffset() != glm::vec2(0.0f)) {
			std::vector<ID> free;
			for (const auto& n : graph->GetNodes())
				if (n.TypeName == ImageTexture) if (const Pin* v = n.FindInput("Vector"); v && !graph->GetLinkInto(v->PinID)) free.push_back(n.NodeID);
			if (!free.empty()) {
				const ID tcID = graph->AddNode(TexCoordNode, { -480.0f, 0.0f })->NodeID;
				const ID mapID = graph->AddNode(MappingNode, { -280.0f, 0.0f })->NodeID;
				graph->FindNode(mapID)->FindInput("Scale")->DefaultValue = glm::vec4(m.GetUVTiling(), 1.0f, 0.0f);
				graph->FindNode(mapID)->FindInput("Location")->DefaultValue = glm::vec4(m.GetUVOffset(), 0.0f, 0.0f);
				link(tcID, "UV", mapID, "Vector");
				for (ID f : free) link(mapID, "Vector", f, "Vector");
			}
		}

		graph->FindNode(bsdfID)->Position.y = std::max(0.0f, (y - 230.0f) * 0.5f - 150.0f);
		graph->FindNode(outID)->Position.y = graph->FindNode(bsdfID)->Position.y;
		return graph;
	}

	// ============================================================================
	// GRAPH -> MATERIAL (bake fallback)
	// ============================================================================

	namespace {
		struct Source {
			bool IsTexture = false;
			std::string Path;
			int Channel = -1;              // -1 = RGB, 0..3 = R/G/B/A
			glm::vec4 Value{ 0.0f };       // constant, or factor applied to the texture
			bool ViaNormalMap = false;
		};

		class Resolver {
		public:
			Resolver(const NodeGraph& g, std::vector<std::string>& warnings) : m_Graph(g), m_Warnings(warnings) {}

			Source ResolveInput(const Node& node, const char* name, int depth = 0) {
				const Pin* in = node.FindInput(name);
				if (!in) return {};
				auto [src, pin] = m_Graph.GetSource(in->PinID);
				if (!src) { Source s; s.Value = in->DefaultValue; return s; }
				return ResolveOutput(*src, *pin, depth + 1);
			}

		private:
			Source ResolveOutput(const Node& node, const Pin& pin, int depth) {
				Source s;
				if (depth > 24) { m_Warnings.push_back("Graph is too deep (cycle?)"); return s; }
				const std::string& t = node.TypeName;

				if (t == ColorNode || t == RGBNode) { s.Value = node.Value; return s; }
				if (t == FloatNode || t == ValueNode) { s.Value = glm::vec4(node.Value.x); return s; }
				if (t == TextureNode || t == ImageTexture) {
					s.Path = Prop(node, "Path");
					if (s.Path.empty()) { s.Value = glm::vec4(1.0f); return s; }
					s.IsTexture = true;
					s.Value = glm::vec4(1.0f);
					const std::string& n = pin.Name;
					s.Channel = (n == "R") ? 0 : (n == "G") ? 1 : (n == "B") ? 2 : (n == "A" || n == "Alpha") ? 3 : -1;
					return s;
				}
				if (t == SeparateColor) {
					Source c = ResolveInput(node, "Color", depth);
					const std::string& n = pin.Name;
					int ch = n == "Red" ? 0 : n == "Green" ? 1 : n == "Blue" ? 2 : 3;
					if (c.IsTexture) { c.Channel = ch; return c; }
					s.Value = glm::vec4(c.Value[ch]); return s;
				}
				if (t == NormalMapNode) {
					Source c = ResolveInput(node, "Color", depth);
					c.ViaNormalMap = true;
					c.Value = ResolveInput(node, "Strength", depth).Value;
					return c;
				}
				if (t == MultiplyNode || (t == MathNode && Prop(node, "Operation") == "Multiply") ||
					(t == MixNode && Prop(node, "Blending") == "Multiply")) {
					const bool isMix = t == MixNode;
					Source a = ResolveInput(node, isMix ? "A" : "A", depth);
					Source b = ResolveInput(node, isMix ? "B" : "B", depth);
					if (a.IsTexture && b.IsTexture) return a;
					if (!a.IsTexture && !b.IsTexture) { s.Value = a.Value * b.Value; return s; }
					Source tex = a.IsTexture ? a : b;
					tex.Value *= (a.IsTexture ? b : a).Value;
					return tex;
				}
				m_Warnings.push_back("Rendered by the graph shader: " + node.Title);
				s.Value = glm::vec4(0.8f, 0.8f, 0.8f, 1.0f);
				return s;
			}

			const NodeGraph& m_Graph;
			std::vector<std::string>& m_Warnings;
		};

		// `color`: albedo and emission maps, color images (sRGB textures). The rest are data
		Ref<Texture2D> LoadTexture(const std::string& path, const Ref<Texture2D>& current, const std::string& currentPath, bool color = false) {
			if (path.empty()) return nullptr;
			if (current && currentPath == path) return current;
			Ref<Texture2D> texture = TextureLibrary::Load(path, color);
			return texture->IsLoaded() ? texture : nullptr;
		}

		Ref<Texture2D> LoadColorTexture(const std::string& path, const Ref<Texture2D>& current, const std::string& currentPath) {
			return LoadTexture(path, current, currentPath, true);
		}
	}

	std::vector<std::string> Apply(const NodeGraph& graph, MaterialAsset& m) {
		std::vector<std::string> warnings;
		Resolver resolver(graph, warnings);

		// The node whose inputs describe the surface: legacy output, or the BSDF behind Material Output
		const Node* surface = graph.FindNodeByType(OutputNode);
		bool legacy = surface != nullptr;
		if (!surface) {
			const Node* out = graph.FindNodeByType(MaterialOutput);
			if (!out) { warnings.push_back("The graph has no Material Output node"); return warnings; }
			auto [src, pin] = graph.GetSource(out->FindInput("Surface")->PinID);
			if (!src) return warnings;
			if (src->TypeName != PrincipledBSDF) {
				// Emission / mixed shaders: rendered by the graph shader only
				m.SetAlbedoMap(nullptr);
				return warnings;
			}
			surface = src;
		}
		auto get = [&](const char* legacyName, const char* name) { return resolver.ResolveInput(*surface, legacy ? legacyName : name); };

		// ---- Base color ----
		Source base = get("Base Color", "Base Color");
		if (base.IsTexture) {
			m.SetAlbedoMap(LoadColorTexture(base.Path, m.GetAlbedoMap(), m.GetAlbedoPath()));
			m.SetAlbedo(glm::vec4(glm::vec3(base.Value), 1.0f));
		}
		else {
			m.SetAlbedoMap(nullptr);
			m.SetAlbedo(glm::vec4(glm::vec3(base.Value), base.Value.a > 0.0f ? base.Value.a : 1.0f));
		}

		// ---- Normal ----
		Source normal = get("Normal", "Normal");
		m.SetNormalMap(normal.IsTexture ? LoadTexture(normal.Path, m.GetNormalMap(), m.GetNormalPath()) : nullptr);
		if (legacy) m.SetNormalIntensity(resolver.ResolveInput(*surface, "Normal Strength").Value.x);
		else if (normal.ViaNormalMap) m.SetNormalIntensity(normal.Value.x);

		// ---- Scalar channels (metallic / roughness / AO may share a packed ORM texture) ----
		Source metal = get("Metallic", "Metallic"), rough = get("Roughness", "Roughness");
		Source ao = get("Ambient Occlusion", "Ambient Occlusion"), spec = get("Specular", "Specular");

		std::string packedPath;
		{
			std::unordered_map<std::string, int> users;
			for (const Source* s : { &metal, &rough, &ao }) if (s->IsTexture) users[s->Path]++;
			for (const Source* s : { &metal, &rough, &ao })
				if (s->IsTexture && (s->Channel > 0 || users[s->Path] > 1)) { packedPath = s->Path; break; }
		}
		LayeredTextureConfig cfg = m.GetLayeredTextureConfig();
		cfg.UseForMetallic = cfg.UseForRoughness = cfg.UseForAO = false;
		auto toChannel = [](int c) { return static_cast<TextureChannel>(c < 0 ? 0 : c); };
		auto usesPacked = [&](const Source& s) { return s.IsTexture && s.Path == packedPath; };

		if (usesPacked(metal)) { cfg.UseForMetallic = true; cfg.MetallicChannel = toChannel(metal.Channel); m.SetMetallicMap(nullptr); m.SetMetallicMultiplier(metal.Value.x); }
		else if (metal.IsTexture) { m.SetMetallicMap(LoadTexture(metal.Path, m.GetMetallicMap(), m.GetMetallicPath())); m.SetMetallicMultiplier(metal.Value.x); }
		else { m.SetMetallicMap(nullptr); m.SetMetallic(metal.Value.x); }

		if (usesPacked(rough)) { cfg.UseForRoughness = true; cfg.RoughnessChannel = toChannel(rough.Channel); m.SetRoughnessMap(nullptr); m.SetRoughnessMultiplier(rough.Value.x); }
		else if (rough.IsTexture) { m.SetRoughnessMap(LoadTexture(rough.Path, m.GetRoughnessMap(), m.GetRoughnessPath())); m.SetRoughnessMultiplier(rough.Value.x); }
		else { m.SetRoughnessMap(nullptr); m.SetRoughness(rough.Value.x); }

		if (usesPacked(ao)) { cfg.UseForAO = true; cfg.AOChannel = toChannel(ao.Channel); m.SetAOMap(nullptr); m.SetAOMultiplier(ao.Value.x); }
		else if (ao.IsTexture) { m.SetAOMap(LoadTexture(ao.Path, m.GetAOMap(), m.GetAOPath())); m.SetAOMultiplier(ao.Value.x); }
		else { m.SetAOMap(nullptr); }

		if (!packedPath.empty()) {
			cfg.Texture = LoadTexture(packedPath, cfg.Texture, cfg.Path);
			cfg.Path = cfg.Texture ? packedPath : "";
			cfg.Enabled = cfg.Texture != nullptr;
		}
		else {
			cfg.Enabled = false;
		}
		m.SetLayeredTextureConfig(cfg);

		if (spec.IsTexture) { m.SetSpecularMap(LoadTexture(spec.Path, m.GetSpecularMap(), m.GetSpecularPath())); m.SetSpecularMultiplier(spec.Value.x); }
		else { m.SetSpecularMap(nullptr); m.SetSpecular(spec.Value.x); }

		// ---- Emission ----
		Source emission = get("Emission", "Emission Color");
		m.SetEmissionMap(emission.IsTexture ? LoadColorTexture(emission.Path, m.GetEmissionMap(), m.GetEmissionPath()) : nullptr);
		m.SetEmissionColor(glm::vec3(emission.Value));
		m.SetEmissionIntensity(get("Emission Strength", "Emission Strength").Value.x);

		// ---- Subsurface ----
		m.SetSubsurfaceColor(glm::vec3(get("Subsurface Color", "Subsurface Color").Value));
		m.SetSubsurfaceAmount(get("Subsurface", "Subsurface Weight").Value.x);

		return warnings;
	}

} // namespace Lunex::MaterialGraph
