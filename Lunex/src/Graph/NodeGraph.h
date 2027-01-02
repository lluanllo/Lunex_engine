#pragma once

/**
 * @file NodeGraph.h
 * @brief Generic, editor-agnostic node graph (data model + serialization).
 *
 * Shared base for every node-based tool: material graphs today, visual scripting
 * (blueprints) later. A graph only stores nodes, typed pins and links; what a node
 * MEANS is defined by a NodeRegistry for that domain (MaterialGraph registers the
 * material nodes, a future BlueprintGraph registers flow/script nodes).
 *
 * The editor UI lives in Lunex-Editor (UI/Graph/NodeGraphEditor, imgui-node-editor).
 */

#include <glm/glm.hpp>

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace YAML {
	class Emitter;
	class Node;
}

namespace Lunex::Graph {

	using ID = uint64_t;

	enum class PinType : uint8_t {
		Float = 0,
		Vec2,
		Vec3,
		Color,      // vec4
		Texture,    // sampled texture (RGBA) - legacy material graphs
		Flow,       // execution flow (blueprints)
		Any,
		Shader,     // BSDF closure (material graphs)
		Bool,       // blueprints
		Int,
		String,
		Entity,
		Geometry,   // meshes, points, curves, instances (geometry nodes)
		Material,   // a material asset: path in Pin::StringValue (geometry nodes)
		Pose,       // a skeleton pose (animation graphs)
		Transition, // state machine wiring: state -> transition -> state (animation graphs)
		Behavior,   // a node and its children (behavior trees)
		Sound,      // what is heard (sound graphs)
		Form,       // a shape (simulation graphs, and the three below)
		Feed,       // what gives gas or liquid
		Pull,       // a force
		Matter      // the gas or the liquid
	};

	enum class PinKind : uint8_t { Input = 0, Output };

	const char* PinTypeToString(PinType type);
	PinType PinTypeFromString(const std::string& s);
	bool ArePinTypesCompatible(PinType from, PinType to);

	struct Pin {
		ID PinID = 0;
		std::string Name;
		PinType Type = PinType::Float;
		PinKind Kind = PinKind::Input;
		glm::vec4 DefaultValue{ 0.0f };   // used by unconnected inputs
		glm::vec2 Range{ 0.0f };          // slider range for unconnected Float inputs (0,0 = free drag)
		bool HideValue = false;           // no inline editor (e.g. Normal: implicit geometry normal)
		bool MultiInput = false;          // takes several links, in link order (Join Geometry)
		std::string StringValue;          // String inputs (blueprints)
		std::string Label;                // display name when it differs from Name (unique key)
		std::string Panel;                // collapsible group in the node UI (Blender panels: "Coat", "Sheen"...)

		const std::string& DisplayName() const { return Label.empty() ? Name : Label; }
	};

	class NodeGraph;

	// ---- Built-in node types, available in every graph (not part of a domain registry) ----
	inline constexpr const char* RerouteType = "Graph.Reroute";          // pass-through point on a link
	inline constexpr const char* GroupType = "Graph.Group";              // node group (owns a subgraph)
	inline constexpr const char* GroupInputType = "Graph.GroupInput";    // inside a group: its inputs
	inline constexpr const char* GroupOutputType = "Graph.GroupOutput";  // inside a group: its outputs
	inline constexpr const char* NewSocketPin = "__new";                 // virtual socket that grows the group interface

	// Socket of a group interface (Blender "group sockets")
	struct InterfaceSocket {
		std::string Name;
		PinType Type = PinType::Float;
		glm::vec4 Default{ 0.0f };
		glm::vec2 Range{ 0.0f };
	};

	struct Node {
		ID NodeID = 0;
		std::string TypeName;             // registry key, e.g. "Material.TextureSample"
		std::string Title;
		glm::vec2 Position{ 0.0f };
		std::vector<Pin> Inputs;
		std::vector<Pin> Outputs;

		// Node-specific data (constant values, texture path, ...)
		glm::vec4 Value{ 0.0f };
		std::map<std::string, std::string> Properties;

		// The nodes inside: groups, and node types with NodeTypeInfo::BuildSubgraph (state machines, states)
		std::shared_ptr<NodeGraph> Subgraph;

		bool IsReroute() const { return TypeName == RerouteType; }
		bool IsGroup() const { return TypeName == GroupType; }

		Pin* FindInput(const std::string& name);
		Pin* FindOutput(const std::string& name);
		const Pin* FindInput(const std::string& name) const;
		const Pin* FindOutput(const std::string& name) const;
	};

	struct Link {
		ID LinkID = 0;
		ID FromPin = 0;   // output
		ID ToPin = 0;     // input
	};

