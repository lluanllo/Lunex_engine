#pragma once

/**
 * @file LunexPlugin.h
 * @brief Plugins: C++ that extends the engine for a whole project, in the editor and in the game.
 *
 * A plugin is a folder under the project's Assets/Plugins with a descriptor <Name>.luplugin and
 * its sources. The engine compiles them into one DLL (like scripts) when the project opens, and
 * loads it. A plugin can:
 *
 *   - offer a service to scripts and to other plugins: RegisterService("Name", &table), and
 *     scripts reach it with Service<T>("Name"). The table starts with "uint32_t Size = sizeof(T);",
 *     like the engine tables, so a script built against an older table gets null instead of garbage
 *   - add console commands (the editor's Console and the game's developer console)
 *   - add blueprint nodes (actions with a flow, or pure nodes that only compute values)
 *   - add items to the editor's Plugins menu
 *   - run every frame of a playing scene (OnSceneStart / OnUpdate / OnSceneStop) and every frame
 *     of the editor (OnEditorUpdate)
 *
 *   #include "LunexPlugin.h"
 *   class Hello : public Lunex::Plugin {
 *   public:
 *       void OnLoad() override {
 *           AddCommand("hello", "says hello", [](const std::string& args) { return "Hello " + args; });
 *           Node("Hello.Add", "Add (Hello)", "Hello").In("A").In("B").Out("Sum").Pure()
 *               .Run([](Lunex::PluginNode& n) { n.SetFloat(0, n.Float(0) + n.Float(1)); });
 *       }
 *   };
 *   LUNEX_PLUGIN(Hello)
 *
 * The engine and plugins talk through C function tables (PluginHost, PluginNodeIO): what crosses
 * between them is plain data, so a plugin keeps working while the engine changes inside.
 */

