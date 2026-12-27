#include "stpch.h"
#include "SoundGraphPanel.h"

#include "AudioEditorPanel.h"
#include "Audio/SoundGraph.h"
#include "Editor/Undo/UndoDocuments.h"
#include "Gameplay/Footsteps.h"
#include "Log/Log.h"
#include "Panels/ContentBrowser/AssetFileTypes.h"
#include "Panels/ContentBrowser/ContentBrowserPayload.h"
#include "UI/Controls/SurfaceField.h"
#include "UI/Controls/ValueSlider.h"
#include "UI/Graph/NodeWidgets.h"
#include "UI/Input/ShortcutScopes.h"
#include "UI/Input/Shortcuts.h"
#include "UI/UICore.h"
#include "UI/UILayout.h"
#include "UI/Controls/ContextMenu.h"
#include "UI/Controls/UIText.h"
#include "UI/Controls/UIButton.h"
#include "Utils/PlatformUtils.h"

#include <imgui.h>

#include <algorithm>
#include <sstream>

namespace Lunex {

	using namespace Graph;

	namespace {
		const ImVec4 kGood(0.45f, 0.85f, 0.45f, 1.0f), kBad(0.95f, 0.55f, 0.25f, 1.0f);
		constexpr const char* kFiles = "Audio\0*.wav;*.mp3;*.flac;*.ogg;*.oga;*.opus;*.aif;*.aiff;*.aifc;*.au;*.snd;*.aac;*.m4a;*.mp4;*.wma;*.ac3;*.3gp;*.webm\0All files\0*.*\0";

		// The sounds of a drag out of the Content Browser, one or several
		std::vector<std::filesystem::path> Sounds(const ImGuiPayload& payload) {
			std::vector<std::filesystem::path> files;
			if (payload.IsDataType("CONTENT_BROWSER_ITEMS")) {
				std::istringstream lines(std::string(static_cast<const char*>(payload.Data), static_cast<size_t>(payload.DataSize)).c_str());
				for (std::string line; std::getline(lines, line);) files.emplace_back(line);
			}
			else files.emplace_back(static_cast<const ContentBrowserPayload*>(payload.Data)->FilePath);
			std::erase_if(files, [](const auto& f) { return !AudioAsset::IsAudioFile(AssetFileTypes::Extension(f)); });
			return files;
		}
	}

