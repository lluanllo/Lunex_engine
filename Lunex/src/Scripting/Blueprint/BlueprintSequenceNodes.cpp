#include "stpch.h"
#include "BlueprintExec.h"

#include "Cinematics/SequencePlayer.h"
#include "Scene/Systems/SequenceSystem.h"

// Blueprint nodes of cinematics, and of what is seen

namespace Lunex::Blueprint::Detail {

	void RegisterSequenceNodes(NodeRegistry& r) {
		NodeTypeInfo& finished = Define(r, "BP.OnSequenceFinished", "On Sequence Finished", "Events", 200.0f,
			[](Node& n) { n.Outputs = { FlowOut(), P("Name", PinType::String), P("Who", PinType::Entity) }; n.Properties["Name"] = ""; },
			[](Exec& x, const Node& n, const std::string&) { x.Then(n); });
		finished.Description = "A sequence got to its end (or was skipped), on any entity. Name: only that one; empty: all";

		const Pin target = Target();
		NodeTypeInfo& play = DefineAction(r, "BP.PlaySequence", "Play Sequence", "Cinematics", 190.0f, { target, P("From Start", PinType::Bool, glm::vec4(1.0f)) }, {},
			[](Exec& x, const Node& n) { SequenceSystem::Play(x.E(n), x.B(n, "From Start")); });
		play.Description = "The one of the Sequence component of the entity";
		DefineAction(r, "BP.PauseSequence", "Pause Sequence", "Cinematics", 180.0f, { target }, {}, [](Exec& x, const Node& n) { SequenceSystem::Pause(x.E(n)); })
			.Description = "It stays where it is. Play without From Start goes on";
		DefineAction(r, "BP.StopSequence", "Stop Sequence", "Cinematics", 180.0f, { target }, {}, [](Exec& x, const Node& n) { SequenceSystem::Stop(x.E(n)); })
			.Description = "It lets go of everything now";
		DefineAction(r, "BP.SkipSequence", "Skip Sequence", "Cinematics", 180.0f, { target }, {}, [](Exec& x, const Node& n) { SequenceSystem::Skip(x.E(n)); })
			.Description = "To its end";
		DefineAction(r, "BP.SequenceTime", "Set Sequence Time", "Cinematics", 190.0f, { target, P("Seconds", PinType::Float) }, {}, [](Exec& x, const Node& n) {
			if (auto* p = SequenceSystem::Of(x.E(n))) p->Seek(*x.SceneRef, x.F(n, "Seconds") * p->Get()->FrameRate);
		});
		DefineAction(r, "BP.BindSequence", "Bind Sequence Entity", "Cinematics", 200.0f, { target, Str("Name", "Player"), P("Entity", PinType::Entity) }, {}, [](Exec& x, const Node& n) {
			if (auto* p = SequenceSystem::Of(x.E(n))) p->Bind(x.S(n, "Name"), x.Linked(n, "Entity") ? x.E(n, "Entity") : Entity{});
		}).Description = "Another entity takes the part of one of the sequence, by its name there";
		DefineAction(r, "BP.PlaySequenceFile", "Play Sequence File", "Cinematics", 210.0f, { Str("File", "Cinematics/Intro.lusequence") }, { P("Player", PinType::Entity) }, [](Exec& x, const Node& n) {
			x.SetE(n, "Player", SequenceSystem::PlayFile(*x.SceneRef, x.S(n, "File")));
		}).Description = "Once, without a Sequence component";
		DefinePure(r, "BP.SequenceState", "Get Sequence State", "Cinematics", 190.0f, { target }, { P("Playing", PinType::Bool), P("Seconds", PinType::Float), P("Length", PinType::Float) }, [](Exec& x, const Node& n) {
			const Entity e = x.E(n);
			const auto* p = SequenceSystem::Of(e);
			x.SetB(n, "Playing", SequenceSystem::IsPlaying(e));
			x.SetF(n, "Seconds", p ? p->Frame() / p->Get()->FrameRate : 0.0f);
			x.SetF(n, "Length", p ? p->Get()->Seconds() : 0.0f);
		});

		DefineAction(r, "BP.SetVisible", "Set Visible", "Entity", 180.0f, { target, P("Visible", PinType::Bool, glm::vec4(1.0f)) }, {}, [](Exec& x, const Node& n) {
			Entity e = x.E(n);
			if (!e || !x.SceneRef->IsEntityValid(e)) return;
			if (x.B(n, "Visible")) { if (e.HasComponent<HiddenComponent>()) e.RemoveComponent<HiddenComponent>(); }
			else if (!e.HasComponent<HiddenComponent>()) e.AddComponent<HiddenComponent>();
		}).Description = "Not drawn, with its children. Its physics and its scripts go on";
		DefinePure(r, "BP.IsVisible", "Is Visible", "Entity", 160.0f, { target }, { P("Visible", PinType::Bool) }, [](Exec& x, const Node& n) {
			const Entity e = x.E(n);
			x.SetB(n, "Visible", e && x.SceneRef->IsEntityValid(e) && !x.SceneRef->IsHidden(e));
		});
	}

}
