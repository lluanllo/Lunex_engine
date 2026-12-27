#include "stpch.h"
#include "SequencerPanel.h"
#include "Editor/Layout/EditorLayouts.h"
#include "UI/Controls/EmptyState.h"

#include "Cinematics/SequenceScreen.h"
#include "Editor/Selection/EntitySelection.h"
#include "Editor/Undo/UndoDocuments.h"
#include "Log/Log.h"
#include "Panels/ContentBrowser/AssetFileTypes.h"
#include "Panels/ContentBrowser/ContentBrowserPayload.h"
#include "Project/Project.h"
#include "Scene/Camera/EditorCamera.h"
#include "Scene/Components.h"
#include "Scene/Systems/SequenceSystem.h"

#include "UI/UICore.h"
#include "UI/Icons/Icons.h"
#include "UI/Input/Shortcuts.h"
#include "UI/Input/ShortcutScopes.h"

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>

// The panel: its file, the preview on the scene, the toolbar and the keys

namespace Lunex {

	using Cinematics::Sequence;
	using UI::Icon;

	SequencerPanel::SequencerPanel(EntitySelection& selection) : m_Selection(selection) { s_Instance = this; }
	SequencerPanel::~SequencerPanel() { if (s_Instance == this) s_Instance = nullptr; }

	void SequencerPanel::Open(const std::filesystem::path& path, Entity watched) { if (s_Instance) s_Instance->OpenFile(path, watched); }

	std::filesystem::path SequencerPanel::CreateIn(const std::filesystem::path& folder, const std::string& name) {
		std::filesystem::path path = folder / (name + Cinematics::SequenceExtension);
		for (int i = 1; std::filesystem::exists(path); i++) path = folder / (name + "_" + std::to_string(i) + Cinematics::SequenceExtension);
		if (!Sequence::CreateNew(path)) { LNX_LOG_ERROR("Cannot create {0}", path.string()); return {}; }
		LNX_LOG_INFO("Sequence created: {0}", path.string());
		return path;
	}

	void SequencerPanel::OpenFile(const std::filesystem::path& path, Entity watched) {
		const auto sequence = Sequence::GetOrLoad(path);
		if (!sequence) { LNX_LOG_ERROR("Cannot open sequence {0}", path.string()); return; }
		if (sequence != m_Sequence) {
			if (m_Sequence && m_Dirty) Save();
			EndFrame();
			StopPreview();
			m_Player.reset();
			m_Sequence = sequence;
			m_Dirty = false;
			m_Sections.clear();
			m_Collapsed.clear();
			m_Expanded.clear();
			m_Active = 0;
			m_FrameAll = m_FitCurves = true;
		}
		m_Watched = watched ? static_cast<uint64_t>(watched.GetUUID()) : 0;
		m_Open = true;
		m_Focus = 3;
	}

	void SequencerPanel::Save() {
		if (!m_Sequence) return;
		if (m_Sequence->Save()) m_Dirty = false;
		else LNX_LOG_ERROR("Failed to save sequence {0}", m_Sequence->Path.string());
	}

	// ============================================================================
	// PREVIEW
	// ============================================================================

	SequencerPanel::Player* SequencerPanel::Now() {
		if (m_Editing) return m_Player.get();
		const auto scene = m_Scene.lock();
		if (!scene || !m_Sequence) return nullptr;
		Player* found = nullptr;
		for (const auto handle : scene->GetAllEntitiesWith<SequenceComponent>()) {
			Entity e{ handle, scene.get() };
			if (!e.GetComponent<SequenceComponent>().Runtime) continue;
			Player* player = SequenceSystem::Of(e);
			if (!player || player->Get() != m_Sequence) continue;
			if (static_cast<uint64_t>(e.GetUUID()) == m_Watched) return player;
			if (!found || player->IsPlaying()) found = player;
		}
		return found;
	}

	float SequencerPanel::Frame() { const Player* p = Now(); return p ? p->Frame() : 0.0f; }

	void SequencerPanel::Seek(float frame) {
		const auto scene = m_Scene.lock();
		Player* player = Now();
		if (!scene || !player) return;
		if (m_Editing) player->Pause();
		player->Seek(*scene, Snapped(frame));
	}

	void SequencerPanel::TogglePlay() {
		Player* player = Now();
		if (!player) return;
		if (player->IsPlaying()) player->Pause();
		else player->Play();
	}

	void SequencerPanel::ReleaseView(EditorCamera& view) {
		if (!m_SavedView) return;
		view.SetFromTransform(m_SavedView->Position, m_SavedView->Forward);
		view.SetFieldOfView(m_SavedView->FieldOfView);
		m_SavedView.reset();
	}

