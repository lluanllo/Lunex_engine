#pragma once

#include "Core/Core.h"
#include "Core/Timestep.h"
#include "Input/Action.h"
#include "Input/ActionRegistry.h"
#include "Input/InputScope.h"
#include "Input/KeyMap.h"

#include <set>
#include <string>
#include <unordered_map>
#include <vector>

namespace Lunex {

	/**
	 * InputManager - Keys to actions, for the whole engine
	 *
	 * - Actions (ActionRegistry) carry their scope and default keys; Register binds those keys
	 *   unless the user chose others (or none) in Input Settings.
	 * - Key events run the actions of the key whose scope is active. When an active scope other
	 *   than Global binds the key, the Global actions on it stay quiet (see InputScope.h).
	 * - Polled actions are read by their owner: IsActionDown (raw keyboard, e.g. the fly camera)
	 *   or the editor's Shortcuts::Pressed (ImGui panels).
	 * - Bindings persist in one editor-wide file (InputConfig).
	 */
	class InputManager {
	public:
		static InputManager& Get() {
			static InputManager instance;
			return instance;
		}

		// Registers the engine's actions and loads the user's bindings
		void Initialize();
		// Saves the bindings
		void Shutdown();

		// Start of a frame: the scopes reported last frame age, Held actions run
		void Update(Timestep ts);
		void OnKeyPressed(KeyCode key, uint8_t modifiers);
		void OnKeyReleased(KeyCode key, uint8_t modifiers);

		// ---- Actions ----
		// Adds (or replaces) an action; its default keys are bound when the user has not chosen
		void Register(Ref<Action> action);
		Action* FindAction(const std::string& name) const { return ActionRegistry::Get().GetAction(name); }
		ActionRegistry& GetRegistry() { return ActionRegistry::Get(); }

		// ---- Scopes ----
		InputScopes& GetScopes() { return m_Scopes; }
		void ActivateScope(const std::string& scope) { m_Scopes.Activate(scope); }
		bool IsScopeActive(const std::string& scope) const { return m_Scopes.IsActive(scope); }
		// The action may react to this chord now: its scope is active and, being Global, no
		// active scope claims the chord
		bool CanTrigger(const Action& action, KeyCode key, uint8_t modifiers) const;

		// ---- Bindings (what Input Settings edits) ----
		KeyMap& GetKeyMap() { return m_KeyMap; }
		const KeyMap& GetKeyMap() const { return m_KeyMap; }
		void SetKey(const std::string& action, KeyChord chord);   // replaces its keys
		void ClearKeys(const std::string& action);                // no keys, also after restarting
		void ResetAction(const std::string& action);              // its default keys
		void ResetToDefaults();                                   // every action, then saves
		// Other actions on the same keys that can be active at the same time (same scope)
		std::vector<std::string> GetConflicts(const std::string& action) const;
		bool SaveBindings();
		bool LoadBindings();

		// ---- State ----
		// A key of the action is held now with its modifiers (raw keyboard, any scope)
		bool IsActionDown(const std::string& actionName) const;
		// Pressed by key events and not released yet
		bool IsActionPressed(const std::string& actionName) const;

	private:
		InputManager() = default;
		~InputManager() = default;
		InputManager(const InputManager&) = delete;
		InputManager& operator=(const InputManager&) = delete;

		void RegisterEngineActions();
		void BindDefaults(const Action& action);
		void BindMissingDefaults();
		// Actions of the chord that may react now (scope rules applied)
		std::vector<Action*> ActionsFor(KeyCode key, uint8_t modifiers) const;

	private:
		KeyMap m_KeyMap;
		std::set<std::string> m_Unbound;   // left without keys on purpose
		InputScopes m_Scopes;
		std::unordered_map<std::string, ActionState> m_ActionStates;
		bool m_Initialized = false;
	};

} // namespace Lunex