	SoundGraphPanel::SoundGraphPanel() {
		UI::GraphWorkspace::Config c;
		c.EditorID = "SoundGraph";
		c.RootName = "Sound";
		c.DocumentName = "sound";
		c.OutputType = Sound::OutputType;
		c.LibraryFilter = "Sounds and groups (*.luaudio;*.lunodegroup)\0*.luaudio;*.lunodegroup\0";
		c.InterfaceTypes = { { "Sound", PinType::Sound }, { "Float", PinType::Float } };
		c.ExtraFirst = true;
		c.Tip = "Drop audio files on the canvas and take them to the Output. In between: which one plays (Random, Switch), when (One After Another, Repeat, Delay), "
			"together (Mix, Blend by distance) and how (Adjust, Vary, Fade). Green nodes are numbers: they move the volume, the pitch or the muffling while it sounds.";
		c.Hints = "Space Play / stop | Shift+A Add | Drop audio files | G Move | Ctrl+RMB drag Cut links | X Delete | Ctrl+G Group | Ctrl+S Save";
		c.Root = [this]() -> std::shared_ptr<NodeGraph> { return m_Asset ? m_Asset->Nodes : nullptr; };
		c.OnChanged = [this] {
			if (m_Asset && m_Asset->Nodes) m_Asset->Nodes->SyncSocketsDeep();
			m_Dirty = true;
		};
		c.DrawNodeDetails = [this](Node& node, float width) {
			ImGui::PushItemWidth(width);
			bool changed = false;
			if (node.TypeName == Sound::ClipType) changed = DrawClip(node);
			else if (node.TypeName == "Sound.Curve") changed = UI::CurveWidget(node, { "C" }, 0.0f, 1.0f);
			ImGui::PopItemWidth();
			return changed;
		};
		// The cases of a Switch by surface are picked from the list
		c.DrawPinValue = [](Node& node, Pin& pin, float width, bool& changed) {
			const Pin* group = node.FindInput("Group");
			if (pin.Type != PinType::String || &pin == group || !group || group->StringValue != Footsteps::kSwitch) return false;
			changed = UI::SurfaceField("##surface", pin.StringValue, "Pick a surface", width);
			return true;
		};
		m_Workspace = std::make_unique<UI::GraphWorkspace>(std::move(c));

		UI::NodeGraphConfig& canvas = m_Workspace->Editor().Config;
		canvas.CanvasDropPayloads = { "CONTENT_BROWSER_ITEM", "CONTENT_BROWSER_ITEMS" };
		canvas.DrawNodeBody = [this](Node& node) { return DrawBody(node); };
		canvas.GetNodeActivity = [this](const Node& node) { return m_Active.count(node.NodeID) ? 1.0f : 0.0f; };
		canvas.GetLinkActivity = [this](const Link& link) {
			const NodeGraph* graph = m_Workspace->Editor().GetCurrentGraph();
			const Node* from = graph ? graph->FindPinOwner(link.FromPin) : nullptr;
			return from && m_Active.count(from->NodeID) ? 1.0f : 0.0f;
		};
		canvas.GetNodeBadge = [this](const Node& node, std::string& text) { return Badge(node, text); };
		canvas.OnCanvasDrop = [this](NodeGraph& g, const ImGuiPayload& payload, const glm::vec2& at) { return Drop(g, payload, at); };
		s_Instance = this;
	}

	SoundGraphPanel::~SoundGraphPanel() { if (s_Instance == this) s_Instance = nullptr; }

	void SoundGraphPanel::Open(const std::filesystem::path& path) { if (s_Instance) s_Instance->OpenFile(path); }

	std::filesystem::path SoundGraphPanel::CreateIn(const std::filesystem::path& folder) {
		std::filesystem::path path = folder / "NewSoundGraph.luaudio";
		for (int i = 1; std::filesystem::exists(path); i++) path = folder / ("NewSoundGraph_" + std::to_string(i) + ".luaudio");
		const Ref<AudioAsset> asset = AudioAsset::CreateNew(path);
		if (!asset) { LNX_LOG_ERROR("Cannot create {0}", path.string()); return {}; }
		asset->Nodes = Sound::CreateGraph();
		NodeGraph& g = *asset->Nodes;
		const ID random = g.AddNode("Sound.Random", { -60.0f, 0.0f })->NodeID, vary = g.AddNode("Sound.Vary", { 190.0f, 0.0f })->NodeID;
		const auto pin = [&g](ID node, const char* input) { return g.FindNode(node)->FindInput(input)->PinID; };
		g.Connect(g.FindNode(random)->Outputs[0].PinID, pin(vary, "Sound"));
		g.Connect(g.FindNode(vary)->Outputs[0].PinID, pin(g.FindNodeByType(Sound::OutputType)->NodeID, "Sound"));
		asset->Save();
		AudioEngine::RefreshEvents();
		return path;
	}

	void SoundGraphPanel::OpenFile(const std::filesystem::path& path) {
		const Ref<AudioAsset> asset = AudioAsset::GetOrLoad(path);
		if (!asset) { LNX_LOG_ERROR("Cannot open {0}", path.string()); return; }
		if (asset != m_Asset) {
			if (m_Asset && m_Dirty) Save();
			if (m_Voice) AudioEngine::Stop(m_Voice, 0.05f);
			m_Voice = 0;
			m_Asset = asset;
			m_Dirty = false;
		}
		if (!m_Asset->Nodes) { m_Asset->MakeGraph(); m_Dirty = true; }
		m_Workspace->Editor().RequestFrameAll();
		m_Open = true;
		m_Focus = 3;
	}