	void SequencerPanel::StopPreview() {
		if (m_View) ReleaseView(*m_View);
		if (!m_Player) return;
		if (m_Player->IsPlaying()) m_Player->Pause();
		if (const auto scene = m_Scene.lock()) m_Player->Release(*scene);
		if (m_Editing) Cinematics::Screen() = {};
	}

	void SequencerPanel::OnUpdate(const Ref<Scene>& scene, bool editing, float dt, EditorCamera& view) {
		m_View = &view;
		const bool same = m_Scene.lock() == scene && editing == m_Editing;
		const bool shown = editing && m_Open && m_Visible && m_Sequence && scene;
		if (!same || !shown) {
			StopPreview();   // (its values are not in the scene now: EndFrame)
			m_Scene = scene;
			m_Editing = editing;
		}
		if (!shown) return;
		if (!m_Player) m_Player = std::make_unique<Player>(m_Sequence, true);
		m_Player->Loop = m_Loop;
		if (m_Player->IsPlaying()) m_Player->Update(*scene, std::min(dt, 0.1f));
		else m_Player->Apply(*scene);

		const Cinematics::CameraCut cut = m_ThroughCameras ? m_Player->Cut(*scene) : Cinematics::CameraCut{};
		Cinematics::Screen() = m_ThroughCameras ? m_Player->Screen() : Cinematics::ScreenState{};
		if (!cut) { ReleaseView(view); return; }
		using Cinematics::CameraShot;
		CameraShot shot = CameraShot::Of(*scene, cut.Camera);
		if (cut.From && cut.Blend < 1.0f) shot = CameraShot::Mix(CameraShot::Of(*scene, cut.From), shot, cut.Blend);
		if (!m_SavedView) m_SavedView = SavedView{ view.GetPosition(), view.GetForwardDirection(), view.GetFieldOfView() };
		view.SetFromTransform(shot.Position, shot.Rotation * glm::vec3(0.0f, 0.0f, -1.0f));
		view.SetFieldOfView(glm::degrees(shot.FieldOfView));
	}

	void SequencerPanel::EndFrame() {
		const auto scene = m_Scene.lock();
		if (!m_Player || !scene || !m_Editing) return;
		for (const Player::Change& change : m_Player->TakeChanges(*scene)) {
			Track* track = m_Sequence->FindTrack(change.Track);
			if (!track) continue;
			const bool keyed = static_cast<size_t>(change.Channel) < track->Curves.size() && !track->Curves[static_cast<size_t>(change.Channel)].Keys.empty();
			if (m_AutoKey && !m_Player->IsPlaying()) SetValue(*track, change.Channel, change.Value);
			else if (keyed) m_Player->Hold(change.Track, change.Channel, change.Value);   // until the time moves, or it is keyed
			else m_Player->Keep(change.Track, change.Channel, change.Value);
		}
		m_Player->Restore(*scene);
	}

	// ============================================================================
	// PANEL
	// ============================================================================

	void SequencerPanel::CollectDocuments(OpenDocuments& out) {
		if (!m_Sequence) return;
		out.push_back({ m_Sequence->Path, m_Dirty, [this] { Save(); return !m_Dirty; }, [this] { return m_Sequence->ToText(); }, [this] {
			EndFrame();
			StopPreview();
			m_Player.reset();
			m_Sequence->Forget();
			m_Sequence = nullptr;
			m_Open = m_Dirty = false;
		} });
	}

	void SequencerPanel::OnImGuiRender() {
		m_Visible = false;
		if (!m_Open) return;
		if (m_Sequence) UndoDocuments::TrackSequence(m_Sequence, [this] { m_Dirty = true; });

		EditorLayouts::Place("###SequencerPanel");
		if (m_Focus > 0) { ImGui::SetNextWindowFocus(); m_Focus--; }
		ImGui::SetNextWindowSize(ImVec2(1200, 420), ImGuiCond_FirstUseEver);
		const std::string title = "Sequencer" + (m_Sequence ? " - " + m_Sequence->Path.stem().string() + (m_Dirty ? " *" : "") : std::string()) + "###SequencerPanel";
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(6, 4));
		const bool visible = ImGui::Begin(title.c_str(), &m_Open, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoCollapse);
		ImGui::PopStyleVar();
		if (!visible) { ImGui::End(); return; }
		m_Visible = true;
		if (!m_Sequence) { DrawWelcome(); ImGui::End(); return; }

		HandleKeys();
		// Tab is the curves: no field of the panel takes the keyboard with it
		ImGui::PushItemFlag(ImGuiItemFlags_NoTabStop, true);
		DrawToolbar();

