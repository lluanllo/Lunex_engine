#pragma once

#include "Core/Core.h"
#include "KeyBinding.h"
#include "Log/Log.h"

#include <algorithm>
#include <unordered_map>
#include <vector>

namespace Lunex {

	/**
	 * KeyMap - Which actions each key + modifiers triggers
	 *
	 * A key may trigger several actions: each action decides whether it applies in the current
	 * situation (e.g. S moves the fly camera back while the right button is held, and scales the
	 * selection in the viewport otherwise).
	 *
	 * Usage:
	 *   KeyMap keyMap;
	 *   keyMap.Bind(Key::W, KeyModifiers::None, "MoveForward");
	 *   keyMap.Bind(Key::S, KeyModifiers::Ctrl, "SaveScene");
	 *   for (const std::string& action : keyMap.GetActionsFor(Key::W, KeyModifiers::None)) { ... }
	 */
	class KeyMap {
	public:
		KeyMap() = default;

		/**
		 * Bind a key+modifiers to an action
		 * @return false if that action was already bound to that key
		 */
		bool Bind(KeyCode key, uint8_t modifiers, const std::string& actionName) {
			auto& actions = m_Bindings[KeyBinding(key, modifiers, "")];
			if (std::find(actions.begin(), actions.end(), actionName) != actions.end()) return false;
			actions.push_back(actionName);
			return true;
		}

		/** Unbind every action of a key+modifiers */
		void Unbind(KeyCode key, uint8_t modifiers) {
			m_Bindings.erase(KeyBinding(key, modifiers, ""));
		}

		/** Unbind one action from a key+modifiers */
		void Unbind(KeyCode key, uint8_t modifiers, const std::string& actionName) {
			auto it = m_Bindings.find(KeyBinding(key, modifiers, ""));
			if (it == m_Bindings.end()) return;
			auto& actions = it->second;
			actions.erase(std::remove(actions.begin(), actions.end(), actionName), actions.end());
			if (actions.empty()) m_Bindings.erase(it);
		}

		/** Unbind all keys of an action */
		void UnbindAction(const std::string& actionName) {
			for (auto it = m_Bindings.begin(); it != m_Bindings.end();) {
				auto& actions = it->second;
				actions.erase(std::remove(actions.begin(), actions.end(), actionName), actions.end());
				it = actions.empty() ? m_Bindings.erase(it) : std::next(it);
			}
		}

		/** Actions triggered by a key+modifiers (in binding order) */
		const std::vector<std::string>& GetActionsFor(KeyCode key, uint8_t modifiers) const {
			static const std::vector<std::string> kNone;
			auto it = m_Bindings.find(KeyBinding(key, modifiers, ""));
			return it != m_Bindings.end() ? it->second : kNone;
		}

		/** Keys of an action */
		std::vector<KeyBinding> GetBindingsFor(const std::string& actionName) const {
			std::vector<KeyBinding> result;
			for (const auto& [binding, actions] : m_Bindings)
				if (std::find(actions.begin(), actions.end(), actionName) != actions.end())
					result.emplace_back(binding.Key, binding.Modifiers, actionName);
			return result;
		}

		bool IsBound(KeyCode key, uint8_t modifiers) const {
			return m_Bindings.find(KeyBinding(key, modifiers, "")) != m_Bindings.end();
		}

		/** Every (key, action) pair, sorted by key so saved files are stable */
		std::vector<KeyBinding> GetAllBindings() const {
			std::vector<KeyBinding> result;
			for (const auto& [binding, actions] : m_Bindings)
				for (const std::string& action : actions)
					result.emplace_back(binding.Key, binding.Modifiers, action);
			std::sort(result.begin(), result.end(), [](const KeyBinding& a, const KeyBinding& b) {
				if (a.Key != b.Key) return a.Key < b.Key;
				if (a.Modifiers != b.Modifiers) return a.Modifiers < b.Modifiers;
				return a.ActionName < b.ActionName;
			});
			return result;
		}

		void Clear() { m_Bindings.clear(); }

		/** Number of (key, action) pairs */
		size_t GetBindingCount() const {
			size_t count = 0;
			for (const auto& [binding, actions] : m_Bindings) count += actions.size();
			return count;
		}

	private:
		// Key + modifiers (the binding's action name is unused here) -> actions
		std::unordered_map<KeyBinding, std::vector<std::string>, KeyBindingHash> m_Bindings;
	};

} // namespace Lunex