	void SoundGraphPanel::Save() {
		if (!m_Asset) return;
		if (m_Asset->Save()) m_Dirty = false;
		else LNX_LOG_ERROR("Failed to save {0}", m_Asset->Path.string());
	}

	void SoundGraphPanel::TogglePlay() {
		if (AudioEngine::IsPlaying(m_Voice)) { AudioEngine::Stop(m_Voice, 0.05f); m_Voice = 0; return; }
		AudioEngine::StopPreviews();
		AudioEngine::SetPreviewDistance(m_Distance);
		AudioPlayParams params;
		params.Preview = true;
		m_Voice = AudioEngine::Play(m_Asset, params);
	}

	// ------------------------------------------------------------------ frame

	void SoundGraphPanel::CollectDocuments(OpenDocuments& out) {
		if (!m_Asset) return;
		out.push_back({ m_Asset->Path, m_Dirty, [this] { Save(); return !m_Dirty; }, [this] { return m_Asset->ToText(); }, [this] {
			m_Asset->Forget();
			m_Asset = nullptr;
			m_Open = m_Dirty = false;
		} });
	}

	void SoundGraphPanel::OnImGuiRender() {
		if (!m_Open || !m_Asset || !m_Asset->Nodes) return;
		UndoDocuments::TrackAudio(m_Asset, [this] { m_Dirty = true; });

		m_Active.clear();
		m_Used.clear();
		m_Problems.clear();
		m_Progress.clear();
		const auto program = m_Asset->GetProgram();
		for (ID id : program->Used) m_Used.insert(id);
		for (const auto& [id, text] : program->Problems) m_Problems.emplace(id, text);
		for (uint64_t id : AudioEngine::GetActiveNodes(*m_Asset)) m_Active.insert(id);
		const bool playing = AudioEngine::IsPlaying(m_Voice);
		if (!m_Active.empty())
			for (const AudioVoiceInfo& v : AudioEngine::GetVoices()) if (v.Name == m_Asset->Name && v.Duration > 0.0f) m_Progress[v.Clip] = std::clamp(v.Time / v.Duration, 0.0f, 1.0f);
		if (m_Again && !playing) TogglePlay();

		const std::string title = "Sound Graph - " + m_Asset->Name + (m_Dirty ? " *" : "") + "###SoundGraphPanel";
		bool open = true;
		if (UI::BeginGraphWindow(title.c_str(), open, m_Focus)) {
			Shortcuts::ActivateIfFocused(ShortcutScope::SoundEditor);
			if (Shortcuts::Pressed("SoundGraph.Save")) Save();
			if (Shortcuts::Pressed("SoundGraph.Play")) { m_Again = false; TogglePlay(); }
			DrawToolbar();
			if (m_Workspace->Draw(*m_Asset->Nodes, "Drop audio files here, or Shift+A to add nodes. Take them to the Output.", m_SidebarRatio, [this] { DrawListening(); })) {
				m_Asset->Nodes->SyncSocketsDeep();
				m_Asset->Nodes->Touch();
				m_Dirty = true;
			}
		}
		ImGui::End();
		if (!open) {
			m_Again = false;
			if (AudioEngine::IsPlaying(m_Voice)) AudioEngine::Stop(m_Voice, 0.05f);
			AudioEngine::SetPreviewDistance(-1.0f);
			if (m_Dirty) Save();
			m_Open = false;
		}
	}

