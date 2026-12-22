#pragma once

/**
 * @file Blackboard.h
 * @brief What an AI knows: named values with a type that its behavior tree, its scripts and its
 * blueprint read and write ("Target", "Alert", "Last Seen"...).
 */

#include "Graph/NodeGraph.h"
#include "Scripting/Blueprint/Blueprint.h"

#include <glm/glm.hpp>

#include <map>
#include <string>
#include <vector>

namespace Lunex {

	class Scene;
	class Entity;

	namespace AI {

		using Blueprint::Value;

		// A value declared in a behavior tree. Exposed ones can be changed per entity in the inspector
		struct BlackboardKey {
			std::string Name;
			std::string Type = "Float";      // Float, Int, Bool, Vector, String, Entity
			std::string Default;             // as text; vectors and entities without it start empty
			bool Exposed = false;
		};

		const std::vector<std::string>& BlackboardTypes();
		Graph::PinType PinTypeOf(const std::string& type);

		class Blackboard {
		public:
			struct Entry { std::string Type; Value Data; bool Filled = false; };

			// Keeps the values of the keys that are there already (subtrees share the board of their tree)
			void Declare(const std::vector<BlackboardKey>& keys, const std::map<std::string, std::string>& changed = {});
			const Entry* Find(const std::string& key) const;
			// Makes the key when nobody declared it. Numbers of any kind are interchangeable; otherwise
			// the type has to be the one of the key (false: nothing changed)
			bool Set(const std::string& key, const std::string& type, const Value& value);
			bool SetNumber(const std::string& key, float value);
			bool SetVector(const std::string& key, const glm::vec3& value);
			bool SetEntity(const std::string& key, Entity value);
			void Clear(const std::string& key);

			float Number(const std::string& key) const;
			glm::vec3 Vector(const std::string& key) const;
			Entity EntityOf(Scene& scene, const std::string& key) const;   // empty when it was destroyed
			// True, not zero, not empty, or an entity that still exists
			bool IsSet(Scene& scene, const std::string& key) const;
			std::string Text(Scene& scene, const std::string& key) const;
			// "{Target} at {Distance} m" with the values
			std::string Format(Scene& scene, const std::string& text) const;

			const std::map<std::string, Entry>& All() const { return m_Entries; }

		private:
			std::map<std::string, Entry> m_Entries;
		};

	}

}
