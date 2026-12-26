#include "stpch.h"
#include "ShaderEditorPanel.h"

#include "ContentBrowser/AssetFileOperations.h"
#include "Project/ProjectManager.h"

#include "Core/JobSystem/JobSystem.h"
#include "ImGui/ImGuiLayer.h"
#include "Log/Log.h"
#include "UI/Controls/UIButton.h"
#include "UI/Controls/UIText.h"
#include "UI/Input/ShortcutScopes.h"
#include "UI/Input/Shortcuts.h"
#include "UI/UICore.h"

#include <imgui.h>

#include <fstream>
#include <sstream>

namespace Lunex {

	namespace {
		// What a shader can use: for the reference and for the colours
		struct Help { const char* Group; const char* Text; const char* About; const char* Write; int Kinds; };   // Kinds: 1 lighting, 2 post, 4 surface
		constexpr Help kHelp[] = {
			{ "What You Write", "light(s, l)", "What one light adds to a surface", "vec3 light(Surface s, LightRay l) {\n\treturn StandardLight(s, l);\n}\n", 1 },
			{ "What You Write", "ambient(s, around, reflected)", "What comes from everywhere else", "vec3 ambient(Surface s, vec3 around, vec3 reflected) {\n\treturn s.Color * (1.0 - s.Metallic) * around * s.Occlusion + reflected;\n}\n", 1 },
			{ "What You Write", "finish(s, color)", "The last word on the colour, after every light", "vec3 finish(Surface s, vec3 color) {\n\treturn color;\n}\n", 1 },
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

		bool IsAny(const std::string& word, std::initializer_list<const char*> of) { return std::any_of(of.begin(), of.end(), [&](const char* w) { return word == w; }); }

		UI::CodeWord KindOf(const std::string& word) {
			static const std::unordered_set<std::string> keywords = { "shader", "uniform", "const", "in", "out", "inout", "if", "else", "for", "while", "do", "return", "break", "continue", "discard", "struct", "switch", "case", "default", "true", "false",
				"range", "color", "lighting", "post", "surface", "hdr" };
			static const std::unordered_set<std::string> types = { "void", "float", "int", "uint", "bool", "vec2", "vec3", "vec4", "ivec2", "ivec3", "ivec4", "uvec2", "uvec3", "uvec4", "mat2", "mat3", "mat4", "sampler2D", "Surface", "LightRay", "Material" };
			static const std::unordered_set<std::string> known = [] {
				std::unordered_set<std::string> names = { "SUN", "POINT", "SPOT", "AREA", "PI", "light", "ambient", "finish",
					"abs", "sign", "floor", "ceil", "round", "fract", "mod", "min", "max", "clamp", "mix", "step", "smoothstep", "length", "distance", "dot", "cross", "normalize", "reflect", "refract", "pow", "exp", "log", "exp2", "log2", "sqrt",
					"sin", "cos", "tan", "asin", "acos", "atan", "radians", "degrees", "texture", "textureLod", "textureSize", "dFdx", "dFdy", "fwidth" };
				for (const Help& h : kHelp) {
					const std::string name = std::string(h.Text).substr(0, std::string_view(h.Text).find('('));
					if (std::isupper(static_cast<unsigned char>(name[0])) && std::string_view(h.Group) != "Values For The Inspector") names.insert(name);
				}
				return names;
			}();
			if (keywords.contains(word)) return UI::CodeWord::Keyword;
			if (types.contains(word)) return UI::CodeWord::Type;
			return known.contains(word) ? UI::CodeWord::Known : UI::CodeWord::Plain;
		}
	}

