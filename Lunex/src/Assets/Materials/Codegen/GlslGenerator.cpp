#include "stpch.h"
#include "GlslGenerator.h"
#include "NodeEmitterRegistry.h"

#include "Assets/Materials/MaterialGraph.h"
#include "Assets/Materials/MaterialExpressionNodes.h"

#include <algorithm>

namespace Lunex::MaterialGraph::Codegen {

	using namespace Graph;

	GlslGenerator::GlslGenerator(const NodeGraph& graph, CompiledGraph& out) : m_Graph(graph), m_Out(out), m_Body(m_OwnBody) {}

	GlslGenerator::GlslGenerator(const NodeGraph& graph, CompiledGraph& out, std::string& body, const Bindings* inputs)
		: m_Graph(graph), m_Out(out), m_Body(body), m_GroupInputs(inputs) {}

	std::string GlslGenerator::Surface() {
		if (const Node* out = FindOutput(m_Graph)) {
			std::string surface = In(*out, "Surface", T::BSDF);
			// The Volume of a World Output is the medium of the world (WorldVolume), not part of the sky
			if (out->TypeName != MaterialOutput) return surface;
			const Pin* volume = out->FindInput("Volume");
			if (volume && m_Graph.GetLinkInto(volume->PinID)) {
				// Without a surface the boundary is invisible (Blender)
				const Pin* sp = out->FindInput("Surface");
				const bool only = !sp || !m_Graph.GetLinkInto(sp->PinID);
				Line("LnxBSDF lnx_body = " + surface + ";");
				if (only) Line("lnx_body.BaseColor = vec3(1.0); lnx_body.Specular = 0.0; lnx_body.Roughness = 0.0; lnx_body.Transmission = 1.0; lnx_body.Refract = 0.0; lnx_body.IOR = 1.0;");
				Line("LnxBSDF lnx_inside = " + In(*out, "Volume", T::BSDF) + ";");
				Line("lnx_body.VolAbsorption = lnx_inside.VolAbsorption; lnx_body.VolScatter = lnx_inside.VolScatter; lnx_body.VolEmission = lnx_inside.VolEmission; lnx_body.VolG = lnx_inside.VolG;");
				surface = "lnx_body";
				Transmission |= only;
			}
			const Pin* disp = out->FindInput("Displacement");
			if (!disp || !m_Graph.GetLinkInto(disp->PinID)) return surface;
			Line("LnxBSDF lnx_surface = " + surface + ";");
			Line("lnx_surface.Normal = lnx_bump(1.0, 1.0, dot(" + In(*out, "Displacement", T::Vec3) + ", LNX_NORMAL), normalize(lnx_surface.Normal), false);");
			return "lnx_surface";
		}
		if (const Node* legacy = m_Graph.FindNodeByType(OutputNode))
			return LegacyOutput(*legacy);
		m_Out.Errors.push_back("The graph has no output node");
		return "lnx_bsdf_default()";
	}

	std::string GlslGenerator::PreviewExpr(const Node& n) {
		Emit(n);
		for (const auto& o : n.Outputs) {
			if (o.Name == NewSocketPin) continue;
			auto it = m_OutVars.find(o.PinID);
			if (it == m_OutVars.end()) continue;
			const T type = m_OutTypes[o.PinID];
			if (type == T::BSDF) return "vec4(" + it->second + ".BaseColor + " + it->second + ".Emission, 1.0)";
			if (type == T::Vec3 && o.Type == PinType::Vec3) return "vec4(" + it->second + ", 1.0)";
			return Conv(it->second, type, T::Vec4);
		}
		return "vec4(0.0, 0.0, 0.0, 1.0)";
	}

	int GlslGenerator::AddParam(const ParamRef& ref) {
		m_Out.Params.push_back(ref);
		const int slot = static_cast<int>(m_Out.Params.size());   // slot 0 is time
		if (slot >= kMaxGraphParams && m_Out.Errors.empty())
			m_Out.Errors.push_back("Too many constant values in the graph (max " + std::to_string(kMaxGraphParams - 1) + ")");
		return slot;
	}

	std::string GlslGenerator::ParamExpr(int slot, T t) {
		const std::string base = "u_GraphParams[" + std::to_string(std::min(slot, kMaxGraphParams - 1)) + "]";
		switch (t) {
			case T::Float: return base + ".x";
			case T::Vec2: return base + ".xy";
			case T::Vec3: return base + ".xyz";
			default: return base;
		}
	}

