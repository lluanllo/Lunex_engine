#include "stpch.h"
#include "SimulationPanel.h"

#include "../../Editor/Undo/UndoDocuments.h"
#include "Log/Log.h"
#include "Project/Project.h"
#include "RHI/RHI.h"
#include "Renderer/Texture.h"
#include "Scene/Components.h"
#include "Scene/Scene.h"
#include "Simulation/SimAsset.h"
#include "Simulation/SimGraph.h"
#include "UI/Graph/NodeWidgets.h"
#include "UI/Input/ShortcutScopes.h"
#include "UI/Input/Shortcuts.h"
#include "UI/LunexUI.h"
#include "UI/Components/Readouts.h"
#include "UI/Icons/Icons.h"
#include "UI/UILayout.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>

namespace Lunex {

	using namespace Graph;
	using UI::Icon;

	namespace {
		constexpr float kPictureAt = 1.2f;   // seconds of a preset before its picture is kept
		constexpr uint32_t kPictureSide = 192;

		struct Quick { const char* Label; const char* Type; };
		constexpr Quick kForces[] = { { "Wind", "Sim.Wind" }, { "Push", "Sim.PushForce" }, { "Attract", "Sim.Attract" }, { "Vortex", "Sim.Vortex" }, { "Turbulence", "Sim.Stir" }, { "Thick Air", "Sim.Slow" } };
		constexpr Quick kModulators[] = { { "Flicker", "Sim.Flicker" }, { "Curve", "Sim.Curve" }, { "Envelope", "Sim.Envelope" }, { "Oscillator", "Sim.Oscillator" }, { "Random", "Sim.Random" },
			{ "Orbit", "Sim.Orbit" }, { "Time", "Sim.Time" }, { "Value", "Sim.Value" }, { "Math", "Sim.Math" }, { "Map Range", "Sim.Range" }, { "Combine XYZ", "Sim.Vector" }, { "Color Ramp", "Sim.Ramp" } };

		std::filesystem::path FreePath(const std::filesystem::path& folder, const std::string& name) {
			std::string base = name.empty() ? "Simulation" : name;
			for (char& c : base) if (std::string_view("\\/:*?\"<>|").find(c) != std::string_view::npos) c = '_';
			std::error_code ec;
			std::filesystem::create_directories(folder, ec);
			std::filesystem::path path = folder / (base + Sim::kAssetExtension);
			for (int i = 1; std::filesystem::exists(path, ec); i++) path = folder / (base + "_" + std::to_string(i) + Sim::kAssetExtension);
			return path;
		}

		// ---- "Edit As Nodes" ----
		void Set(Node& node, const char* input, const glm::vec4& value) { if (Pin* pin = node.FindInput(input)) pin->DefaultValue = value; }
		void Set(Node& node, const char* input, float value) { Set(node, input, glm::vec4(value)); }
		void Set(Node& node, const char* input, const glm::vec3& value) { Set(node, input, glm::vec4(value, 1.0f)); }

		ID Add(NodeGraph& graph, const char* type, float x, float y) {
			Node* node = graph.AddNode(type, { x, y });
			return node ? node->NodeID : 0;
		}
		void Join(NodeGraph& graph, ID from, const char* output, ID to, const char* input) {
			const Node *a = graph.FindNode(from), *b = graph.FindNode(to);
			if (!a || !b) return;
			const Pin *out = a->FindOutput(output), *in = b->FindInput(input);
			if (out && in) graph.Connect(out->PinID, in->PinID);
		}

