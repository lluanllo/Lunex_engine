#pragma once

/**
 * @file SequencerPanel.h
 * @brief Editor of cinematics (.lusequence): the entities and their tracks on the left, their keys and
 * sections in time on the right, the details of what is selected beside them.
 *
 * While it is seen in Edit mode the scene shows the sequence at the playhead. Those values are put in the
 * scene only while it is drawn and the panels are built: EndFrame looks for what the user changed
 * (a key, with Auto Key) and puts the scene back, so undo, files and Play never see them.
 *
 * Parts: SequencerPanel (frame, preview, toolbar), SequencerTracks (the list), SequencerCanvas (keys and
 * sections), SequencerCurves, SequencerDetails, SequencerEdit (operations).
 */

#include "Cinematics/Sequence.h"
#include "Cinematics/SequencePlayer.h"
#include "Core/Core.h"
#include "Editor/Scene/OpenDocument.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"

#include <imgui.h>

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

namespace Lunex {

	class EditorCamera;
	class EntitySelection;

	class SequencerPanel {
	public:
		explicit SequencerPanel(EntitySelection& selection);
		~SequencerPanel();

		// `watched`: the entity that plays it, whose time is shown in Play
		static void Open(const std::filesystem::path& path, Entity watched = {});
		static std::filesystem::path CreateIn(const std::filesystem::path& folder, const std::string& name = "Cinematic");
		void Toggle() { m_Open = !m_Open; m_Focus = m_Open ? 2 : 0; }

		// Before the scene is drawn: the values of the sequence, and the view through its cameras
		void OnUpdate(const Ref<Scene>& scene, bool editing, float dt, EditorCamera& view);
		// After the panels, and before anyone reads the scene (save, Play, undo): its own values back
		void EndFrame();
		void OnImGuiRender();
		// Its document, when there is one
		void CollectDocuments(OpenDocuments& out);

	private:
		using Track = Cinematics::Track;
		using Section = Cinematics::Section;
		using Player = Cinematics::SequencePlayer;

		struct Row {
			enum class Kind { Binding, Track, Channel } What = Kind::Track;
			uint32_t Binding = 0, Track = 0;
			int Channel = -1;
			float Y = 0.0f, Height = 0.0f;   // from the top of the list
		};
		struct Rect { float X0, Y0, X1, Y1; bool Has(const ImVec2& p) const { return p.x >= X0 && p.x < X1 && p.y >= Y0 && p.y < Y1; } };
		enum class Drag { None, Move, Start, End, BlendIn, BlendOut, Box, Pan, Curve, HandleLeft, HandleRight };

		// ---- SequencerPanel.cpp
		void OpenFile(const std::filesystem::path& path, Entity watched);
		void Save();
		void Changed() { m_Dirty = true; }
		Player* Now();                              // what is shown: the preview, or the one of the game
		float Frame();
		void Seek(float frame);
		void TogglePlay();
		void ReleaseView(EditorCamera& view);
		void StopPreview();
		void DrawWelcome();
		void DrawToolbar();
		void HandleKeys();

		// ---- SequencerTracks.cpp
		void BuildRows();
		void DrawList(const Rect& area);
		void DrawBindingRow(const Row& row, float width);
		void DrawTrackRow(const Row& row, float width);
		void DrawValues(Track& track, int channel, float width);
		void AddMenu();                             // of the toolbar
		void AddTrackMenu(uint32_t binding, Entity entity);
		void AddSectionMenu(Track& track);
		std::string LabelOf(const Track& track) const;

		// ---- SequencerCanvas.cpp
		void DrawRuler(const Rect& area);
		void DrawCanvas(const Rect& area);
		void DrawSection(ImDrawList* dl, const Row& row, const Track& track, const Section& section, const Rect& r);
		void DragItems(const Rect& area);
		void CanvasMenu();
		void DrawWaveform(ImDrawList* dl, const Section& section, const Rect& r);
		float ToX(float frame) const { return m_Canvas.X0 + (frame - m_ViewStart) * m_Zoom; }
		float ToFrame(float x) const { return m_ViewStart + (x - m_Canvas.X0) / m_Zoom; }
		float Snapped(float frame) const { return m_Snap ? std::round(frame) : frame; }
		void FrameAll();
		void ZoomAt(float x, float factor);