		const ImVec2 origin = ImGui::GetCursorScreenPos(), avail = ImGui::GetContentRegionAvail();
		// (narrow: the time line keeps at least half)
		const float ruler = 22.0f, details = std::clamp(avail.x * 0.22f, 150.0f, m_DetailsWidth);
		const float list = std::clamp(m_ListWidth, 170.0f, std::max(avail.x * 0.32f, 170.0f));
		const float bottom = origin.y + std::max(avail.y, 60.0f), right = origin.x + avail.x - details - 6.0f;
		m_Canvas = { origin.x + list + 5.0f, origin.y + ruler, std::max(right, origin.x + list + 60.0f), bottom };
		if (m_FrameAll) { FrameAll(); m_FrameAll = false; }
		BuildRows();

		// Between the list and the time line
		ImGui::SetCursorScreenPos(ImVec2(origin.x + list, origin.y));
		ImGui::InvisibleButton("##width", ImVec2(5.0f, bottom - origin.y));
		if (ImGui::IsItemHovered() || ImGui::IsItemActive()) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
		if (ImGui::IsItemActive()) m_ListWidth = list + ImGui::GetIO().MouseDelta.x;

		DrawList({ origin.x, m_Canvas.Y0, origin.x + list, bottom });
		DrawRuler({ m_Canvas.X0, origin.y, m_Canvas.X1, m_Canvas.Y0 });
		if (m_Curves) DrawCurves(m_Canvas);
		else DrawCanvas(m_Canvas);

		// Playhead, over it all
		ImDrawList* dl = ImGui::GetWindowDrawList();
		const float x = ToX(Frame());
		if (x >= m_Canvas.X0 - 1.0f && x <= m_Canvas.X1) {
			const ImU32 color = ImGui::GetColorU32(UI::Colors::Primary().ToImVec4());
			dl->AddLine(ImVec2(x, origin.y + 14.0f), ImVec2(x, bottom), color, 1.5f);
			dl->AddTriangleFilled(ImVec2(x - 6, origin.y + 12.0f), ImVec2(x + 6, origin.y + 12.0f), ImVec2(x, origin.y + 21.0f), color);
		}

		// The totals, over the list
		ImGui::SetCursorScreenPos(ImVec2(origin.x, origin.y));
		ImGui::AlignTextToFramePadding();
		const size_t entities = m_Sequence->Bindings.size(), tracks = m_Sequence->Tracks.size();
		ImGui::TextDisabled("%d %s, %d %s", static_cast<int>(entities), entities == 1 ? "entity" : "entities", static_cast<int>(tracks), tracks == 1 ? "track" : "tracks");

