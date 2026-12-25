#pragma once

/**
 * @file BehaviorRun.h
 * @brief A behavior tree running on an entity: where it is, what every node remembers, and what the
 * nodes see while they run (Step).
 */

#include "AI/BehaviorTree.h"
#include "Scene/Entity.h"

#include <map>
#include <memory>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

namespace Lunex::AI {

	class BehaviorRun;

	// What a node remembers
	struct Memory {
		Status Now = Status::Idle;       // of this run, or how the last one ended
		float Ended = -1000.0f;          // time of the tree when it ended

		// From when it starts to when it ends
		float Time = 0.0f, Timer = 0.0f;
		int Child = 0, Count = 0;
		bool Fresh = true, Passed = false;
		glm::vec3 Point{ 0.0f };
		glm::vec3 Goal{ 0.0f };           // where a way was asked to
		std::vector<glm::vec3> Way;       // the corners still ahead
		bool Partial = false;             // the way only gets close
		std::vector<int> Order;
		std::vector<Status> Results;
		std::shared_ptr<BehaviorRun> Sub;

		// Kept between runs
		bool Seen = false;               // what the condition said the last time
		float Until = -1.0f;             // cooldown
		float LastSeen = -1000.0f;
		int Index = -1, Direction = 1;

		void Begin() { Time = Timer = 0.0f; Child = Count = 0; Fresh = true; Passed = Partial = false; Point = Goal = glm::vec3(0.0f); Way.clear(); Order.clear(); Results.clear(); Sub.reset(); }
	};

	// Shared by a tree and its subtrees
	struct BehaviorShared {
		Blackboard Board;
		glm::vec3 Home{ 0.0f };                  // where the entity was when the tree started
		std::set<std::string> Asked;             // script tasks that are running
		std::map<std::string, bool> Answers;     // the ones that a script finished
		bool Moving = false;                     // a Move To is taking the entity somewhere (a Route waits)
	};

	class BehaviorRun {
	public:
		explicit BehaviorRun(Ref<BehaviorTree> tree, std::shared_ptr<BehaviorShared> shared = nullptr, int depth = 0);
		~BehaviorRun();
		BehaviorRun(const BehaviorRun&) = delete;
		BehaviorRun& operator=(const BehaviorRun&) = delete;

		// One frame. It starts again when the tree ends
		Status Update(Scene& scene, Entity self, float dt);
		// Stops what is running
		void Abort(Scene& scene, Entity self);
		// From the root, in the next frame
		void Restart() { m_Restart = true; }
		// A script ended a Script Task (`task` empty: the ones that are running); false when there was none
		bool FinishTask(bool success, const std::string& task = {});

		const Ref<BehaviorTree>& Tree() const { return m_Tree; }
		Blackboard& Board() { return m_Shared->Board; }
		const std::shared_ptr<BehaviorShared>& SharedState() const { return m_Shared; }
		const Memory* Find(Graph::ID node) const;
		float Now() const { return m_Time; }
		int Depth() const { return m_Depth; }
		uint64_t Owner() const { return m_Owner; }
		// Titles of the tasks that are running, subtrees included ("Move To, Look At")
		std::string Current();
		// The ones of a tree (live view of the editor)
		static std::vector<BehaviorRun*> FindRunning(const BehaviorTree& tree);

	private:
		friend struct Step;
		struct Item { const Graph::Node* Node = nullptr; const NodeDef* Def = nullptr; std::vector<int> Children; Memory Mem; };

		void Compile();
		void Refresh();                          // the tree was edited while it runs
		int Add(const Graph::Node& node, std::set<Graph::ID>& seen);
		Status Tick(int item, Scene& scene, Entity self, float dt);
		Status RunItem(Step& step);
		void AbortItem(int item, Scene& scene, Entity self);
		bool WantsTurn(int item, Scene& scene, Entity self, float dt);

		Ref<BehaviorTree> m_Tree;
		std::shared_ptr<BehaviorShared> m_Shared;
		std::vector<Item> m_Items;               // 0: the root
		std::unordered_map<Graph::ID, int> m_ByNode;
		uint64_t m_Version = 0, m_Revision = 0;  // of the graph when it was compiled
		float m_Time = 0.0f;
		int m_Depth = 0;
		bool m_Restart = false, m_Started = false;
		uint64_t m_Owner = 0;
	};

	// What a node sees while it runs
	struct Step {
		Scene& World;
		Entity Self;
		float Dt;
		BehaviorRun& Run;
		int Item;
		const Graph::Node& Node;
		Memory& M;
		Blackboard& Board;
		BehaviorShared& Shared;

		// ---- Settings
		std::string Text(const char* param) const { return ParamText(Node, param); }
		float Number(const char* param) const;                  // written, or in a key
		bool Flag(const char* param) const { return Text(param) == "1"; }
		glm::vec3 Vector(const char* param) const;
		// The point of a key (an entity or a position); false when it has none. Empty key: this entity
		bool Place(const char* param, glm::vec3& out) const;
		Entity Who(const char* param) const;                    // empty key: this entity
		float Now() const { return Run.m_Time; }

		// ---- Children
		int Children() const;
		Status TickChild(int child);
		void AbortChild(int child);
		bool WantsTurn(int child);
	};

}