	/**
	 * @brief Describes a node type: how to build its pins and where it appears in menus
	 */
	// Drop-down stored in Node::Properties[Key] (e.g. Math operation, Mix blend mode)
	struct NodeEnumProperty {
		std::string Key;
		std::vector<std::string> Options;
	};

	// Numeric value stored in Node::Properties[Key] (Blender node properties that are not sockets)
	struct NodeNumberProperty {
		std::string Key;
		float Min = 0.0f, Max = 0.0f;
		bool IsInt = false;
	};

	struct NodeTypeInfo {
		std::string TypeName;
		std::string Title;
		std::string Category;
		bool Unique = false;                         // e.g. the material output node
		std::function<void(Node&)> Build;            // adds pins + default values
		// Optional: the pins that depend on the properties of the node (those of the file it uses), added after Build
		std::function<bool(Node&)> Sockets;
		glm::vec4 HeaderColor{ 0.0f };               // 0 = category default of the editor
		float Width = 0.0f;                          // fixed node width (0 = auto)
		bool HiddenInMenu = false;                   // legacy types kept only for loading old files
		std::vector<NodeEnumProperty> Enums;
		std::vector<std::string> Toggles;            // checkboxes stored as "1"/"0" in Properties
		std::vector<NodeNumberProperty> Numbers;     // sliders stored as text in Properties
		std::string Description;
		// Optional: hide sockets that the current operation does not use (Blender-style)
		std::function<bool(const Node&, const Pin&)> PinVisible;
		// Optional: the node owns a graph of its own that the editor opens like a group (Tab /
		// double-click), e.g. a state machine and its states. Fills the new, empty subgraph.
		std::function<void(NodeGraph&)> BuildSubgraph;
		bool Renameable = false;                     // Title is the user's (saved with the node)
		bool PropertiesInDetails = false;            // Enums / Toggles / Numbers only in the details, not on the canvas
	};

	class NodeRegistry {
	public:
		void Register(const NodeTypeInfo& info);
		const NodeTypeInfo* Get(const std::string& typeName) const;
		const std::vector<std::string>& GetOrder() const { return m_Order; }

	private:
		std::map<std::string, NodeTypeInfo> m_Types;
		std::vector<std::string> m_Order;
	};

	class NodeGraph {
	public:
		explicit NodeGraph(const NodeRegistry* registry = nullptr) : m_Registry(registry), m_Counter(std::make_shared<ID>(1)) {}
		// Deep copy: group subgraphs are cloned (the copy gets its own ID counter)
		NodeGraph(const NodeGraph& other);
		NodeGraph& operator=(const NodeGraph& other);

		void SetRegistry(const NodeRegistry* registry);
		const NodeRegistry* GetRegistry() const { return m_Registry; }
		// Domain registry first, then the built-in types (reroute, groups)
		const NodeTypeInfo* GetTypeInfo(const std::string& typeName) const;
		static const NodeRegistry& GetBuiltinRegistry();

		// ---- Nodes ----
		Node* AddNode(const std::string& typeName, const glm::vec2& position = glm::vec2(0.0f));
		bool RemoveNode(ID nodeID);
		// Copy of a node (values, properties, input defaults) with fresh IDs; links are not copied
		Node* DuplicateNode(ID nodeID, const glm::vec2& offset = glm::vec2(40.0f));
		Node* FindNode(ID nodeID);
		const Node* FindNode(ID nodeID) const;
		Node* FindNodeByType(const std::string& typeName);
		const Node* FindNodeByType(const std::string& typeName) const;
		std::vector<Node>& GetNodes() { return m_Nodes; }
		const std::vector<Node>& GetNodes() const { return m_Nodes; }

		// ---- Pins ----
		Pin* FindPin(ID pinID);
		const Pin* FindPin(ID pinID) const;
		Node* FindPinOwner(ID pinID);
		const Node* FindPinOwner(ID pinID) const;

		// ---- Links ----
		// Validates kinds/types; an input accepts one link (the old one is replaced)
		bool CanConnect(ID a, ID b) const;
		const Link* Connect(ID a, ID b);
		bool RemoveLink(ID linkID);
		const Link* GetLinkInto(ID inputPin) const;
		const std::vector<Link>& GetLinks() const { return m_Links; }

		// Follow the link into an input: returns the source node/pin (or nulls). Reroutes are walked through.
		std::pair<const Node*, const Pin*> GetSource(ID inputPin) const;
		// Every source of an input (several for a MultiInput pin), in link order, reroutes walked through
		std::vector<std::pair<const Node*, const Pin*>> GetSources(ID inputPin) const;
		// Every input fed by an output (reroutes walked through)
		std::vector<std::pair<const Node*, const Pin*>> GetTargets(ID outputPin) const;