		ID AddGas(NodeGraph& graph, const GasDomainComponent& d, const glm::vec3& size) {
			const ID id = Add(graph, "Sim.Gas", 0, 0);
			Node& n = *graph.FindNode(id);
			Set(n, "Size", size); Set(n, "Resolution", static_cast<float>(d.Resolution)); Set(n, "Speed", d.TimeScale);
			Set(n, "Ignition", d.Ignition); Set(n, "Burn Rate", d.BurnRate); Set(n, "Heat", d.Heat); Set(n, "Soot", d.Soot);
			Set(n, "Expansion", d.Expansion); Set(n, "Oxygen", d.Oxygen); Set(n, "Cooling", d.Cooling);
			Set(n, "Lift", d.Lift); Set(n, "Smoke Weight", d.SmokeWeight); Set(n, "Wind", d.Wind); Set(n, "Air Drag", d.AirDrag);
			Set(n, "Swirl", d.Swirl); Set(n, "Large Swirl", d.SwirlLarge); Set(n, "Turbulence", d.Turbulence); Set(n, "Turbulence Size", d.TurbulenceSize);
			Set(n, "Only Where Hot", d.HotDetail); Set(n, "Shred", d.Shred); Set(n, "Smoke Fade", d.SmokeFade); Set(n, "Thin Smoke Fade", d.ThinFade);
			n.Properties["Open Top"] = d.OpenTop ? "1" : "0";
			n.Properties["Open Sides"] = d.OpenSides ? "1" : "0";
			n.Properties["Open Bottom"] = d.OpenBottom ? "1" : "0";
			n.Properties["Collide With Scene"] = d.Collide ? "1" : "0";
			return id;
		}

		ID AddLook(NodeGraph& graph, const GasDomainComponent& d) {
			const ID id = Add(graph, "Sim.Look", 290, 0);
			Node& n = *graph.FindNode(id);
			Set(n, "Smoke Color", d.SmokeColor); Set(n, "Smoke Density", d.SmokeDensity); Set(n, "Toward The Light", d.Anisotropy); Set(n, "Deep Light", d.Scattering);
			Set(n, "Flame Temperature", d.FlameTemperature); Set(n, "Fire Tint", d.FireTint); Set(n, "Fire Intensity", d.FireIntensity); Set(n, "Light On The Scene", d.LightIntensity);
			n.Properties["Smoke Casts Shadow"] = d.CastShadow ? "1" : "0";
			n.Properties["Light Casts Shadows"] = d.LightShadows ? "1" : "0";
			return id;
		}

		// `floor`: from the world to meters from the middle of the floor of the box
		void AddSource(NodeGraph& graph, ID gas, const GasSourceComponent& s, const glm::mat4& floor, const glm::mat4& world, float row) {
			const glm::vec3 scale(glm::length(glm::vec3(world[0])), glm::length(glm::vec3(world[1])), glm::length(glm::vec3(world[2])));
			const glm::mat3 axes(glm::vec3(world[0]) / std::max(scale.x, 1e-6f), glm::vec3(world[1]) / std::max(scale.y, 1e-6f), glm::vec3(world[2]) / std::max(scale.z, 1e-6f));
			const glm::mat3 local = glm::mat3(floor) * axes;
			const glm::vec3 position(floor * world[3]);
			const float thin = 0.5f * std::min(scale.x, std::min(scale.y, scale.z));

			const ID shape = Add(graph, "Sim.Primitive", -760, row);
			Node& p = *graph.FindNode(shape);
			p.Properties["Type"] = s.Shape == GasSourceComponent::SourceShape::Box ? "Box" : s.Shape == GasSourceComponent::SourceShape::Disc ? "Cylinder" : "Sphere";
			Set(p, "Position", position);
			Set(p, "Rotation", glm::degrees(glm::eulerAngles(glm::quat_cast(local))));
			const float eaten = glm::clamp(s.BreakUp, 0.0f, 1.0f) * thin;
			Set(p, "Size", glm::max(scale - eaten, scale * 0.2f));   // (there noise only eats)

			const ID torn = Add(graph, "Sim.BreakUp", -520, row);
			Node& b = *graph.FindNode(torn);
			Set(b, "Amount", eaten);
			Set(b, "Size", s.BreakUpSize);

			const ID emitter = Add(graph, "Sim.Emitter", -280, row);
			Node& e = *graph.FindNode(emitter);
			Set(e, "Fuel", s.Fuel); Set(e, "Temperature", s.Temperature); Set(e, "Smoke", s.Smoke); Set(e, "Flow", s.Flow);
			Set(e, "Velocity", local * s.Velocity); Set(e, "Outward", s.Burst); Set(e, "Inherit Velocity", s.InheritVelocity);
			Set(e, "Start", s.Delay); Set(e, "Duration", s.Duration); Set(e, "Repeat", s.Repeat);

			Join(graph, shape, "Shape", torn, "Shape");
			Join(graph, torn, "Shape", emitter, "Shape");
			Join(graph, emitter, "Emitter", gas, "Emitters");

			if (s.Force <= 0.0f) return;
			const ID shock = Add(graph, "Sim.Shock", -280, row + 300);
			Node& w = *graph.FindNode(shock);
			Set(w, "Position", position); Set(w, "Start", s.Delay); Set(w, "Repeat", s.Repeat); Set(w, "Reach", s.ForceRadius);
			Set(w, "Push Bodies", s.Force); Set(w, "Push Gas", 0.0f); Set(w, "Dust", 0.0f); Set(w, "Haze", 0.0f);
			Join(graph, shock, "Force", gas, "Forces");
		}
	}