#include "LunexScriptingAPI.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace Lunex {

	constexpr uint32_t PLUGIN_API_VERSION = 1;

	enum class PluginPinType : uint8_t { Float = 0, Int, Bool, Text, Vector, Entity };

	struct PluginPinDesc {
		const char* Name = "";
		PluginPinType Type = PluginPinType::Float;
		float Default[3] = { 0.0f, 0.0f, 0.0f };
		const char* DefaultText = "";
	};

	struct PluginNodeCall;   // a node running (engine side)

	// What a node reads and writes while it runs: inputs and outputs by their index
	struct PluginNodeIO {
		float (*GetFloat)(PluginNodeCall* call, int input);
		int   (*GetText)(PluginNodeCall* call, int input, char* out, int outSize);   // full length
		void  (*GetVector)(PluginNodeCall* call, int input, float* xyz);
		void* (*GetEntity)(PluginNodeCall* call, int input);                         // a script handle
		void  (*SetFloat)(PluginNodeCall* call, int output, float value);
		void  (*SetText)(PluginNodeCall* call, int output, const char* text);
		void  (*SetVector)(PluginNodeCall* call, int output, const float* xyz);
		void  (*SetEntity)(PluginNodeCall* call, int output, void* handle);
		void* (*Self)(PluginNodeCall* call);                                          // the blueprint's entity
		float (*DeltaTime)(PluginNodeCall* call);
	};

	using PluginNodeFn = void (*)(void* user, PluginNodeCall* call, const PluginNodeIO* io);

	struct PluginNodeDesc {
		const char* Type = "";           // unique: "MyPlugin.DoThing"
		const char* Title = "";
		const char* Category = "Plugins";
		const char* Description = "";
		bool Pure = false;               // no flow pins: runs when an output is read
		const PluginPinDesc* Inputs = nullptr;
		int InputCount = 0;
		const PluginPinDesc* Outputs = nullptr;
		int OutputCount = 0;
		PluginNodeFn Run = nullptr;
		void* User = nullptr;
	};

	using PluginCommandFn = int (*)(void* user, const char* args, char* out, int outSize);   // full length of the answer
	using PluginMenuFn = void (*)(void* user);

	// What the engine offers a plugin
	struct PluginHost {
		uint32_t Version = PLUGIN_API_VERSION;
		void* Plugin = nullptr;          // (the engine's: which plugin calls)
		void  (*Log)(void* plugin, int level, const char* text);   // 0 info, 1 warning, 2 error
		void  (*RegisterService)(void* plugin, const char* name, const void* table);
		const void* (*FindService)(const char* name);
		void  (*AddCommand)(void* plugin, const char* name, const char* help, PluginCommandFn run, void* user);
		void  (*AddNode)(void* plugin, const PluginNodeDesc* node);
		void  (*AddMenuItem)(void* plugin, const char* path, PluginMenuFn run, void* user);
		bool  (*IsEditor)();
		int   (*GetFolder)(void* plugin, char* out, int outSize);   // the plugin's folder
	};

	// A node of a plugin while it runs
	class PluginNode {
	public:
		PluginNode(PluginNodeCall* call, const PluginNodeIO* io) : m_Call(call), m_IO(io) {}
		float Float(int input) const { return m_IO->GetFloat(m_Call, input); }
		int   Int(int input) const { return static_cast<int>(std::lround(m_IO->GetFloat(m_Call, input))); }
		bool  Bool(int input) const { return m_IO->GetFloat(m_Call, input) != 0.0f; }
		Vec3  Vector(int input) const { float v[3] = { 0, 0, 0 }; m_IO->GetVector(m_Call, input, v); return Vec3(v[0], v[1], v[2]); }
		void* Entity(int input) const { return m_IO->GetEntity(m_Call, input); }
		std::string Text(int input) const {
			char buffer[256];
			const int n = m_IO->GetText(m_Call, input, buffer, sizeof(buffer));
			if (n < static_cast<int>(sizeof(buffer))) return std::string(buffer, n > 0 ? static_cast<size_t>(n) : 0);
			std::string big(static_cast<size_t>(n) + 1, '\0');
			m_IO->GetText(m_Call, input, big.data(), n + 1);
			big.resize(static_cast<size_t>(n));
			return big;
		}
		void SetFloat(int output, float v) { m_IO->SetFloat(m_Call, output, v); }
		void SetInt(int output, int v) { m_IO->SetFloat(m_Call, output, static_cast<float>(v)); }
		void SetBool(int output, bool v) { m_IO->SetFloat(m_Call, output, v ? 1.0f : 0.0f); }
		void SetVector(int output, const Vec3& v) { const float xyz[3] = { v.x, v.y, v.z }; m_IO->SetVector(m_Call, output, xyz); }
		void SetText(int output, const std::string& v) { m_IO->SetText(m_Call, output, v.c_str()); }
		void SetEntity(int output, void* handle) { m_IO->SetEntity(m_Call, output, handle); }
		void* Self() const { return m_IO->Self(m_Call); }
		float DeltaTime() const { return m_IO->DeltaTime(m_Call); }

	private:
		PluginNodeCall* m_Call;
		const PluginNodeIO* m_IO;
	};

	class Plugin {
	public:
		virtual ~Plugin() = default;

		virtual void OnLoad() {}
		virtual void OnUnload() {}
		// A scene starts playing (the game, or Play in the editor), each of its frames, and its end
		virtual void OnSceneStart() {}
		virtual void OnUpdate(float /*deltaTime*/) {}
		virtual void OnSceneStop() {}
		// Every frame of the editor (not in games)
		virtual void OnEditorUpdate(float /*deltaTime*/) {}

		// (the engine, before OnLoad)
		void SetHost(const PluginHost* host) { m_Host = host; }

	protected:
		// ---- Log (the engine's log and console)
		void Log(const std::string& text) const     { if (m_Host) m_Host->Log(m_Host->Plugin, 0, text.c_str()); }
		void Warning(const std::string& text) const { if (m_Host) m_Host->Log(m_Host->Plugin, 1, text.c_str()); }
		void Error(const std::string& text) const   { if (m_Host) m_Host->Log(m_Host->Plugin, 2, text.c_str()); }

		bool IsEditor() const { return m_Host && m_Host->IsEditor(); }
		std::string Folder() const {
			if (!m_Host) return {};
			char buffer[512];
			const int n = m_Host->GetFolder(m_Host->Plugin, buffer, sizeof(buffer));
			return n > 0 && n < static_cast<int>(sizeof(buffer)) ? std::string(buffer, static_cast<size_t>(n)) : std::string();
		}

		// ---- Services: a table of functions scripts reach with Service<T>(name); it starts with
		// "uint32_t Size = sizeof(T);" and must live as long as the plugin
		void RegisterService(const std::string& name, const void* table) { if (m_Host) m_Host->RegisterService(m_Host->Plugin, name.c_str(), table); }
		template<typename T> const T* FindService(const std::string& name) const { return m_Host ? static_cast<const T*>(m_Host->FindService(name.c_str())) : nullptr; }

		// ---- Console commands: what it returns is printed
		void AddCommand(const std::string& name, const std::string& help, std::function<std::string(const std::string& args)> run) {
			if (!m_Host) return;
			m_Commands.push_back(std::make_unique<std::function<std::string(const std::string&)>>(std::move(run)));
			m_Host->AddCommand(m_Host->Plugin, name.c_str(), help.c_str(), [](void* user, const char* args, char* out, int size) {
				const std::string answer = (*static_cast<std::function<std::string(const std::string&)>*>(user))(args ? args : "");
				if (out && size > 0) { const size_t n = std::min(answer.size(), static_cast<size_t>(size - 1)); std::memcpy(out, answer.data(), n); out[n] = '\0'; }
				return static_cast<int>(answer.size());
			}, m_Commands.back().get());
		}

		// ---- Editor menu: "Plugins/<path>"
		void AddMenuItem(const std::string& path, std::function<void()> run) {
			if (!m_Host) return;
			m_Menus.push_back(std::make_unique<std::function<void()>>(std::move(run)));
			m_Host->AddMenuItem(m_Host->Plugin, path.c_str(), [](void* user) { (*static_cast<std::function<void()>*>(user))(); }, m_Menus.back().get());
		}

		// ---- Blueprint nodes: Node(...).In(...).Out(...).Run(...) registers it when Run is given
		class NodeBuilder {
		public:
			NodeBuilder(Plugin& owner, std::string type, std::string title, std::string category) : m_Owner(owner) {
				m_Type = std::move(type); m_Title = std::move(title); m_Category = std::move(category);
			}
			NodeBuilder& In(const std::string& name, PluginPinType type = PluginPinType::Float, float a = 0.0f, float b = 0.0f, float c = 0.0f) { m_In.push_back({ name, type, { a, b, c }, "" }); return *this; }
			NodeBuilder& InText(const std::string& name, const std::string& value = "") { m_In.push_back({ name, PluginPinType::Text, { 0, 0, 0 }, value }); return *this; }
			NodeBuilder& Out(const std::string& name, PluginPinType type = PluginPinType::Float) { m_Out.push_back({ name, type, { 0, 0, 0 }, "" }); return *this; }
			NodeBuilder& Pure(bool pure = true) { m_Pure = pure; return *this; }
			NodeBuilder& Description(const std::string& text) { m_Description = text; return *this; }
			void Run(std::function<void(PluginNode&)> run) {
				if (!m_Owner.m_Host) return;
				m_Owner.m_Nodes.push_back(std::make_unique<std::function<void(PluginNode&)>>(std::move(run)));
				std::vector<PluginPinDesc> ins, outs;
				for (const Pin& p : m_In) ins.push_back(Desc(p));
				for (const Pin& p : m_Out) outs.push_back(Desc(p));
				PluginNodeDesc d;
				d.Type = m_Type.c_str(); d.Title = m_Title.c_str(); d.Category = m_Category.c_str(); d.Description = m_Description.c_str();
				d.Pure = m_Pure;
				d.Inputs = ins.data(); d.InputCount = static_cast<int>(ins.size());
				d.Outputs = outs.data(); d.OutputCount = static_cast<int>(outs.size());
				d.Run = [](void* user, PluginNodeCall* call, const PluginNodeIO* io) { PluginNode node(call, io); (*static_cast<std::function<void(PluginNode&)>*>(user))(node); };
				d.User = m_Owner.m_Nodes.back().get();
				m_Owner.m_Host->AddNode(m_Owner.m_Host->Plugin, &d);   // copied by the engine
			}

		private:
			struct Pin { std::string Name; PluginPinType Type; float Default[3]; std::string Text; };
			static PluginPinDesc Desc(const Pin& p) { PluginPinDesc d; d.Name = p.Name.c_str(); d.Type = p.Type; d.Default[0] = p.Default[0]; d.Default[1] = p.Default[1]; d.Default[2] = p.Default[2]; d.DefaultText = p.Text.c_str(); return d; }
			Plugin& m_Owner;
			std::string m_Type, m_Title, m_Category, m_Description;
			std::vector<Pin> m_In, m_Out;
			bool m_Pure = false;
		};
		NodeBuilder Node(const std::string& type, const std::string& title, const std::string& category = "Plugins") { return NodeBuilder(*this, type, title, category); }

	private:
		const PluginHost* m_Host = nullptr;
		std::vector<std::unique_ptr<std::function<std::string(const std::string&)>>> m_Commands;
		std::vector<std::unique_ptr<std::function<void()>>> m_Menus;
		std::vector<std::unique_ptr<std::function<void(PluginNode&)>>> m_Nodes;
	};

}

#define LUNEX_PLUGIN(PluginClass) \
	extern "C" { \
		LUNEX_API uint32_t Lunex_GetPluginAPIVersion() { return Lunex::PLUGIN_API_VERSION; } \
		LUNEX_API Lunex::Plugin* Lunex_CreatePlugin() { return new PluginClass(); } \
		LUNEX_API void Lunex_DestroyPlugin(Lunex::Plugin* plugin) { delete plugin; } \
	}
