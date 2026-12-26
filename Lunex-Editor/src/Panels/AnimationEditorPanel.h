#pragma once

/**
 * @file AnimationEditorPanel.h
 * @brief Blender's animation editors in one panel, on the clip the selected Animator plays:
 *
 *   Dope Sheet    the keys of every channel over time: select, move (G), scale (S), duplicate,
 *                 copy / paste, delete, interpolation (T), handles (V), key type (R), insert (I)
 *   Graph Editor  the F-curves themselves: keys and Bezier handles in value and time, normalize,
 *                 extrapolation, and the F-curve modifiers in the sidebar (N)
 *   NLA           tracks of clip strips blended over each other (Anim::NlaTrack on the Animator):
 *                 add, move, trim, repeat, scale, blend in / out, blend mode, mute / solo,
 *                 push the active clip down, tweak a strip's clip
 *
 * Clips are edited as actions (.luaction); an imported clip becomes one first, like Pose mode
 * does. Posing and keying bones happens in the viewport's Pose mode: its selected bones are the
 * channels shown (Only Selected), and the current frame is shared with it and the Timeline.
 */

#include "Core/Core.h"
#include "Scene/Scene.h"
#include "Scene/Entity.h"
#include "Scene/Components.h"
#include "Scene/Systems/AnimatorClips.h"
#include "Animation/Curves/FCurve.h"

#include <glm/glm.hpp>
#include <imgui.h>

#include <filesystem>
#include <set>
#include <string>
#include <vector>

namespace Lunex {

	class ActionAsset;
	namespace Anim { class Action; struct NlaStrip; }

	class AnimationEditorPanel {
	public:
		AnimationEditorPanel();
		~AnimationEditorPanel();

		void SetContext(const Ref<Scene>& scene);
		void SetSelectedEntity(Entity entity);

		void Open() { m_IsOpen = true; m_Focus = true; }
		void Toggle() { m_IsOpen = !m_IsOpen; m_Focus = m_IsOpen; }
		bool IsOpen() const { return m_IsOpen; }

		// A clip file (.luaction / .luanim) dropped or opened from the Content Browser: added to the
		// Animator of the selected entity and made its clip
		void OpenAsset(const std::filesystem::path& path);

		void OnUpdate(float dt);
		void OnImGuiRender();

		static void OpenFor(Entity entity);   // the Animator inspector's button

	private:
		enum class View { DopeSheet, Graph, Nla };

		// What is edited this frame
		struct Target {
			AnimatorComponent* Animator = nullptr;
			const Model* ModelPtr = nullptr;
			const Skeleton* Skel = nullptr;
			AnimatorClip Clip;
			Ref<ActionAsset> Action;
			std::filesystem::path File;     // of the action
			float Fps = 30.0f;
		};
		bool ResolveTarget(Target& t) const;

		// ---- Channels: groups (bones) of F-curves ----
		struct Channel {
			int Curve = -1;
			std::string Label;
			ImU32 Color = 0;
		};
		struct Group {
			std::string Name;            // bone name, or the curve group
			std::vector<Channel> Channels;
		};
		// A row of the channel list / dope sheet
		struct Row {
			enum Kind { Summary, GroupRow, ChannelRow } Type = Summary;
			int GroupIndex = -1;
			int Curve = -1;
			float Y = 0.0f;
		};
		void BuildChannels(const Anim::Action& action, const Skeleton* skeleton);
		void BuildRows();
		std::vector<int> RowCurves(const Row& row) const;   // the curves a row stands for
		bool CurveVisible(int curve) const;                // passes the filters (and the eye in the Graph Editor)

		// ---- Shared drawing / input ----
		void DrawToolbar(Target& t);
		void DrawChannelList(Target& t, const ImVec2& origin, const ImVec2& size);
		void DrawRuler(Target& t, const ImVec2& origin, float width);
		void DrawSidebar(Target& t);
		void HandleScrub(Target& t, const ImVec2& origin, float width);
		float FrameToX(float frame) const { return m_CanvasX + (frame - m_ViewStart) * m_PixelsPerFrame; }
		float XToFrame(float x) const { return m_ViewStart + (x - m_CanvasX) / m_PixelsPerFrame; }
		float CurrentFrame(const Target& t) const;
		void SetCurrentFrame(Target& t, float frame);
		void TogglePlay(Target& t);
		bool UseNewAction(Target& t, int index);
		void ZoomPan(bool graph);
		void ViewAll(Target& t);

		// ---- Dope Sheet ----
		void DrawDopeSheet(Target& t, const ImVec2& origin, const ImVec2& size);
		// ---- Graph Editor ----
		void DrawGraph(Target& t, const ImVec2& origin, const ImVec2& size);
		float ValueToY(float v) const { return m_CanvasY + m_CanvasH * 0.5f - (v - m_ValueCenter) * m_PixelsPerValue; }
		float YToValue(float y) const { return m_ValueCenter - (y - (m_CanvasY + m_CanvasH * 0.5f)) / m_PixelsPerValue; }
		void CurveNormalization(const Anim::FCurve& c, float& scale, float& offset) const;   // shown = v * scale + offset
		// ---- NLA ----
		void DrawNla(Target& t, const ImVec2& origin, const ImVec2& size);
		void DrawNlaChannels(Target& t, const ImVec2& origin, const ImVec2& size);
		void DrawNlaSidebar(Target& t);
		void AddStripMenu(Target& t);
		void PushDown(Target& t);

