#pragma once

/**
 * @file Blueprint.h
 * @brief Visual scripting: node graphs (.lublueprint) interpreted per entity.
 *
 * A blueprint is a Graph::NodeGraph whose nodes come from the blueprint registry:
 * events (On Start, On Update, On Key...), flow control (Branch, Sequence, For Loop,
 * Delay, Do Once), actions on the entity (transform, physics, materials, particles,
 * animation) and pure data nodes (math, vectors, comparisons, variables, input).
 *
 * It is attached through the ScriptComponent (BlueprintPath) and executed by the
 * BlueprintSystem in Play mode, next to the C++ scripts. Execution follows the white
 * Flow links; data inputs are pulled from pure nodes on demand.
 */

#include "Core/Core.h"
#include "Graph/NodeGraph.h"

#include <glm/glm.hpp>

#include <filesystem>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace Lunex {

	struct GameEvent;
	struct PluginNodeDesc;

	class Scene;
	class Entity;

	namespace Blueprint {

		const Graph::NodeRegistry& GetRegistry();

		// Nodes of plugins (BlueprintPluginNodes.cpp): added once, run while their plugin is loaded
		bool AddPluginNode(const std::string& plugin, const PluginNodeDesc& desc);
		void RemovePluginNodes(const std::string& plugin);

		// A new blueprint with On Start / On Update ready to be wired
		std::shared_ptr<Graph::NodeGraph> CreateDefault();

		// Variable declared in the blueprint. Exposed ones can be changed per entity in the inspector
		struct Variable {
			std::string Name;
			std::string Type = "Float";      // Float, Int, Bool, Vector, Color, String, Entity
			std::string Default;
			bool Exposed = false;
		};

		class BlueprintAsset {
		public:
			std::string Name;
			std::vector<Variable> Variables;
			std::filesystem::path Path;
			std::shared_ptr<Graph::NodeGraph> Graph;

			bool Save() const;
			std::string FileText() const;   // what Save writes
			static Ref<BlueprintAsset> Load(const std::filesystem::path& path);
			// Cached by path, reloaded when the file changes on disk
			static Ref<BlueprintAsset> GetOrLoad(const std::filesystem::path& path);
			// The changes made here are thrown away: the next GetOrLoad reads the file
			void Forget() { m_LoadedTime = {}; }
			static Ref<BlueprintAsset> CreateNew(const std::filesystem::path& path);

		private:
			std::filesystem::file_time_type m_LoadedTime{};
		};

		struct Value {
			glm::vec4 V{ 0.0f };
			std::string S;
			uint64_t Entity = 0;   // UUID, 0 = self
		};

		Value ParseValue(const std::string& type, const std::string& text);
		std::string FormatValue(Graph::PinType type, const Value& value, Scene* scene = nullptr);

		// Runtime state of one blueprint on one entity
		class Instance {
		public:
			explicit Instance(Ref<BlueprintAsset> asset);
			~Instance();
			Instance(const Instance&) = delete;
			Instance& operator=(const Instance&) = delete;

			void Start(Scene* scene, Entity self);
			void Update(Scene* scene, Entity self, float deltaTime);
			void Stop(Scene* scene, Entity self);
			void FireCustom(Scene* scene, Entity self, const std::string& name, const Value& value, Entity sender);
			// Collisions, triggers and interaction (messages go through FireCustom)
			void FireEvent(Scene* scene, Entity self, const GameEvent& event);
			bool UsesCollisions();

			const Ref<BlueprintAsset>& GetAsset() const { return m_Asset; }
			uint64_t GetOwner() const { return Owner_; }
			// Instances of a blueprint file (live debugging in the editor)
			static std::vector<Instance*> FindRunning(const std::filesystem::path& path);

			// Which graph a node is in, and the group node that owns that graph (null = root)
			struct Owner { const Graph::NodeGraph* Graph = nullptr; const Graph::Node* Group = nullptr; };
			Owner OwnerOf(Graph::ID node);
			const Graph::Node* FindNode(Graph::ID node);

			// State used by node implementations
			std::unordered_map<std::string, Value> Variables;
			std::unordered_map<std::string, std::vector<Value>> Lists;
			std::unordered_map<Graph::ID, Value> Outputs;         // last value of every output pin
			std::unordered_map<Graph::ID, float> Timers;          // On Timer accumulators
			std::unordered_map<Graph::ID, bool> Flags;            // Do Once, key edge detection
			std::unordered_map<Graph::ID, int> Counters;
			struct PendingDelay { Graph::ID Node = 0; float Remaining = 0.0f; std::string Entered; };
			std::vector<PendingDelay> Delays;
			struct TweenState { float Elapsed = 0.0f; Value From, To; };
			std::unordered_map<Graph::ID, TweenState> Tweens;
			// When nodes / flow outputs last ran (steady clock seconds)
			std::unordered_map<Graph::ID, double> RunTimes, FlowTimes;

		private:
			void Fire(Scene* scene, Entity self, const Graph::Node& node, float deltaTime, const std::string& entered = "");
			void Index();

			Ref<BlueprintAsset> m_Asset;
			uint64_t Owner_ = 0;
			bool m_Indexed = false, m_UsesCollisions = false;
			uint64_t m_IndexedVersion = 0;
			std::unordered_map<Graph::ID, Owner> m_Owners;
			std::vector<const Graph::Node*> m_Events;
		};

	}

} // namespace Lunex
