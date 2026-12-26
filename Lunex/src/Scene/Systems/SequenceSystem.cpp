#include "stpch.h"
#include "SequenceSystem.h"

#include "Cinematics/SequencePlayer.h"
#include "Cinematics/SequenceScreen.h"
#include "Gameplay/GameEvents.h"
#include "Input/Gamepad.h"
#include "Input/KeyNames.h"
#include "Log/Log.h"
#include "Project/Project.h"
#include "Scene/Components.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Scene/Systems/UISystem.h"

#include <algorithm>

namespace Lunex {

	using Cinematics::SequencePlayer;

	struct SequenceSystem::Runtime {
		std::string File;
		SequencePlayer Player;
		bool Active = false;       // playing or paused in the middle: what it animates is its own
		bool SkipDown = true;      // (the key that started it does not skip it)
		Runtime(const std::string& file, Ref<Cinematics::Sequence> sequence) : File(file), Player(std::move(sequence)) {}
	};

	namespace {
		bool SkipPressed(const SequenceComponent& c) {
			if (UISystem::IsTyping()) return false;
			if (!c.SkipKey.empty() && KeyNames::IsDown(c.SkipKey)) return true;
			const auto& names = Gamepad::ButtonNames();
			const auto it = std::find(names.begin(), names.end(), c.SkipButton);
			return !c.SkipButton.empty() && it != names.end() && Gamepad::IsDown(static_cast<GamepadButton>(it - names.begin()));
		}
	}

	std::shared_ptr<SequenceSystem::Runtime> SequenceSystem::Get(Entity entity) {
		if (!entity || !entity.HasComponent<SequenceComponent>()) return nullptr;
		Scene* scene = entity.GetScene();
		auto* system = scene ? scene->GetSystem<SequenceSystem>() : nullptr;
		return system && system->m_Running ? system->Prepare(entity) : nullptr;
	}

	std::shared_ptr<SequenceSystem::Runtime> SequenceSystem::Prepare(entt::entity entity) {
		auto& c = m_Context->Registry->get<SequenceComponent>(entity);
		auto runtime = std::static_pointer_cast<Runtime>(c.Runtime);
		if (runtime && runtime->File == c.Sequence) return runtime;
		if (runtime) { runtime->Player.Release(*m_Context->OwningScene); c.Runtime.reset(); m_Live.erase(entity); }
		if (c.Sequence.empty()) return nullptr;
		auto sequence = Cinematics::Sequence::GetOrLoad(Project::ResolveAssetPath(c.Sequence));
		if (!sequence) {
			if (m_Missing.insert(c.Sequence).second) LNX_LOG_WARN("Sequence not found: {0}", c.Sequence);
			return nullptr;
		}
		runtime = std::make_shared<Runtime>(c.Sequence, std::move(sequence));
		for (const auto& [name, id] : c.Bindings)
			if (Entity bound = id ? m_Context->OwningScene->GetEntityByUUID(UUID(id)) : Entity{}) runtime->Player.Bind(name, bound);
		c.Runtime = runtime;
		return runtime;
	}

	// ============================================================================
	// SYSTEM
	// ============================================================================

	void SequenceSystem::OnRuntimePrepare(SceneMode mode) {
		if (!IsActiveInMode(mode) || !m_Context || !m_Context->Registry) return;
		m_Running = true;
		m_Missing.clear();
		m_Live.clear();
		Cinematics::Screen() = {};
	}

	void SequenceSystem::OnRuntimeStart(SceneMode mode) {
		if (!m_Running || !IsActiveInMode(mode)) return;
		for (const auto e : m_Context->Registry->view<SequenceComponent>())
			if (m_Context->Registry->get<SequenceComponent>(e).PlayOnStart) Play(Entity{ e, m_Context->OwningScene }, true);
	}

	void SequenceSystem::OnRuntimeStop() {
		if (!m_Running) return;
		m_Running = false;
		Cinematics::Screen() = {};
		if (!m_Context || !m_Context->Registry) return;
		for (const auto& [entity, runtime] : m_Live) runtime->Player.Release(*m_Context->OwningScene);
		m_Live.clear();
		for (const auto e : m_Context->Registry->view<SequenceComponent>()) m_Context->Registry->get<SequenceComponent>(e).Runtime.reset();
	}

	void SequenceSystem::Finish(entt::entity entity, Runtime& runtime) {
		Scene& scene = *m_Context->OwningScene;
		auto& registry = *m_Context->Registry;
		runtime.Active = false;
		runtime.Player.Release(scene);
		const bool has = registry.valid(entity) && registry.all_of<SequenceComponent>(entity);
		if (has && registry.get<SequenceComponent>(entity).RestoreAtEnd) runtime.Player.Restore(scene);
		GameEvent event;
		event.What = GameEvent::Kind::SequenceEnd;
		event.Name = runtime.Player.Get()->Name;
		if (has) event.Other = Entity{ entity, &scene };
		GameEvents::Broadcast(scene, event);
		if (has && registry.valid(entity) && registry.all_of<SequenceComponent>(entity) && registry.get<SequenceComponent>(entity).DestroyAtEnd && !runtime.Active)
			scene.DestroyEntity(Entity{ entity, &scene });
	}