	int GlslGenerator::AddTexture(const std::string& path, bool color) {
		for (size_t i = 0; i < m_Out.TexturePaths.size(); i++)
			if (m_Out.TexturePaths[i] == path && (m_Out.TextureColors[i] != 0) == color) return static_cast<int>(i);
		if (static_cast<int>(m_Out.TexturePaths.size()) >= kMaxGraphTextures) {
			m_Out.Errors.push_back("Too many image textures (max " + std::to_string(kMaxGraphTextures) + ")");
			return -1;
		}
		m_Out.TexturePaths.push_back(path);
		m_Out.TextureColors.push_back(color ? 1 : 0);
		return static_cast<int>(m_Out.TexturePaths.size()) - 1;
	}

	std::string GlslGenerator::Prop(const Node& n, const char* key, const char* fallback) {
		auto it = n.Properties.find(key);
		return it != n.Properties.end() ? it->second : fallback;
	}

	int GlslGenerator::Op(const Node& n, const char* key) {
		const NodeTypeInfo* info = m_Graph.GetTypeInfo(n.TypeName);
		if (!info) return 0;
		const std::string value = Prop(n, key);
		for (const auto& e : info->Enums) {
			if (e.Key != key) continue;
			for (size_t i = 0; i < e.Options.size(); i++) if (e.Options[i] == value) return static_cast<int>(i);
		}
		return 0;
	}

	bool GlslGenerator::Toggle(const Node& n, const char* key) { return Prop(n, key, "0") == "1"; }

	bool GlslGenerator::PinActive(const Node& n, const char* name, float threshold, bool greater) {
		const Pin* p = n.FindInput(name);
		if (!p) return false;
		if (m_Graph.GetLinkInto(p->PinID)) return true;
		return greater ? p->DefaultValue.x > threshold : p->DefaultValue.x < threshold;
	}

	std::string GlslGenerator::Curve(const Node& n, const std::string& key, const std::string& x) {
		auto it = n.Properties.find(key);
		const auto points = ParseCurve(it != n.Properties.end() ? it->second : "");
		std::vector<std::string> P;
		for (int i = 0; i < static_cast<int>(points.size()); i++) {
			ParamRef ref{ n.NodeID, 0, i, false };
			ref.Curve = key;
			P.push_back(ParamExpr(AddParam(ref), T::Vec4));
		}
		const std::string v = "n" + std::to_string(n.NodeID) + "_cv" + std::to_string(m_CurveCounter++);
		Line("float " + v + " = " + P[0] + ".y;");
		Line("{ float cx = " + x + ";");
		for (size_t i = 0; i + 1 < P.size(); i++) Line("if (cx > " + P[i] + ".x) " + v + " = lnx_hermite(" + P[i] + ", " + P[i + 1] + ", cx);");
		Line("if (cx >= " + P.back() + ".x) " + v + " = " + P.back() + ".y; }");
		return v;
	}

	std::string GlslGenerator::Var(const Node& n, const std::string& outName) {
		for (size_t i = 0; i < n.Outputs.size(); i++)
			if (n.Outputs[i].Name == outName) return "n" + std::to_string(n.NodeID) + "_" + std::to_string(i);
		return "n" + std::to_string(n.NodeID) + "_x";
	}

	void GlslGenerator::Decl(const Node& n, const std::string& outName, T type, const std::string& expr) {
		const Pin* pin = n.FindOutput(outName);
		const std::string var = Var(n, outName);
		m_Body += "\t" + std::string(GL(type)) + " " + var + " = " + expr + ";\n";
		if (pin) { m_OutVars[pin->PinID] = var; m_OutTypes[pin->PinID] = type; }
	}

	void GlslGenerator::Line(const std::string& code) { m_Body += "\t" + code + "\n"; }

	std::string GlslGenerator::In(const Node& n, const char* name, T want, const char* implicitExpr, T implicitType) {
		const Pin* pin = n.FindInput(name);
		if (!pin) return Conv("0.0", T::Float, want);

		if (m_Graph.GetLinkInto(pin->PinID)) {
			const auto [src, srcPin] = m_Graph.GetSource(pin->PinID);   // reroutes walked through
			if (src && srcPin) {
				Emit(*src);
				auto it = m_OutVars.find(srcPin->PinID);
				if (it != m_OutVars.end()) return Conv(it->second, m_OutTypes[srcPin->PinID], want);
			}
		}

		if (want == T::BSDF || pin->Type == PinType::Shader) return "lnx_bsdf_default()";
		if (implicitExpr) return Conv(implicitExpr, implicitType, want);
		if (pin->HideValue) {
			if (pin->Type == PinType::Vec3) return Conv("LNX_NORMAL", T::Vec3, want);
			return Conv("0.0", T::Float, want);
		}
		const int slot = AddParam({ n.NodeID, pin->PinID });
		// Instances / scripts can override every unlinked Principled socket by its name ("Roughness"...)
		if (n.TypeName == PrincipledBSDF || n.TypeName == ShaderFileNode) m_Out.NamedParams.try_emplace(pin->Name, slot);
		return Conv(ParamExpr(slot, TypeOf(pin->Type)), TypeOf(pin->Type), want);
	}