		// ---- Groups ----
		// Interface of this graph when it is the subgraph of a group node
		std::vector<InterfaceSocket>& GetInterfaceInputs() { return m_InterfaceInputs; }
		std::vector<InterfaceSocket>& GetInterfaceOutputs() { return m_InterfaceOutputs; }
		const std::vector<InterfaceSocket>& GetInterfaceInputs() const { return m_InterfaceInputs; }
		const std::vector<InterfaceSocket>& GetInterfaceOutputs() const { return m_InterfaceOutputs; }
		// Adds an interface socket (unique name) and refreshes the Group Input/Output nodes
		std::string AddInterfaceSocket(bool input, const std::string& name, PinType type, const glm::vec4& def = glm::vec4(0.0f), const glm::vec2& range = glm::vec2(0.0f));
		void RemoveInterfaceSocket(bool input, size_t index);
		// Rebuilds Group Input / Group Output pins from the interface (keeps pin IDs by name)
		void SyncInterfaceNodes();
		// Rebuilds a group node's pins from its subgraph interface (keeps pin IDs / defaults by name)
		void SyncGroupNode(Node& group);
		// Rebuilds the pins of a node with NodeTypeInfo::Sockets (keeps pin IDs / defaults by name). True when they change
		bool SyncSockets(Node& node);
		// Of every one of them, in nested graphs too
		bool SyncSocketsDeep();
		// Syncs every group node of this graph and of every nested subgraph
		void SyncGroupsDeep();
		// Empty subgraph sharing this graph's ID space, with Group Input / Output nodes
		std::shared_ptr<NodeGraph> CreateSubgraph();
		// Empty subgraph sharing this graph's ID space (nothing in it)
		std::shared_ptr<NodeGraph> CreateEmptySubgraph();
		// Ctrl+G: moves `nodes` into a new group node (links crossing the selection become sockets). Returns the group node ID.
		ID MakeGroup(const std::vector<ID>& nodes);
		// Ctrl+Alt+G: puts the group's nodes back into this graph
		bool Ungroup(ID groupNode);

		// Lookups through every nested group (IDs are unique in the whole tree)
		Node* FindNodeDeep(ID nodeID);
		const Node* FindNodeDeep(ID nodeID) const;
		Pin* FindPinDeep(ID pinID);
		const Pin* FindPinDeep(ID pinID) const;

		// ---- Copies between graphs (clipboard, group library, append) ----
		// The nodes (with groups) and the links between them as YAML text
		std::string ExportNodes(const std::vector<ID>& nodes) const;
		// Adds exported nodes with fresh IDs, centered at `position`. Returns the new node IDs
		std::vector<ID> ImportNodes(const std::string& text, const glm::vec2& position);

		// Groups stored in a file (exported nodes, or an asset with a "NodeGraph" key), nested ones too.
		// Assets also give one entry with every node except `outputType`.
		struct NamedNodes { std::string Name; std::string Text; };
		static std::vector<NamedNodes> ExtractGroups(const std::string& fileText, const NodeRegistry* registry, const std::string& outputType);

		// ---- Change tracking ----
		uint64_t GetVersion() const { return m_Version; }
		void Touch() { m_Version++; }
		// Whole state as text, and back into this same object (undo history)
		std::string ToText() const;
		bool FromText(const std::string& text);
		// Changes when the content was replaced from outside: editors refresh node positions
		uint64_t GetRevision() const { return m_Revision; }

		// ---- Serialization ----
		// `property`: how the value of a property is written in a file, when it is not as it is (paths of assets)
		using PropertyText = std::string (*)(const std::string& name, const std::string& value);
		void Serialize(YAML::Emitter& out, PropertyText property = nullptr) const;
		bool Deserialize(const YAML::Node& node);

	private:
		ID NextID() { return (*m_Counter)++; }
		void AssignPinIDs(Node& node);
		void BuildBuiltinPins(Node& node);
		void SetCounterDeep(const std::shared_ptr<ID>& counter);
		ID MaxIDDeep() const;
		bool DeserializeInto(const YAML::Node& data);

		const NodeRegistry* m_Registry = nullptr;
		std::vector<Node> m_Nodes;
		std::vector<Link> m_Links;
		std::shared_ptr<ID> m_Counter;          // shared by a graph and all its subgraphs
		std::vector<InterfaceSocket> m_InterfaceInputs, m_InterfaceOutputs;
		uint64_t m_Version = 1;
		uint64_t m_Revision = 1;
	};

} // namespace Lunex::Graph
