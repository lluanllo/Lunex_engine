#include "stpch.h"
#include "Panels/Properties/Inspectors.h"
#include "UI/Controls/UIText.h"
#include "UI/Icons/Icons.h"

#include "Network/NetReplication.h"
#include "Network/NetSession.h"
#include "Scene/Components.h"
#include "UI/Components/ComponentDrawer.h"
#include "UI/Controls/PropertyFields.h"
#include "UI/Controls/ContextMenu.h"
#include "UI/LunexUI.h"

#include <imgui.h>

#include <algorithm>

// Network Object: what of the entity every player shares

namespace Lunex::Inspectors {

	void DrawNetworkObject(Entity entity, InspectorContext&) {
		using namespace UI;
		ComponentDrawer::Draw<NetworkObjectComponent>("Network Object", entity, [entity](auto& c) mutable {
			PropertyCheckbox("Sync Transform", c.SyncTransform, "Where it is goes to the other players (snapshots, interpolated)");
			PropertyCheckbox("Client Authority", c.ClientAuthority, "Its owner moves it, the server passes it on (a player's character)");
			PropertyCheckbox("Destroy With Owner", c.DestroyWithOwner, "Spawned for a player: destroyed when they leave");
			if (c.ClientAuthority) PropertyFloat("Max Speed", c.MaxSpeed, 0.5f, 0.0f, 1000.0f, "The server refuses faster moves of its owner and puts it back (m/s; 0: trusted)");

			// What else of it goes
			if (entity.HasComponent<AnimatorComponent>())
				PropertyCheckbox("Sync Animator", c.SyncAnimator, "The parameters, triggers and montages of its animator go too: the scripts of the other machines need not set them");
			ComponentDrawer::DrawSectionHeader("", "Synchronized Properties");
			int removed = -1;
			for (int i = 0; i < static_cast<int>(c.SyncProperties.size()); i++) {
				ImGui::PushID(i);
				if (UI::RemoveButton()) removed = i;
				ImGui::SameLine();
				ImGui::AlignTextToFramePadding();
				if (NetReplication::HasProperty(entity, c.SyncProperties[i])) ImGui::TextUnformatted(c.SyncProperties[i].c_str());
				else {
					ImGui::TextColored(Colors::Warning().ToImVec4(), "%s", c.SyncProperties[i].c_str());
					if (ImGui::IsItemHovered()) ImGui::SetTooltip("This entity has not got it");
				}
				ImGui::PopID();
			}
			if (removed >= 0) c.SyncProperties.erase(c.SyncProperties.begin() + removed);
			if (c.SyncProperties.size() < NetReplication::kMostProperties && ButtonBlock("Add a Property")) ImGui::OpenPopup("NetProperties");
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("Lights, colors, sounds, particles, text... of this entity that the other players see change");
			if (ContextMenu::Begin("NetProperties")) {
				bool any = false;
				for (const std::string& name : NetReplication::PropertiesOf(entity)) {
					if (std::find(c.SyncProperties.begin(), c.SyncProperties.end(), name) != c.SyncProperties.end()) continue;
					any = true;
					if (ImGui::MenuItem(name.c_str())) c.SyncProperties.push_back(name);
				}
				if (!any) UI::TextWrapped("Nothing else of this entity can be synchronized", UI::TextVariant::Muted);
				ContextMenu::End();
			}
			ComponentDrawer::DrawSectionHeader("", "Bandwidth");
			PropertyFloat("Priority", c.Priority, 0.05f, 0.05f, 100.0f, "When everything does not fit, how often it goes compared with the others");
			PropertyFloat("Detail Distance", c.DetailDistance, 1.0f, 0.0f, 100000.0f, "Farther than this from a player it goes to them five times a second (m; 0: always every tick)");

			// While playing in a session: what the network knows about it
			if (NetSession::GetRole() == NetSession::Role::Offline || !c.NetID) return;
			ImGui::Spacing();
			ImGui::TextDisabled("Network ID %016llx", static_cast<unsigned long long>(c.NetID));
			const NetSession::Player* owner = c.Owner ? NetSession::FindPlayer(c.Owner) : nullptr;
			ImGui::TextDisabled("Owner: %s%s", c.Owner == 0 ? "the server" : owner ? owner->Name.c_str() : "?",
				NetSession::HasAuthority(entity) ? "  (authority here)" : "");
			if (!c.Prefab.empty()) ImGui::TextDisabled("Spawned from %s", c.Prefab.c_str());
		});
	}

}