	// ------------------------------------------------------------------ files

	SimulationPanel::SimulationPanel() {
		UI::GraphWorkspace::Config config;
		config.EditorID = "Simulation";
		config.RootName = "Simulation";
		config.DocumentName = "simulation";
		config.OutputType = "Sim.Output";
		config.LibraryFilter = "Simulations and node groups (*.lusim;*.lunodegroup)\0*.lusim;*.lunodegroup\0";
		config.Tip = "Shapes feed Emitters, Emitters and Forces go into the Gas, and the Gas goes to the Output. "
			"What is added to the Interface can be changed on each entity.";
		config.Hints = "Shift+A Add | G Move | Ctrl+C / Ctrl+V Copy, paste | Ctrl+G Group, Tab enter | Ctrl+RMB drag Cut links | F Link";
		config.InterfaceTypes = { { "Float", PinType::Float }, { "Integer", PinType::Int }, { "Boolean", PinType::Bool }, { "Vector", PinType::Vec3 }, { "Color", PinType::Color } };
		config.RootInterface = true;
		config.Root = [this] { return m_Asset ? m_Asset->Graph : nullptr; };
		config.OnChanged = [this] { if (m_Asset && m_Asset->Graph) m_Asset->Graph->Touch(); };
		m_Workspace = std::make_unique<UI::GraphWorkspace>(std::move(config));

		UI::NodeGraphConfig& canvas = m_Workspace->Editor().Config;
		canvas.DrawNodeBody = [this](Node& node) {
			if (node.TypeName == "Sim.Curve") return UI::CurveWidget(node, { "V" }, 0.0f, 1.0f);
			const auto colors = node.Properties.find("Fire Color");
			if (node.TypeName == "Sim.Ramp" || (node.TypeName == "Sim.Look" && colors != node.Properties.end() && colors->second == "Colors"))
				return UI::RampWidget(node, m_Workspace->Editor());
			return false;
		};
		canvas.GetNodeBadge = [this](const Node& node, std::string& text) {
			if (!m_Stage) return false;
			for (const auto& [id, error] : m_Stage->Errors())
				if (id == node.NodeID) { text = error; return true; }
			return false;
		};
		s_Instance = this;
	}

	SimulationPanel::~SimulationPanel() {
		if (s_Instance == this) s_Instance = nullptr;
	}

	void SimulationPanel::Open(const std::filesystem::path& path) { if (s_Instance) s_Instance->OpenFile(path); }

	std::filesystem::path SimulationPanel::ProjectFolder() {
		return Project::GetActive() ? Project::GetActiveAssetDirectory() / "Simulations" : std::filesystem::path("Simulations");
	}

	std::filesystem::path SimulationPanel::CreateIn(const std::filesystem::path& folder, const std::string& name, const std::string& preset) {
		const std::filesystem::path path = FreePath(folder, name);
		const auto asset = Sim::SimAsset::CreateNew(path, preset);
		std::error_code ec;
		if (!asset || !std::filesystem::exists(path, ec)) { LNX_LOG_ERROR("Cannot create {0}", path.string()); return {}; }
		LNX_LOG_INFO("Simulation created: {0}", path.string());
		if (s_Instance) s_Instance->m_AskPreset = preset.empty();
		return path;
	}

