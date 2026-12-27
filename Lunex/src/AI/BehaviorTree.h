#pragma once

/**
 * @file BehaviorTree.h
 * @brief Behavior trees (.lubehavior): what an AI decides to do, as a node graph.
 *
 * The tree grows from the Root to the right; the children of a node go from top to bottom, the most
 * important first. Every frame the tree continues where it was:
 *
 *  - Composites choose: Selector (the first child that succeeds), Sequence (all of them in order),
 *    Parallel (at the same time), Random.
 *  - Conditions let their branch run or not. With Interrupts they also watch while something else runs:
 *    "Itself" stops the branch when the condition stops being true; "Lower ones" takes the turn from
 *    the children below it (of a Selector) when it becomes true.
 *  - Decorators change how their branch ends (Loop, Cooldown, Time Limit, Invert...).
 *  - Services do something now and then while their branch runs (look for a target).
 *  - Tasks are the leaves: wait, move, play an animation, or something of a script (Script Task).
 *
 * What the AI knows is in its Blackboard. BehaviorRun.h executes the tree on an entity.
 */

#include "AI/Blackboard.h"
#include "Core/Core.h"
#include "Graph/NodeGraph.h"

#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace Lunex::AI {

	struct Step;

	enum class Status : uint8_t { Idle = 0, Running, Success, Failure, Aborted };

	// A setting of a node, kept as text in Node::Properties[Name]
	struct Param {
		enum class Kind {
			Number,      // or the name of a key
			Flag, Text, Choice,
			Key,         // a key of the blackboard (Types: which ones, empty = any)
			Value,       // of the type of the key in the param named Of
			Vector, Tag, Sound, Tree
		};
		std::string Name;
		Kind Type = Kind::Number;
		std::string Default;
		std::string Help;
		std::vector<std::string> Options;        // Choice: what it can be. Key: its types
		float Min = 0.0f, Max = 0.0f;
		std::string Of;                          // Value: param with the key
		std::function<bool(const Graph::Node&)> Visible;
	};

	enum class NodeKind : uint8_t { Root = 0, Composite, Condition, Decorator, Service, Task };

	struct NodeDef {
		NodeKind Kind = NodeKind::Task;
		std::vector<Param> Params;
		// How it runs. Conditions only need Test, services only Work; the others need Run
		std::function<void(Step&)> Enter;
		std::function<Status(Step&)> Run;
		std::function<void(Step&, bool aborted)> Leave;
		std::function<bool(Step&)> Test;
		std::function<void(Step&)> Work;
		// One line for the canvas
		std::function<std::string(const Graph::Node&)> Summary;
	};

	const Graph::NodeRegistry& BehaviorRegistry();
	const NodeDef* FindBehavior(const std::string& type);
	// The text of a setting, or its default
	std::string ParamText(const Graph::Node& node, const std::string& name);

	inline constexpr const char* BehaviorExtension = ".lubehavior";
	inline constexpr const char* RootType = "BT.Root";

	// The nodes below one, in the order they run (from top to bottom)
	std::vector<const Graph::Node*> ChildrenOf(const Graph::NodeGraph& graph, const Graph::Node& node);
	// Puts every node in its place: parents on the left, children in their order
	void Arrange(Graph::NodeGraph& graph);

	class BehaviorTree {
	public:
		std::string Name;
		std::filesystem::path Path;
		std::vector<BlackboardKey> Keys;
		std::shared_ptr<Graph::NodeGraph> Graph;

		const BlackboardKey* FindKey(const std::string& name) const;

		// Another name for a key, in the nodes that use it as well
		void RenameKey(const std::string& name, const std::string& to);

		bool Save();
		std::string FileText() const;   // what Save writes
		// Keys and graph, and back into this same object (undo history)
		std::string ToText() const;
		void FromText(const std::string& text);
		static Ref<BehaviorTree> Load(const std::filesystem::path& path);
		// Cached by path, read again when the file changes
		static Ref<BehaviorTree> GetOrLoad(const std::filesystem::path& path);
		// The changes made here are thrown away: the next GetOrLoad reads the file
		void Forget() { m_LoadedTime = {}; }
		// A tree that wanders around, ready to be changed
		static Ref<BehaviorTree> CreateNew(const std::filesystem::path& path);

	private:
		std::filesystem::file_time_type m_LoadedTime{};
	};

}
