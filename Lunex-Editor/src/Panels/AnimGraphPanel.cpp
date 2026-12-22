#include "stpch.h"
#include "AnimGraphPanel.h"

#include "../Editor/Undo/UndoDocuments.h"
#include "Assets/Animation/AnimGraphAsset.h"
#include "Animation/Graph/AnimGraphInstance.h"
#include "Panels/ContentBrowser/ContentBrowserPayload.h"
#include "Project/Project.h"
#include "Resources/Mesh/Model.h"
#include "Scene/Components.h"
#include "Scene/Systems/AnimatorClips.h"
#include "Log/Log.h"

#include "UI/UICore.h"
#include "UI/Controls/UIText.h"
#include "UI/Controls/ValueSlider.h"
#include "UI/Input/Shortcuts.h"
#include "UI/Input/ShortcutScopes.h"

#include <imgui.h>
#include <glm/gtc/type_ptr.hpp>

#include <algorithm>

namespace Lunex {

	using namespace Graph;
	namespace N = Anim::Nodes;

	namespace {
		constexpr const char* kExtension = ".luanimgraph";

		std::string Lower(std::string s) { for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c))); return s; }
		bool IsClipFile(const std::string& ext) { return ext == ".luanim" || ext == ".luaction"; }

		std::string Prop(const Node& n, const std::string& key, const std::string& def = {}) {
			auto it = n.Properties.find(key);
			return it != n.Properties.end() ? it->second : def;
		}

		bool SameFile(const std::filesystem::path& a, const std::filesystem::path& b) {
			std::error_code ec;
			return std::filesystem::equivalent(a, b, ec);
		}

		// Kind of graph `target` is: "sm" inside a state machine, "pose" elsewhere ("" = not in `g`)
		std::string KindOf(const NodeGraph& g, const NodeGraph& target, const std::string& kind) {
			if (&g == &target) return kind;
			for (const auto& n : g.GetNodes()) {
				if (!n.Subgraph) continue;
				const std::string inner = n.TypeName == N::StateMachine ? "sm" : n.IsGroup() ? kind : "pose";
				std::string found = KindOf(*n.Subgraph, target, inner);
				if (!found.empty()) return found;
			}
			return {};
		}

		// The names of the Save Pose nodes of the whole document
		void SavedPoses(const NodeGraph& g, std::vector<std::string>& out) {
			for (const auto& n : g.GetNodes()) {
				if (n.TypeName == N::SavePose) {
					const std::string name = Prop(n, "Name", "Cached");
					if (std::find(out.begin(), out.end(), name) == out.end()) out.push_back(name);
				}
				if (n.Subgraph) SavedPoses(*n.Subgraph, out);
			}
		}

		// Text property in the details; true when changed
		bool TextProp(Node& node, const char* key, const char* hint, float width, bool multiline = false) {
			char buf[1024];
			strncpy_s(buf, Prop(node, key).c_str(), sizeof(buf) - 1);
			ImGui::TextDisabled("%s", key);
			ImGui::PushID(key);
			bool changed;
			if (multiline) changed = ImGui::InputTextMultiline("##t", buf, sizeof(buf), ImVec2(width, ImGui::GetTextLineHeight() * 3.5f));
			else { ImGui::SetNextItemWidth(width); changed = ImGui::InputTextWithHint("##t", hint, buf, sizeof(buf)); }
			ImGui::PopID();
			if (changed) node.Properties[key] = buf;
			return changed;
		}

		std::string ShortClip(const std::string& clip) {
			if (clip.empty()) return "No clip";
			const std::filesystem::path p(clip);
			return p.has_extension() && IsClipFile(Lower(p.extension().string())) ? p.stem().string() : clip;
		}

		const char* kParamTypes[] = { "Float", "Int", "Bool", "Trigger", "Vector" };
	}

	// ------------------------------------------------------------------ setup

	AnimGraphPanel::AnimGraphPanel() {
		UI::GraphWorkspace::Config c;
		c.EditorID = "AnimGraph";
		c.RootName = "Anim Graph";
		c.DocumentName = "animation graph";
		c.OutputType = N::Output;
		c.LibraryFilter = "Animation graphs and node groups (*.luanimgraph;*.lunodegroup)\0*.luanimgraph;*.lunodegroup\0";
		c.Tip = "The Output Pose is the character's pose. State machines (Tab or double-click to open) hold states "
			"wired State Out -> Transition -> State In; each state (Tab) is a pose graph of its own. "
			"Parameters are set from scripts and blueprints (animator.SetFloat...).";
		c.Hints = "Shift+A Add | Tab / double-click Open state machine or state, Tab Back | G Move | Ctrl+G Group | "
			"Drop .luanim / .luaction: Play Clip | Ctrl+RMB drag Cut links | Shift+RMB drag Reroute | Ctrl+S Save";
		c.InterfaceTypes = { { "Pose", PinType::Pose }, { "Float", PinType::Float }, { "Integer", PinType::Int },
			{ "Boolean", PinType::Bool }, { "Vector", PinType::Vec3 } };
		c.RootInterface = false;
		c.Root = [this]() -> std::shared_ptr<NodeGraph> { return m_Asset ? m_Asset->Document().Root : nullptr; };
		c.OnChanged = [this] { if (m_Asset) m_Asset->Document().Root->Touch(); };
		c.DrawNodeDetails = [this](Node& node, float width) { return NodeDetails(node, width); };
		m_Workspace = std::make_unique<UI::GraphWorkspace>(std::move(c));

		UI::NodeGraphConfig& canvas = m_Workspace->Editor().Config;
		canvas.FilterNodeType = [this](const NodeGraph& g, const NodeTypeInfo& info) { return FilterType(g, info); };
		canvas.DrawNodeBody = [this](Node& node) { return NodeBody(node); };
		canvas.OnCanvasDrop = [this](NodeGraph& g, const ImGuiPayload& payload, const glm::vec2& at) { return CanvasDrop(g, payload, at); };
		canvas.GetNodeActivity = [this](const Node& node) { return NodeActivity(node); };
		canvas.GetLinkActivity = [this](const Link& link) { return LinkActivity(link); };
		canvas.GetNodeBadge = [this](const Node& node, std::string& text) { return NodeBadge(node, text); };
		s_Instance = this;
	}

	AnimGraphPanel::~AnimGraphPanel() {
		if (s_Instance == this) s_Instance = nullptr;
	}

	void AnimGraphPanel::Open(const std::filesystem::path& path, Entity debug) {
		if (s_Instance) s_Instance->OpenFile(path, debug);
	}

	std::filesystem::path AnimGraphPanel::CreateIn(const std::filesystem::path& folder, const std::string& name) {
		std::filesystem::path path = folder / (name + kExtension);
		for (int i = 1; std::filesystem::exists(path); i++) path = folder / (name + "_" + std::to_string(i) + kExtension);
		AnimGraphAsset asset(path.stem().string());
		asset.Set(Anim::NewDocument());
		if (!asset.SaveToFile(path)) { LNX_LOG_ERROR("Cannot create {0}", path.string()); return {}; }
		LNX_LOG_INFO("Animation graph created: {0}", path.string());
		return path;
	}

	void AnimGraphPanel::OpenFile(const std::filesystem::path& path, Entity debug) {
		if (m_Asset && m_Dirty && !SameFile(path, m_Path)) Save();
		Ref<AnimGraphAsset> asset = AnimGraphAsset::GetOrLoad(path);
		if (!asset) { LNX_LOG_ERROR("Cannot open animation graph {0}", path.string()); return; }
		const bool same = asset == m_Asset;
		m_Asset = asset;
		m_Path = path;
		m_DebugID = debug && debug.HasComponent<IDComponent>() ? debug.GetUUID() : UUID(0);
		if (!same) {
			if (Project::GetActive()) m_Workspace->SetProjectAssets(Project::GetActiveAssetDirectory());
			m_Workspace->Editor().ExitAllGroups();
			m_Workspace->Editor().RequestFrameAll();
			m_Dirty = false;
		}
		m_SeenVersion = m_Asset->GetVersion();
		m_Open = true;
		m_Focus = 3;
	}

	void AnimGraphPanel::Save() {
		if (!m_Asset) return;
		if (AnimGraphAsset::Save(m_Asset)) { m_Dirty = false; m_SeenVersion = m_Asset->GetVersion(); }
		else LNX_LOG_ERROR("Failed to save animation graph {0}", m_Path.string());
	}

	// ------------------------------------------------------------------ the character shown

	Entity AnimGraphPanel::Debugged() {
		if (!m_Scene || !m_Asset) return {};
		if (m_DebugID) {
			Entity e = m_Scene->GetEntityByUUID(m_DebugID);
			if (e && e.HasComponent<AnimatorComponent>()) {
				const auto& a = e.GetComponent<AnimatorComponent>();
				if (!a.Graph.empty() && SameFile(Project::ResolveAssetPath(a.Graph), m_Path)) return e;
			}
		}
		auto view = m_Scene->GetAllEntitiesWith<AnimatorComponent>();
		for (auto id : view) {
			const auto& a = view.get<AnimatorComponent>(id);
			if (!a.Graph.empty() && SameFile(Project::ResolveAssetPath(a.Graph), m_Path)) return Entity{ id, m_Scene.get() };
		}
		return {};
	}

	Ref<Model> AnimGraphPanel::DebugModel() {
		if (!m_Debug || !m_Debug.HasComponent<MeshComponent>()) return nullptr;
		Ref<Model> model = m_Debug.GetComponent<MeshComponent>().MeshModel;
		return model && model->IsSkinned() ? model : nullptr;
	}

	std::vector<std::string> AnimGraphPanel::ClipNames() {
		std::vector<std::string> names;
		Ref<Model> model = DebugModel();
		if (!model) return names;
		const auto& animator = m_Debug.GetComponent<AnimatorComponent>();
		for (int i = 0; i < AnimatorClips::Count(*model, animator); i++) {
			const AnimatorClip clip = AnimatorClips::Resolve(*model, animator, i);
			if (clip) names.push_back(clip.Name);
		}
		return names;
	}

	std::vector<std::string> AnimGraphPanel::BoneNames() {
		std::vector<std::string> names;
		Ref<Model> model = DebugModel();
		if (!model || !model->GetSkeleton()) return names;
		for (const auto& n : model->GetSkeleton()->Nodes) names.push_back(n.Name);
		return names;
	}

	// ------------------------------------------------------------------ frame

	void AnimGraphPanel::OnImGuiRender() {
		if (!m_Open || !m_Asset) return;
		auto root = m_Asset->Document().Root;
		UndoDocuments::TrackGraph(m_Asset->GetName(), root, [this] { m_Dirty = true; });
		if (m_Asset->GetVersion() != m_SeenVersion) { m_Dirty = true; m_SeenVersion = m_Asset->GetVersion(); }
		m_Debug = Debugged();

		const std::string title = "Animation Graph - " + m_Path.stem().string() + (m_Dirty ? " *" : "") + "###AnimGraphPanel";
		const ImGuiViewport* vp = ImGui::GetMainViewport();
		ImGui::SetNextWindowSize(ImVec2(vp->WorkSize.x * 0.8f, vp->WorkSize.y * 0.75f), ImGuiCond_FirstUseEver);
		ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x * 0.1f, vp->WorkPos.y + vp->WorkSize.y * 0.12f), ImGuiCond_FirstUseEver);
		if (m_Focus > 0) { ImGui::SetNextWindowFocus(); m_Focus--; }

		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
		bool open = true;
		const bool visible = ImGui::Begin(title.c_str(), &open, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoCollapse);
		ImGui::PopStyleVar();
		if (visible) {
			Shortcuts::ActivateIfFocused(ShortcutScope::AnimGraphEditor);
			if (Shortcuts::Pressed("AnimGraph.Save")) Save();
			DrawToolbar();
			if (m_Workspace->Draw(*root, "Shift+A or right-click to add nodes. The Output Pose is the character's pose.",
				m_SidebarRatio, [this] { DrawSidebar(); }))
				root->Touch();
		}
		ImGui::End();
		if (!open) {
			if (m_Dirty) Save();
			m_Open = false;
		}
	}

	void AnimGraphPanel::DrawToolbar() {
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8, 5));
		ImGui::PushStyleColor(ImGuiCol_ChildBg, UI::Colors::BgDark().ToImVec4());
		ImGui::BeginChild("##toolbar", ImVec2(0, ImGui::GetFrameHeight() + 10.0f), ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar);
		if (ImGui::Button("Save")) Save();
		ImGui::SameLine();
		if (ImGui::Button("Frame All")) m_Workspace->Editor().RequestFrameAll();
		ImGui::SameLine();
		if (ImGui::Button("Append...")) m_Workspace->Library().RequestAppend();
		if (ImGui::IsItemHovered()) ImGui::SetTooltip("Bring node groups from other animation graphs or a saved .lunodegroup");
		ImGui::SameLine();
		ImGui::TextDisabled("|");
		ImGui::SameLine();
		if (m_Debug) {
			const auto& run = m_Debug.GetComponent<AnimatorComponent>().GraphRun;
			if (run.Instance && !run.Instance->Messages().empty())
				ImGui::TextColored(ImVec4(0.95f, 0.55f, 0.25f, 1.0f), "%s: %d messages", m_Debug.GetName().c_str(), static_cast<int>(run.Instance->Messages().size()));
			else if (run.Instance)
				ImGui::TextColored(ImVec4(0.45f, 0.85f, 0.45f, 1.0f), "Debugging %s", m_Debug.GetName().c_str());
			else ImGui::TextDisabled("%s (not running yet)", m_Debug.GetName().c_str());
		}
		else ImGui::TextDisabled("No Animator of the scene uses this graph");
		ImGui::EndChild();
		ImGui::PopStyleColor();
		ImGui::PopStyleVar();
	}

	void AnimGraphPanel::DrawSidebar() {
		DrawParameters();
		DrawDebug();
	}

	// ------------------------------------------------------------------ parameters

	void AnimGraphPanel::DrawParameters() {
		auto& params = m_Asset->Document().Parameters;
		std::shared_ptr<Anim::AnimGraphInstance> live;
		if (m_Debug) live = m_Debug.GetComponent<AnimatorComponent>().GraphRun.Instance;
		const bool liveMatches = live && live->Document() && live->Document()->Parameters.size() == params.size();

		ImGui::Spacing();
		ImGui::SeparatorText("Parameters");
		bool changed = false;
		int remove = -1;
		const float width = ImGui::GetContentRegionAvail().x;
		for (size_t i = 0; i < params.size(); i++) {
			auto& p = params[i];
			ImGui::PushID(static_cast<int>(i));
			char buf[64];
			strncpy_s(buf, p.Name.c_str(), sizeof(buf) - 1);
			ImGui::SetNextItemWidth(width * 0.45f);
			if (ImGui::InputText("##name", buf, sizeof(buf), ImGuiInputTextFlags_EnterReturnsTrue) && buf[0] && m_Asset->Document().FindParameter(buf) < 0) {
				p.Name = buf;
				changed = true;
			}
			ImGui::SameLine();
			int type = static_cast<int>(p.Type);
			ImGui::SetNextItemWidth(width * 0.33f);
			if (ImGui::Combo("##type", &type, kParamTypes, IM_ARRAYSIZE(kParamTypes))) { p.Type = static_cast<Anim::ParamType>(type); changed = true; }
			ImGui::SameLine();
			if (ImGui::SmallButton("x")) remove = static_cast<int>(i);
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("Remove the parameter");

			// Default, then the live value of the character (changes it while it runs)
			ImGui::SetNextItemWidth(width);
			switch (p.Type) {
				case Anim::ParamType::Vector:
					changed |= ImGui::DragFloat3("##def", glm::value_ptr(p.DefaultVector), 0.01f);
					break;
				case Anim::ParamType::Bool: case Anim::ParamType::Trigger: {
					bool v = p.Default != 0.0f;
					if (ImGui::Checkbox("Default", &v)) { p.Default = v ? 1.0f : 0.0f; changed = true; }
					break;
				}
				default:
					changed |= UI::ValueSlider("##def", "Default", &p.Default, 0.0f, 0.0f, width, p.Type == Anim::ParamType::Int);
			}
			if (liveMatches) {
				glm::vec3& v = live->ValueAt(i);
				ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.45f, 0.85f, 0.45f, 1.0f));
				switch (p.Type) {
					case Anim::ParamType::Vector:
						ImGui::SetNextItemWidth(width);
						ImGui::DragFloat3("Live##v", glm::value_ptr(v), 0.01f);
						break;
					case Anim::ParamType::Bool: {
						bool b = v.x != 0.0f;
						if (ImGui::Checkbox("Live", &b)) v.x = b ? 1.0f : 0.0f;
						break;
					}
					case Anim::ParamType::Trigger:
						if (ImGui::Button(v.x != 0.0f ? "Live: set (waiting)" : "Fire trigger", ImVec2(width, 0))) live->SetTrigger(p.Name);
						break;
					default:
						UI::ValueSlider("##live", "Live", &v.x, 0.0f, 0.0f, width, p.Type == Anim::ParamType::Int);
				}
				ImGui::PopStyleColor();
			}
			ImGui::PopID();
			ImGui::Spacing();
		}
		if (remove >= 0) { params.erase(params.begin() + remove); changed = true; }

		if (ImGui::Button("+ Parameter", ImVec2(width, 0))) ImGui::OpenPopup("##addparam");
		if (ImGui::BeginPopup("##addparam")) {
			for (int t = 0; t < IM_ARRAYSIZE(kParamTypes); t++)
				if (ImGui::MenuItem(kParamTypes[t])) {
					std::string name = Lower(kParamTypes[t]);
					for (int k = 1; m_Asset->Document().FindParameter(name) >= 0; k++) name = Lower(kParamTypes[t]) + std::to_string(k);
					Anim::GraphParameter p;
					p.Name = name;
					p.Type = static_cast<Anim::ParamType>(t);
					params.push_back(p);
					changed = true;
				}
			ImGui::EndPopup();
		}
		if (changed) { m_Asset->Changed(); m_Dirty = true; }
	}

	// ------------------------------------------------------------------ live state

	void AnimGraphPanel::DrawDebug() {
		ImGui::Spacing();
		ImGui::SeparatorText("Debug");
		// Which character: any Animator running this graph
		std::vector<Entity> users;
		if (m_Scene) {
			auto view = m_Scene->GetAllEntitiesWith<AnimatorComponent>();
			for (auto id : view) {
				const auto& a = view.get<AnimatorComponent>(id);
				if (!a.Graph.empty() && SameFile(Project::ResolveAssetPath(a.Graph), m_Path)) users.push_back(Entity{ id, m_Scene.get() });
			}
		}
		if (users.empty()) { ImGui::TextDisabled("No Animator uses this graph. Set it in an Animator to see it run."); return; }
		const float width = ImGui::GetContentRegionAvail().x;
		ImGui::SetNextItemWidth(width);
		if (ImGui::BeginCombo("##debug", m_Debug ? m_Debug.GetName().c_str() : "None")) {
			for (Entity e : users)
				if (ImGui::Selectable(e.GetName().c_str(), e == m_Debug)) m_DebugID = e.GetUUID();
			ImGui::EndCombo();
		}
		if (!m_Debug) return;
		const auto& animator = m_Debug.GetComponent<AnimatorComponent>();
		const auto& run = animator.GraphRun;
		if (!run.Instance) { ImGui::TextDisabled("Not running (Play, or enable Preview in the Animator)"); return; }

		for (const auto& m : run.Instance->Machines()) {
			ImGui::TextColored(ImVec4(0.30f, 0.78f, 0.95f, 1.0f), "%s", m.Name.c_str());
			ImGui::SameLine();
			ImGui::Text("%s  %.2f s", m.State.c_str(), m.StateTime);
			if (m.InTransition) { ImGui::SameLine(); ImGui::TextColored(ImVec4(0.98f, 0.72f, 0.28f, 1.0f), "(blending)"); }
			ImGui::ProgressBar(m.Normalized - std::floor(m.Normalized), ImVec2(width, 4.0f), "");
		}
		if (run.Instance->IsMontagePlaying())
			ImGui::Text("Montage: %.2f s", run.Instance->MontagePosition());
		if (!animator.Events.empty()) {
			std::string events;
			for (const auto& e : animator.Events) events += (events.empty() ? "" : ", ") + e;
			ImGui::TextWrapped("Events: %s", events.c_str());
		}
		if (!run.Instance->Curves().empty()) {
			ImGui::TextDisabled("Curves");
			for (const auto& [name, value] : run.Instance->Curves()) ImGui::Text("  %s = %.3f", name.c_str(), value);
		}
		if (!run.Instance->Messages().empty()) {
			ImGui::SeparatorText("Messages");
			for (const auto& m : run.Instance->Messages()) {
				ImGui::PushID(&m);
				ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.95f, 0.55f, 0.25f, 1.0f));
				ImGui::TextWrapped("! %s", m.Text.c_str());
				ImGui::PopStyleColor();
				ImGui::PopID();
			}
		}
	}

	// ------------------------------------------------------------------ canvas hooks

	bool AnimGraphPanel::FilterType(const NodeGraph& graph, const NodeTypeInfo& info) const {
		if (info.TypeName.rfind("Anim.", 0) != 0) return true;   // reroutes, groups
		if (!m_Asset) return true;
		const std::string kind = KindOf(*m_Asset->Document().Root, graph, "pose");
		if (Anim::IsValueNode(info.TypeName)) return true;
		if (kind == "sm") return Anim::IsStateMachineNode(info.TypeName);
		return Anim::IsPoseNode(info.TypeName);
	}

	float AnimGraphPanel::NodeActivity(const Node& node) const {
		if (!m_Debug) return 0.0f;
		const auto& run = m_Debug.GetComponent<AnimatorComponent>().GraphRun;
		if (!run.Instance) return 0.0f;
		return std::clamp(run.Instance->NodeWeight(node.NodeID), 0.0f, 1.0f);
	}

	float AnimGraphPanel::LinkActivity(const Link& link) const {
		if (!m_Debug || !m_Workspace->Editor().GetCurrentGraph()) return 0.0f;
		const auto& run = m_Debug.GetComponent<AnimatorComponent>().GraphRun;
		if (!run.Instance) return 0.0f;
		const NodeGraph& g = *m_Workspace->Editor().GetCurrentGraph();
		const Node* from = g.FindPinOwner(link.FromPin);
		const Node* to = g.FindPinOwner(link.ToPin);
		if (!from || !to) return 0.0f;
		// A transition link glows while that transition runs; a pose link by the weight of its source
		if (to->TypeName == N::Transition) return run.Instance->NodeWeight(to->NodeID) > 0.0f ? 1.0f : 0.0f;
		if (from->TypeName == N::Transition) return run.Instance->NodeWeight(from->NodeID) > 0.0f ? 1.0f : 0.0f;
		return std::clamp(run.Instance->NodeWeight(from->NodeID), 0.0f, 1.0f);
	}

	bool AnimGraphPanel::NodeBadge(const Node& node, std::string& text) const {
		if (!m_Debug) return false;
		const auto& run = m_Debug.GetComponent<AnimatorComponent>().GraphRun;
		if (!run.Instance) return false;
		for (const auto& m : run.Instance->Messages())
			if (m.Node == node.NodeID) { text += (text.empty() ? "" : "\n") + m.Text; }
		if (!text.empty()) return true;
		if (node.TypeName == N::State)
			for (const auto& m : run.Instance->Machines())
				if (m.StateNode == node.NodeID) {
					char buf[64];
					snprintf(buf, sizeof(buf), "%.2f s", m.StateTime);
					text = buf;
					return true;
				}
		return false;
	}

	// The summary of a node on the canvas (what is set in the details)
	bool AnimGraphPanel::NodeBody(Node& node) {
		const std::string& t = node.TypeName;
		std::string line;
		if (t == N::Clip || t == N::EvaluateClip) line = ShortClip(Prop(node, "Clip")) + (Prop(node, "Loop", "1") == "1" ? "" : "  (once)");
		else if (t == N::BlendSpace1D || t == N::BlendSpace2D) {
			const auto samples = Anim::ParseSamples(Prop(node, "Samples"));
			line = samples.empty() ? "No clips" : std::to_string(samples.size()) + " clips";
		}
		else if (t == N::Slot) line = Prop(node, "Slot", "DefaultSlot");
		else if (t == N::RandomPlayer) {
			const auto clips = Anim::ParseSamples(Prop(node, "Clips"));
			line = clips.empty() ? "No clips" : std::to_string(clips.size()) + " clips, random";
		}
		else if (t == N::AimOffset) {
			const auto samples = Anim::ParseSamples(Prop(node, "Samples"));
			line = samples.empty() ? "No aim poses" : std::to_string(samples.size()) + " aim poses";
		}
		else if (t == N::Mirror) line = "Across " + Prop(node, "Axis", "X");
		else if (t == N::TwoBoneIK || t == N::LookAt || t == N::TransformBone || t == N::Fabrik || t == N::SpringBone ||
			t == N::WiggleBone || t == N::OscillateBone || t == N::JiggleChain || t == N::Lean)
			line = Prop(node, "Bone").empty() ? "No bone" : Prop(node, "Bone");
		else if (t == N::FootPlacement)
			line = Prop(node, "Left Foot").empty() || Prop(node, "Right Foot").empty() ? "Pick the feet" : Prop(node, "Left Foot") + " + " + Prop(node, "Right Foot");
		else if (t == N::ProceduralLegs) {
			const auto feet = Anim::ParseNames(Prop(node, "Feet"));
			line = feet.empty() ? "Add the feet" : std::to_string(feet.size()) + " legs";
		}
		else if (t == N::CopyBone)
			line = (Prop(node, "Source").empty() ? std::string("?") : Prop(node, "Source")) + " -> " + (Prop(node, "Bone").empty() ? std::string("?") : Prop(node, "Bone"));
		else if (t == N::LayeredBlend || t == N::ApplyAdditive) { const std::string b = Prop(node, "Bones"); line = b.empty() ? "Whole body" : b; }
		else if (t == N::Parameter) line = Prop(node, "Parameter").empty() ? "No parameter" : Prop(node, "Parameter");
		else if (t == N::Expression) line = Prop(node, "Expression").empty() ? "(empty)" : Prop(node, "Expression");
		else if (t == N::Curve) line = Prop(node, "Curve").empty() ? "No curve" : Prop(node, "Curve");
		else if (t == N::Transition) {
			char buf[96];
			const bool exit = Prop(node, "Has Exit Time") == "1";
			snprintf(buf, sizeof(buf), "%.2f s%s", std::atof(Prop(node, "Duration", "0.2").c_str()),
				exit ? (" | exit " + Prop(node, "Exit Time", "1")).c_str() : "");
			line = buf;
			if (!Prop(node, "Expression").empty()) line += "\nif " + Prop(node, "Expression");
		}
		else if (t == N::State || t == N::StateMachine) {
			// What plays inside: the first player found
			if (node.Subgraph) {
				int players = 0;
				std::string first;
				for (const auto& n : node.Subgraph->GetNodes()) {
					if (n.TypeName == N::Clip) { players++; if (first.empty()) first = ShortClip(Prop(n, "Clip")); }
					else if (n.TypeName == N::BlendSpace1D || n.TypeName == N::BlendSpace2D || n.TypeName == N::AimOffset) { players++; if (first.empty()) first = n.Title; }
					else if (n.TypeName == N::RandomPlayer) { players++; if (first.empty()) first = "Random clips"; }
					else if (n.TypeName == N::StateMachine || n.TypeName == N::EvaluateClip) { players++; if (first.empty()) first = n.TypeName == N::EvaluateClip ? ShortClip(Prop(n, "Clip")) : n.Title; }
					else if (n.TypeName == N::State) players++;
				}
				if (t == N::StateMachine) line = std::to_string(players) + " states";
				else line = players == 0 ? "Bind pose" : players == 1 ? first : first + " +" + std::to_string(players - 1);
			}
		}
		if (line.empty()) return false;
		const NodeTypeInfo* info = Anim::AnimNodeRegistry().Get(t);
		const float wrap = (info && info->Width > 0.0f ? info->Width : 160.0f) - 24.0f;
		ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.75f, 0.78f, 0.82f, 1.0f));
		if (line.find('\n') == std::string::npos) ImGui::TextUnformatted(UI::FitText(line, wrap).c_str());
		else {
			size_t start = 0;
			while (start <= line.size()) {
				const size_t end = line.find('\n', start);
				ImGui::TextUnformatted(UI::FitText(line.substr(start, end - start), wrap).c_str());
				if (end == std::string::npos) break;
				start = end + 1;
			}
		}
		ImGui::PopStyleColor();
		return false;
	}

	// A .luanim / .luaction dropped on the canvas plays in a Play Clip node; saved groups are appended
	bool AnimGraphPanel::CanvasDrop(NodeGraph& g, const ImGuiPayload& payload, const glm::vec2& at) {
		const auto* data = static_cast<const ContentBrowserPayload*>(payload.Data);
		if (data->IsDirectory) return false;
		const std::string ext = Lower(data->Extension);
		if (ext == ".lunodegroup") return m_Workspace->Library().AppendFile(g, data->FilePath, at);
		if (!IsClipFile(ext)) return false;
		if (m_Asset && KindOf(*m_Asset->Document().Root, g, "pose") == "sm") return false;
		Node* node = g.AddNode(N::Clip, at);
		if (!node) return false;
		node->Properties["Clip"] = AnimatorClips::StoredPath(data->FilePath);
		return true;
	}

	// ------------------------------------------------------------------ details

	bool AnimGraphPanel::ClipField(const char* label, std::string& clip, float width) {
		bool changed = false;
		ImGui::PushID(label);
		ImGui::SetNextItemWidth(width);
		if (ImGui::BeginCombo("##clip", ShortClip(clip).c_str())) {
			const auto names = ClipNames();
			if (names.empty()) ImGui::TextDisabled("Set the graph in an Animator to list its clips");
			for (const auto& n : names)
				if (ImGui::Selectable(n.c_str(), n == clip)) { clip = n; changed = true; }
			ImGui::EndCombo();
		}
		if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s\nA clip of the model, or drop a .luanim / .luaction here", clip.empty() ? "No clip" : clip.c_str());
		if (ImGui::BeginDragDropTarget()) {
			if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("CONTENT_BROWSER_ITEM")) {
				const auto* data = static_cast<const ContentBrowserPayload*>(payload->Data);
				if (!data->IsDirectory && IsClipFile(Lower(data->Extension))) { clip = AnimatorClips::StoredPath(data->FilePath); changed = true; }
			}
			ImGui::EndDragDropTarget();
		}
		ImGui::PopID();
		return changed;
	}

	bool AnimGraphPanel::BoneField(const char* label, std::string& bone, float width) {
		bool changed = false;
		ImGui::PushID(label);
		ImGui::SetNextItemWidth(width);
		if (ImGui::BeginCombo("##bone", bone.empty() ? "No bone" : bone.c_str(), ImGuiComboFlags_HeightLarge)) {
			if (ImGui::IsWindowAppearing()) { m_BoneFilter[0] = 0; ImGui::SetKeyboardFocusHere(); }
			ImGui::SetNextItemWidth(-1);
			ImGui::InputTextWithHint("##filter", "Search...", m_BoneFilter, sizeof(m_BoneFilter));
			const std::string filter = Lower(m_BoneFilter);
			const auto names = BoneNames();
			if (names.empty()) ImGui::TextDisabled("Set the graph in an Animator to list its bones");
			for (const auto& n : names) {
				if (!filter.empty() && Lower(n).find(filter) == std::string::npos) continue;
				if (ImGui::Selectable(n.c_str(), n == bone)) { bone = n; changed = true; }
			}
			ImGui::EndCombo();
		}
		ImGui::PopID();
		return changed;
	}

	bool AnimGraphPanel::NotifiesField(Node& node, float width) {
		auto notifies = Anim::ParseNotifies(Prop(node, "Notifies"));
		bool changed = false;
		int remove = -1;
		ImGui::TextDisabled("Notifies (events at a time of the clip)");
		for (size_t i = 0; i < notifies.size(); i++) {
			ImGui::PushID(static_cast<int>(i));
			char buf[64];
			strncpy_s(buf, notifies[i].Name.c_str(), sizeof(buf) - 1);
			ImGui::SetNextItemWidth(width * 0.5f);
			if (ImGui::InputText("##n", buf, sizeof(buf))) { notifies[i].Name = buf; changed = true; }
			ImGui::SameLine();
			ImGui::SetNextItemWidth(width * 0.5f - 30.0f);
			changed |= ImGui::SliderFloat("##t", &notifies[i].Time, 0.0f, 1.0f, "%.2f");
			ImGui::SameLine();
			if (ImGui::SmallButton("x")) remove = static_cast<int>(i);
			ImGui::PopID();
		}
		if (remove >= 0) { notifies.erase(notifies.begin() + remove); changed = true; }
		if (ImGui::SmallButton("+ Notify")) { notifies.push_back({ "event", 0.5f }); changed = true; }
		if (changed) node.Properties["Notifies"] = Anim::FormatNotifies(notifies);
		return changed;
	}

	bool AnimGraphPanel::SamplesField(Node& node, bool twoD, float width, const char* key, const char* xLabel, const char* yLabel) {
		auto samples = Anim::ParseSamples(Prop(node, key));
		bool changed = false;
		int remove = -1;
		const bool aim = std::string(key) == "Samples" && node.TypeName == N::AimOffset;
		if (aim) ImGui::TextDisabled("Aim poses (Yaw, Pitch)");
		else ImGui::TextDisabled(twoD ? "Clips (position X, Y and play rate)" : "Clips (position X and play rate)");
		for (size_t i = 0; i < samples.size(); i++) {
			auto& s = samples[i];
			ImGui::PushID(static_cast<int>(i));
			changed |= ClipField("clip", s.Clip, width - 30.0f);
			ImGui::SameLine();
			if (ImGui::SmallButton("x")) remove = static_cast<int>(i);
			const float w = (width - 8.0f) / (twoD ? 3.0f : 2.0f);
			const std::string fx = std::string(xLabel) + " %.2f", fy = std::string(yLabel) + " %.2f";
			ImGui::SetNextItemWidth(w);
			changed |= ImGui::DragFloat("##x", &s.Position.x, 0.01f, 0.0f, 0.0f, fx.c_str());
			if (twoD) { ImGui::SameLine(); ImGui::SetNextItemWidth(w); changed |= ImGui::DragFloat("##y", &s.Position.y, 0.01f, 0.0f, 0.0f, fy.c_str()); }
			if (!aim) {
				ImGui::SameLine();
				ImGui::SetNextItemWidth(w);
				changed |= ImGui::DragFloat("##s", &s.Speed, 0.01f, 0.0f, 10.0f, "Rate %.2f");
			}
			ImGui::PopID();
			ImGui::Spacing();
		}
		if (remove >= 0) { samples.erase(samples.begin() + remove); changed = true; }
		if (ImGui::SmallButton("+ Clip")) {
			Anim::MotionSample s;
			if (!samples.empty()) s.Position = samples.back().Position + glm::vec2(1.0f, 0.0f);
			samples.push_back(s);
			changed = true;
		}
		if (changed) node.Properties[key] = Anim::FormatSamples(samples);
		return changed;
	}

	// Random Sequence Player: clip, weight (how often) and play rate of each
	bool AnimGraphPanel::RandomClipsField(Node& node, float width) {
		auto clips = Anim::ParseSamples(Prop(node, "Clips"));
		bool changed = false;
		int remove = -1;
		ImGui::TextDisabled("Clips (weight: how often, play rate)");
		for (size_t i = 0; i < clips.size(); i++) {
			auto& s = clips[i];
			ImGui::PushID(static_cast<int>(i));
			changed |= ClipField("clip", s.Clip, width - 30.0f);
			ImGui::SameLine();
			if (ImGui::SmallButton("x")) remove = static_cast<int>(i);
			const float w = (width - 8.0f) / 2.0f;
			ImGui::SetNextItemWidth(w);
			changed |= ImGui::DragFloat("##w", &s.Position.x, 0.01f, 0.0f, 100.0f, "Weight %.2f");
			ImGui::SameLine();
			ImGui::SetNextItemWidth(w);
			changed |= ImGui::DragFloat("##s", &s.Speed, 0.01f, 0.0f, 10.0f, "Rate %.2f");
			ImGui::PopID();
			ImGui::Spacing();
		}
		if (remove >= 0) { clips.erase(clips.begin() + remove); changed = true; }
		if (ImGui::SmallButton("+ Clip")) {
			Anim::MotionSample s;
			s.Position.x = 1.0f;
			clips.push_back(s);
			changed = true;
		}
		if (changed) node.Properties["Clips"] = Anim::FormatSamples(clips);
		return changed;
	}

	bool AnimGraphPanel::ParameterField(Node& node, float width) {
		const auto& params = m_Asset->Document().Parameters;
		const std::string current = Prop(node, "Parameter");
		bool changed = false;
		ImGui::TextDisabled("Parameter");
		ImGui::SetNextItemWidth(width);
		if (ImGui::BeginCombo("##param", current.empty() ? "None" : current.c_str())) {
			if (params.empty()) ImGui::TextDisabled("Add parameters below (Parameters)");
			for (const auto& p : params) {
				const std::string label = p.Name + "  (" + Anim::ParamTypeName(p.Type) + ")";
				if (ImGui::Selectable(label.c_str(), p.Name == current)) {
					node.Properties["Parameter"] = p.Name;
					node.Properties["Type"] = Anim::ParamTypeName(p.Type);
					changed = true;
				}
			}
			ImGui::EndCombo();
		}
		// Keep the node's outputs in step with the parameter's type
		const int index = m_Asset->Document().FindParameter(current);
		if (index >= 0 && Prop(node, "Type") != Anim::ParamTypeName(params[index].Type)) {
			node.Properties["Type"] = Anim::ParamTypeName(params[index].Type);
			changed = true;
		}
		return changed;
	}

	bool AnimGraphPanel::NodeDetails(Node& node, float width) {
		const std::string& t = node.TypeName;
		bool changed = false;
		if (t == N::Clip || t == N::EvaluateClip) {
			ImGui::TextDisabled("Clip");
			std::string clip = Prop(node, "Clip");
			if (ClipField("clip", clip, width)) { node.Properties["Clip"] = clip; changed = true; }
			if (t == N::Clip) changed |= TextProp(node, "Sync Group", "e.g. feet (players of a group stay in step)", width);
			changed |= NotifiesField(node, width);
		}
		else if (t == N::BlendSpace1D || t == N::BlendSpace2D) {
			changed |= SamplesField(node, t == N::BlendSpace2D, width);
			changed |= TextProp(node, "Sync Group", "e.g. feet", width);
			changed |= NotifiesField(node, width);
		}
		else if (t == N::Slot) changed |= TextProp(node, "Slot", "DefaultSlot", width);
		else if (t == N::RandomPlayer) {
			changed |= RandomClipsField(node, width);
			changed |= TextProp(node, "Event", "Event when the next clip starts", width);
			changed |= NotifiesField(node, width);
		}
		else if (t == N::AimOffset) {
			changed |= SamplesField(node, true, width, "Samples", "Yaw", "Pitch");
			ImGui::TextDisabled("Reference (empty: the pose at 0, 0)");
			std::string ref = Prop(node, "Reference");
			if (ClipField("reference", ref, width)) { node.Properties["Reference"] = ref; changed = true; }
		}
		else if (t == N::Mirror) {
			changed |= TextProp(node, "Pairs", "e.g. Hand_Lft=Hand_Rgt (names that do not tell)", width);
			if (ImGui::IsItemHovered())
				ImGui::SetTooltip("Left/Right, .L/.R, _L/_R, L_/R_ (and lower case) are found by name.\n"
					"Add here the partners named otherwise, separated by commas.");
		}
		else if (t == N::SavePose) changed |= TextProp(node, "Name", "Cached", width);
		else if (t == N::UsePose) {
			std::vector<std::string> names;
			SavedPoses(*m_Asset->Document().Root, names);
			const std::string current = Prop(node, "Name", "Cached");
			ImGui::TextDisabled("Name");
			ImGui::SetNextItemWidth(width);
			if (ImGui::BeginCombo("##use", current.c_str())) {
				if (names.empty()) ImGui::TextDisabled("Add a Save Pose first");
				for (const auto& n : names)
					if (ImGui::Selectable(n.c_str(), n == current)) { node.Properties["Name"] = n; changed = true; }
				ImGui::EndCombo();
			}
		}
		else if (t == N::LayeredBlend || t == N::ApplyAdditive) {
			changed |= TextProp(node, "Bones", t == N::LayeredBlend ? "e.g. mixamorig:Spine1" : "Empty: the whole body", width);
			std::string add;
			if (BoneField("addbone", add, width) && !add.empty()) {
				std::string bones = Prop(node, "Bones");
				node.Properties["Bones"] = bones.empty() ? add : bones + ", " + add;
				changed = true;
			}
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("Add a bone (with everything under it)");
		}
		else if (t == N::FootPlacement) {
			for (const char* field : { "Left Foot", "Right Foot", "Pelvis" }) {
				ImGui::TextDisabled("%s", field);
				std::string bone = Prop(node, field);
				if (BoneField(field, bone, width)) { node.Properties[field] = bone; changed = true; }
			}
		}
		else if (t == N::ProceduralLegs) {
			changed |= TextProp(node, "Feet", "The end bone of each leg, e.g. foot.L, foot.R", width);
			std::string add;
			if (BoneField("addfoot", add, width) && !add.empty()) {
				std::string feet = Prop(node, "Feet");
				node.Properties["Feet"] = feet.empty() ? add : feet + ", " + add;
				changed = true;
			}
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("Add a foot (the two bones above it bend to reach the ground)");
		}
		else if (t == N::TwoBoneIK || t == N::LookAt || t == N::TransformBone || t == N::Fabrik || t == N::SpringBone || t == N::CopyBone ||
			t == N::WiggleBone || t == N::OscillateBone || t == N::JiggleChain || t == N::Lean) {
			ImGui::TextDisabled(t == N::TwoBoneIK ? "Bone (the end: hand, foot)" : t == N::Fabrik ? "Bone (the end of the chain)" :
				t == N::JiggleChain ? "Bone (the first of the chain)" : "Bone");
			std::string bone = Prop(node, "Bone");
			if (BoneField("bone", bone, width)) { node.Properties["Bone"] = bone; changed = true; }
			if (t == N::CopyBone) {
				ImGui::TextDisabled("Source (copied from)");
				std::string source = Prop(node, "Source");
				if (BoneField("source", source, width)) { node.Properties["Source"] = source; changed = true; }
			}
		}
		else if (t == N::State) {
			changed |= TextProp(node, "Enter Event", "Event when the state starts", width);
			changed |= TextProp(node, "Exit Event", "Event when the state ends", width);
			if (ImGui::Button("Edit the state's pose", ImVec2(width, 0))) m_Workspace->Editor().EnterGroup(node.NodeID);
		}
		else if (t == N::StateMachine) {
			if (ImGui::Button("Open the state machine", ImVec2(width, 0))) m_Workspace->Editor().EnterGroup(node.NodeID);
		}
		else if (t == N::Transition) {
			// Which states it joins
			if (const NodeGraph* g = m_Workspace->Editor().GetCurrentGraph()) {
				const Pin* from = node.FindInput("From");
				const Pin* to = node.FindOutput("To");
				const auto src = from ? g->GetSource(from->PinID) : std::pair<const Node*, const Pin*>{};
				const auto dst = to ? g->GetTargets(to->PinID) : std::vector<std::pair<const Node*, const Pin*>>{};
				ImGui::Text("%s  ->  %s", src.first ? src.first->Title.c_str() : "?", dst.empty() ? "?" : dst.front().first->Title.c_str());
			}
			changed |= TextProp(node, "Expression", "e.g. speed > 0.1 and not crouch", width, true);
			if (ImGui::IsItemHovered())
				ImGui::SetTooltip("Python-like: parameters by name, state_time, normalized_time, remaining.\n"
					"And-ed with the Condition pin. Triggers used here are consumed when the transition is taken.");
			if (Prop(node, "Curve") == "Custom") changed |= TextProp(node, "Custom Curve", "x,y;x,y (0,0 ... 1,1)", width);
			changed |= TextProp(node, "Blend Profile", "e.g. mixamorig:Spine=0.5, mixamorig:LeftUpLeg=2", width);
			if (ImGui::IsItemHovered())
				ImGui::SetTooltip("Bones (with what is under them) that blend over a multiple of Duration:\n"
					"0.5 = twice as fast, 2 = twice as slow. The others blend over Duration.");
			std::string add;
			if (BoneField("profilebone", add, width) && !add.empty()) {
				const std::string profile = Prop(node, "Blend Profile");
				node.Properties["Blend Profile"] = profile.empty() ? add + "=1" : profile + ", " + add + "=1";
				changed = true;
			}
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("Add a bone to the blend profile");
		}
		else if (t == N::Parameter) changed |= ParameterField(node, width);
		else if (t == N::Expression) {
			changed |= TextProp(node, "Expression", "e.g. clamp(speed / 4, 0, 1)", width, true);
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("Python-like: parameters by name, state_time, normalized_time, remaining");
		}
		else if (t == N::Curve) changed |= TextProp(node, "Curve", "Name of an action's custom property curve", width);
		return changed;
	}

}
