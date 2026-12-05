#include "stpch.h"
#include "InputManager.h"

#include "Input/InputConfig.h"
#include "Core/Input.h"
#include "Log/Log.h"

#include <algorithm>

namespace Lunex {

	namespace {
		uint8_t HeldModifiers() {
			uint8_t modifiers = KeyModifiers::None;
			if (Input::IsKeyPressed(Key::LeftControl) || Input::IsKeyPressed(Key::RightControl)) modifiers |= KeyModifiers::Ctrl;
			if (Input::IsKeyPressed(Key::LeftShift) || Input::IsKeyPressed(Key::RightShift)) modifiers |= KeyModifiers::Shift;
			if (Input::IsKeyPressed(Key::LeftAlt) || Input::IsKeyPressed(Key::RightAlt)) modifiers |= KeyModifiers::Alt;
			if (Input::IsKeyPressed(Key::LeftSuper) || Input::IsKeyPressed(Key::RightSuper)) modifiers |= KeyModifiers::Super;
			return modifiers;
		}
	}

	// ============================================================================
	// LIFETIME
	// ============================================================================

	void InputManager::Initialize() {
		if (m_Initialized) return;
		RegisterEngineActions();
		if (!LoadBindings()) {
			LNX_LOG_WARN("No input bindings at {0}: using the defaults", InputConfig::GetEditorConfigPath().string());
			ResetToDefaults();
		}
		m_Initialized = true;
		LNX_LOG_INFO("InputManager: {0} actions, {1} bindings", ActionRegistry::Get().GetActionCount(), m_KeyMap.GetBindingCount());
	}

	void InputManager::Shutdown() {
		if (!m_Initialized) return;
		SaveBindings();
		m_ActionStates.clear();
		m_Scopes.Clear();
		m_KeyMap.Clear();
		m_Initialized = false;
	}

	void InputManager::RegisterEngineActions() {
		// The fly camera (right mouse button over the viewport) reads these while it moves
		auto fly = [this](const char* name, const char* description, std::vector<KeyChord> keys) {
			Register(CreateRef<PolledAction>(ActionInfo{ name, description, InputScope::FlyCamera, std::move(keys) }));
		};
		fly("Camera.MoveForward", "Fly forward", { { Key::W } });
		fly("Camera.MoveBackward", "Fly backward", { { Key::S } });
		fly("Camera.MoveLeft", "Fly left", { { Key::A } });
		fly("Camera.MoveRight", "Fly right", { { Key::D } });
		fly("Camera.MoveUp", "Fly up", { { Key::E } });
		fly("Camera.MoveDown", "Fly down", { { Key::Q } });
		fly("Camera.Faster", "Fly three times faster while held", { { Key::LeftShift }, { Key::RightShift } });
	}

	// ============================================================================
	// EVENTS
	// ============================================================================

	void InputManager::Update(Timestep ts) {
		m_Scopes.NextFrame();
		for (auto& [actionName, state] : m_ActionStates) {
			state.WasPressed = state.IsPressed;
			if (!state.IsPressed) { state.HeldTime = 0.0f; continue; }
			state.HeldTime += ts;
			Action* action = FindAction(actionName);
			if (action && action->GetContext() == ActionContext::Held && !action->IsPolled()) action->Execute(state);
		}
	}

	std::vector<Action*> InputManager::ActionsFor(KeyCode key, uint8_t modifiers) const {
		std::vector<Action*> result;
		bool claimed = false;   // an active scope other than Global binds the chord
		for (const std::string& name : m_KeyMap.GetActionsFor(key, modifiers)) {
			Action* action = FindAction(name);
			if (!action || !m_Scopes.IsActive(action->GetScope())) continue;
			claimed |= action->GetScope() != InputScope::Global;
			result.push_back(action);
		}
		if (claimed)
			result.erase(std::remove_if(result.begin(), result.end(),
				[](const Action* a) { return a->GetScope() == InputScope::Global; }), result.end());
		return result;
	}

	bool InputManager::CanTrigger(const Action& action, KeyCode key, uint8_t modifiers) const {
		const std::vector<Action*> actions = ActionsFor(key, modifiers);
		return std::find(actions.begin(), actions.end(), &action) != actions.end();
	}

	void InputManager::OnKeyPressed(KeyCode key, uint8_t modifiers) {
		// Copied: an action may change the bindings
		for (Action* action : ActionsFor(key, modifiers)) {
			ActionState& state = m_ActionStates[action->GetName()];
			state.WasPressed = state.IsPressed;   // before IsPressed, so JustPressed() works
			state.IsPressed = true;
			if (action->IsPolled()) continue;
			const ActionContext context = action->GetContext();
			if ((context == ActionContext::Pressed && state.JustPressed()) || context == ActionContext::Any)
				action->Execute(state);
		}
	}