	void ShaderEditorPanel::Open(const std::filesystem::path& path, int line) {
		if (!s_Instance) return;
		ShaderEditorPanel& self = *s_Instance;
		const std::filesystem::path at = path.lexically_normal();
		Document* found = nullptr;
		for (auto& d : self.m_Documents) if (d->Path == at) found = d.get();
		if (!found) {
			auto made = std::make_unique<Document>();
			made->Path = at;
			if (!self.Load(*made)) return;
			found = self.m_Documents.emplace_back(std::move(made)).get();
			found->Editor.Kind = [found](const std::string& word) { return found->Names.contains(word) ? UI::CodeWord::Mine : KindOf(word); };
		}
		found->Open = true;
		if (line > 0) found->Editor.GoTo(line);
		self.m_Select = found;
		self.m_Focus = 3;
	}

	bool ShaderEditorPanel::Load(Document& d) {
		std::ifstream in(d.Path, std::ios::binary);
		if (!in) { LNX_LOG_ERROR("Could not open {0}", d.Path.string()); return false; }
		std::ostringstream text;
		text << in.rdbuf();
		d.Text = text.str();
		if (d.Text.rfind("\xEF\xBB\xBF", 0) == 0) d.Text.erase(0, 3);
		std::erase(d.Text, '\r');
		d.Saved = d.Shown = d.Text;
		d.Editor.Replaced();
		std::error_code error;
		d.Time = std::filesystem::last_write_time(d.Path, error);
		d.Changed = 1e-3;   // (checked at once)
		return true;
	}

	void ShaderEditorPanel::Save(Document& d) {
		std::ofstream out(d.Path, std::ios::binary | std::ios::trunc);
		out << d.Text;
		out.close();
		if (!out) { LNX_LOG_ERROR("Could not save {0}", d.Path.string()); return; }
		d.Saved = d.Shown = d.Text;
		std::error_code error;
		d.Time = std::filesystem::last_write_time(d.Path, error);
		ShaderFiles::Update(d.Path.string());
	}

	void ShaderEditorPanel::Work(Document& d) {
		if (d.Checking && d.Checking->Done.load(std::memory_order_acquire)) {
			ShaderFile::Checked result = std::move(d.Checking->Result);
			d.Checking.reset();
			d.Marks.clear();
			for (const ShaderMessage& e : result.Errors) d.Marks.push_back({ e.Line, e.Text });
			std::unordered_set<std::string> names;
			d.Kind = result.Code->Kind;
			for (const ShaderValue& v : result.Code->Values) names.insert(v.Name);
			if (names != d.Names) { d.Names = std::move(names); d.Editor.Recolor(); }
			if (m_Live && d.Changed == 0.0 && d.Text != d.Shown) {
				d.Shown = d.Text;
				ShaderFiles::Show(d.Path.string(), std::move(result));
			}
		}
		// A moment after the last key
		if (d.Changed > 0.0 && !d.Checking && ImGui::GetTime() - d.Changed > 0.25) {
			d.Changed = 0.0;
			d.Checking = std::make_shared<Check>();
			const auto work = [check = d.Checking, text = d.Text] {
				check->Result = ShaderFiles::Check(text);
				check->Done.store(true, std::memory_order_release);
			};
			if (JobSystem::IsInitialized()) JobSystem::Get().ScheduleIO(work);
			else work();
		}
		// Changed by another program: taken, unless there is something here that would be lost
		std::error_code error;
		const auto time = std::filesystem::last_write_time(d.Path, error);
		if (!error && time != d.Time) {
			d.Time = time;
			if (!d.Dirty()) Load(d);
			else LNX_LOG_WARN("{0} has changed on disk too: saving keeps what is in the editor", d.Path.filename().string());
		}
	}

