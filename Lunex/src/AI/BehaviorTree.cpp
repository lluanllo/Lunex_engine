#include "stpch.h"
#include "BehaviorTree.h"

#include "Log/Log.h"

#include <yaml-cpp/yaml.h>

#include <algorithm>
#include <fstream>
#include <set>

namespace Lunex::AI {

	using namespace Graph;

	std::string ParamText(const Node& node, const std::string& name) {
		if (const auto it = node.Properties.find(name); it != node.Properties.end()) return it->second;
		if (const NodeDef* def = FindBehavior(node.TypeName))
			for (const Param& p : def->Params) if (p.Name == name) return p.Default;
		return {};
	}

	std::vector<const Node*> ChildrenOf(const NodeGraph& graph, const Node& node) {
		std::vector<const Node*> children;
		for (const Pin& out : node.Outputs)
			for (const auto& [target, pin] : graph.GetTargets(out.PinID)) if (target) children.push_back(target);
		std::stable_sort(children.begin(), children.end(), [](const Node* a, const Node* b) {
			return a->Position.y != b->Position.y ? a->Position.y < b->Position.y : a->Position.x < b->Position.x;
		});
		return children;
	}

	void Arrange(NodeGraph& graph) {
		constexpr float kColumn = 290.0f, kRow = 125.0f;
		const Node* root = graph.FindNodeByType(RootType);
		if (!root) return;
		std::map<ID, glm::vec2> places;
		std::set<ID> seen;
		float row = 0.0f;
		std::function<float(const Node&, int)> place = [&](const Node& node, int depth) {
			seen.insert(node.NodeID);
			float first = 0.0f, last = 0.0f;
			int count = 0;
			for (const Node* child : ChildrenOf(graph, node)) {
				if (seen.count(child->NodeID)) continue;
				last = place(*child, depth + 1);
				if (count++ == 0) first = last;
			}
			const float y = count ? (first + last) * 0.5f : row++;
			places[node.NodeID] = glm::vec2(static_cast<float>(depth) * kColumn, y * kRow);
			return y;
		};
		const float top = place(*root, 0);
		for (Node& n : graph.GetNodes()) if (const auto it = places.find(n.NodeID); it != places.end()) n.Position = it->second - glm::vec2(0.0f, top * kRow);
		graph.Touch();
		graph.FromText(graph.ToText());   // (the canvas reads the positions again)
	}

	const BlackboardKey* BehaviorTree::FindKey(const std::string& name) const {
		for (const BlackboardKey& key : Keys) if (key.Name == name) return &key;
		return nullptr;
	}

	void BehaviorTree::RenameKey(const std::string& name, const std::string& to) {
		for (BlackboardKey& key : Keys) if (key.Name == name) key.Name = to;
		if (!Graph) return;
		for (Node& node : Graph->GetNodes())
			if (const NodeDef* def = FindBehavior(node.TypeName))
				for (const Param& p : def->Params)
					if ((p.Type == Param::Kind::Key || p.Type == Param::Kind::Number) && ParamText(node, p.Name) == name) node.Properties[p.Name] = to;
		Graph->Touch();
	}

	static void WriteKeys(YAML::Emitter& out, const std::vector<BlackboardKey>& keys) {
		out << YAML::BeginSeq;
		for (const BlackboardKey& k : keys)
			out << YAML::Flow << YAML::BeginMap << YAML::Key << "Name" << YAML::Value << k.Name << YAML::Key << "Type" << YAML::Value << k.Type
				<< YAML::Key << "Default" << YAML::Value << k.Default << YAML::Key << "Exposed" << YAML::Value << k.Exposed << YAML::EndMap;
		out << YAML::EndSeq;
	}

	static std::vector<BlackboardKey> ReadKeys(const YAML::Node& data) {
		std::vector<BlackboardKey> keys;
		for (const auto& k : data)
			keys.push_back({ k["Name"].as<std::string>(""), k["Type"].as<std::string>("Float"), k["Default"].as<std::string>(""), k["Exposed"].as<bool>(false) });
		return keys;
	}

	std::string BehaviorTree::ToText() const {
		YAML::Emitter out;
		out << YAML::BeginMap << YAML::Key << "Blackboard" << YAML::Value;
		WriteKeys(out, Keys);
		out << YAML::Key << "Graph" << YAML::Value << YAML::Literal << (Graph ? Graph->ToText() : std::string()) << YAML::EndMap;
		return out.c_str();
	}

