#include "stpch.h"
#include "Panels/Properties/Inspectors.h"

#include "UI/LunexUI.h"
#include "UI/Components/ComponentDrawer.h"
#include "UI/Controls/PropertyFields.h"
#include "Scene/Components.h"

// Text in the world

namespace Lunex::Inspectors {

	void DrawTextRenderer(Entity entity, InspectorContext&) {
		using namespace UI;
		ComponentDrawer::Draw<TextComponent>("Text", entity, [](auto& c) {
			ComponentDrawer::BeginIndent();
			PropertyText("Text", c.Text, true);
			PropertyAssetPath("Font", c.FontPath, { ".ttf", ".otf" });
			PropertyColorAlpha("Color", c.Color);
			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "Layout");
			ComponentDrawer::BeginIndent();
			PropertyFloat("Size", c.Size, 0.01f, 0.001f, 1000.0f, "Height of the letters (em), world units");
			PropertyEnum("Align", c.Align, { "Left", "Center", "Right" });
			PropertyFloat("Line Spacing", c.LineSpacing, 0.01f, 0.1f, 10.0f, "Times the font's line height");
			PropertyFloat("Max Width", c.MaxWidth, 0.05f, 0.0f, 10000.0f, "Lines wrap at this width (world units); 0 = only at line breaks");
			ComponentDrawer::EndIndent();
		});
	}

}