	void ShaderEditorPanel::DrawToolbar(Document& d) {
		using namespace UI;
		if (Button("Save", d.Dirty() ? ButtonVariant::Primary : ButtonVariant::Default, ButtonSize::Small)) Save(d);
		ImGui::SameLine();
		ImGui::BeginDisabled(!d.Dirty());
		if (Button("Undo All", ButtonVariant::Default, ButtonSize::Small)) {
			d.Text = d.Shown = d.Saved;
			d.Changed = ImGui::GetTime();
			ShaderFiles::Reload(d.Path.string());
		}
		if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("Back to the file as it was saved");
		ImGui::EndDisabled();
		ImGui::SameLine();
		if (ImGui::Checkbox("Live", &m_Live)) {
			if (m_Live) d.Changed = ImGui::GetTime();
			else if (d.Shown != d.Saved) {
				d.Shown = d.Saved;
				ShaderFiles::Reload(d.Path.string());
			}
		}
		if (ImGui::IsItemHovered()) ImGui::SetTooltip("The viewport shows what is written, before it is saved");
		ImGui::SameLine();
		ImGui::Checkbox("Reference", &m_Reference);
		if (d.Kind == ShaderKind::Surface) {
			ImGui::SameLine();
			if (Button("Make Material", ButtonVariant::Default, ButtonSize::Small)) {
				if (d.Dirty()) Save(d);
				if (const auto made = AssetFiles::CreateMaterialFromShader(d.Path); !made.empty()) { ProjectManager::RefreshAssetDatabase(); if (m_OnMaterialMade) m_OnMaterialMade(made); }
			}
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("A material that looks as this says: drag it onto any object");
		}
		ImGui::SameLine(0.0f, 18.0f);
		ImGui::AlignTextToFramePadding();
		if (d.Checking || d.Changed > 0.0) TextStyled("Compiling...", TextVariant::Muted);
		else if (d.Marks.empty()) TextStyled("It works", TextVariant::Success);
		else {
			char text[96];
			std::snprintf(text, sizeof(text), d.Marks.size() == 1 ? "1 error: the last version that worked is still shown" : "%d errors: the last version that worked is still shown", static_cast<int>(d.Marks.size()));
			TextStyled(text, TextVariant::Danger);
		}
		char at[48];
		std::snprintf(at, sizeof(at), "Line %d, column %d", d.Editor.Line(), d.Editor.Column());
		ImGui::SameLine();
		const float width = ImGui::CalcTextSize(at).x;
		if (ImGui::GetContentRegionAvail().x > width + 8.0f) {
			ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - width);
			TextStyled(at, TextVariant::Muted);
		}
		else ImGui::NewLine();
	}

