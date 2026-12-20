#include "stpch.h"
#include "BehaviorRun.h"

#include "AI/Steering.h"
#include "Log/Log.h"
#include "Scene/Scene.h"

#include <algorithm>
#include <cstdlib>

namespace Lunex::AI {

	static std::vector<BehaviorRun*>& Running() { static std::vector<BehaviorRun*> list; return list; }

	BehaviorRun::BehaviorRun(Ref<BehaviorTree> tree, std::shared_ptr<BehaviorShared> shared, int depth)
		: m_Tree(std::move(tree)), m_Shared(shared ? std::move(shared) : std::make_shared<BehaviorShared>()), m_Depth(depth) {
		Running().push_back(this);
		if (m_Tree) m_Shared->Board.Declare(m_Tree->Keys);
		Compile();
	}

	BehaviorRun::~BehaviorRun() { std::erase(Running(), this); }

	std::vector<BehaviorRun*> BehaviorRun::FindRunning(const BehaviorTree& tree) {
		std::vector<BehaviorRun*> found;
		for (BehaviorRun* r : Running()) if (r->m_Tree && r->m_Started && r->m_Tree->Path == tree.Path) found.push_back(r);
		return found;
	}

	void BehaviorRun::Compile() {
		m_Items.clear();
		m_ByNode.clear();
		const Graph::Node* root = m_Tree && m_Tree->Graph ? m_Tree->Graph->FindNodeByType(RootType) : nullptr;
		if (!root) return;
		m_Version = m_Tree->Graph->GetVersion();
		m_Revision = m_Tree->Graph->GetRevision();
		std::set<Graph::ID> seen;
		Add(*root, seen);
	}

	// The nodes moved in memory: they are looked for again, with what each one remembers. With other
	// nodes, or in another order, the tree starts again
	void BehaviorRun::Refresh() {
		if (!m_Tree || !m_Tree->Graph || (m_Tree->Graph->GetVersion() == m_Version && m_Tree->Graph->GetRevision() == m_Revision)) return;
		std::vector<Item> before = std::move(m_Items);
		const auto places = std::move(m_ByNode);
		Compile();
		m_Shared->Board.Declare(m_Tree->Keys);
		bool same = before.size() == m_Items.size();
		for (auto& [node, index] : m_ByNode) {
			const auto old = places.find(node);
			if (old == places.end()) { same = false; continue; }
			Item& was = before[static_cast<size_t>(old->second)];
			Item& now = m_Items[static_cast<size_t>(index)];
			same = same && old->second == index && was.Children == now.Children;
			now.Mem = std::move(was.Mem);
		}
		if (!same) m_Restart = true;
	}

	int BehaviorRun::Add(const Graph::Node& node, std::set<Graph::ID>& seen) {
		const NodeDef* def = FindBehavior(node.TypeName);
		if (!def || !seen.insert(node.NodeID).second) return -1;
		const int index = static_cast<int>(m_Items.size());
		m_Items.push_back({ &node, def });
		m_ByNode[node.NodeID] = index;
		std::vector<int> children;
		for (const Graph::Node* child : ChildrenOf(*m_Tree->Graph, node))
			if (const int c = Add(*child, seen); c >= 0) children.push_back(c);
		// Only composites choose between several
		if (def->Kind != NodeKind::Composite && children.size() > 1) children.resize(1);
		m_Items[static_cast<size_t>(index)].Children = std::move(children);
		return index;
	}

	const Memory* BehaviorRun::Find(Graph::ID node) const {
		const auto it = m_ByNode.find(node);
		return it != m_ByNode.end() ? &m_Items[static_cast<size_t>(it->second)].Mem : nullptr;
	}

	std::string BehaviorRun::Current() {
		Refresh();
		std::string text;
		for (const Item& i : m_Items) {
			if (i.Mem.Now != Status::Running || i.Def->Kind != NodeKind::Task) continue;
			const std::string name = i.Mem.Sub ? i.Mem.Sub->Current() : i.Node->TypeName == "BT.ScriptTask" ? ParamText(*i.Node, "Task") : i.Node->Title;
			if (!name.empty()) text += (text.empty() ? "" : ", ") + name;
		}
		return text;
	}

	bool BehaviorRun::FinishTask(bool success, const std::string& task) {
		bool any = false;
		for (const std::string& asked : m_Shared->Asked) if (task.empty() || asked == task) { m_Shared->Answers[asked] = success; any = true; }
		return any;
	}

	// ============================================================================
	// RUNNING
	// ============================================================================

	Status BehaviorRun::Update(Scene& scene, Entity self, float dt) {
		Refresh();
		if (m_Items.empty() || !self) return Status::Failure;
		if (!m_Started) {
			m_Started = true;
			m_Owner = static_cast<uint64_t>(self.GetUUID());
			if (m_Depth == 0) m_Shared->Home = Steering::PositionOf(scene, self);
		}
		if (m_Restart) {
			m_Restart = false;
			AbortItem(0, scene, self);
			for (Item& i : m_Items) if (i.Mem.Now == Status::Running) i.Mem.Now = Status::Aborted;   // (edited: no longer under the root)
		}
		m_Time += dt;
		return Tick(0, scene, self, dt);
	}

	void BehaviorRun::Abort(Scene& scene, Entity self) { Refresh(); if (!m_Items.empty()) AbortItem(0, scene, self); }

