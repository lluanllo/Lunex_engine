#include "stpch.h"
#include "Panels/Properties/Inspectors.h"

#include "Panels/ContentBrowser/ShaderTemplates.h"
#include "Panels/ContentBrowser/AssetFileOperations.h"
#include "Project/Project.h"
#include "Renderer/Pipeline/RenderPipeline.h"
#include "Renderer/Style/ShaderFiles.h"
#include "Renderer/Style/StyleFrame.h"
#include "Scene/Components.h"
#include "Scene/Scene.h"
#include "UI/Components/ComponentDrawer.h"
#include "UI/Controls/PickerMenu.h"
#include "UI/Controls/PropertyFields.h"
#include "UI/LunexUI.h"

#include <imgui.h>

// Render Style: the shaders of the user that light the scene and change its image, with the values of each one

namespace Lunex::Inspectors {

	namespace {
		// LineHeight -> Line Height
		std::string Spaced(const std::string& name) {
			std::string out;
			for (size_t i = 0; i < name.size(); i++) {
				if (i && std::isupper(static_cast<unsigned char>(name[i])) && std::islower(static_cast<unsigned char>(name[i - 1]))) out += ' ';
				out += name[i] == '_' ? ' ' : name[i];
			}
			return out;
		}

		void DrawValue(const ShaderValue& v, ShaderUse& use) {
			using namespace UI;
			const std::string label = Spaced(v.Name);
			const char* help = v.Help.empty() ? nullptr : v.Help.c_str();
			if (v.Kind == ShaderValue::Type::Texture) {
				std::string path = use.Textures.contains(v.Name) ? use.Textures[v.Name] : std::string();
				if (PropertyAssetPath(label.c_str(), path, { ".png", ".jpg", ".jpeg", ".bmp", ".tga" })) {
					if (path.empty()) use.Textures.erase(v.Name);
					else use.Textures[v.Name] = path;
				}
				return;
			}
			const auto it = use.Values.find(v.Name);
			glm::vec4 value = it != use.Values.end() ? it->second : v.Default;
			const bool range = v.Range.x < v.Range.y;
			bool changed = false;
			switch (v.Kind) {
				case ShaderValue::Type::Float:
					changed = range ? PropertySlider(label, value.x, v.Range.x, v.Range.y, "%.3g", help) : PropertyFloat(label, value.x, 0.01f, 0.0f, 0.0f, help);
					break;
				case ShaderValue::Type::Int: {
					int whole = static_cast<int>(std::lround(value.x));
					changed = PropertyInt(label, whole, 0.1f, static_cast<int>(v.Range.x), static_cast<int>(v.Range.y), help);
					value.x = static_cast<float>(whole);
					break;
				}
				case ShaderValue::Type::Bool: {
					bool on = value.x != 0.0f;
					changed = PropertyCheckbox(label, on, help);
					value.x = on ? 1.0f : 0.0f;
					break;
				}
				case ShaderValue::Type::Vec2: {
					glm::vec2 two(value);
					changed = PropertyVec2(label, two, 0.01f, help);
					value = glm::vec4(two, 0.0f, 0.0f);
					break;
				}
				case ShaderValue::Type::Vec3:
					if (v.Color) {
						Color3 color{ value.r, value.g, value.b };
						changed = PropertyColor(label, color, help);
						value = { color.r, color.g, color.b, 0.0f };
					}
					else {
						glm::vec3 three(value);
						changed = PropertyVec3(label, three, 0.01f, help);
						value = glm::vec4(three, 0.0f);
					}
					break;
				default: changed = PropertyRGBA(label.c_str(), value); break;
			}
			if (!changed) return;
			if (value == v.Default) use.Values.erase(v.Name);   // (it follows the file again)
			else use.Values[v.Name] = value;
		}

		// The errors and the values of a shader. False when it is not one of `kind`
		void DrawShader(ShaderUse& use, ShaderKind kind) {
			using namespace UI;
			const Ref<ShaderFile> file = ShaderFiles::Get(use.Shader);
			if (!file) return;
			if (!file->Errors().empty()) {
				const ShaderMessage& e = file->Errors().front();
				TextWrapped((e.Line > 0 ? "Line " + std::to_string(e.Line) + ": " + e.Text : e.Text) + (file->Good() ? " (the last version that worked is used)" : ""), TextVariant::Danger);
			}
			else if (file->Good() && file->Good()->Kind != kind) {
				TextWrapped(kind == ShaderKind::Lighting ? "This shader does not light the scene: it starts by \"shader post;\". Add it below, as an effect." : "This shader is not an effect: it needs to start by \"shader post;\".", TextVariant::Warning);
				return;
			}
			if (file->Good()) for (const ShaderValue& v : file->Good()->Values) DrawValue(v, use);
		}

		// The shaders there are to choose from: those that come with the engine, those of the project and a new one
		bool PickShader(const char* popup, ShaderKind kind, std::string& path) {
			using namespace UI;
			static std::vector<ShaderTemplates::InProject> s_Project;
			static ImGuiID s_For = 0;
			if (!PickerMenu::Begin(popup)) {
				if (s_For == ImGui::GetID(popup)) s_For = 0;
				return false;
			}
			if (s_For != ImGui::GetID(popup)) { s_For = ImGui::GetID(popup); s_Project = ShaderTemplates::Find(); }
			const ImU32 color = IM_COL32(170, 158, 240, 255);
			std::string chosen;
			bool open = false;
			std::vector<PickerItem> items;
			for (const auto& p : s_Project)
				if (p.Kind == kind) items.push_back({ "This Project", std::filesystem::path(p.Path).stem().string(), p.Path, Icon::AssetShader, color, [&chosen, &p] { chosen = p.Path; } });
			for (const auto& t : ShaderTemplates::All())
				if (t.Kind == kind && !t.Blank) items.push_back({ "Ready Made", t.Name, t.Help, Icon::AssetShader, color, [&chosen, &t] { chosen = ShaderTemplates::OfProject(t); } });
			for (const auto& t : ShaderTemplates::All())
				if (t.Kind == kind && t.Blank) items.push_back({ "Write One", t.Name, t.Help, Icon::Pencil, color, [&chosen, &open, &t] { chosen = ShaderTemplates::OfProject(t); open = true; } });
			PickerMenu::Draw(popup, "Which shader?", items);
			PickerMenu::End();
			if (chosen.empty()) return false;
			path = chosen;
			if (open) AssetFiles::OpenCode(Project::ResolveAssetPath(chosen));
			return true;
		}