	void SoundGraphPanel::DrawToolbar() {
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8, 5));
		ImGui::PushStyleColor(ImGuiCol_ChildBg, UI::Colors::BgDark().ToImVec4());
		ImGui::BeginChild("##toolbar", ImVec2(0, ImGui::GetFrameHeight() + 10.0f), ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar);
		const bool playing = AudioEngine::IsPlaying(m_Voice);
		if (UI::Button(playing ? "Stop" : "Play", UI::ButtonVariant::Primary, UI::ButtonSize::Medium, UI::Size(74.0f, ImGui::GetFrameHeight()))) { m_Again = false; TogglePlay(); }
		if (ImGui::IsItemHovered()) ImGui::SetTooltip("Hears it as the game would (Space)");
		ImGui::SameLine();
		UI::Checkbox("Again and again", &m_Again);
		if (ImGui::IsItemHovered()) ImGui::SetTooltip("Plays it once more each time it ends: to hear how much it changes");
		ImGui::SameLine();
		ImGui::TextDisabled("|");
		ImGui::SameLine();
		if (ImGui::Button("Save")) Save();
		ImGui::SameLine();
		if (ImGui::Button("Start from...")) ImGui::OpenPopup("##templates");
		if (ImGui::IsItemHovered()) ImGui::SetTooltip("Graphs ready to drop your files in. It takes the place of this one (Ctrl+Z brings it back)");
		if (UI::ContextMenu::Begin("##templates")) {
			for (const Sound::Template& t : Sound::Templates()) {
				if (UI::ContextMenu::Item(t.Name, UI::Icon::AssetAudio)) {
					m_Asset->Nodes->FromText(t.Make()->ToText());
					m_Workspace->Editor().RequestFrameAll();
					m_Dirty = true;
				}
				if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", t.Help);
			}
			UI::ContextMenu::End();
		}
		ImGui::SameLine();
		if (ImGui::Button("Frame All")) m_Workspace->Editor().RequestFrameAll();
		ImGui::SameLine();
		if (ImGui::Button("Append...")) m_Workspace->Library().RequestAppend();
		if (ImGui::IsItemHovered()) ImGui::SetTooltip("Bring the nodes of another sound or a saved group");
		ImGui::SameLine();
		if (ImGui::Button("Volume, bus, distance...")) if (auto* editor = AudioEditorPanel::Get()) editor->Open(m_Asset->Path, true);
		if (ImGui::IsItemHovered()) ImGui::SetTooltip("The settings of the whole asset, in the Audio Editor");
		ImGui::SameLine();
		if (m_Problems.empty()) ImGui::TextColored(kGood, "%s", playing ? "Playing" : "Ready");
		else ImGui::TextColored(kBad, "%d to look at", static_cast<int>(m_Problems.size()));
		if (!m_Problems.empty() && ImGui::IsItemHovered()) ImGui::SetTooltip("The nodes with something missing say what");
		ImGui::EndChild();
		ImGui::PopStyleColor();
		ImGui::PopStyleVar();
	}

	// What the game would say, to hear it here
	void SoundGraphPanel::DrawListening() {
		const auto program = m_Asset->GetProgram();
		const float width = ImGui::GetContentRegionAvail().x;
		ImGui::SeparatorText("Listening");
		const AudioSpatial spatial = AudioEngine::SpatialOf(*m_Asset);
		const float reach = spatial.Enabled ? spatial.MaxDistance * 1.1f : 100.0f;
		if (UI::ValueSlider("##distance", "Distance (m)", &m_Distance, 0.0f, reach, width)) AudioEngine::SetPreviewDistance(m_Distance);
		if (ImGui::IsItemHovered()) ImGui::SetTooltip("From how far it is heard here. The volume follows the distance of the asset");
		if (!spatial.Enabled) UI::TextWrapped("Not 3D: only the nodes hear it", UI::TextVariant::Muted);

		for (const std::string& name : program->Parameters) {
			ImGui::PushID(name.c_str());
			float value = AudioEngine::GetParameter(name);
			// As far as the nodes look at it
			float low = 0.0f, high = 1.0f;
			for (const Sound::Value& v : program->Values)
				if ((v.What == Sound::Value::Kind::MapRange || v.What == Sound::Value::Kind::Curve) && program->Values[v.In[0]].Name == name) { low = program->Values[v.In[1]].Number; high = program->Values[v.In[2]].Number; }
			for (const Sound::Op& op : program->Ops)
				if (op.What == Sound::Op::Kind::Blend && program->Values[op.Values[0]].Name == name)
					for (size_t i = 1; i < op.Values.size(); i++) { low = std::min(low, program->Values[op.Values[i]].Number); high = std::max(high, program->Values[op.Values[i]].Number); }
			if (UI::ValueSlider("##value", name.c_str(), &value, std::min(low, high), std::max(low, high), width)) AudioEngine::SetParameter(name, value);
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("Game parameter. A script sets it with audio.SetParameter(\"%s\", value)", name.c_str());
			ImGui::PopID();
		}
		for (const std::string& group : program->Switches) {
			ImGui::PushID(group.c_str());
			ImGui::TextDisabled("%s", group.c_str());
			ImGui::SetNextItemWidth(width);
			const std::string now = AudioEngine::GetState(group);
			if (ImGui::BeginCombo("##state", now.empty() ? "Any other" : now.c_str())) {
				if (ImGui::Selectable("Any other", now.empty())) AudioEngine::SetState(group, "");
				for (const Sound::Op& op : program->Ops)
					if (op.What == Sound::Op::Kind::Switch && op.Text == group)
						for (const std::string& value : op.Cases) if (!value.empty() && ImGui::Selectable(value.c_str(), value == now)) AudioEngine::SetState(group, value);
				ImGui::EndCombo();
			}
			ImGui::PopID();
		}
		if (program->Parameters.empty() && program->Switches.empty()) UI::TextWrapped("The parameters and switches it uses appear here", UI::TextVariant::Muted);
		ImGui::Spacing();
	}

	// ------------------------------------------------------------------ canvas

	bool SoundGraphPanel::Badge(const Node& node, std::string& text) const {
		const auto it = m_Problems.find(node.NodeID);
		if (it == m_Problems.end()) return false;
		text = it->second;
		return true;
	}

	bool SoundGraphPanel::DrawBody(Node& node) {
		bool changed = false;
		if (node.TypeName == Sound::ClipType) changed = DrawClip(node);
		else if (node.TypeName == "Sound.Curve") changed = UI::CurveWidget(node, { "C" }, 0.0f, 1.0f);
		if (!m_Used.count(node.NodeID) && m_Asset->Nodes->FindNode(node.NodeID)) ImGui::TextColored(kBad, "Not heard: not linked");
		return changed;
	}

	// Its waveform (click: hear only this) and its file
	bool SoundGraphPanel::DrawClip(Node& node) {
		bool changed = false;
		const auto set = [&](const std::filesystem::path& file) { node.Properties["File"] = AudioAsset::MakeRelative(file); changed = true; };
		const auto found = node.Properties.find("File");
		const std::string stored = found != node.Properties.end() ? found->second : std::string();
		const std::filesystem::path file = stored.empty() ? std::filesystem::path() : AudioAsset::Resolve(stored);
		const auto number = [&](const char* name) { const auto it = node.Properties.find(name); return it != node.Properties.end() ? static_cast<float>(std::atof(it->second.c_str())) : 0.0f; };
		const AudioSlice slice{ number("From"), number("To") };
		const float width = ImGui::CalcItemWidth(), height = 46.0f;
		const ImVec2 p = ImGui::GetCursorScreenPos(), end(p.x + width, p.y + height);
		const bool pressed = ImGui::InvisibleButton("##wave", ImVec2(width, height));
		const bool hovered = ImGui::IsItemHovered();
		if (ImGui::BeginDragDropTarget()) {
			if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("CONTENT_BROWSER_ITEM")) if (const auto files = Sounds(*payload); !files.empty()) set(files[0]);
			ImGui::EndDragDropTarget();
		}
		ImDrawList* dl = ImGui::GetWindowDrawList();
		dl->AddRectFilled(p, end, UI::Colors::BgDark().ToImU32(), 4.0f);
		if (hovered) dl->AddRect(p, end, UI::Colors::Border().ToImU32(), 4.0f);
		const auto wave = file.empty() ? nullptr : m_Waves.Get(file);
		if (wave && !wave->Columns.empty()) {
			const auto progress = m_Active.count(node.NodeID) ? m_Progress.find(file.filename().string()) : m_Progress.end();
			const float total = std::max(wave->Seconds, 0.001f), length = static_cast<float>(slice.Length(total));
			const float from = length < total ? std::clamp(slice.From / total, 0.0f, 1.0f) : 0.0f, to = std::min(from + length / total, 1.0f);
			const float played = progress != m_Progress.end() ? from + progress->second * (to - from) : 0.0f, middle = (p.y + end.y) * 0.5f;
			const int count = static_cast<int>(width / 3.0f);
			for (int i = 0; i < count; i++) {
				const float t = (static_cast<float>(i) + 0.5f) / static_cast<float>(count);
				const glm::vec2& c = wave->Columns[std::min(static_cast<size_t>(t * static_cast<float>(wave->Columns.size())), wave->Columns.size() - 1)];
				const float half = std::max(std::max(c.y, -c.x) * height * 0.44f, 0.6f), x = p.x + t * width;
				dl->AddLine(ImVec2(x, middle - half), ImVec2(x, middle + half), t < from || t > to ? IM_COL32(245, 128, 168, 45) : t < played ? IM_COL32(255, 235, 240, 255) : IM_COL32(245, 128, 168, 170), 1.6f);
			}
			char seconds[24];
			snprintf(seconds, sizeof(seconds), "%.2f s", length);
			dl->AddText(ImVec2(end.x - ImGui::CalcTextSize(seconds).x - 5.0f, end.y - ImGui::GetTextLineHeight() - 1.0f), UI::Colors::TextMuted().ToImU32(), seconds);
		}
		else {
			const char* text = file.empty() ? "Drop a sound, or click" : "Reading...";
			const ImVec2 size = ImGui::CalcTextSize(text);
			dl->AddText(ImVec2(p.x + (width - size.x) * 0.5f, p.y + (height - size.y) * 0.5f), UI::Colors::TextMuted().ToImU32(), text);
		}
		if (pressed) {
			if (file.empty()) { if (const std::string picked = FileDialogs::OpenFile(kFiles); !picked.empty()) set(picked); }
			else {
				AudioPlayParams params;
				params.Preview = true;
				params.Slice = slice;
				AudioEngine::StopPreviews();
				AudioEngine::Play(file.string(), params);
			}
		}
		const std::string name = stored.empty() ? "No file" : std::filesystem::path(stored).filename().string();
		if (ImGui::Button(UI::FitText(name, width - 12.0f).c_str(), ImVec2(width, 0.0f)))
			if (const std::string picked = FileDialogs::OpenFile(kFiles); !picked.empty()) set(picked);
		return changed;
	}

	// Files on the empty canvas: a Clip each. Several: with a Random that chooses among them
	bool SoundGraphPanel::Drop(NodeGraph& g, const ImGuiPayload& payload, const glm::vec2& at) {
		const auto files = Sounds(payload);
		if (files.empty()) return false;
		std::vector<ID> added;
		for (size_t i = 0; i < files.size(); i++) {
			Node* n = g.AddNode(Sound::ClipType, at + glm::vec2(0.0f, static_cast<float>(i) * 170.0f));
			n->Properties["File"] = AudioAsset::MakeRelative(files[i]);
			added.push_back(n->NodeID);
		}
		if (added.size() > 1 && added.size() <= 12) {
			Node* random = g.AddNode("Sound.Random", at + glm::vec2(280.0f, 0.0f));
			const ID id = random->NodeID;
			random->Properties["Inputs"] = std::to_string(added.size());
			g.SyncSockets(*random);
			for (size_t i = 0; i < added.size(); i++) g.Connect(g.FindNode(added[i])->Outputs[0].PinID, g.FindNode(id)->FindInput("Sound " + std::to_string(i + 1))->PinID);
			added.push_back(id);
		}
		m_Workspace->Editor().SelectAdded(added);
		return true;
	}

}