	Status BehaviorRun::Tick(int index, Scene& scene, Entity self, float dt) {
		Item& item = m_Items[static_cast<size_t>(index)];
		Step step{ scene, self, dt, *this, index, *item.Node, item.Mem, m_Shared->Board, *m_Shared };
		if (item.Mem.Now != Status::Running) {
			item.Mem.Begin();
			item.Mem.Now = Status::Running;
			if (item.Def->Enter) item.Def->Enter(step);
		}
		else item.Mem.Time += dt;
		const Status result = RunItem(step);
		item.Mem.Fresh = false;
		if (result == Status::Running) return result;
		item.Mem.Now = result;
		item.Mem.Ended = m_Time;
		if (item.Def->Leave) item.Def->Leave(step, false);
		item.Mem.Sub.reset();
		return result;
	}

	Status BehaviorRun::RunItem(Step& step) {
		const Item& item = m_Items[static_cast<size_t>(step.Item)];
		const NodeDef& def = *item.Def;
		if (def.Run) return def.Run(step);
		if (def.Test) {
			const std::string interrupts = step.Text("Interrupts");
			if (step.M.Fresh || interrupts == "Itself" || interrupts == "Both") {
				step.M.Seen = def.Test(step) != step.Flag("Not");
				if (!step.M.Seen) { if (step.Children()) step.AbortChild(0); return Status::Failure; }
				step.M.Passed = true;
			}
		}
		else if (def.Work) {
			step.M.Timer -= step.Dt;
			if (step.M.Fresh || step.M.Timer <= 0.0f) { step.M.Timer = std::max(step.Number("Every"), 0.0f); def.Work(step); }
		}
		return step.Children() ? step.TickChild(0) : Status::Success;
	}

	void BehaviorRun::AbortItem(int index, Scene& scene, Entity self) {
		Item& item = m_Items[static_cast<size_t>(index)];
		if (item.Mem.Now != Status::Running) return;
		for (const int child : item.Children) AbortItem(child, scene, self);
		Step step{ scene, self, 0.0f, *this, index, *item.Node, item.Mem, m_Shared->Board, *m_Shared };
		if (item.Mem.Sub) item.Mem.Sub->Abort(scene, self);
		if (item.Def->Leave) item.Def->Leave(step, true);
		item.Mem.Sub.reset();
		item.Mem.Now = Status::Aborted;
		item.Mem.Ended = m_Time;
	}

	// Conditions at the start of a branch that does not run: has one that interrupts become true, with the
	// rest of them true as well? (Only the change counts: a branch that has just failed does not come back
	// because its condition is still true)
	bool BehaviorRun::WantsTurn(int index, Scene& scene, Entity self, float dt) {
		bool rises = false;
		std::vector<Memory*> risen;
		for (int i = index; i >= 0;) {
			Item& item = m_Items[static_cast<size_t>(i)];
			if (item.Def->Kind != NodeKind::Condition && item.Def->Kind != NodeKind::Decorator && item.Def->Kind != NodeKind::Service) break;
			if (item.Def->Test) {
				Step step{ scene, self, dt, *this, i, *item.Node, item.Mem, m_Shared->Board, *m_Shared };
				if (item.Def->Test(step) == step.Flag("Not")) { item.Mem.Seen = false; return false; }
				const std::string interrupts = step.Text("Interrupts");
				if ((interrupts == "Lower ones" || interrupts == "Both") && !item.Mem.Seen) { rises = true; risen.push_back(&item.Mem); }
			}
			i = item.Children.empty() ? -1 : item.Children[0];
		}
		for (Memory* m : risen) m->Seen = true;
		return rises;
	}

	// ============================================================================
	// STEP
	// ============================================================================

	float Step::Number(const char* param) const {
		const std::string text = Text(param);
		char* end = nullptr;
		const float value = std::strtof(text.c_str(), &end);
		return text.empty() || (end && *end == 0) ? value : Board.Number(text);
	}

	glm::vec3 Step::Vector(const char* param) const { return glm::vec3(Blueprint::ParseValue("Vector", Text(param)).V); }

	Entity Step::Who(const char* param) const {
		const std::string key = Text(param);
		return key.empty() ? Self : Board.EntityOf(World, key);
	}

	bool Step::Place(const char* param, glm::vec3& out) const {
		const std::string key = Text(param);
		const Blackboard::Entry* entry = key.empty() ? nullptr : Board.Find(key);
		if (entry && entry->Type == "Vector") { out = glm::vec3(entry->Data.V); return entry->Filled; }
		const Entity e = Who(param);
		if (!e) return false;
		out = Steering::PositionOf(World, e);
		return true;
	}

	int Step::Children() const { return static_cast<int>(Run.m_Items[static_cast<size_t>(Item)].Children.size()); }
	Status Step::TickChild(int child) { return Run.Tick(Run.m_Items[static_cast<size_t>(Item)].Children[static_cast<size_t>(child)], World, Self, Dt); }
	void Step::AbortChild(int child) { Run.AbortItem(Run.m_Items[static_cast<size_t>(Item)].Children[static_cast<size_t>(child)], World, Self); }
	bool Step::WantsTurn(int child) { return Run.WantsTurn(Run.m_Items[static_cast<size_t>(Item)].Children[static_cast<size_t>(child)], World, Self, Dt); }

}