	bool GlslGenerator::Visible(const Node& n, const char* pinName) {
		const NodeTypeInfo* info = m_Graph.GetTypeInfo(n.TypeName);
		const Pin* p = n.FindInput(pinName);
		return !(info && info->PinVisible && p) || info->PinVisible(n, *p);
	}

	void GlslGenerator::Emit(const Node& root) {
		if (m_Done.count(root.NodeID)) return;
		struct Frame { const Node* N; size_t Input; };
		std::vector<Frame> stack;
		auto push = [&](const Node& n) {
			if (!m_Visiting.insert(n.NodeID).second) {
				m_Out.Errors.push_back("The graph contains a cycle (" + n.Title + ")");
				return false;
			}
			stack.push_back({ &n, 0 });
			return true;
		};
		if (!push(root)) return;
		while (!stack.empty()) {
			const Node& n = *stack.back().N;
			if (stack.back().Input < n.Inputs.size()) {
				const Pin& pin = n.Inputs[stack.back().Input++];
				const NodeTypeInfo* info = m_Graph.GetTypeInfo(n.TypeName);
				if (info && info->PinVisible && !info->PinVisible(n, pin)) continue;
				const auto [src, srcPin] = m_Graph.GetSource(pin.PinID);
				if (src && srcPin && !m_Done.count(src->NodeID)) push(*src);
				continue;
			}
			EmitNode(n);
			m_Visiting.erase(n.NodeID);
			m_Done.insert(n.NodeID);
			stack.pop_back();
		}
	}

	void GlslGenerator::EmitNode(const Node& n) {
		const std::string& t = n.TypeName;

		// ---------------- Groups ----------------
		if (t == GroupType) {
			EmitGroup(n);
			return;
		}
		if (t == GroupInputType) {
			for (const auto& o : n.Outputs) {
				if (o.Name == NewSocketPin) continue;
				const T type = TypeOf(o.Type);
				std::string expr = Conv("0.0", T::Float, type);
				if (m_GroupInputs) {
					auto it = m_GroupInputs->find(o.Name);
					if (it != m_GroupInputs->end()) expr = Conv(it->second.first, it->second.second, type);
				}
				Decl(n, o.Name, type, expr);
			}
			return;
		}
		if (t == RerouteType || t == GroupOutputType) {
			for (const auto& o : n.Outputs) Decl(n, o.Name, TypeOf(o.Type), Conv("0.0", T::Float, TypeOf(o.Type)));
			return;
		}

		if (NodeEmitter emit = NodeEmitterRegistry::Get().Find(t)) {
			emit(*this, n);
			return;
		}
		if (const ExprNode* expr = FindExpressionNode(t)) {
			EmitExpression(n, *expr);
			return;
		}

		m_Out.Errors.push_back("Node type not supported by the shader compiler: " + n.Title);
		for (const auto& out : n.Outputs) Decl(n, out.Name, TypeOf(out.Type), Conv("0.0", T::Float, TypeOf(out.Type)));
	}

	void GlslGenerator::EmitGroup(const Node& n) {
		if (!n.Subgraph) {
			for (const auto& o : n.Outputs) Decl(n, o.Name, TypeOf(o.Type), Conv("0.0", T::Float, TypeOf(o.Type)));
			return;
		}
		Bindings bindings;
		for (size_t i = 0; i < n.Inputs.size(); i++) {
			const Pin& in = n.Inputs[i];
			const T type = TypeOf(in.Type);
			const std::string var = "n" + std::to_string(n.NodeID) + "_in" + std::to_string(i);
			Line(std::string(GL(type)) + " " + var + " = " + In(n, in.Name.c_str(), type) + ";");
			bindings[in.Name] = { var, type };
		}
		GlslGenerator child(*n.Subgraph, m_Out, m_Body, &bindings);
		const Node* groupOut = n.Subgraph->FindNodeByType(GroupOutputType);
		for (const auto& o : n.Outputs) {
			const T type = TypeOf(o.Type);
			const std::string expr = groupOut ? child.In(*groupOut, o.Name.c_str(), type) : Conv("0.0", T::Float, type);
			Decl(n, o.Name, type, expr);
		}
		Transmission |= child.Transmission;
		PartialAlpha |= child.PartialAlpha;
		CutAlpha |= child.CutAlpha;
		ShaderToRGB |= child.ShaderToRGB;
	}