	void BehaviorTree::FromText(const std::string& text) {
		try {
			const YAML::Node data = YAML::Load(text);
			Keys = ReadKeys(data["Blackboard"]);
			if (Graph) { Graph->FromText(data["Graph"].as<std::string>("")); Graph->Touch(); }
		}
		catch (const YAML::Exception& e) { LNX_LOG_ERROR("Behavior tree: {0}", e.what()); }
	}

	std::string BehaviorTree::FileText() const {
		if (!Graph) return {};
		YAML::Emitter out;
		out << YAML::BeginMap;
		out << YAML::Key << "BehaviorTree" << YAML::Value << Name;
		out << YAML::Key << "Blackboard" << YAML::Value;
		WriteKeys(out, Keys);
		out << YAML::Key << "Graph" << YAML::Value;
		Graph->Serialize(out);
		out << YAML::EndMap;
		return out.c_str();
	}

	bool BehaviorTree::Save() {
		if (!Graph) return false;
		std::error_code ec;
		std::filesystem::create_directories(Path.parent_path(), ec);
		std::ofstream file(Path);
		if (!file) return false;
		file << FileText();
		file.close();
		if (!file) return false;
		m_LoadedTime = std::filesystem::last_write_time(Path, ec);   // (what is in the cache is this one)
		return true;
	}

	Ref<BehaviorTree> BehaviorTree::Load(const std::filesystem::path& path) {
		try {
			const YAML::Node data = YAML::LoadFile(path.string());
			auto tree = CreateRef<BehaviorTree>();
			tree->Path = path;
			tree->Name = path.stem().string();   // the one inside is old in a copied or renamed file
			tree->Keys = ReadKeys(data["Blackboard"]);
			tree->Graph = std::make_shared<NodeGraph>(&BehaviorRegistry());
			if (data["Graph"]) tree->Graph->Deserialize(data["Graph"]);
			std::error_code ec;
			tree->m_LoadedTime = std::filesystem::last_write_time(path, ec);
			return tree;
		}
		catch (const std::exception& e) {
			LNX_LOG_ERROR("Behavior tree: cannot load {0}: {1}", path.string(), e.what());
			return nullptr;
		}
	}

	Ref<BehaviorTree> BehaviorTree::GetOrLoad(const std::filesystem::path& path) {
		static std::unordered_map<std::string, Ref<BehaviorTree>> cache;
		std::error_code ec;
		if (path.empty() || !std::filesystem::is_regular_file(path, ec)) return nullptr;
		const std::filesystem::path real = std::filesystem::weakly_canonical(path, ec);
		const std::string key = real.string();
		const auto time = std::filesystem::last_write_time(path, ec);
		const auto it = cache.find(key);
		if (it != cache.end() && it->second && (ec || it->second->m_LoadedTime == time)) return it->second;
		auto tree = Load(real);
		if (tree) cache[key] = tree;
		return tree;
	}

	Ref<BehaviorTree> BehaviorTree::CreateNew(const std::filesystem::path& path) {
		auto tree = CreateRef<BehaviorTree>();
		tree->Path = path;
		tree->Name = path.stem().string();
		tree->Keys = { { "Destination", "Vector", "", false } };
		tree->Graph = std::make_shared<NodeGraph>(&BehaviorRegistry());
		NodeGraph& g = *tree->Graph;
		auto add = [&](const char* type, ID parent, float x, float y) {
			const ID id = g.AddNode(type, { x, y })->NodeID;
			if (parent) g.Connect(g.FindNode(parent)->Outputs[0].PinID, g.FindNode(id)->Inputs[0].PinID);
			return id;
		};
		const ID root = add(RootType, 0, 0.0f, 0.0f);
		const ID choose = add("BT.Selector", root, 290.0f, 0.0f);
		const ID wander = add("BT.Sequence", choose, 580.0f, 0.0f);
		g.FindNode(add("BT.RandomPoint", wander, 870.0f, -125.0f))->Properties["Save In"] = "Destination";
		g.FindNode(add("BT.MoveTo", wander, 870.0f, 0.0f))->Properties["Target"] = "Destination";
		add("BT.Wait", wander, 870.0f, 125.0f);
		return tree->Save() ? tree : nullptr;
	}

}