		void EditCode(const ShaderUse& use) {
			const Ref<ShaderFile> file = ShaderFiles::Get(use.Shader);
			if (file) AssetFiles::OpenCode(file->Path(), file->Errors().empty() ? 0 : file->Errors().front().Line);
		}
	}

	void DrawRenderStyle(Entity entity, InspectorContext&) {
		using namespace UI;
		ComponentDrawer::Draw<RenderStyleComponent>("Render Style", entity, [entity](RenderStyleComponent& c) mutable {
			Scene& scene = *entity.GetScene();
			ShaderFiles::Update();
			if (scene.GetAllEntitiesWith<RenderStyleComponent>().size() > 1) TextWrapped("There is more than one in the scene: only the first one that is on is used.", TextVariant::Warning);
			if (RenderPipelineRegistry::GetRequested() == RenderEngineType::PathTracer && !c.Lighting.Shader.empty())
				TextWrapped("The path tracer keeps its own light: it follows real rays. The effects are seen in it too.", TextVariant::Muted);
			PropertyCheckbox("Enabled", c.Enabled);

			ComponentDrawer::DrawSectionHeader("", "Lighting");
			ComponentDrawer::BeginIndent();
			ImGui::PushID("lighting");
			if (PropertyAssetPath("Shader", c.Lighting.Shader, { ".lushader" })) c.Lighting = { c.Lighting.Shader };
			if (Button(c.Lighting.Shader.empty() ? "Choose A Light..." : "Change...", c.Lighting.Shader.empty() ? ButtonVariant::Primary : ButtonVariant::Default, ButtonSize::Small)) ImGui::OpenPopup("PickLighting");
			if (!c.Lighting.Shader.empty()) {
				ImGui::SameLine();
				if (Button("Edit Code", ButtonVariant::Default, ButtonSize::Small)) EditCode(c.Lighting);
				ImGui::SameLine();
				ImGui::BeginDisabled(c.Lighting.Values.empty());
				if (Button("Reset Values", ButtonVariant::Default, ButtonSize::Small)) c.Lighting.Values.clear();
				ImGui::EndDisabled();
			}
			std::string chosen;
			if (PickShader("PickLighting", ShaderKind::Lighting, chosen)) c.Lighting = { chosen };
			DrawShader(c.Lighting, ShaderKind::Lighting);
			ImGui::PopID();
			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "Effects Over The Image");
			ComponentDrawer::BeginIndent();
			int remove = -1, up = -1;
			for (size_t i = 0; i < c.Effects.size(); i++) {
				ShaderUse& use = c.Effects[i];
				ImGui::PushID(static_cast<int>(i));
				ImGui::Checkbox("##on", &use.Enabled);
				if (ImGui::IsItemHovered()) ImGui::SetTooltip("On or off");
				ImGui::SameLine();
				const float buttons = ImGui::GetFrameHeight() * 4.0f + ImGui::GetStyle().ItemSpacing.x * 4.0f + 12.0f;
				const std::string name = std::filesystem::path(use.Shader).stem().string();
				const bool open = ImGui::TreeNodeEx((name + "###effect").c_str(), ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_FramePadding | ImGuiTreeNodeFlags_AllowOverlap | ImGuiTreeNodeFlags_NoTreePushOnOpen);
				ImGui::SameLine(std::max(ImGui::GetCursorPosX() + 60.0f, ImGui::GetContentRegionMax().x - buttons));
				if (ImGui::Button("Edit")) EditCode(use);
				ImGui::SameLine(0.0f, 4.0f);
				ImGui::BeginDisabled(i == 0);
				if (ImGui::ArrowButton("##up", ImGuiDir_Up)) up = static_cast<int>(i);
				ImGui::EndDisabled();
				if (ImGui::IsItemHovered()) ImGui::SetTooltip("Before the one above: each one is drawn over the result of the one before");
				ImGui::SameLine(0.0f, 4.0f);
				if (ImGui::Button("x", ImVec2(ImGui::GetFrameHeight(), 0.0f))) remove = static_cast<int>(i);
				if (ImGui::IsItemHovered()) ImGui::SetTooltip("Take it away");
				if (open) {
					ImGui::BeginDisabled(!use.Enabled);
					DrawShader(use, ShaderKind::Post);
					ImGui::EndDisabled();
				}
				ImGui::PopID();
			}
			if (up > 0) std::swap(c.Effects[up], c.Effects[up - 1]);
			if (remove >= 0) c.Effects.erase(c.Effects.begin() + remove);
			if (c.Effects.size() < StyleFrame::kMaxEffects) {
				if (Button("+ Add Effect", ButtonVariant::Primary, ButtonSize::Small)) ImGui::OpenPopup("PickEffect");
			}
			else TextStyled("No more than eight at once", TextVariant::Muted);
			if (PickShader("PickEffect", ShaderKind::Post, chosen)) c.Effects.push_back({ chosen });
			ComponentDrawer::EndIndent();
		});
	}

}