	std::filesystem::path SimulationPanel::CreateFromDomain(Entity domain) {
		if (!domain || !domain.HasComponent<GasDomainComponent>()) return {};
		Scene& scene = *domain.GetScene();
		const std::filesystem::path path = FreePath(ProjectFolder(), domain.GetComponent<TagComponent>().Tag);
		const auto asset = Sim::SimAsset::CreateNew(path);
		if (!asset || !asset->Graph) return {};

		const glm::mat4 world = scene.GetWorldTransform(domain);
		const glm::vec3 size(glm::length(glm::vec3(world[0])), glm::length(glm::vec3(world[1])), glm::length(glm::vec3(world[2])));
		const glm::mat3 axes(glm::normalize(glm::vec3(world[0])), glm::normalize(glm::vec3(world[1])), glm::normalize(glm::vec3(world[2])));
		const glm::vec3 middle = glm::vec3(world[3]) - axes[1] * (size.y * 0.5f);
		const glm::mat4 standing = glm::translate(glm::mat4(1.0f), middle) * glm::mat4(axes);
		const glm::mat4 toFloor = glm::inverse(standing);

		NodeGraph& graph = *asset->Graph;
		graph = NodeGraph(&Sim::Registry());
		GasDomainComponent& d = domain.GetComponent<GasDomainComponent>();
		const ID gas = AddGas(graph, d, size);
		const ID look = AddLook(graph, d);
		const ID out = Add(graph, "Sim.Output", 590, 0);
		Join(graph, gas, "Gas", look, "Gas");
		Join(graph, look, "Gas", out, "Simulation");

		// (their places in the world stay when the domain moves)
		std::vector<std::pair<Entity, glm::mat4>> children;
		for (Entity child : scene.GetChildren(domain)) children.push_back({ child, scene.GetWorldTransform(child) });
		float row = 0.0f;
		for (auto& [child, place] : children) {
			if (!child.HasComponent<GasSourceComponent>()) continue;
			GasSourceComponent& source = child.GetComponent<GasSourceComponent>();
			// (particles that feed have no node: they go on as they are)
			if (!source.Enabled || source.Shape == GasSourceComponent::SourceShape::Particles) continue;
			AddSource(graph, gas, source, toFloor, place, row);
			source.Enabled = false;
			row += 460.0f;
		}
		graph.Touch();
		asset->Save();

		d.Asset = Project::StoredAssetPath(path);
		d.Restart();
		scene.SetWorldTransform(domain, standing);
		for (auto& [child, place] : children) scene.SetWorldTransform(child, place);
		LNX_LOG_INFO("Simulation created: {0}", path.string());
		return path;
	}

	void SimulationPanel::OpenFile(const std::filesystem::path& path) {
		const auto asset = Sim::SimAsset::GetOrLoad(path);
		if (!asset || !asset->Graph) { LNX_LOG_ERROR("Cannot open {0}", path.string()); return; }
		if (asset != m_Asset) {
			if (m_Asset && m_Dirty) Save();
			m_Asset = asset;
			m_Dirty = false;
			m_SeenVersion = asset->Graph->GetVersion();
			if (Project::GetActive()) m_Workspace->SetProjectAssets(Project::GetActiveAssetDirectory());
			m_Workspace->Editor().ExitAllGroups();
			m_Workspace->Editor().SelectAdded({});   // (the places of the nodes are the file's)
			m_Workspace->Editor().RequestFrameAll();
			if (!m_Stage) m_Stage = std::make_unique<SimulationStage>();
			m_Stage->SetGraph(asset->Graph);
			m_Stage->Play();
		}
		if (m_AskPreset) m_ShowLibrary = true;
		m_AskPreset = false;
		m_Open = true;
		m_Focus = 3;
	}

	void SimulationPanel::Save() {
		if (!m_Asset) return;
		if (m_Asset->Save()) { m_Dirty = false; m_SeenVersion = m_Asset->Graph->GetVersion(); }
		else LNX_LOG_ERROR("Failed to save {0}", m_Asset->Path.string());
	}

	void SimulationPanel::CollectDocuments(OpenDocuments& out) {
		if (!m_Asset) return;
		out.push_back({ m_Asset->Path, m_Dirty, [this] { Save(); return !m_Dirty; }, [this] { return m_Asset->FileText(); }, [this] {
			m_Asset->Forget();
			m_Asset = nullptr;
			if (m_Stage) m_Stage->SetGraph(nullptr);
			m_Open = m_Dirty = false;
		} });
	}

	Graph::NodeGraph& SimulationPanel::Shown() {
		NodeGraph* current = m_Workspace->Editor().GetCurrentGraph();
		return current ? *current : *m_Asset->Graph;
	}

