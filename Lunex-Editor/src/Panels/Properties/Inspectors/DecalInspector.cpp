#include "stpch.h"
#include "Panels/Properties/Inspectors.h"

#include "Panels/ContentBrowser/DecalMaterials.h"
#include "RHI/RHI.h"
#include "Scene/Components.h"
#include "UI/Components/ComponentDrawer.h"
#include "UI/Controls/PropertyFields.h"
#include "UI/LunexUI.h"

#include <imgui.h>

// A material painted over what is there

namespace Lunex::Inspectors {

	void DrawDecal(Entity entity, InspectorContext&) {
		using namespace UI;
		ComponentDrawer::Draw<DecalComponent>("Decal", entity, [&](DecalComponent& d) {
			ComponentDrawer::BeginIndent();
			if (RHI::GetCurrentAPI() != RHI::GraphicsAPI::Vulkan) TextWrapped("Decals are drawn on Vulkan only: OpenGL does not show them.", TextVariant::Warning);
			PropertyAssetPath("Material", d.Material, { ".lumat" });
			if (d.Material.empty()) {
				TextWrapped("Any material: its alpha says where there is paint. Or one that is ready:", TextVariant::Muted);
				const float width = ImGui::GetContentRegionAvail().x;
				float x = 0.0f;
				for (const DecalLooks::Look& look : DecalLooks::All()) {
					const float w = ImGui::CalcTextSize(look.Name).x + ImGui::GetStyle().FramePadding.x * 2.0f + 6.0f;
					if (x > 0.0f && x + w < width) ImGui::SameLine(0.0f, 6.0f); else x = 0.0f;
					x += w;
					if (ImGui::SmallButton(look.Name)) d.Material = DecalMaterials::OfProject(look);
					if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", look.Help);
				}
			}
			glm::vec3 tint(d.Tint);
			if (PropertyColor("Tint", tint)) d.Tint = glm::vec4(tint, d.Tint.a);
			PropertySlider("Opacity", d.Tint.a, 0.0f, 1.0f);
			PropertyEnum("Paints", d.On, { "What is still", "Everything", "Its parent only" });
			static const char* const kHelp[] = { "Not on characters, nor on what the physics moves", "Whatever is in its box", "It goes with its parent, and nothing else gets it" };
			TextWrapped(kHelp[glm::clamp(static_cast<int>(d.On), 0, 2)], TextVariant::Muted);
			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "Of Its Material");
			ComponentDrawer::BeginIndent();
			PropertyCheckbox("Color", d.PaintsColor, "Its color, how metallic it is, and its glow");
			PropertyCheckbox("Relief", d.PaintsNormal, "Its normals and bumps");
			PropertyCheckbox("Surface", d.PaintsSurface, "How rough and how occluded it is");
			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "Edges");
			ComponentDrawer::BeginIndent();
			PropertySlider("Max Angle", d.MaxAngle, 5.0f, 89.0f, "%.0f", "Degrees. Surfaces turned more than that from it are left alone, or it would be stretched on them");
			PropertySlider("Soft Depth", d.SoftDepth, 0.0f, 1.0f, "%.2f", "Share of its depth (scale in Y) where it goes away");
			PropertyFloat("View Distance", d.ViewDistance, 1.0f, 0.0f, 10000.0f, "Metres. It has gone by then. 0: always seen");
			PropertyInt("Order", d.Order, 1, -1000, 1000, "The higher ones are painted over the others");
			ComponentDrawer::EndIndent();
		});
	}

}
