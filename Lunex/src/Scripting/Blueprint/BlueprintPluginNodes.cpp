#include "stpch.h"
#include "BlueprintExec.h"

#include "Scripting/Bindings/ScriptBindings.h"
#include "../../../../Lunex-ScriptCore/src/LunexPlugin.h"

// Blueprint nodes that plugins add (Plugins/PluginManager.h). The node type stays registered once
// added (saved graphs keep loading); what it does goes through a slot the plugin fills while it is
// loaded, so an unloaded plugin leaves its nodes doing nothing.

namespace Lunex {

	// A plugin node running: what PluginNodeIO reads and writes
	struct PluginNodeCall {
		Blueprint::Detail::Exec* X = nullptr;
		const Graph::Node* N = nullptr;
		const std::vector<std::string>* Inputs = nullptr;
		const std::vector<std::string>* Outputs = nullptr;
	};

}

namespace Lunex::Blueprint {

	using namespace Detail;

	struct PluginNodeSlot {
		PluginNodeFn Run = nullptr;
		void* User = nullptr;
		std::string Plugin;
		std::vector<std::string> Inputs, Outputs;   // pin names by index
		bool Warned = false;
	};

	namespace {
		std::unordered_map<std::string, std::shared_ptr<PluginNodeSlot>>& Slots() { static std::unordered_map<std::string, std::shared_ptr<PluginNodeSlot>> slots; return slots; }

		const char* InName(PluginNodeCall* c, int i) { return i >= 0 && i < static_cast<int>(c->Inputs->size()) ? (*c->Inputs)[static_cast<size_t>(i)].c_str() : nullptr; }
		const char* OutName(PluginNodeCall* c, int i) { return i >= 0 && i < static_cast<int>(c->Outputs->size()) ? (*c->Outputs)[static_cast<size_t>(i)].c_str() : nullptr; }

		const PluginNodeIO& IO() {
			static const PluginNodeIO io = {
				[](PluginNodeCall* c, int i) { const char* n = InName(c, i); return n ? c->X->F(*c->N, n) : 0.0f; },
				[](PluginNodeCall* c, int i, char* out, int size) { const char* n = InName(c, i); return ScriptBindings::CopyText(n ? c->X->S(*c->N, n) : std::string(), out, size); },
				[](PluginNodeCall* c, int i, float* xyz) { const char* n = InName(c, i); const glm::vec3 v = n ? c->X->V3(*c->N, n) : glm::vec3(0.0f); xyz[0] = v.x; xyz[1] = v.y; xyz[2] = v.z; },
				[](PluginNodeCall* c, int i) -> void* { const char* n = InName(c, i); const Entity e = n ? c->X->E(*c->N, n) : Entity{}; return e ? ScriptBindings::HandleOf(static_cast<entt::entity>(e)) : nullptr; },
				[](PluginNodeCall* c, int o, float v) { if (const char* n = OutName(c, o)) c->X->SetF(*c->N, n, v); },
				[](PluginNodeCall* c, int o, const char* text) { if (const char* n = OutName(c, o)) c->X->SetS(*c->N, n, text ? text : ""); },
				[](PluginNodeCall* c, int o, const float* xyz) { if (const char* n = OutName(c, o)) c->X->SetV(*c->N, n, glm::vec3(xyz[0], xyz[1], xyz[2])); },
				[](PluginNodeCall* c, int o, void* handle) { if (const char* n = OutName(c, o)) c->X->SetE(*c->N, n, ScriptBindings::EntityOf(handle)); },
				[](PluginNodeCall* c) -> void* { return c->X->Self ? ScriptBindings::HandleOf(static_cast<entt::entity>(c->X->Self)) : nullptr; },
				[](PluginNodeCall* c) { return c->X->DeltaTime; },
			};
			return io;
		}

		PinType TypeOf(PluginPinType t) {
			switch (t) {
				case PluginPinType::Int: return PinType::Int;
				case PluginPinType::Bool: return PinType::Bool;
				case PluginPinType::Text: return PinType::String;
				case PluginPinType::Vector: return PinType::Vec3;
				case PluginPinType::Entity: return PinType::Entity;
				default: return PinType::Float;
			}
		}

		Pins PinsOf(const PluginPinDesc* pins, int count, std::vector<std::string>& names) {
			Pins out;
			names.clear();
			for (int i = 0; pins && i < count; ++i) {
				const PluginPinDesc& d = pins[i];
				names.emplace_back(d.Name ? d.Name : "");
				Pin p = P("", TypeOf(d.Type), glm::vec4(d.Default[0], d.Default[1], d.Default[2], 0.0f));
				p.Name = names.back();
				if (d.Type == PluginPinType::Text) p.StringValue = d.DefaultText ? d.DefaultText : "";
				out.push_back(p);
			}
			return out;
		}
	}

	bool AddPluginNode(const std::string& plugin, const PluginNodeDesc& desc) {
		if (!desc.Type || !*desc.Type || !desc.Run) return false;
		const std::string type = desc.Type;
		auto& slot = Slots()[type];
		if (slot) {
			// Known type (the plugin was loaded before): its pins stay, the new code runs
			if (!slot->Plugin.empty() && slot->Plugin != plugin && slot->Run) {
				LNX_LOG_ERROR("Plugin {0}: the blueprint node {1} belongs to the plugin {2}", plugin, type, slot->Plugin);
				return false;
			}
			slot->Run = desc.Run;
			slot->User = desc.User;
			slot->Plugin = plugin;
			slot->Warned = false;
			return true;
		}
		if (GetRegistry().Get(type)) { LNX_LOG_ERROR("Plugin {0}: a blueprint node {1} already exists", plugin, type); return false; }

		slot = std::make_shared<PluginNodeSlot>();
		slot->Run = desc.Run;
		slot->User = desc.User;
		slot->Plugin = plugin;
		const Pins inputs = PinsOf(desc.Inputs, desc.InputCount, slot->Inputs);
		const Pins outputs = PinsOf(desc.Outputs, desc.OutputCount, slot->Outputs);
		const std::shared_ptr<PluginNodeSlot> s = slot;
		auto run = [s](Exec& x, const Node& n) {
			if (!s->Run) {
				if (!s->Warned) { s->Warned = true; LNX_LOG_WARN("[Blueprint] {0}: the plugin {1} is not loaded, the node does nothing", n.TypeName, s->Plugin); }
				return;
			}
			PluginNodeCall call{ &x, &n, &s->Inputs, &s->Outputs };
			s->Run(s->User, &call, &IO());
		};
		// The registry is built at start; plugins add to it later (it is not shared between threads)
		auto& registry = const_cast<Graph::NodeRegistry&>(GetRegistry());
		const char* title = desc.Title && *desc.Title ? desc.Title : desc.Type;
		const char* category = desc.Category && *desc.Category ? desc.Category : "Plugins";
		NodeTypeInfo& info = desc.Pure ? DefinePure(registry, type.c_str(), title, category, 190.0f, inputs, outputs, run)
			: DefineAction(registry, type.c_str(), title, category, 190.0f, inputs, outputs, run);
		if (desc.Description && *desc.Description) info.Description = desc.Description;
		return true;
	}

	void RemovePluginNodes(const std::string& plugin) {
		for (auto& [type, slot] : Slots())
			if (slot && slot->Plugin == plugin) { slot->Run = nullptr; slot->User = nullptr; }
	}

}
