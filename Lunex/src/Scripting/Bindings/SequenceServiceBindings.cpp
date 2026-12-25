#include "stpch.h"
#include "ScriptBindings.h"
#include "ScriptWarnings.h"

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
		constexpr const char* kNoSequence = "has no Sequence component";
		SequenceComponent* ComponentToChange(void* entity, const char* function) {
			return ComponentFor<SequenceComponent>(entity, function, kNoSequence);
		}
		// After a call that did nothing for lack of a player. A file that was not found was said by the system
		void WhyNoPlayer(void* entity, const char* function) {
			const auto* c = ComponentToChange(entity, function);
			if (c && c->Sequence.empty()) Warn(function, entity, "names no sequence");
		}
	}

	void BindSequenceService() {
		static SequenceService t{};
		t.Size = sizeof(SequenceService);
		t.Has = [](void* e) { return PlayerOf(e) != nullptr; };
		t.Play = [](void* e, bool fromStart) {
			if (SequenceSystem::Play(EntityOf(e), fromStart)) return true;
			WhyNoPlayer(e, "sequence.Play");
			return false;
		};
		t.Pause = [](void* e) {
			if (SequenceSystem::Pause(EntityOf(e))) return true;
			ComponentToStop<SequenceComponent>(e, "sequence.Pause", kNoSequence);
			return false;
		};
		t.Stop = [](void* e) {
			if (SequenceSystem::Stop(EntityOf(e))) return true;
			ComponentToStop<SequenceComponent>(e, "sequence.Stop", kNoSequence);
			return false;
		};
		t.Skip = [](void* e) {
			if (SequenceSystem::Skip(EntityOf(e))) return true;
			ComponentToStop<SequenceComponent>(e, "sequence.Skip", kNoSequence);
			return false;
		};
		t.IsPlaying = [](void* e) { return SequenceSystem::IsPlaying(EntityOf(e)); };
		t.GetTime = [](void* e) { const auto* p = PlayerOf(e); return p ? p->Frame() / p->Get()->FrameRate : 0.0f; };
		t.SetTime = [](void* e, float seconds) {
			if (auto* p = PlayerOf(e)) p->Seek(*CurrentScene(), seconds * p->Get()->FrameRate);
			else WhyNoPlayer(e, "sequence.SetTime");
		};
		t.GetLength = [](void* e) { const auto* p = PlayerOf(e); return p ? p->Get()->Seconds() : 0.0f; };
		t.GetSpeed = [](void* e) { const auto* c = Component(e); return c ? c->Speed : 1.0f; };
		t.SetSpeed = [](void* e, float speed) { if (auto* c = ComponentToChange(e, "sequence.SetSpeed")) c->Speed = speed; };
		t.Bind = [](void* e, const char* name, void* entity) {
			auto* p = PlayerOf(e);
			if (!p) { WhyNoPlayer(e, "sequence.Bind"); return false; }
			if (!p->Get()->FindBinding(std::string(Safe(name)))) {
				Warn("sequence.Bind", e, "has a sequence without a binding called", Safe(name));
				return false;
			}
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
