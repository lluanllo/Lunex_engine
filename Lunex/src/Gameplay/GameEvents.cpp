#include "stpch.h"
#include "GameEvents.h"

#include "Scene/Components.h"
#include "Scene/Scene.h"
#include "Scripting/Blueprint/Blueprint.h"

#include <deque>
#include <unordered_map>

namespace Lunex::GameEvents {

	namespace {
		struct Waiting { uint64_t Number, Frame; GameEvent Event; };
		std::unordered_map<uint32_t, std::deque<Waiting>> s_Inbox;   // by entity handle
		uint64_t s_Number = 0, s_Frame = 1;

		void ToBlueprint(Scene& scene, Entity target, const GameEvent& event) {
			if (!target.HasComponent<BlueprintComponent>()) return;
			const auto instance = std::static_pointer_cast<Blueprint::Instance>(target.GetComponent<BlueprintComponent>().Runtime);
			if (!instance) return;
			if (event.What == GameEvent::Kind::Message) {
				Blueprint::Value value;
				value.V = event.Value;
				value.S = event.Text;
				instance->FireCustom(&scene, target, event.Name, value, event.Other);
			}
			else instance->FireEvent(&scene, target, event);
		}
	}

	void Queue(Entity target, const GameEvent& event) {
		if (!target || !target.HasComponent<ScriptComponent>()) return;
		auto& inbox = s_Inbox[static_cast<uint32_t>(target)];
		if (inbox.size() >= 4096) inbox.pop_front();   // (messages that answer each other)
		inbox.push_back({ ++s_Number, s_Frame, event });
	}

	void Send(Scene& scene, Entity target, const GameEvent& event) {
		if (!target || !scene.IsEntityValid(target)) return;
		Queue(target, event);
		ToBlueprint(scene, target, event);
	}

	void Broadcast(Scene& scene, const GameEvent& event) {
		// (collected first: a blueprint may create entities)
		std::vector<Entity> all;
		for (auto h : scene.GetAllEntitiesWith<ScriptComponent>()) all.emplace_back(h, &scene);
		for (auto h : scene.GetAllEntitiesWith<BlueprintComponent>()) if (Entity e{ h, &scene }; !e.HasComponent<ScriptComponent>()) all.push_back(e);
		for (Entity e : all) Send(scene, e, event);
	}

	const GameEvent* Next(Entity target, uint64_t& cursor) {
		const auto it = s_Inbox.find(static_cast<uint32_t>(target));
		if (it == s_Inbox.end()) return nullptr;
		for (const Waiting& w : it->second) {
			if (w.Number <= cursor) continue;
			cursor = w.Number;
			return &w.Event;
		}
		return nullptr;
	}

	void NewFrame() {
		s_Frame++;
		for (auto it = s_Inbox.begin(); it != s_Inbox.end();) {
			// What was sent after a script ran is read in its next Update
			while (!it->second.empty() && it->second.front().Frame + 1 < s_Frame) it->second.pop_front();
			it = it->second.empty() ? s_Inbox.erase(it) : std::next(it);
		}
	}

	void Clear() { s_Inbox.clear(); }

}