	void ShaderEditorPanel::DrawProblems(Document& d) {
		if (!ImGui::BeginChild("##problems", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Borders)) { ImGui::EndChild(); return; }
		for (size_t i = 0; i < d.Marks.size(); i++) {
			const UI::CodeMark& m = d.Marks[i];
			ImGui::PushID(static_cast<int>(i));
			const std::string text = m.Line > 0 ? "Line " + std::to_string(m.Line) + ": " + m.Text : m.Text;
			ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(255, 140, 130, 255));
			if (ImGui::Selectable(text.c_str()) && m.Line > 0) d.Editor.GoTo(m.Line);
			ImGui::PopStyleColor();
			ImGui::PopID();
		}
		ImGui::EndChild();
	}

	void ShaderEditorPanel::DrawReference(Document& d, float width) {
		if (!ImGui::BeginChild("##reference", ImVec2(width, 0.0f), ImGuiChildFlags_Borders)) { ImGui::EndChild(); return; }
		ImGui::SetNextItemWidth(-1.0f);
		ImGui::InputTextWithHint("##search", "Search what you can use...", m_Search, sizeof(m_Search));
		const char* group = nullptr;
		bool shown = true;
		const int kind = d.Kind == ShaderKind::Surface ? 4 : d.Kind == ShaderKind::Post ? 2 : 1;
		std::string what = m_Search;
		const auto lower = [](std::string s) { for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c))); return s; };
		what = lower(what);
		for (const Help& h : kHelp) {
			if (!(h.Kinds & kind)) continue;
			if (!what.empty() && lower(std::string(h.Text) + " " + h.About).find(what) == std::string::npos) continue;
			if (!group || std::string_view(group) != h.Group) {
				group = h.Group;
				if (!what.empty()) ImGui::SetNextItemOpen(true);
				shown = ImGui::CollapsingHeader(group, ImGuiTreeNodeFlags_DefaultOpen);
			}
			if (!shown) continue;
			ImGui::PushID(&h);
			ImGui::PushFont(ImGuiLayer::Fonts().Mono, 13.0f);
			const bool picked = ImGui::Selectable(h.Text);
			ImGui::PopFont();
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s%sClick to write it where the cursor is:\n\n%s", h.About, *h.About ? "\n" : "", h.Write);
			if (picked) {
				d.Editor.Insert(d.Text, h.Write);
				d.Changed = ImGui::GetTime();
			}
			ImGui::PopID();
		}
		ImGui::EndChild();
	}

	void ShaderEditorPanel::OnImGuiRender() {
		if (m_Documents.empty()) return;
		// Under the viewport the first time, which goes on being seen with the inspector
		const ImGuiViewport* screen = ImGui::GetMainViewport();
		ImGui::SetNextWindowPos(ImVec2(screen->Pos.x + screen->Size.x * 0.235f, screen->Pos.y + screen->Size.y * 0.47f), ImGuiCond_FirstUseEver);
		ImGui::SetNextWindowSize(ImVec2(screen->Size.x * 0.5f, screen->Size.y * 0.5f), ImGuiCond_FirstUseEver);
		if (m_Focus > 0) { ImGui::SetNextWindowFocus(); m_Focus--; }
		bool open = true;
		if (ImGui::Begin("Shader Editor###ShaderEditor", &open)) {
			Shortcuts::ActivateIfFocused(ShortcutScope::ShaderEditor);
			if (m_Current && Shortcuts::Pressed("ShaderEditor.Save")) Save(*m_Current);
			if (ImGui::BeginTabBar("##files", ImGuiTabBarFlags_AutoSelectNewTabs | ImGuiTabBarFlags_FittingPolicyScroll)) {
				Document* const select = m_Select;
				m_Select = nullptr;
				for (auto& holder : m_Documents) {
					Document& d = *holder;
					const std::string title = d.Path.stem().string() + "###" + d.Path.string();
					const ImGuiTabItemFlags flags = (d.Dirty() ? ImGuiTabItemFlags_UnsavedDocument : 0) | (&d == select ? ImGuiTabItemFlags_SetSelected : 0);
					if (!ImGui::BeginTabItem(title.c_str(), &d.Open, flags)) continue;
					m_Current = &d;
					DrawToolbar(d);
					const float side = m_Reference ? std::min(290.0f, ImGui::GetContentRegionAvail().x * 0.4f) : 0.0f;
					const float below = d.Marks.empty() ? 0.0f : ImGui::GetTextLineHeightWithSpacing() * (std::min<size_t>(d.Marks.size(), 4) + 1.0f);
					ImGui::BeginChild("##code", ImVec2(m_Reference ? -side - ImGui::GetStyle().ItemSpacing.x : 0.0f, 0.0f));
					if (d.Editor.Draw("code", d.Text, d.Marks, ImVec2(0.0f, below > 0.0f ? -below : 0.0f))) d.Changed = ImGui::GetTime();
					if (below > 0.0f) DrawProblems(d);
					ImGui::EndChild();
					if (m_Reference) { ImGui::SameLine(); DrawReference(d, 0.0f); }
					ImGui::EndTabItem();
				}
				ImGui::EndTabBar();
			}
		}
		ImGui::End();

		for (auto& d : m_Documents) {
			Work(*d);
			if ((!open || !d->Open) && d->Dirty()) Save(*d);   // like the other editors
		}
		std::erase_if(m_Documents, [&](const auto& d) { return !open || !d->Open; });
		if (std::none_of(m_Documents.begin(), m_Documents.end(), [&](const auto& d) { return d.get() == m_Current; })) m_Current = nullptr;
	}

}