	// ------------------------------------------------------------------ frame

	void SimulationPanel::OnUpdate(float seconds) {
		if (!m_Open || !m_Asset || !m_Visible || !m_Stage) return;
		m_Visible = false;
		m_Stage->Update(seconds);
		m_Stage->Render(static_cast<uint32_t>(m_ViewSize.x), static_cast<uint32_t>(m_ViewSize.y));
		if (m_ShowLibrary) PaintCards(seconds);
	}

	void SimulationPanel::OnImGuiRender() {
		if (!m_Open || !m_Asset || !m_Asset->Graph) return;
		UndoDocuments::TrackGraph(m_Asset->Name, m_Asset->Graph, [this] { m_Dirty = true; });
		if (m_Asset->Graph->GetVersion() != m_SeenVersion) { m_Dirty = true; m_SeenVersion = m_Asset->Graph->GetVersion(); }

		const std::string title = "Simulation - " + m_Asset->Name + (m_Dirty ? " *" : "") + "###SimulationPanel";
		bool open = true;
		if (UI::BeginGraphWindow(title.c_str(), open, m_Focus)) {
			m_Visible = true;
			Shortcuts::ActivateIfFocused(ShortcutScope::Simulation);
			if (Shortcuts::Pressed("Simulation.Save")) Save();
			DrawToolbar();
			const float height = ImGui::GetContentRegionAvail().y;
			ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8, 8));
			if (m_ShowLibrary) {
				ImGui::BeginChild("##library", ImVec2(230.0f, height), ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_ResizeX);
				DrawLibrary();
				ImGui::EndChild();
				ImGui::SameLine(0, 2);
			}
			const float all = ImGui::GetContentRegionAvail().x;
			const float left = std::clamp(all * m_Split, 260.0f, std::max(all - 520.0f, 260.0f));
			ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
			ImGui::BeginChild("##left", ImVec2(left, height), ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
			const float timeline = std::clamp(height * 0.24f, 110.0f, 220.0f);
			DrawView(ImVec2(ImGui::GetContentRegionAvail().x, std::max(height - timeline - 4.0f, 80.0f)));
			DrawTimeline();
			ImGui::EndChild();
			ImGui::PopStyleVar();
			ImGui::SameLine(0, 0);
			ImGui::InvisibleButton("##split", ImVec2(6.0f, height));
			if (ImGui::IsItemHovered() || ImGui::IsItemActive()) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
			if (ImGui::IsItemActive() && all > 0.0f) m_Split = std::clamp(m_Split + ImGui::GetIO().MouseDelta.x / all, 0.2f, 0.7f);
			ImGui::SameLine(0, 0);
			ImGui::BeginChild("##graph", ImVec2(0, height), ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
			if (m_Workspace->Draw(*m_Asset->Graph, "Shift+A or right-click to add nodes", m_SidebarRatio, [this] { DrawErrors(); }))
				m_Asset->Graph->Touch();
			ImGui::EndChild();
			ImGui::PopStyleVar();
		}
		ImGui::End();
		if (!open) {
			if (m_Dirty) Save();
			m_Open = false;
		}
	}

