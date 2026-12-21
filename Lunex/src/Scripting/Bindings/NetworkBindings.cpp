#include "stpch.h"
#include "ScriptBindings.h"

#include "Network/NetSession.h"

// "Lunex.Network": NetSession for C++ scripts

namespace Lunex::ScriptBindings {

	void BindNetworkService() {
		static NetworkService t{};
		t.Size = sizeof(NetworkService);
		t.Host = [](int port) { return NetSession::Host(static_cast<uint16_t>(port)); };
		t.Join = [](const char* address, int port) { return address && NetSession::Join(address, static_cast<uint16_t>(port)); };
		t.Leave = [] { NetSession::Leave(); };
		t.GetRole = [] { return static_cast<int>(NetSession::GetRole()); };
		t.GetState = [] { return static_cast<int>(NetSession::GetState()); };
		t.LocalPlayer = [] { return NetSession::LocalPlayer(); };
		t.GetPlayers = [](uint32_t* ids, int max) {
			const auto& players = NetSession::GetPlayers();
			for (int i = 0; ids && i < max && i < static_cast<int>(players.size()); ++i) ids[i] = players[i].Id;
			return static_cast<int>(players.size());
		};
		t.GetPlayerName = [](uint32_t player, char* out, int size) {
			const NetSession::Player* p = NetSession::FindPlayer(player);
			return p ? CopyText(p->Name, out, size) : -1;
		};
		t.GetPing = [](uint32_t player) { const NetSession::Player* p = NetSession::FindPlayer(player); return p ? p->PingMs : 0.0f; };
		t.Spawn = [](const char* prefab, const float* position, const float* rotation, uint32_t owner) -> void* {
			if (!prefab) return nullptr;
			const glm::vec3 p = position ? glm::vec3(position[0], position[1], position[2]) : glm::vec3(0.0f);
			const glm::vec3 r = rotation ? glm::vec3(rotation[0], rotation[1], rotation[2]) : glm::vec3(0.0f);
			Entity e = NetSession::Spawn(prefab, p, r, owner);
			return e ? HandleOf(static_cast<entt::entity>(e)) : nullptr;
		};
		t.Despawn = [](void* entity) { return NetSession::Despawn(EntityOf(entity)); };
		t.GetOwner = [](void* entity) { return NetSession::GetOwner(EntityOf(entity)); };
		t.SetOwner = [](void* entity, uint32_t owner) { return NetSession::SetOwner(EntityOf(entity), owner); };
		t.HasAuthority = [](void* entity) { return NetSession::HasAuthority(EntityOf(entity)); };
		t.IsOwner = [](void* entity) { return NetSession::IsOwner(EntityOf(entity)); };
		t.FindPlayerObject = [](uint32_t player) -> void* {
			Entity e = NetSession::FindPlayerObject(player);
			return e ? HandleOf(static_cast<entt::entity>(e)) : nullptr;
		};
		t.SetVar = [](void* entity, const char* name, const float* numbers, int count, const char* text) {
			if (!name || count < 0 || count > 4) return false;
			NetSession::Value v;
			v.Count = numbers ? count : 0;
			for (int i = 0; i < v.Count; ++i) v.Numbers[i] = numbers[i];
			if (v.Count == 0) v.Text = text ? text : "";
			return NetSession::SetVar(EntityOf(entity), name, v);
		};
		t.GetVar = [](void* entity, const char* name, float* out4, char* text, int textSize) {
			NetSession::Value v;
			if (!name || !NetSession::GetVar(EntityOf(entity), name, v)) return -1;
			if (out4) for (int i = 0; i < 4; ++i) out4[i] = v.Numbers[i];
			if (v.Count == 0) CopyText(v.Text, text, textSize);
			return v.Count;
		};
		t.SendEvent = [](void* entity, const char* name, float value, const char* text, int target) {
			if (name) NetSession::SendEvent(entity ? EntityOf(entity) : Entity{}, name, value, text ? text : "", target);
		};
		t.LoadScene = [](const char* scene) { return scene && NetSession::LoadScene(scene); };
		t.GetError = [](char* out, int size) { return CopyText(NetSession::LastError(), out, size); };
		t.GetStats = [](float* out) {
			if (!out) return;
			const NetSession::Stats s = NetSession::GetStats();
			out[0] = s.SentKBs; out[1] = s.ReceivedKBs; out[2] = s.PingMs;
			out[3] = static_cast<float>(s.Objects); out[4] = static_cast<float>(s.PacketsDropped);
			out[5] = static_cast<float>(NetSession::GetPlayers().size());
		};
		RegisterService("Lunex.Network", &t);
	}

}
