#include "stpch.h"
#include "Panels/Properties/Inspectors.h"

#include "Scene/Components.h"
#include "Scene/Systems/CableSystem.h"
#include "UI/LunexUI.h"
#include "UI/Components/ComponentDrawer.h"
#include "UI/Controls/PropertyFields.h"
#include "Viewport/CableTool.h"

#include <cstdio>

namespace Lunex::Inspectors {

	void DrawCable(Entity entity, InspectorContext& context) {
		using namespace UI;
		Scene* scene = context.ActiveScene;
		ComponentDrawer::Draw<CableComponent>("Cable", entity, [entity, scene](auto& c) mutable {
			ComponentDrawer::BeginIndent();
			TextWrapped("In the viewport: drag its ends onto what they are tied to, and its middle to give it rope.", TextVariant::Muted);
			PropertyEntity("From", scene, c.From, "This entity", false);
			PropertyVec3("From Point", c.FromAnchor, 0.02f, "In the space of the entity it is tied to");
			PropertyCheckbox("Loose End", c.Loose, "It hangs from its beginning");
			if (!c.Loose) {
				PropertyEntity("To", scene, c.To, "This entity", false);
				PropertyVec3("To Point", c.ToAnchor, 0.02f, "In the space of the entity it is tied to");
			}
			Separator();
			if (c.Length <= 0.0f) PropertySlider("Slack", c.Slack, 0.0f, 2.0f, "%.2f", "How much longer than the way between its ends: 0 is tight");
			PropertyFloat("Length", c.Length, 0.05f, 0.0f, 10000.0f, "Metres of rope. 0: by the slack");
			char length[48];
			std::snprintf(length, sizeof(length), "%.2f m of rope", CableSystem::LengthOf(*scene, entity));
			TextStyled(length, TextVariant::Muted);
			PropertyFloat("Radius", c.Radius, 0.001f, 0.001f, 5.0f);
			PropertySlider("Stiffness", c.Stiffness, 0.0f, 1.0f, "%.2f", "0 a string, 1 a bar that hardly bends");
			PropertyFloat("Damping", c.Damping, 0.02f, 0.0f, 20.0f, "How soon it stops swinging");
			PropertyFloat("Gravity Scale", c.GravityScale, 0.02f, -5.0f, 5.0f);
			PropertyFloat("Air Drag", c.AirDrag, 0.02f, 0.0f, 20.0f, "How much the wind of the force fields takes it along");
			Separator();
			PropertyCheckbox("Holds Bodies", c.Holds, "The rigid bodies tied to it go no farther than its length: lamps, wrecking balls, towing");
			if (c.Holds) PropertyFloat("Break Force (N)", c.BreakForce, 5.0f, 0.0f, 10000000.0f, "The pull that parts it. 0: nothing does");
			PropertyCheckbox("Collides", c.Collides, "It lies on what it touches");
			if (c.Collides) PropertySlider("Friction", c.Friction, 0.0f, 1.0f);
			Separator();
			PropertyDragInt("Segments", c.Segments, 2, 256);
			PropertyDragInt("Sides", c.Sides, 3, 32);
			PropertyFloat("Texture Length", c.Tile, 0.01f, 0.01f, 100.0f, "Metres of rope for one image of its material");
			if (c.Runtime && c.Runtime->Cut) TextStyled("Cut", TextVariant::Danger);
			ComponentDrawer::EndIndent();
		});
	}

}