		// ---- Key operations (on the selected keys of the shown curves) ----
		bool AnySelected(const Target& t) const;
		void SelectAll(Target& t, int mode);               // 0 deselect, 1 select, 2 invert
		void DeleteSelected(Target& t);
		void DuplicateSelected(Target& t);
		void CopySelected(Target& t);
		void Paste(Target& t);
		void InsertKeys(Target& t);
		void SetInterpolation(Target& t, Anim::Interpolation interp);
		void SetEasing(Target& t, Anim::Easing ease);
		void SetHandleType(Target& t, Anim::HandleType type);
		void SetKeyType(Target& t, Anim::KeyType type);
		void SetExtrapolation(Target& t, Anim::Extrapolation extrap, bool cyclic);
		// The choices of a key property, as items of a menu or as a submenu
		enum class KeyChoice { Interpolation, Easing, Handle, Type };
		void KeyItems(Target& t, KeyChoice choice);
		void KeySubmenu(Target& t, KeyChoice choice, const char* label);
		void Commit(Target& t, bool recalc = true);        // after an edit: handles, version, save
		void KeyMenus(Target& t);                          // T / V / R / Shift+E popups

		// Grab / scale of keys (mouse drags and G / S)
		enum class KeyTransform { None, Move, Scale, MoveHandle };
		void BeginKeyTransform(Target& t, KeyTransform mode, bool modal);
		void UpdateKeyTransform(Target& t);
		void EndKeyTransform(Target& t, bool apply);

		// Selection sync with Pose mode
		void SelectBoneOfGroup(Target& t, int group, bool extend);
		std::set<std::string> PoseSelectedBones(const Target& t) const;

	private:
		bool m_IsOpen = false;
		bool m_DockChecked = false;
		bool m_Focus = false;   // bring the tab to the front when opened
		Ref<Scene> m_Scene;
		Entity m_Entity;
		View m_View = View::DopeSheet;
		bool m_ShowSidebar = true;
		bool m_OnlySelected = true;      // channels of the bones selected in Pose mode
		bool m_Normalize = false;
		bool m_ShowAllHandles = false;
		bool m_Snap = true;              // keys and strips on whole frames
		std::string m_Search;

		// Channels of the action shown
		const void* m_ChannelsFor = nullptr;
		size_t m_ChannelsCurveCount = 0;
		std::vector<Group> m_Groups;
		std::set<std::string> m_Collapsed;   // group names
		std::set<std::string> m_Hidden;      // "path|index" hidden in the Graph Editor
		std::vector<Row> m_Rows;
		int m_ActiveCurve = -1;
		int m_ActiveGroup = -1;
		float m_ChannelScroll = 0.0f;
		static constexpr float kRowHeight = 20.0f;
		static constexpr float kRulerHeight = 22.0f;
		static constexpr float kChannelWidth = 230.0f;

		// View
		float m_ViewStart = -2.0f;       // frame at the left edge
		float m_PixelsPerFrame = 8.0f;
		float m_ValueCenter = 0.0f;
		float m_PixelsPerValue = 60.0f;
		float m_CanvasX = 0.0f, m_CanvasY = 0.0f, m_CanvasW = 0.0f, m_CanvasH = 0.0f;
		bool m_ViewInitialized = false;

		// Interaction
		bool m_Scrubbing = false;
		bool m_BoxSelecting = false;
		bool m_BoxExtend = false;
		ImVec2 m_BoxStart{};
		KeyTransform m_Transform = KeyTransform::None;
		bool m_TransformModal = false;   // started by a key (G / S): ends with a click, Esc cancels
		ImVec2 m_TransformStartMouse{};
		glm::vec2 m_TransformPivot{ 0.0f };
		int m_AxisLock = 0;              // 0 free, 1 time only, 2 value only
		struct KeySnapshot { int Curve; std::vector<Anim::Keyframe> Keys; };
		std::vector<KeySnapshot> m_TransformStart;
		int m_DragHandleCurve = -1, m_DragHandleKey = -1, m_DragHandleSide = 0;   // side: 1 left, 2 right
		ImVec2 m_PanStart{};
		bool m_Panning = false;

		struct ClipboardKey { std::string Path; int Index; Anim::Keyframe Key; };
		std::vector<ClipboardKey> m_Clipboard;
		float m_ClipboardStart = 0.0f;

		// NLA interaction
		int m_ActiveTrack = -1;
		enum class StripDrag { None, Move, TrimLeft, TrimRight };
		StripDrag m_StripDrag = StripDrag::None;
		float m_StripDragStartFrame = 0.0f;
		struct StripSnapshot { int Track, Strip; float Start, ClipStart, ClipEnd; };
		std::vector<StripSnapshot> m_StripStart;
		int m_RenameTrack = -1;
		char m_RenameBuffer[64] = {};

		std::string m_Message;
		static AnimationEditorPanel* s_Instance;
	};

} // namespace Lunex
