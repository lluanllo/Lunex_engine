#include "stpch.h"
#include "ScriptBindings.h"

#include "Cinematics/SequencePlayer.h"
#include "Scene/Systems/SequenceSystem.h"

// "Lunex.Sequence": the cinematics of the entities

namespace Lunex::ScriptBindings {

	namespace {
		const char* Safe(const char* text) { return text ? text : ""; }
		Cinematics::SequencePlayer* PlayerOf(void* entity) { return SequenceSystem::Of(EntityOf(entity)); }
		SequenceComponent* Component(void* entity) {
			Entity e = EntityOf(entity);
			return e && e.HasComponent<SequenceComponent>() ? &e.GetComponent<SequenceComponent>() : nullptr;
		}
	}

	void BindSequenceService() {
		static SequenceService t{};
		t.Size = sizeof(SequenceService);
		t.Has = [](void* e) { return PlayerOf(e) != nullptr; };
		t.Play = [](void* e, bool fromStart) { return SequenceSystem::Play(EntityOf(e), fromStart); };
		t.Pause = [](void* e) { return SequenceSystem::Pause(EntityOf(e)); };
		t.Stop = [](void* e) { return SequenceSystem::Stop(EntityOf(e)); };
		t.Skip = [](void* e) { return SequenceSystem::Skip(EntityOf(e)); };
		t.IsPlaying = [](void* e) { return SequenceSystem::IsPlaying(EntityOf(e)); };
		t.GetTime = [](void* e) { const auto* p = PlayerOf(e); return p ? p->Frame() / p->Get()->FrameRate : 0.0f; };
		t.SetTime = [](void* e, float seconds) { if (auto* p = PlayerOf(e)) p->Seek(*CurrentScene(), seconds * p->Get()->FrameRate); };
		t.GetLength = [](void* e) { const auto* p = PlayerOf(e); return p ? p->Get()->Seconds() : 0.0f; };
		t.GetSpeed = [](void* e) { const auto* c = Component(e); return c ? c->Speed : 1.0f; };
		t.SetSpeed = [](void* e, float speed) { if (auto* c = Component(e)) c->Speed = speed; };
		t.Bind = [](void* e, const char* name, void* entity) {
			auto* p = PlayerOf(e);
			if (!p || !p->Get()->FindBinding(std::string(Safe(name)))) return false;
			p->Bind(Safe(name), EntityOf(entity));
			return true;
		};
		t.PlayFile = [](const char* path) -> void* {
			Scene* scene = CurrentScene();
			const Entity e = scene ? SequenceSystem::PlayFile(*scene, Safe(path)) : Entity{};
			return e ? HandleOf(e) : nullptr;
		};
		RegisterService("Lunex.Sequence", &t);
	}

}
