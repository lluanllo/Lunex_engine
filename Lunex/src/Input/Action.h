#pragma once

#include "Core/Core.h"
#include "Input/InputScope.h"
#include "Input/KeyBinding.h"

#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace Lunex {

	/**
	 * ActionContext - When a key event runs an action
	 */
	enum class ActionContext {
		Pressed,  // once when the key goes down
		Released, // once when the key goes up
		Held,     // every frame while the key is down
		Any       // on every change
	};

	/**
	 * ActionState - Current state of an action
	 */
	struct ActionState {
		bool IsPressed = false;
		bool WasPressed = false; // Previous frame state
		float HeldTime = 0.0f;   // How long has been held (seconds)

		bool JustPressed() const { return IsPressed && !WasPressed; }
		bool JustReleased() const { return !IsPressed && WasPressed; }
		bool IsHeld() const { return IsPressed && WasPressed; }
	};

	// A key with the modifiers that must be held
	struct KeyChord {
		KeyCode Key = Key::Space;
		uint8_t Modifiers = KeyModifiers::None;
	};

	/**
	 * ActionInfo - What the user sees of an action (Input Settings) and where it applies
	 */
	struct ActionInfo {
		std::string Name;                       // "Viewport.Move"
		std::string Description;
		std::string Scope = InputScope::Global;
		std::vector<KeyChord> DefaultKeys;      // bound when the user has not chosen keys
		bool Remappable = true;
	};

	/**
	 * Action - A logical operation that keys trigger (Command Pattern): decouples "what key"
	 * from "what happens".
	 */
	class Action {
	public:
		explicit Action(ActionInfo info) : m_Info(std::move(info)) {}
		virtual ~Action() = default;

		virtual void Execute(const ActionState& state) = 0;
		virtual ActionContext GetContext() const = 0;
		// Read by its owner while it draws (Shortcuts::Pressed, InputManager::IsActionDown)
		// instead of run by key events
		virtual bool IsPolled() const { return false; }

		const ActionInfo& GetInfo() const { return m_Info; }
		const std::string& GetName() const { return m_Info.Name; }
		const std::string& GetDescription() const { return m_Info.Description; }
		const std::string& GetScope() const { return m_Info.Scope; }
		const std::vector<KeyChord>& GetDefaultKeys() const { return m_Info.DefaultKeys; }
		bool IsRemappable() const { return m_Info.Remappable; }

	private:
		ActionInfo m_Info;
	};

	/**
	 * FunctionAction - Runs a function when its keys say so
	 */
	class FunctionAction : public Action {
	public:
		using ActionFunc = std::function<void(const ActionState&)>;

		FunctionAction(ActionInfo info, ActionContext context, ActionFunc func)
			: Action(std::move(info)), m_Context(context), m_Function(std::move(func)) {}

		void Execute(const ActionState& state) override { if (m_Function) m_Function(state); }
		ActionContext GetContext() const override { return m_Context; }

	private:
		ActionContext m_Context;
		ActionFunc m_Function;
	};

	/**
	 * PolledAction - Named, remappable keys that their owner reads while it draws (a panel's own
	 * shortcuts, the fly camera keys). Key events do not run anything.
	 */
	class PolledAction : public Action {
	public:
		explicit PolledAction(ActionInfo info) : Action(std::move(info)) {}

		void Execute(const ActionState&) override {}
		ActionContext GetContext() const override { return ActionContext::Pressed; }
		bool IsPolled() const override { return true; }
	};

} // namespace Lunex
