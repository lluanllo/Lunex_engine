#include "stpch.h"
#include "Panels/Properties/Inspectors.h"

#include "Network/NetSession.h"
#include "Scene/Components.h"
#include "UI/Components/ComponentDrawer.h"
#include "UI/Controls/PropertyFields.h"
#include "UI/LunexUI.h"

#include <imgui.h>

// Network Object: what of the entity every player shares

namespace Lunex::Inspectors {

	void DrawNetworkObject(Entity entity, InspectorContext&) {
		using namespace UI;
		ComponentDrawer::Draw<NetworkObjectComponent>("Network Object", entity, [entity](auto& c) mutable {
			PropertyCheckbox("Sync Transform", c.SyncTransform, "Where it is goes to the other players (snapshots, interpolated)");
			PropertyCheckbox("Client Authority", c.ClientAuthority, "Its owner moves it, the server passes it on (a player's character)");
			PropertyCheckbox("Destroy With Owner", c.DestroyWithOwner, "Spawned for a player: destroyed when they leave");
			if (c.ClientAuthority) PropertyFloat("Max Speed", c.MaxSpeed, 0.5f, 0.0f, 1000.0f, "The server refuses faster moves of its owner and puts it back (m/s; 0: trusted)");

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