	void SequenceSystem::OnUpdate(Timestep ts, SceneMode mode) {
		if (!m_Running || !IsActiveInMode(mode) || !m_Context || !m_Context->Registry) return;
		auto& registry = *m_Context->Registry;
		Scene& scene = *m_Context->OwningScene;
		// A long frame (a hitch, the first draw) does not jump over part of the cinematic
		const float dt = std::min(static_cast<float>(ts), 0.1f);

		const auto live = m_Live;   // (events may start and stop others)
		for (const auto& [entity, runtime] : live) {
			if (!runtime->Active) continue;
			const bool there = registry.valid(entity) && registry.all_of<SequenceComponent>(entity) && registry.get<SequenceComponent>(entity).Runtime == runtime;
			if (!there) { runtime->Active = false; runtime->Player.Release(scene); continue; }
			const SequenceComponent c = registry.get<SequenceComponent>(entity);
			runtime->Player.Speed = c.Speed;
			runtime->Player.Loop = c.Loop;
			const bool skip = SkipPressed(c), skipped = skip && !runtime->SkipDown && runtime->Player.IsPlaying();
			runtime->SkipDown = skip;
			bool ended = false;
			if (skipped) { runtime->Player.Skip(scene); ended = true; }
			else if (dt > 0.0f && runtime->Player.IsPlaying()) ended = runtime->Player.Update(scene, dt);
			else runtime->Player.Apply(scene);
			if (ended) Finish(entity, *runtime);
		}
		std::erase_if(m_Live, [](const auto& entry) { return !entry.second->Active; });

		Cinematics::ScreenState screen;
		for (const auto& [entity, runtime] : m_Live) {
			if (!runtime->Player.UsesScreen()) continue;
			const Cinematics::ScreenState& s = runtime->Player.Screen();
			if (s.Fade >= screen.Fade) { screen.Fade = s.Fade; screen.FadeColor = s.FadeColor; }
			screen.Bars = std::max(screen.Bars, s.Bars);
			screen.Interface = std::min(screen.Interface, s.Interface);
			if (s.SubtitleAlpha > screen.SubtitleAlpha) { screen.Subtitle = s.Subtitle; screen.Speaker = s.Speaker; screen.SubtitleAlpha = s.SubtitleAlpha; }
		}
		Cinematics::Screen() = screen;
	}

	void SequenceSystem::UpdateCameras() {
		if (!m_Running || !m_Context || !m_Context->OwningScene) return;
		for (const auto& [entity, runtime] : m_Live) if (runtime->Active) runtime->Player.ApplyCamera(*m_Context->OwningScene);
	}

	void SequenceCameraSystem::OnUpdate(Timestep, SceneMode) {
		if (auto* sequences = m_Context && m_Context->OwningScene ? m_Context->OwningScene->GetSystem<SequenceSystem>() : nullptr) sequences->UpdateCameras();
	}

	// ============================================================================
	// FROM THE GAME
	// ============================================================================

	SequencePlayer* SequenceSystem::Of(Entity entity) {
		const auto runtime = Get(entity);
		return runtime ? &runtime->Player : nullptr;
	}

	bool SequenceSystem::Play(Entity entity, bool fromStart) {
		const auto runtime = Get(entity);
		if (!runtime) return false;
		auto* system = entity.GetScene()->GetSystem<SequenceSystem>();
		if (!runtime->Active) {
			runtime->Active = true;
			runtime->SkipDown = true;
			system->m_Live[entity] = runtime;
		}
		const auto& c = entity.GetComponent<SequenceComponent>();
		runtime->Player.Speed = c.Speed;
		runtime->Player.Loop = c.Loop;
		runtime->Player.Play();
		if (fromStart) runtime->Player.Seek(*entity.GetScene(), c.Speed >= 0.0f ? 0.0f : runtime->Player.Get()->Length);
		return true;
	}

	bool SequenceSystem::Pause(Entity entity) {
		const auto runtime = Get(entity);
		if (runtime) runtime->Player.Pause();
		return runtime != nullptr;
	}

	bool SequenceSystem::Stop(Entity entity) {
		const auto runtime = Get(entity);
		if (!runtime) return false;
		Scene& scene = *entity.GetScene();
		runtime->Active = false;
		runtime->Player.Pause();
		runtime->Player.Release(scene);
		if (entity.GetComponent<SequenceComponent>().RestoreAtEnd) runtime->Player.Restore(scene);
		return true;
	}

	bool SequenceSystem::Skip(Entity entity) {
		const auto runtime = Get(entity);
		if (!runtime || !runtime->Active) return false;
		runtime->Player.Skip(*entity.GetScene());
		entity.GetScene()->GetSystem<SequenceSystem>()->Finish(entity, *runtime);
		return true;
	}

	bool SequenceSystem::IsPlaying(Entity entity) {
		const auto runtime = Get(entity);
		return runtime && runtime->Active && runtime->Player.IsPlaying();
	}

	Entity SequenceSystem::PlayFile(Scene& scene, const std::string& path) {
		if (!Cinematics::Sequence::GetOrLoad(Project::ResolveAssetPath(path))) { LNX_LOG_WARN("Sequence not found: {0}", path); return {}; }
		Entity entity = scene.CreateEntity("Sequence " + std::filesystem::path(path).stem().string());
		auto& c = entity.AddComponent<SequenceComponent>();
		c.Sequence = path;
		c.DestroyAtEnd = true;
		Play(entity, true);
		return entity;
	}

}