		// ---- SequencerCurves.cpp
		void DrawCurves(const Rect& area);
		void FitCurves();
		float ToY(float value) const { return m_Canvas.Y0 + (m_ValueTop - value) * m_ValueZoom; }
		float ToValue(float y) const { return m_ValueTop - (y - m_Canvas.Y0) / m_ValueZoom; }

		// ---- SequencerDetails.cpp
		void DrawDetails(float width);
		void DrawSectionDetails(Track& track, Section& section);
		void DrawKeyDetails();

		// ---- SequencerEdit.cpp
		Entity EntityOf(uint32_t binding);
		bool CurrentValues(const Track& track, float out[4]);
		void KeyTrack(Track& track, int channel = -1);
		void SetValue(Track& track, int channel, float value);
		bool HasKeyAt(const Track& track, int channel, float frame) const;
		void RemoveKeysAt(Track& track, int channel, float frame);
		void KeyTransform(Entity entity);
		uint32_t Bind(Entity entity);
		Track& AddProperty(uint32_t binding, const std::string& property, const std::string& param = {});
		void AddCut(Entity camera);
		void NewCamera();
		Section& NewSection(Track& track, float length);
		void AddAnimation(Track& track, const std::string& clip);
		void AddSound(Track& track, const std::string& sound);
		void Drop(const std::filesystem::path& file, uint32_t binding, float frame);
		void ClearSelection();
		void SelectAll(bool select);
		bool AnySelected() const;
		void SelectKeys(Track& track, int channel, float frame, bool select);
		bool KeysSelected(const Track& track, int channel, float frame) const;
		void DeleteSelected();
		void DuplicateSelected();
		void CopySelected();
		void Paste();
		void SplitSections();
		void MoveSelected(const std::vector<Track>& from, float frames);
		void MergeKeys();                           // a key that was moved onto another one takes its place
		void ForSelectedKeys(const std::function<void(Anim::FCurve&, Anim::Keyframe&)>& apply);
		void JumpToKey(int direction);

		EntitySelection& m_Selection;
		Ref<Cinematics::Sequence> m_Sequence;
		std::weak_ptr<Scene> m_Scene;
		std::unique_ptr<Player> m_Player;           // preview
		EditorCamera* m_View = nullptr;
		struct SavedView { glm::vec3 Position, Forward; float FieldOfView; };
		std::optional<SavedView> m_SavedView;

		bool m_Open = false, m_Dirty = false, m_Editing = false, m_Visible = false;
		int m_Focus = 0;
		uint64_t m_Watched = 0;
		bool m_AutoKey = false, m_ThroughCameras = true, m_Snap = true, m_Loop = false, m_Curves = false, m_Seconds = false;

		// View
		std::vector<Row> m_Rows;
		std::set<uint32_t> m_Collapsed, m_Expanded; // bindings, tracks
		float m_ListWidth = 330.0f, m_DetailsWidth = 240.0f;
		Rect m_Canvas{};
		float m_ViewStart = -5.0f, m_Zoom = 5.0f;   // frame at the left, pixels per frame
		float m_ValueTop = 1.0f, m_ValueZoom = 50.0f;
		bool m_FrameAll = true, m_FitCurves = true;
		float m_ScrollY = 0.0f;

		// Selection: keys have their flag, sections are here
		std::set<uint32_t> m_Sections;
		uint32_t m_Active = 0;                      // track
		Drag m_Drag = Drag::None;
		std::vector<Track> m_DragFrom;
		ImVec2 m_DragStart{ 0, 0 };
		uint32_t m_DragSection = 0;
		int m_DragChannel = 0, m_DragKey = 0;
		bool m_DragMoved = false;
		float m_MenuFrame = 0.0f;
		uint32_t m_MenuTrack = 0;
		std::vector<Track> m_Clipboard;
		float m_ClipboardStart = 0.0f;
		std::unordered_map<std::string, std::vector<glm::vec2>> m_Waveforms;
		std::unordered_map<std::string, float> m_Durations;

		static inline SequencerPanel* s_Instance = nullptr;
	};

}