		ImGui::SetCursorScreenPos(ImVec2(m_Canvas.X1 + 6.0f, origin.y));
		if (ImGui::BeginChild("##details", ImVec2(details, bottom - origin.y))) DrawDetails(details);
		ImGui::EndChild();
		ImGui::PopItemFlag();
		ImGui::End();
	}

	void SequencerPanel::DrawWelcome() {
		if (UI::EmptyState(UI::Icon::Timeline, "No sequence open", "A cinematic: cameras, animations, sounds, subtitles and any property of the scene, along a time line.\nOpen one from the Content Browser or start a new one", "New Sequence")) {
			const std::filesystem::path folder = Project::GetActive() ? Project::GetActiveAssetDirectory() / "Cinematics" : std::filesystem::path("Cinematics");
			const auto path = CreateIn(folder);
			if (!path.empty()) OpenFile(path, {});
		}
	}

	void SequencerPanel::DrawToolbar() {
		const float h = ImGui::GetFrameHeight();
		const auto button = [&](const char* id, Icon icon, const char* tip, bool selected = false, ImU32 color = IM_COL32(220, 220, 220, 255)) {
			UI::IconButtonProps props;
			props.Size = h;
			props.Selected = selected;
			props.Tooltip = tip;
			props.Color = color;
			const bool pressed = UI::IconButton(id, icon, props);
			ImGui::SameLine(0, 2);
			return pressed;
		};
		const auto gap = [] { ImGui::SameLine(0, 12); };

		if (ImGui::Button("+ Add")) ImGui::OpenPopup("##add");
		if (ImGui::IsItemHovered()) ImGui::SetTooltip("An entity, cameras, subtitles, sounds, a fade... (an entity can also be dropped on the list)");
		AddMenu();
		ImGui::SameLine(0, 4);
		if (ImGui::Button(m_Dirty ? "Save *" : "Save")) Save();
		gap();

		Player* player = Now();
		const bool playing = player && player->IsPlaying();
		if (button("start", Icon::JumpStart, "To the start")) Seek(0.0f);
		if (button("prev", Icon::PrevKey, "Previous key")) JumpToKey(-1);
		if (button("play", playing ? Icon::Pause : Icon::Play, "Play / pause (Space)", playing)) TogglePlay();
		if (button("next", Icon::NextKey, "Next key")) JumpToKey(1);
		if (button("end", Icon::JumpEnd, "To the end")) Seek(m_Sequence->Length);
		if (button("loop", Icon::Loop, "Again from the start at the end (here only: the game has it in the component)", m_Loop)) m_Loop = !m_Loop;
		gap();

		float frame = Frame();
		if (m_Seconds) {
			float seconds = frame / m_Sequence->FrameRate;
			ImGui::SetNextItemWidth(70.0f);
			if (ImGui::DragFloat("##time", &seconds, 0.01f, 0.0f, m_Sequence->Seconds(), "%.2f s")) Seek(seconds * m_Sequence->FrameRate);
		}
		else {
			int whole = static_cast<int>(std::round(frame));
			ImGui::SetNextItemWidth(70.0f);
			if (ImGui::DragInt("##time", &whole, 0.25f, 0, static_cast<int>(m_Sequence->Length))) Seek(static_cast<float>(whole));
		}
		ImGui::SameLine(0, 4);
		char total[48];
		if (m_Seconds) snprintf(total, sizeof(total), "/ %.2f s", m_Sequence->Seconds());
		else snprintf(total, sizeof(total), "/ %.0f", m_Sequence->Length);
		ImGui::TextDisabled("%s", total);
		if (ImGui::IsItemHovered()) ImGui::SetTooltip("Click: frames or seconds");
		if (ImGui::IsItemClicked()) m_Seconds = !m_Seconds;
		gap();

		if (button("auto", Icon::Record, "Auto Key: what you change on an entity is keyed at this frame, on the tracks it has", m_AutoKey, m_AutoKey ? IM_COL32(240, 80, 80, 255) : IM_COL32(220, 220, 220, 255))) m_AutoKey = !m_AutoKey;
		if (button("key", Icon::Plus, "Key the position and rotation of the selected entity at this frame")) KeyTransform(m_Selection.GetActive());
		if (button("through", Icon::EntityCamera, "See through the cameras of the sequence, with its fades and subtitles", m_ThroughCameras)) m_ThroughCameras = !m_ThroughCameras;
		if (button("snap", Icon::Magnet, "Whole frames", m_Snap)) m_Snap = !m_Snap;
		if (button("curves", Icon::AssetAnimation, "Curves of the selected track (Tab)", m_Curves)) { m_Curves = !m_Curves; m_FitCurves = true; }
		if (button("all", Icon::Frame, "Frame everything (Home)")) m_FrameAll = m_FitCurves = true;
		if (!m_Editing) {
			gap();
			ImGui::TextColored(UI::Colors::Success().ToImVec4(), player ? "Shown live from the game" : "The game is not playing it");
		}
		ImGui::NewLine();
	}

	void SequencerPanel::HandleKeys() {
		Shortcuts::ActivateIfFocused(ShortcutScope::Sequencer);
		using Shortcuts::Pressed;
		if (Pressed("Sequencer.Save")) Save();
		if (Pressed("Sequencer.TogglePlay")) TogglePlay();
		if (Pressed("Sequencer.PreviousFrame", true)) Seek(Frame() - 1.0f);
		if (Pressed("Sequencer.NextFrame", true)) Seek(Frame() + 1.0f);
		if (Pressed("Sequencer.PreviousKey", true)) JumpToKey(-1);
		if (Pressed("Sequencer.NextKey", true)) JumpToKey(1);
		if (Pressed("Sequencer.First")) Seek(0.0f);
		if (Pressed("Sequencer.Last")) Seek(m_Sequence->Length);
		if (Pressed("Sequencer.InsertKey")) {
			if (Track* track = m_Sequence->FindTrack(m_Active); track && track->Type == Cinematics::TrackType::Property) KeyTrack(*track);
			else KeyTransform(m_Selection.GetActive());
		}
		if (Pressed("Sequencer.Delete")) DeleteSelected();
		if (Pressed("Sequencer.Duplicate")) DuplicateSelected();
		if (Pressed("Sequencer.Copy")) CopySelected();
		if (Pressed("Sequencer.Paste")) Paste();
		if (Pressed("Sequencer.Split")) SplitSections();
		if (Pressed("Sequencer.SelectAll")) SelectAll(true);
		if (Pressed("Sequencer.DeselectAll")) SelectAll(false);
		if (Pressed("Sequencer.Curves")) { m_Curves = !m_Curves; m_FitCurves = true; }
		if (Pressed("Sequencer.FrameAll")) m_FrameAll = m_FitCurves = true;
	}

}