	void SimulationPanel::DrawToolbar() {
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8, 5));
		ImGui::PushStyleColor(ImGuiCol_ChildBg, UI::Colors::BgDark().ToImVec4());
		ImGui::BeginChild("##toolbar", ImVec2(0, ImGui::GetFrameHeight() + 10.0f), ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar);
		if (ImGui::Button("Save")) Save();
		ImGui::SameLine();
		if (ImGui::Button("Library")) m_ShowLibrary = !m_ShowLibrary;
		ImGui::SetItemTooltip("Effects to start from");
		ImGui::SameLine();
		if (ImGui::Button("Frame All")) m_Workspace->Editor().RequestFrameAll();
		ImGui::SameLine();
		if (ImGui::Button("Restart")) { m_Stage->Restart(); m_Stage->Play(); }
		ImGui::SameLine(0, 18);
		ImGui::AlignTextToFramePadding();
		ImGui::TextDisabled("+ Add");
		ImGui::SameLine();
		if (ImGui::Button("Shape")) AddNode("Sim.Primitive");
		ImGui::SameLine(0, 4);
		const bool liquid = Shown().FindNodeByType("Sim.Liquid") != nullptr;
		if (ImGui::Button("Emitter")) AddNode(liquid ? "Sim.LiquidEmitter" : "Sim.Emitter");
		ImGui::SetItemTooltip(liquid ? "A shape that liquid comes out of" : "A shape that fire and smoke come out of");
		ImGui::SameLine(0, 4);
		if (ImGui::Button("Solid")) AddNode("Obstacle");
		ImGui::SetItemTooltip("A shape that it goes around");
		ImGui::SameLine(0, 4);
		if (ImGui::Button("Burst")) AddNode("Sim.Burst");
		ImGui::SameLine(0, 4);
		if (ImGui::Button("Force >")) ImGui::OpenPopup("##forces");
		if (ImGui::BeginPopup("##forces")) {
			for (const Quick& q : kForces) if (ImGui::MenuItem(q.Label)) AddNode(q.Type);
			ImGui::EndPopup();
		}
		ImGui::SameLine(0, 4);
		if (ImGui::Button("Shock Wave")) AddNode("Sim.Shock");
		ImGui::SameLine(0, 4);
		if (ImGui::Button("Modulator >")) ImGui::OpenPopup("##modulators");
		if (ImGui::BeginPopup("##modulators")) {
			for (const Quick& q : kModulators) if (ImGui::MenuItem(q.Label)) AddNode(q.Type);
			ImGui::EndPopup();
		}

		const char* place = "Place In Scene";
		const float width = ImGui::CalcTextSize(place).x + ImGui::GetStyle().FramePadding.x * 2.0f + 8.0f;
		ImGui::SameLine();
		ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), ImGui::GetWindowWidth() - width - 8.0f));
		ImGui::PushStyleColor(ImGuiCol_Button, UI::Colors::Primary().ToImVec4());
		if (ImGui::Button(place, ImVec2(width, 0)) && OnPlace) { Save(); OnPlace(m_Asset->Path); }
		ImGui::PopStyleColor();
		ImGui::SetItemTooltip("Adds it to the scene. It can also be dragged from the Content Browser");
		ImGui::EndChild();
		ImGui::PopStyleColor();
		ImGui::PopStyleVar();
	}

	void SimulationPanel::AddNode(const char* type) {
		NodeGraph& graph = Shown();
		const bool obstacle = std::string_view(type) == "Obstacle";
		if (obstacle) type = "Sim.Primitive";
		const glm::vec2 at = m_Workspace->Editor().ViewCenter();
		const ID added = Add(graph, type, at.x - 100.0f, at.y - 60.0f);
		if (!added) return;
		std::vector<ID> selected{ added };
		const Node* gas = graph.FindNodeByType("Sim.Gas");
		if (!gas) gas = graph.FindNodeByType("Sim.Liquid");
		const ID gasID = gas ? gas->NodeID : 0;
		const std::string_view is(type);
		if (obstacle) Join(graph, added, "Shape", gasID, "Obstacles");
		else if (is == "Sim.Emitter" || is == "Sim.LiquidEmitter") {
			// (with something to fill, or it does nothing)
			if (const ID shape = Add(graph, "Sim.Primitive", at.x - 360.0f, at.y - 60.0f)) {
				Join(graph, shape, "Shape", added, "Shape");
				selected = { shape };
			}
			Join(graph, added, "Emitter", gasID, "Emitters");
		}
		else Join(graph, added, "Force", gasID, "Forces");   // (nodes without that socket stay loose)
		graph.Touch();
		if (&graph != m_Asset->Graph.get()) { m_Asset->Graph->SyncGroupsDeep(); m_Asset->Graph->Touch(); }
		m_Workspace->Editor().SelectAdded(selected);
	}

	void SimulationPanel::DrawErrors() {
		if (!m_Stage || m_Stage->Errors().empty()) return;
		ImGui::Spacing();
		ImGui::SeparatorText("Messages");
		for (const auto& [id, error] : m_Stage->Errors()) UI::Note(Icon::Info, UI::Colors::Warning(), error);
	}

	// ------------------------------------------------------------------ the ones to start from

	// (as one step of undo: nothing is asked)
	void SimulationPanel::LoadPreset(const char* name) {
		NodeGraph& graph = *m_Asset->Graph;
		m_Workspace->Editor().ExitAllGroups();
		const uint64_t version = graph.GetVersion();
		if (!Sim::BuildPreset(graph, name)) return;
		// (the new graph counts from the start again: everything that watches it has to see a change)
		while (graph.GetVersion() <= version) graph.Touch();
		m_Dirty = true;
		m_Workspace->Editor().SelectAdded({});
		m_Workspace->Editor().RequestFrameAll();
		m_Stage->Restart();
		m_Stage->Play();
	}

	// One at a time, on a stage of their own
	void SimulationPanel::PaintCards(float seconds) {
		if (RHI::GetCurrentAPI() != RHI::GraphicsAPI::Vulkan) return;
		if (m_Painting.empty()) {
			for (const Sim::Preset& preset : Sim::Presets()) {
				if (m_Cards[preset.Name].Picture) continue;
				auto graph = std::make_shared<NodeGraph>(&Sim::Registry());
				if (!Sim::BuildPreset(*graph, preset.Name)) continue;
				m_Painting = preset.Name;
				m_Painter = std::make_unique<SimulationStage>();
				m_Painter->SetGraph(std::move(graph));
				break;
			}
			if (m_Painting.empty()) return;
		}
		m_Painter->Update(seconds);
		m_Painter->Render(kPictureSide, kPictureSide);
		if (m_Painter->Time() < kPictureAt) return;
		m_Cards[m_Painting].Picture = m_Painter->Picture();
		m_Painter = nullptr;
		m_Painting.clear();
	}

	void SimulationPanel::DrawLibrary() {
		ImGui::TextUnformatted("Start From");
		ImGui::Spacing();
		ImGui::BeginChild("##cards");
		constexpr float kGap = 6.0f;
		const float avail = ImGui::GetContentRegionAvail().x, line = ImGui::GetTextLineHeight();
		const int columns = std::max(1, static_cast<int>((avail + kGap) / (96.0f + kGap)));
		const float side = std::max(48.0f, (avail - kGap * (columns - 1)) / columns);
		const char* group = "";
		int shown = 0;
		for (const Sim::Preset& preset : Sim::Presets()) {
			if (std::string_view(group) != preset.Group) {
				group = preset.Group;
				shown = 0;
				ImGui::TextDisabled("%s", group);
			}
			if (shown++ % columns) ImGui::SameLine(0, kGap);
			ImGui::PushID(preset.Name);
			const ImVec2 at = ImGui::GetCursorScreenPos(), end(at.x + side, at.y + side), all(end.x, end.y + line + 6.0f);
			const bool pressed = ImGui::InvisibleButton((std::string(preset.Name) + "##card").c_str(), ImVec2(side, side + line + 6.0f));
			const bool hovered = ImGui::IsItemHovered();
			if (ImGui::IsItemVisible()) {
				ImDrawList* dl = ImGui::GetWindowDrawList();
				dl->AddRectFilled(at, all, (hovered ? UI::Colors::BgHover() : UI::Colors::BgCard()).ToImU32(), 6.0f);
				const auto card = m_Cards.find(preset.Name);
				if (card != m_Cards.end() && card->second.Picture)
					dl->AddImageRounded((ImTextureID)(intptr_t)card->second.Picture->GetRendererID(), at, end, ImVec2(0, 1), ImVec2(1, 0), IM_COL32_WHITE, 6.0f);
				else UI::DrawIcon(dl, Icon::Burst, ImVec2(at.x + side * 0.3f, at.y + side * 0.3f), side * 0.4f, UI::Colors::TextMuted().ToImU32());
				dl->PushClipRect(at, all, true);
				const float width = ImGui::CalcTextSize(preset.Name).x;
				dl->AddText(ImVec2(at.x + std::max(4.0f, (side - width) * 0.5f), end.y + 3.0f), UI::Colors::TextPrimary().ToImU32(), preset.Name);
				dl->PopClipRect();
				if (hovered) dl->AddRect(at, all, UI::Colors::Primary().ToImU32(), 6.0f, 0, 1.5f);
			}
			if (hovered) ImGui::SetTooltip("%s\n%s\nUndo brings back what there is now", preset.Name, preset.Help);
			ImGui::PopID();
			if (pressed) LoadPreset(preset.Name);
		}
		ImGui::EndChild();
	}

}