	void GlslGenerator::EmitExpression(const Node& n, const ExprNode& expr) {
		const std::string dataType = Prop(n, "Data Type", "Float");
		const T poly = dataType == "Vector" ? T::Vec3 : dataType == "Color" ? T::Vec4 : T::Float;
		auto typeOf = [&](char c) { return c == 'v' ? T::Vec3 : c == 'c' ? T::Vec4 : c == 'p' ? poly : T::Float; };
		// Inputs into locals: an expression may use them several times
		const std::string id = "n" + std::to_string(n.NodeID);
		std::vector<std::pair<std::string, std::string>> subst = { { "${id}", id }, { "${T}", GL(poly) } };
		int index = 0;
		for (const auto& i : expr.Inputs) {
			const std::string pin = i.Type == 'p' ? PolyPinName(i.Name, dataType) : i.Name;
			const T want = typeOf(i.Type);
			const std::string value = In(n, pin.c_str(), want, i.Implicit.empty() ? nullptr : i.Implicit.c_str(), i.Implicit.empty() ? T::Vec3 : want);
			const std::string local = id + "_in" + std::to_string(index++);
			Line(std::string(GL(want)) + " " + local + " = " + value + ";");
			subst.push_back({ "${" + i.Name + "}", local });
		}
		auto expand = [&](std::string s) {
			for (const auto& [key, value] : subst)
				for (size_t at = s.find(key); at != std::string::npos; at = s.find(key, at + value.size())) s.replace(at, key.size(), value);
			return s;
		};
		if (!expr.Prelude.empty()) Line(expand(expr.Prelude));
		for (const auto& o : expr.Outputs)
			Decl(n, o.Type == 'p' ? PolyPinName(o.Name, dataType) : o.Name, typeOf(o.Type), expand(o.Expr));
	}

	void GlslGenerator::RegisterOut(const Node& n, const char* outName, T type) {
		if (const Pin* pin = n.FindOutput(outName)) {
			m_OutVars[pin->PinID] = Var(n, outName);
			m_OutTypes[pin->PinID] = type;
		}
	}

	void GlslGenerator::RegisterName(const Node& n, int slot) {
		const std::string name = Prop(n, "Name");
		if (!name.empty()) m_Out.NamedParams[name] = slot;
	}

	std::string GlslGenerator::LegacyOutput(const Node& n) {
		const std::string b = "legacy_out";
		std::string code = "LnxBSDF " + b + " = lnx_bsdf_default();\n";
		code += "\t" + b + ".BaseColor = " + In(n, "Base Color", T::Vec3) + ";\n";
		code += "\t" + b + ".Metallic = clamp(" + In(n, "Metallic", T::Float) + ", 0.0, 1.0);\n";
		code += "\t" + b + ".Roughness = clamp(" + In(n, "Roughness", T::Float) + ", 0.0, 1.0);\n";
		code += "\t" + b + ".Specular = clamp(" + In(n, "Specular", T::Float) + ", 0.0, 1.0);\n";
		code += "\t" + b + ".Alpha = 1.0;\n";
		const Pin* normal = n.FindInput("Normal");
		code += "\t" + b + ".Normal = " + ((normal && m_Graph.GetLinkInto(normal->PinID))
			? "lnx_normal_map(" + In(n, "Normal", T::Vec4) + ", " + In(n, "Normal Strength", T::Float) + ")"
			: std::string("LNX_NORMAL")) + ";\n";
		code += "\t" + b + ".AO = clamp(" + In(n, "Ambient Occlusion", T::Float) + ", 0.0, 1.0);\n";
		code += "\t" + b + ".Subsurface = vec4(" + In(n, "Subsurface Color", T::Vec3) + ", " + In(n, "Subsurface", T::Float) + ");\n";
		code += "\t" + b + ".Emission = " + In(n, "Emission", T::Vec3) + " * " + In(n, "Emission Strength", T::Float) + ";";
		Line(code);
		return b;
	}

}