	void InputManager::OnKeyReleased(KeyCode key, uint8_t modifiers) {
		// Every action of the key, active or not: none may stay pressed
		for (const std::string& name : std::vector<std::string>(m_KeyMap.GetActionsFor(key, modifiers))) {
			auto it = m_ActionStates.find(name);
			if (it == m_ActionStates.end() || !it->second.IsPressed) continue;
			ActionState& state = it->second;
			state.WasPressed = true;
			state.IsPressed = false;
			Action* action = FindAction(name);
			if (action && !action->IsPolled() &&
				(action->GetContext() == ActionContext::Released || action->GetContext() == ActionContext::Any))
				action->Execute(state);
		}
	}

	// ============================================================================
	// ACTIONS AND BINDINGS
	// ============================================================================

	void InputManager::Register(Ref<Action> action) {
		const Action& registered = *action;
		ActionRegistry::Get().Register(action->GetName(), action);
		if (!m_Unbound.count(registered.GetName()) && m_KeyMap.GetBindingsFor(registered.GetName()).empty())
			BindDefaults(registered);
	}

	void InputManager::BindDefaults(const Action& action) {
		for (const KeyChord& chord : action.GetDefaultKeys()) m_KeyMap.Bind(chord.Key, chord.Modifiers, action.GetName());
	}

	void InputManager::BindMissingDefaults() {
		for (const auto& [name, action] : ActionRegistry::Get().GetAllActions())
			if (!m_Unbound.count(name) && m_KeyMap.GetBindingsFor(name).empty()) BindDefaults(*action);
	}

	void InputManager::SetKey(const std::string& action, KeyChord chord) {
		m_KeyMap.UnbindAction(action);
		m_KeyMap.Bind(chord.Key, chord.Modifiers, action);
		m_Unbound.erase(action);
	}

	void InputManager::ClearKeys(const std::string& action) {
		m_KeyMap.UnbindAction(action);
		m_Unbound.insert(action);
	}

	void InputManager::ResetAction(const std::string& action) {
		m_KeyMap.UnbindAction(action);
		m_Unbound.erase(action);
		if (const Action* a = FindAction(action)) BindDefaults(*a);
	}

	void InputManager::ResetToDefaults() {
		m_KeyMap.Clear();
		m_Unbound.clear();
		m_ActionStates.clear();
		BindMissingDefaults();
		SaveBindings();
	}

	std::vector<std::string> InputManager::GetConflicts(const std::string& actionName) const {
		std::vector<std::string> conflicts;
		const Action* action = FindAction(actionName);
		if (!action) return conflicts;
		for (const KeyBinding& binding : m_KeyMap.GetBindingsFor(actionName))
			for (const std::string& other : m_KeyMap.GetActionsFor(binding.Key, binding.Modifiers)) {
				const Action* o = FindAction(other);
				if (other != actionName && o && o->GetScope() == action->GetScope() &&
					std::find(conflicts.begin(), conflicts.end(), other) == conflicts.end())
					conflicts.push_back(other);
			}
		return conflicts;
	}

	bool InputManager::SaveBindings() {
		const std::filesystem::path path = InputConfig::GetEditorConfigPath();
		std::error_code error;
		std::filesystem::create_directories(path.parent_path(), error);
		if (InputConfig::Save(m_KeyMap, m_Unbound, path)) return true;
		LNX_LOG_ERROR("Failed to save the input bindings to {0}", path.string());
		return false;
	}

	bool InputManager::LoadBindings() {
		InputBindingsFile file;
		if (!InputConfig::Load(file, InputConfig::GetEditorConfigPath())) return false;
		m_KeyMap = std::move(file.Bindings);
		m_Unbound = std::move(file.Unbound);
		m_ActionStates.clear();
		// Actions added after the file was saved get their keys
		BindMissingDefaults();
		return true;
	}

	// ============================================================================
	// STATE
	// ============================================================================

	bool InputManager::IsActionDown(const std::string& actionName) const {
		const uint8_t held = HeldModifiers();
		for (const KeyBinding& binding : m_KeyMap.GetBindingsFor(actionName))
			if (Input::IsKeyPressed(binding.Key) && (held & binding.Modifiers) == binding.Modifiers) return true;
		return false;
	}

	bool InputManager::IsActionPressed(const std::string& actionName) const {
		auto it = m_ActionStates.find(actionName);
		return it != m_ActionStates.end() && it->second.IsPressed;
	}

} // namespace Lunex
