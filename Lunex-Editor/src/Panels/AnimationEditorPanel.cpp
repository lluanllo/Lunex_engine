#include "stpch.h"
#include "UI/UICore.h"
#include "UI/Controls/EmptyState.h"
#include "UI/Controls/ValueSlider.h"
#include "AnimationEditorPanel.h"

#include "Panels/Animation/AnimEditorCommon.h"
#include "Editor/Pose/PoseSession.h"
#include "Editor/Undo/UndoHistory.h"
#include "Assets/Animation/ActionAsset.h"
#include "Animation/Curves/Action.h"
#include "Resources/Mesh/Model.h"
#include "Project/Project.h"
#include "UI/Input/Shortcuts.h"
#include "UI/Input/ShortcutScopes.h"
#include "UI/Controls/ContextMenu.h"
#include "UI/Controls/PickerMenu.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace Lunex {

	using namespace Anim;
	using namespace AnimEditor;
	namespace Menu = UI::ContextMenu;
	using UI::Icon;

	AnimationEditorPanel* AnimationEditorPanel::s_Instance = nullptr;

	// ============================================================================
	// LIFETIME / TARGET
	// ============================================================================

	AnimationEditorPanel::AnimationEditorPanel() { s_Instance = this; }
	AnimationEditorPanel::~AnimationEditorPanel() { if (s_Instance == this) s_Instance = nullptr; }

	void AnimationEditorPanel::OpenFor(Entity entity) {
		if (!s_Instance) return;
		s_Instance->SetSelectedEntity(entity);
		s_Instance->Open();
	}

	void AnimationEditorPanel::SetContext(const Ref<Scene>& scene) {
		if (scene == m_Scene) return;
		m_Scene = scene;
		m_Entity = {};
		m_ChannelsFor = nullptr;
	}

	void AnimationEditorPanel::SetSelectedEntity(Entity entity) {
		if (entity == m_Entity) return;
		m_Entity = entity;
		m_ChannelsFor = nullptr;
		m_ViewInitialized = false;
		m_ActiveCurve = m_ActiveGroup = m_ActiveTrack = -1;
		m_Transform = KeyTransform::None;
	}

	bool AnimationEditorPanel::ResolveTarget(Target& t) const {
		if (!m_Scene || !m_Scene->IsEntityValid(m_Entity)) return false;
		Entity e = m_Entity;
		if (!e.HasComponent<MeshComponent>() || !e.HasComponent<AnimatorComponent>()) return false;
		const auto& mesh = e.GetComponent<MeshComponent>();
		if (!mesh.MeshModel || !mesh.MeshModel->IsSkinned()) return false;
		t.Animator = &e.GetComponent<AnimatorComponent>();
		t.ModelPtr = mesh.MeshModel.get();
		t.Skel = mesh.MeshModel->GetSkeleton().get();
		const int count = AnimatorClips::Count(*t.ModelPtr, *t.Animator);
		if (count > 0) {
			t.Clip = AnimatorClips::Resolve(*t.ModelPtr, *t.Animator, std::clamp(t.Animator->ClipIndex, 0, count - 1));
			t.Action = t.Clip.Action;
			if (t.Action) {
				t.Fps = t.Action->FrameRate > 0.0f ? t.Action->FrameRate : 30.0f;
				const int modelClips = int(t.ModelPtr->GetAnimations().size());
				const int asset = t.Animator->ClipIndex - modelClips;
				if (asset >= 0 && asset < int(t.Animator->AnimationAssets.size()))
					t.File = Project::ResolveAssetPath(t.Animator->AnimationAssets[asset]);
			}
		}
		return true;
	}

	void AnimationEditorPanel::OpenAsset(const std::filesystem::path& path) {
		if (!m_Scene || !m_Scene->IsEntityValid(m_Entity)) { m_IsOpen = true; return; }
		Entity e = m_Entity;
		if (!e.HasComponent<AnimatorComponent>() || !e.HasComponent<MeshComponent>()) { m_IsOpen = true; return; }
		auto& animator = e.GetComponent<AnimatorComponent>();
		const auto& mesh = e.GetComponent<MeshComponent>();
		const std::string stored = AnimatorClips::StoredPath(path);
		auto it = std::find(animator.AnimationAssets.begin(), animator.AnimationAssets.end(), stored);
		if (it == animator.AnimationAssets.end()) { animator.AnimationAssets.push_back(stored); it = animator.AnimationAssets.end() - 1; }
		const int modelClips = mesh.MeshModel ? int(mesh.MeshModel->GetAnimations().size()) : 0;
		animator.ClipIndex = modelClips + int(it - animator.AnimationAssets.begin());
		animator.Time = 0.0f;
		m_ChannelsFor = nullptr;
		m_ViewInitialized = false;
		m_IsOpen = true;
	}

	void AnimationEditorPanel::OnUpdate(float) {}

	// ============================================================================
	// TIME
	// ============================================================================

	static bool PosingEntity(Entity e) { return PoseSession::Get().IsActive() && PoseSession::Get().GetEntity() == e; }

	float AnimationEditorPanel::CurrentFrame(const Target& t) const {
		const float seconds = PosingEntity(m_Entity) ? PoseSession::Get().GetTime() : t.Animator->Time;
		if (t.Action) return t.Action->FrameAt(seconds, t.Animator->Loop && m_View != View::Nla);
		return seconds * t.Fps;
	}

	void AnimationEditorPanel::SetCurrentFrame(Target& t, float frame) {
		float seconds = frame / t.Fps;
		if (t.Action && m_View != View::Nla) seconds = (frame - t.Action->Data.Range().x) / t.Fps;
		seconds = std::max(seconds, 0.0f);
		if (PosingEntity(m_Entity)) PoseSession::Get().SetTime(seconds);
		else t.Animator->Time = seconds;
	}

	// A clip made by Convert / New: it becomes what the Animator plays (and what gets keyed)
	bool AnimationEditorPanel::UseNewAction(Target& t, int index) {
		if (index < 0) return false;
		t.Animator->ClipIndex = index;
		t.Animator->Time = 0.0f;
		m_ViewInitialized = false;
		m_Message.clear();
		return true;
	}

	void AnimationEditorPanel::TogglePlay(Target& t) {
		if (PosingEntity(m_Entity)) PoseSession::Get().SetPlaying(!PoseSession::Get().IsPlaying());
		else if (t.Animator->EditorPlaying || t.Animator->PreviewInEditor) { t.Animator->EditorPlaying = false; t.Animator->PreviewInEditor = false; }
		else t.Animator->EditorPlaying = true;
	}

	// ============================================================================
	// CHANNELS
	// ============================================================================

	void AnimationEditorPanel::BuildChannels(const Action& action, const Skeleton* skeleton) {
		m_Groups.clear();
		std::unordered_map<std::string, int> byName;
		for (int i = 0; i < int(action.Curves.size()); i++) {
			const FCurve& c = action.Curves[i];
			const PropertyPath path = PropertyPath::Parse(c.DataPath);
			std::string group = path.IsBone() ? path.BoneName : (c.Group.empty() ? std::string("Object") : c.Group);
			auto it = byName.find(group);
			if (it == byName.end()) { it = byName.emplace(group, int(m_Groups.size())).first; m_Groups.push_back({ group, {} }); }
			Channel ch;
			ch.Curve = i;
			ch.Label = ChannelLabel(path, c.ArrayIndex);
			ch.Color = ChannelColor(path, c.ArrayIndex);
			m_Groups[it->second].Channels.push_back(ch);
		}
		// Skeleton order (parents before children), like Blender's bone order
		if (skeleton) {
			auto order = [&](const Group& g) {
				auto n = skeleton->NodeIndexByName.find(g.Name);
				return n == skeleton->NodeIndexByName.end() ? 1 << 30 : n->second;
			};
			std::stable_sort(m_Groups.begin(), m_Groups.end(), [&](const Group& a, const Group& b) { return order(a) < order(b); });
		}
	}

	std::set<std::string> AnimationEditorPanel::PoseSelectedBones(const Target&) const {
		std::set<std::string> names;
		if (!PosingEntity(m_Entity)) return names;
		for (int node : PoseSession::Get().GetSelected()) names.insert(PoseSession::Get().BoneName(node));
		return names;
	}

	bool AnimationEditorPanel::CurveVisible(int curve) const {
		// Groups are built from the curves, so a curve belongs to the group that lists it
		for (const Group& g : m_Groups)
			for (const Channel& ch : g.Channels)
				if (ch.Curve == curve) {
					if (m_View == View::Graph && m_Hidden.count(g.Name + "|" + ch.Label)) return false;
					return true;
				}
		return false;
	}

	void AnimationEditorPanel::BuildRows() {
		m_Rows.clear();
		Target t;
		if (!ResolveTarget(t) || !t.Action) return;
		const std::set<std::string> selected = PoseSelectedBones(t);
		const bool filterBones = m_OnlySelected && !selected.empty();
		std::string search = m_Search;
		std::transform(search.begin(), search.end(), search.begin(), [](unsigned char c) { return char(std::tolower(c)); });

		float y = 0.0f;
		m_Rows.push_back({ Row::Summary, -1, -1, y });
		y += kRowHeight;
		for (int g = 0; g < int(m_Groups.size()); g++) {
			const Group& group = m_Groups[g];
			const bool isBone = t.Skel && t.Skel->NodeIndexByName.count(group.Name);
			if (filterBones && isBone && !selected.count(group.Name)) continue;
			if (!search.empty()) {
				std::string name = group.Name;
				std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return char(std::tolower(c)); });
				if (name.find(search) == std::string::npos) continue;
			}
			m_Rows.push_back({ Row::GroupRow, g, -1, y });
			y += kRowHeight;
			if (m_Collapsed.count(group.Name)) continue;
			for (const Channel& ch : group.Channels) {
				m_Rows.push_back({ Row::ChannelRow, g, ch.Curve, y });
				y += kRowHeight;
			}
		}
	}

	std::vector<int> AnimationEditorPanel::RowCurves(const Row& row) const {
		std::vector<int> curves;
		if (row.Type == Row::ChannelRow) { curves.push_back(row.Curve); return curves; }
		for (const Row& r : m_Rows) {
			if (r.Type == Row::Summary) continue;
			if (row.Type == Row::GroupRow && r.GroupIndex != row.GroupIndex) continue;
			if (r.Type == Row::GroupRow) {
				// Collapsed groups have no channel rows: their curves count through the group
				if (m_Collapsed.count(m_Groups[r.GroupIndex].Name))
					for (const Channel& ch : m_Groups[r.GroupIndex].Channels) curves.push_back(ch.Curve);
				continue;
			}
			curves.push_back(r.Curve);
		}
		std::sort(curves.begin(), curves.end());
		curves.erase(std::unique(curves.begin(), curves.end()), curves.end());
		return curves;
	}

	void AnimationEditorPanel::SelectBoneOfGroup(Target& t, int group, bool extend) {
		if (!PosingEntity(m_Entity) || !t.Skel || group < 0 || group >= int(m_Groups.size())) return;
		auto n = t.Skel->NodeIndexByName.find(m_Groups[group].Name);
		if (n != t.Skel->NodeIndexByName.end()) PoseSession::Get().Select(n->second, extend, extend);
	}

	// ============================================================================
	// WINDOW
	// ============================================================================

	void AnimationEditorPanel::OnImGuiRender() {
		if (!m_IsOpen) return;
		ImGui::SetNextWindowSize(ImVec2(1100, 420), ImGuiCond_FirstUseEver);
		// The first time it ever opens: a tab of the bottom area, as Blender's Dope Sheet
		// (afterwards imgui.ini keeps wherever it was put)
		if (!m_DockChecked) {
			m_DockChecked = true;
			if (!ImGui::FindWindowSettingsByID(ImHashStr("Animation Editor")))
				if (ImGuiWindow* browser = ImGui::FindWindowByName("Content Browser"); browser && browser->DockId != 0)
					ImGui::SetNextWindowDockID(browser->DockId, ImGuiCond_Always);
		}
		if (m_Focus) { ImGui::SetNextWindowFocus(); m_Focus = false; }
		if (!ImGui::Begin("Animation Editor", &m_IsOpen)) { ImGui::End(); return; }

		Target t;
		if (!ResolveTarget(t)) {
			UI::EmptyState(UI::Icon::AssetAnimation, "No animation to edit", "Select a rigged model with an Animator.\nPose its bones in the Pose mode of the viewport; its keys, curves and NLA strips are edited here");
			ImGui::End();
			return;
		}

		// The action is watched for undo while it is shown (and saved after undo / redo)
		if (t.Action && !t.File.empty()) {
			std::weak_ptr<ActionAsset> weak = t.Action;
			const std::filesystem::path file = t.File;
			UndoHistory::Get().TrackDocument<ActionAsset>(t.Action, "Action: " + t.Action->Data.Name,
				[](const ActionAsset& a) { return a.ToText(); },
				[](ActionAsset& a, const std::string& state) { a.FromText(state); a.MarkEdited(); },
				[weak, file] { if (auto a = weak.lock()) a->SaveToFile(file); });
		}

		// Channels follow the action's curves
		if (t.Action && (m_ChannelsFor != t.Action.get() || m_ChannelsCurveCount != t.Action->Data.Curves.size())) {
			BuildChannels(t.Action->Data, t.Skel);
			m_ChannelsFor = t.Action.get();
			m_ChannelsCurveCount = t.Action->Data.Curves.size();
			if (m_ActiveCurve >= int(m_ChannelsCurveCount)) m_ActiveCurve = -1;
		}
		if (!t.Action) { m_Groups.clear(); m_ChannelsFor = nullptr; }
		BuildRows();

		DrawToolbar(t);

		Shortcuts::ActivateIfFocused(ShortcutScope::AnimationEditor);
		const bool focused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);

		const ImVec2 avail = ImGui::GetContentRegionAvail();
		// The sidebar (N) leaves the keys at least ~420 px when the area is narrow
		const bool showSidebar = m_ShowSidebar && avail.x > kChannelWidth + 420.0f + 200.0f;
		const float sidebar = showSidebar ? std::clamp(avail.x - kChannelWidth - 420.0f, 200.0f, 290.0f) : 0.0f;
		ImGui::BeginChild("##AnimEditorMain", ImVec2(avail.x - sidebar - (sidebar > 0 ? 6.0f : 0.0f), avail.y), ImGuiChildFlags_None,
			ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
		{
			const ImVec2 origin = ImGui::GetCursorScreenPos();
			const ImVec2 size = ImGui::GetContentRegionAvail();
			if (m_View == View::Nla) DrawNla(t, origin, size);
			else if (!t.Action) {
				ImGui::Dummy(ImVec2(1, 8));
				if (t.Clip) {
					ImGui::TextWrapped("\"%s\" is an imported clip. Its keys are edited as an action (.luaction) made from it; the file it came from is not changed.", t.Clip.Name.c_str());
					if (ImGui::Button("Convert to Action")) {
						Ref<ActionAsset> action; std::filesystem::path file;
						Entity e = m_Entity;
						const std::string stem = e.HasComponent<TagComponent>() ? e.GetComponent<TagComponent>().Tag : std::string("Clip");
						if (!UseNewAction(t, AnimatorClips::EditableAction(*t.ModelPtr, *t.Animator, t.Animator->ClipIndex, stem, action, file)))
							m_Message = "Could not convert the clip";
					}
				}
				else {
					ImGui::TextDisabled("The Animator has no clip.");
					if (ImGui::Button("New Action")) {
						Ref<ActionAsset> action; std::filesystem::path file;
						Entity e = m_Entity;
						const std::string stem = e.HasComponent<TagComponent>() ? e.GetComponent<TagComponent>().Tag : std::string("Clip");
						if (!UseNewAction(t, AnimatorClips::EditableAction(*t.ModelPtr, *t.Animator, -1, stem, action, file)))
							m_Message = "Could not create the action";
					}
				}
			}
			else if (m_View == View::DopeSheet) DrawDopeSheet(t, origin, size);
			else DrawGraph(t, origin, size);
		}
		ImGui::EndChild();
		if (showSidebar) {
			ImGui::SameLine(0.0f, 6.0f);
			ImGui::BeginChild("##AnimEditorSidebar", ImVec2(sidebar, avail.y), ImGuiChildFlags_Borders);
			if (m_View == View::Nla) DrawNlaSidebar(t);
			else DrawSidebar(t);
			ImGui::EndChild();
		}

		// Keys while the panel has the focus (Input Settings > Animation Editor)
		if (focused && m_Transform == KeyTransform::None && m_StripDrag == StripDrag::None) {
			if (Shortcuts::Pressed("AnimationEditor.TogglePlay")) TogglePlay(t);
			if (Shortcuts::Pressed("AnimationEditor.Sidebar")) m_ShowSidebar = !m_ShowSidebar;
			if (Shortcuts::Pressed("AnimationEditor.FrameAll")) ViewAll(t);
			if (Shortcuts::Pressed("AnimationEditor.PreviousFrame", true)) SetCurrentFrame(t, std::round(CurrentFrame(t)) - 1.0f);
			if (Shortcuts::Pressed("AnimationEditor.NextFrame", true)) SetCurrentFrame(t, std::round(CurrentFrame(t)) + 1.0f);
			if (m_View != View::Nla && t.Action) {
				if (Shortcuts::Pressed("AnimationEditor.SelectAll")) SelectAll(t, 1);
				if (Shortcuts::Pressed("AnimationEditor.DeselectAll")) SelectAll(t, 0);
				if (Shortcuts::Pressed("AnimationEditor.InvertSelection")) SelectAll(t, 2);
				if (Shortcuts::Pressed("AnimationEditor.DeleteKey")) DeleteSelected(t);
				if (Shortcuts::Pressed("AnimationEditor.InsertKey")) InsertKeys(t);
				if (Shortcuts::Pressed("AnimationEditor.Copy")) CopySelected(t);
				if (Shortcuts::Pressed("AnimationEditor.Paste")) Paste(t);
				if (Shortcuts::Pressed("AnimationEditor.Duplicate")) DuplicateSelected(t);
				if (Shortcuts::Pressed("AnimationEditor.Grab") && AnySelected(t)) BeginKeyTransform(t, KeyTransform::Move, true);
				if (Shortcuts::Pressed("AnimationEditor.Scale") && AnySelected(t)) BeginKeyTransform(t, KeyTransform::Scale, true);
				if (Shortcuts::Pressed("AnimationEditor.Interpolation")) ImGui::OpenPopup("##KeyInterp");
				if (Shortcuts::Pressed("AnimationEditor.Easing")) ImGui::OpenPopup("##KeyEase");
				if (Shortcuts::Pressed("AnimationEditor.HandleType")) ImGui::OpenPopup("##KeyHandles");
				if (Shortcuts::Pressed("AnimationEditor.KeyType")) ImGui::OpenPopup("##KeyType");
				if (Shortcuts::Pressed("AnimationEditor.Extrapolation")) ImGui::OpenPopup("##KeyExtrap");
			}
		}
		if (m_View != View::Nla && t.Action) KeyMenus(t);
		if (m_Transform != KeyTransform::None) UpdateKeyTransform(t);

		ImGui::End();
	}

	// ============================================================================
	// TOOLBAR
	// ============================================================================

	void AnimationEditorPanel::DrawToolbar(Target& t) {
		auto tab = [&](const char* label, View view) {
			const bool active = m_View == view;
			if (active) ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
			if (ImGui::Button(label)) { m_View = view; m_ViewInitialized = false; }
			if (active) ImGui::PopStyleColor();
			ImGui::SameLine();
		};
		tab("Dope Sheet", View::DopeSheet);
		tab("Graph Editor", View::Graph);
		tab("NLA", View::Nla);
		ImGui::TextDisabled("|"); ImGui::SameLine();

		// The clip the Animator plays (the active action)
		ImGui::SetNextItemWidth(200.0f);
		const int count = AnimatorClips::Count(*t.ModelPtr, *t.Animator);
		const std::string current = t.Clip ? t.Clip.Name : std::string("(no clip)");
		if (ImGui::BeginCombo("##Clip", current.c_str())) {
			for (int i = 0; i < count; i++) {
				const AnimatorClip clip = AnimatorClips::Resolve(*t.ModelPtr, *t.Animator, i);
				std::string label = clip.Name + (clip.Action ? "" : "  (imported)");
				if (ImGui::Selectable(label.c_str(), i == t.Animator->ClipIndex)) {
					t.Animator->ClipIndex = i;
					t.Animator->Time = 0.0f;
					m_ViewInitialized = false;
				}
			}
			ImGui::EndCombo();
		}
		ImGui::SameLine();
		if (ImGui::Button("+")) {
			Ref<ActionAsset> action; std::filesystem::path file;
			Entity e = m_Entity;
			const std::string stem = e.HasComponent<TagComponent>() ? e.GetComponent<TagComponent>().Tag : std::string("Clip");
			if (!UseNewAction(t, AnimatorClips::EditableAction(*t.ModelPtr, *t.Animator, -1, stem, action, file)))
				m_Message = "Could not create the action";
		}
		if (ImGui::IsItemHovered()) ImGui::SetTooltip("New empty action");
		ImGui::SameLine();
		ImGui::TextDisabled("|"); ImGui::SameLine();

		// Transport
		if (ImGui::Button("|<")) SetCurrentFrame(t, t.Action ? t.Action->Data.Range().x : 0.0f);
		ImGui::SameLine();
		const bool playing = PosingEntity(m_Entity) ? PoseSession::Get().IsPlaying() : (t.Animator->EditorPlaying || t.Animator->PreviewInEditor);
		if (ImGui::Button(playing ? "Pause" : "Play")) TogglePlay(t);
		ImGui::SameLine();
		if (ImGui::Button(">|")) SetCurrentFrame(t, t.Action ? t.Action->Data.Range().y : t.Clip.Duration * t.Fps);
		ImGui::SameLine();
		float frame = CurrentFrame(t);
		ImGui::SetNextItemWidth(70.0f);
		if (ImGui::DragFloat("##Frame", &frame, 0.25f, -10000.0f, 100000.0f, "%.0f")) SetCurrentFrame(t, std::round(frame));
		// The next item on this line when it fits (and the sidebar button at the end), else on a new one
		auto next = [](float width) {
			ImGui::SameLine();
			if (ImGui::GetContentRegionAvail().x < width + 40.0f) ImGui::NewLine();
		};

		if (m_View != View::Nla) {
			next(120.0f);
			UI::Checkbox("Only Selected", &m_OnlySelected);
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("Only the channels of the bones selected in Pose mode");
			if (m_View == View::Graph) { next(100.0f); UI::Checkbox("Normalize", &m_Normalize); }
			next(70.0f);
			UI::Checkbox("Snap", &m_Snap);
			next(130.0f);
			ImGui::SetNextItemWidth(130.0f);
			char buf[64]; std::snprintf(buf, sizeof(buf), "%s", m_Search.c_str());
			if (ImGui::InputTextWithHint("##Search", "Search channels", buf, sizeof(buf))) m_Search = buf;
			next(40.0f);
			if (t.Action && ImGui::Button("Key")) ImGui::OpenPopup("##KeyMenu");
			if (Menu::Begin("##KeyMenu")) {
				if (Menu::Item("Insert Keyframes", Icon::Plus, Shortcuts::Label("AnimationEditor.InsertKey").c_str())) InsertKeys(t);
				if (Menu::Item("Duplicate", Icon::Duplicate, Shortcuts::Label("AnimationEditor.Duplicate").c_str())) DuplicateSelected(t);
				ImGui::Separator();
				if (Menu::Item("Copy", Icon::File, Shortcuts::Label("AnimationEditor.Copy").c_str())) CopySelected(t);
				if (Menu::Item("Paste", Icon::Paste, Shortcuts::Label("AnimationEditor.Paste").c_str(), !m_Clipboard.empty())) Paste(t);
				ImGui::Separator();
				KeySubmenu(t, KeyChoice::Interpolation, "Interpolation");
				KeySubmenu(t, KeyChoice::Easing, "Easing");
				KeySubmenu(t, KeyChoice::Handle, "Handle Type");
				KeySubmenu(t, KeyChoice::Type, "Keyframe Type");
				if (Menu::BeginSubmenu("Extrapolation", Icon::Loop)) {
					if (Menu::Item("Constant", Icon::JumpEnd)) SetExtrapolation(t, Extrapolation::Constant, false);
					if (Menu::Item("Linear", Icon::Forward)) SetExtrapolation(t, Extrapolation::Linear, false);
					if (Menu::Item("Make Cyclic", Icon::Loop)) SetExtrapolation(t, Extrapolation::Constant, true);
					Menu::EndSubmenu();
				}
				ImGui::Separator();
				if (Menu::DangerItem("Delete Keyframes", Icon::Trash, Shortcuts::Label("AnimationEditor.DeleteKey").c_str())) DeleteSelected(t);
				Menu::End();
			}
		}
		else {
			next(70.0f);
			UI::Checkbox("Snap", &m_Snap);
		}
		ImGui::SameLine(ImGui::GetWindowContentRegionMax().x - 30.0f);
		if (ImGui::Button(m_ShowSidebar ? ">" : "<")) m_ShowSidebar = !m_ShowSidebar;
		if (ImGui::IsItemHovered()) ImGui::SetTooltip("Sidebar (%s)", Shortcuts::Label("AnimationEditor.Sidebar").c_str());
		if (!m_Message.empty()) { ImGui::TextColored(UI::Colors::Warning().ToImVec4(), "%s", m_Message.c_str()); }
	}

	// ============================================================================
	// CHANNEL LIST, RULER, SCRUBBING, VIEW
	// ============================================================================

	void AnimationEditorPanel::DrawChannelList(Target& t, const ImVec2& origin, const ImVec2& size) {
		ImDrawList* dl = ImGui::GetWindowDrawList();
		const ImVec2 end(origin.x + kChannelWidth, origin.y + size.y);
		dl->AddRectFilled(origin, end, IM_COL32(32, 32, 34, 255));
		dl->PushClipRect(ImVec2(origin.x, origin.y + kRulerHeight), end, true);
		const std::set<std::string> selectedBones = PoseSelectedBones(t);
		const ImVec2 mouse = ImGui::GetIO().MousePos;
		const bool hovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) && mouse.x >= origin.x && mouse.x < end.x && mouse.y >= origin.y + kRulerHeight && mouse.y < end.y;
		if (hovered && ImGui::GetIO().MouseWheel != 0.0f && !ImGui::GetIO().KeyCtrl)
			m_ChannelScroll = std::max(0.0f, m_ChannelScroll - ImGui::GetIO().MouseWheel * kRowHeight * 3.0f);
		const float maxScroll = std::max(0.0f, (m_Rows.empty() ? 0.0f : m_Rows.back().Y + kRowHeight) - (size.y - kRulerHeight));
		m_ChannelScroll = std::min(m_ChannelScroll, maxScroll);

		for (const Row& row : m_Rows) {
			const float y = origin.y + kRulerHeight + row.Y - m_ChannelScroll;
			if (y + kRowHeight < origin.y + kRulerHeight || y > end.y) continue;
			const ImVec2 a(origin.x, y), b(end.x, y + kRowHeight);
			const bool rowHovered = hovered && mouse.y >= a.y && mouse.y < b.y;
			ImU32 bg = IM_COL32(40, 40, 43, 255);
			std::string text;
			float indent = 6.0f;
			ImU32 color = IM_COL32(220, 220, 220, 255);
			if (row.Type == Row::Summary) { bg = IM_COL32(52, 58, 72, 255); text = t.Action ? ("Summary  (" + t.Action->Data.Name + ")") : "Summary"; }
			else if (row.Type == Row::GroupRow) {
				const Group& g = m_Groups[row.GroupIndex];
				const bool sel = selectedBones.count(g.Name) || row.GroupIndex == m_ActiveGroup;
				bg = sel ? IM_COL32(70, 64, 44, 255) : IM_COL32(46, 50, 58, 255);
				text = PrettyGroupName(g.Name);
				indent = 18.0f;
			}
			else {
				const FCurve& c = t.Action->Data.Curves[row.Curve];
				const Group& g = m_Groups[row.GroupIndex];
				const Channel* ch = nullptr;
				for (const Channel& x : g.Channels) if (x.Curve == row.Curve) ch = &x;
				indent = 22.0f;
				text = ch ? ch->Label : c.DataPath;
				if (row.Curve == m_ActiveCurve) bg = IM_COL32(64, 70, 90, 255);
				if (c.Muted) color = IM_COL32(130, 130, 130, 255);
				// Eye (Graph Editor visibility) and mute toggles on the right (drawn below)
				const std::string key = g.Name + "|" + (ch ? ch->Label : c.DataPath);
				const ImVec2 eye(b.x - 38, a.y + 3), mute(b.x - 18, a.y + 3);
				const bool hidden = m_Hidden.count(key) != 0;
				if (rowHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
					if (mouse.x >= eye.x - 2 && mouse.x < eye.x + 14) { if (hidden) m_Hidden.erase(key); else m_Hidden.insert(key); continue; }
					if (mouse.x >= mute.x - 2 && mouse.x < mute.x + 14) { t.Action->Data.Curves[row.Curve].Muted = !c.Muted; Commit(t, false); continue; }
				}
			}
			dl->AddRectFilled(a, b, bg);
			dl->AddLine(ImVec2(a.x, b.y - 1), ImVec2(b.x, b.y - 1), IM_COL32(28, 28, 30, 255));
			if (row.Type == Row::ChannelRow) {
				const Group& g = m_Groups[row.GroupIndex];
				for (const Channel& x : g.Channels) if (x.Curve == row.Curve) dl->AddRectFilled(ImVec2(a.x + 10, a.y + 6), ImVec2(a.x + 16, a.y + 14), x.Color);
				const FCurve& c = t.Action->Data.Curves[row.Curve];
				const std::string key = g.Name + "|" + text;
				const bool hidden = m_Hidden.count(key) != 0;
				DrawEye(dl, ImVec2(b.x - 31, a.y + kRowHeight * 0.5f), !hidden);
				DrawMuteBox(dl, ImVec2(b.x - 11, a.y + kRowHeight * 0.5f), !c.Muted);
			}
			else if (row.Type == Row::GroupRow)
				DrawDisclosure(dl, ImVec2(a.x + 9, a.y + kRowHeight * 0.5f), !m_Collapsed.count(m_Groups[row.GroupIndex].Name), IM_COL32(200, 200, 200, 255));
			dl->AddText(ImVec2(a.x + indent, a.y + 3), color, text.c_str());

			if (rowHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && mouse.x < end.x - 42) {
				const bool extend = ImGui::GetIO().KeyShift || ImGui::GetIO().KeyCtrl;
				if (row.Type == Row::GroupRow) {
					// The arrow folds the group; the name selects its bone in Pose mode
					if (mouse.x < a.x + 18) {
						const std::string& name = m_Groups[row.GroupIndex].Name;
						if (m_Collapsed.count(name)) m_Collapsed.erase(name); else m_Collapsed.insert(name);
					}
					else { m_ActiveGroup = row.GroupIndex; SelectBoneOfGroup(t, row.GroupIndex, extend); }
				}
				else if (row.Type == Row::ChannelRow) { m_ActiveCurve = row.Curve; m_ActiveGroup = row.GroupIndex; }
			}
			if (rowHovered && row.Type == Row::GroupRow && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
				// Double click: the group's keys
				for (int c : RowCurves(row)) for (Anim::Keyframe& k : t.Action->Data.Curves[c].Keys) k.Select = KeySelect::All;
			}
		}
		dl->PopClipRect();
		dl->AddLine(ImVec2(end.x - 1, origin.y), ImVec2(end.x - 1, end.y), IM_COL32(20, 20, 20, 255));
	}

	void AnimationEditorPanel::DrawRuler(Target& t, const ImVec2& origin, float width) {
		ImDrawList* dl = ImGui::GetWindowDrawList();
		const ImVec2 a(origin.x, origin.y), b(origin.x + width, origin.y + kRulerHeight);
		dl->AddRectFilled(a, b, IM_COL32(36, 36, 38, 255));
		// A label every N frames, N chosen so labels are ~60 px apart
		const float steps[] = { 1, 2, 5, 10, 20, 50, 100, 200, 500, 1000 };
		float step = 1000.0f;
		for (float s : steps) if (s * m_PixelsPerFrame >= 50.0f) { step = s; break; }
		const float first = std::floor(m_ViewStart / step) * step;
		dl->PushClipRect(a, b, true);
		for (float f = first; FrameToX(f) < b.x; f += step) {
			const float x = FrameToX(f);
			dl->AddLine(ImVec2(x, b.y - 6), ImVec2(x, b.y), IM_COL32(140, 140, 140, 255));
			char label[16]; std::snprintf(label, sizeof(label), "%.0f", f);
			dl->AddText(ImVec2(x + 3, a.y + 3), IM_COL32(170, 170, 170, 255), label);
		}
		// Current frame
		const float cf = CurrentFrame(t);
		const float x = FrameToX(cf);
		char label[16]; std::snprintf(label, sizeof(label), "%.0f", std::round(cf));
		const ImVec2 ts = ImGui::CalcTextSize(label);
		dl->AddRectFilled(ImVec2(x - ts.x * 0.5f - 4, a.y + 1), ImVec2(x + ts.x * 0.5f + 4, b.y - 1), IM_COL32(70, 120, 220, 255), 3.0f);
		dl->AddText(ImVec2(x - ts.x * 0.5f, a.y + 3), IM_COL32(255, 255, 255, 255), label);
		dl->PopClipRect();
	}

	void AnimationEditorPanel::HandleScrub(Target& t, const ImVec2& origin, float width) {
		const ImVec2 mouse = ImGui::GetIO().MousePos;
		const bool overRuler = ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) && mouse.x >= origin.x && mouse.x < origin.x + width && mouse.y >= origin.y && mouse.y < origin.y + kRulerHeight;
		if (overRuler && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) m_Scrubbing = true;
		if (m_Scrubbing) {
			if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) m_Scrubbing = false;
			else SetCurrentFrame(t, std::round(XToFrame(mouse.x)));
		}
	}

	void AnimationEditorPanel::ZoomPan(bool graph) {
		ImGuiIO& io = ImGui::GetIO();
		const ImVec2 mouse = io.MousePos;
		const bool inside = ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) && mouse.x >= m_CanvasX && mouse.x < m_CanvasX + m_CanvasW && mouse.y >= m_CanvasY - kRulerHeight && mouse.y < m_CanvasY + m_CanvasH;
		if (inside && io.MouseWheel != 0.0f) {
			const float factor = std::pow(1.15f, io.MouseWheel);
			if (graph && io.KeyCtrl) {
				const float v = YToValue(mouse.y);
				m_PixelsPerValue = std::clamp(m_PixelsPerValue * factor, 1e-3f, 1e6f);
				m_ValueCenter = v + (mouse.y - (m_CanvasY + m_CanvasH * 0.5f)) / m_PixelsPerValue;
			}
			else if (!graph && io.KeyCtrl) { /* channel list scrolls */ }
			else {
				const float f = XToFrame(mouse.x);
				m_PixelsPerFrame = std::clamp(m_PixelsPerFrame * factor, 0.05f, 400.0f);
				m_ViewStart = f - (mouse.x - m_CanvasX) / m_PixelsPerFrame;
			}
		}
		if (inside && ImGui::IsMouseClicked(ImGuiMouseButton_Middle)) { m_Panning = true; m_PanStart = mouse; }
		if (m_Panning) {
			if (!ImGui::IsMouseDown(ImGuiMouseButton_Middle)) m_Panning = false;
			else {
				const ImVec2 d(mouse.x - m_PanStart.x, mouse.y - m_PanStart.y);
				m_ViewStart -= d.x / m_PixelsPerFrame;
				if (graph) m_ValueCenter += d.y / m_PixelsPerValue;
				else m_ChannelScroll = std::max(0.0f, m_ChannelScroll - d.y);
				m_PanStart = mouse;
			}
		}
	}

	void AnimationEditorPanel::ViewAll(Target& t) {
		float lo = 0.0f, hi = 0.0f, vlo = 0.0f, vhi = 0.0f;
		bool any = false, anyValue = false;
		if (m_View == View::Nla) {
			for (const auto& track : t.Animator->NlaTracks)
				for (const auto& s : track.Strips) {
					const float a = s.Start * t.Fps, b = s.End() * t.Fps;
					lo = any ? std::min(lo, a) : a; hi = any ? std::max(hi, b) : b; any = true;
				}
			if (t.Clip) { lo = any ? std::min(lo, 0.0f) : 0.0f; hi = std::max(any ? hi : 0.0f, t.Clip.Duration * t.Fps); any = true; }
		}
		else if (t.Action) {
			for (const Row& row : m_Rows) {
				if (row.Type != Row::ChannelRow || !CurveVisible(row.Curve)) continue;
				const FCurve& c = t.Action->Data.Curves[row.Curve];
				float scale = 1.0f, offset = 0.0f;
				if (m_Normalize) CurveNormalization(c, scale, offset);
				for (const Anim::Keyframe& k : c.Keys) {
					lo = any ? std::min(lo, k.Co.x) : k.Co.x; hi = any ? std::max(hi, k.Co.x) : k.Co.x; any = true;
					const float v = k.Co.y * scale + offset;
					vlo = anyValue ? std::min(vlo, v) : v; vhi = anyValue ? std::max(vhi, v) : v; anyValue = true;
				}
			}
			// The action's frame range is always in view (a single key does not zoom to 10 frames)
			const glm::vec2 r = t.Action->Data.Range();
			lo = any ? std::min(lo, r.x) : r.x; hi = any ? std::max(hi, r.y) : r.y; any = true;
		}
		if (!any) { lo = 0.0f; hi = 100.0f; }
		if (hi - lo < 10.0f) { const float c = (lo + hi) * 0.5f; lo = c - 5.0f; hi = c + 5.0f; }
		const float width = std::max(m_CanvasW, 100.0f);
		m_PixelsPerFrame = width * 0.9f / (hi - lo);
		m_ViewStart = lo - (hi - lo) * 0.05f;
		if (anyValue) {
			if (vhi - vlo < 1e-3f) { vlo -= 1.0f; vhi += 1.0f; }
			m_ValueCenter = (vlo + vhi) * 0.5f;
			m_PixelsPerValue = std::max(m_CanvasH, 100.0f) * 0.8f / (vhi - vlo);
		}
	}

	// ============================================================================
	// SIDEBAR (Dope Sheet / Graph Editor)
	// ============================================================================

	void AnimationEditorPanel::DrawSidebar(Target& t) {
		if (!t.Action) { ImGui::TextDisabled("No action"); return; }
		Action& action = t.Action->Data;
		bool changed = false;

		if (ImGui::CollapsingHeader("Action", ImGuiTreeNodeFlags_DefaultOpen)) {
			ImGui::TextDisabled("%s", t.File.filename().string().c_str());
			changed |= ImGui::DragFloat("Frame Rate", &t.Action->FrameRate, 0.1f, 1.0f, 240.0f, "%.1f fps");
			changed |= UI::Checkbox("Loop", &t.Action->Loop);
			changed |= UI::Checkbox("Manual Frame Range", &action.ManualFrameRange);
			if (action.ManualFrameRange) changed |= ImGui::DragFloat2("Range", &action.FrameRange.x, 0.25f, -10000.0f, 100000.0f, "%.0f");
			const glm::vec2 r = action.Range();
			ImGui::TextDisabled("Frames %.0f - %.0f  (%.2f s)  %d curves", r.x, r.y, t.Action->GetDurationSeconds(), int(action.Curves.size()));
		}

		// The active key: the last selected key of the active curve (or of any shown curve)
		FCurve* curve = (m_ActiveCurve >= 0 && m_ActiveCurve < int(action.Curves.size())) ? &action.Curves[m_ActiveCurve] : nullptr;
		Anim::Keyframe* key = nullptr;
		if (curve) for (Anim::Keyframe& k : curve->Keys) if (k.Select & KeySelect::Key) key = &k;
		if (!key) for (const Row& row : m_Rows) {
			if (row.Type != Row::ChannelRow) continue;
			for (Anim::Keyframe& k : action.Curves[row.Curve].Keys) if (k.Select & KeySelect::Key) { key = &k; curve = &action.Curves[row.Curve]; m_ActiveCurve = row.Curve; }
			if (key) break;
		}

		if (curve && ImGui::CollapsingHeader("F-Curve", ImGuiTreeNodeFlags_DefaultOpen)) {
			ImGui::TextWrapped("%s [%d]", curve->DataPath.c_str(), curve->ArrayIndex);
			int extrap = int(curve->Extrap);
			if (ImGui::Combo("Extrapolation", &extrap, "Constant\0Linear\0")) { curve->Extrap = Extrapolation(extrap); changed = true; }
			changed |= UI::Checkbox("Muted", &curve->Muted);
			ImGui::SameLine();
			bool modsOn = !curve->ModifiersOff;
			if (UI::Checkbox("Modifiers", &modsOn)) { curve->ModifiersOff = !modsOn; changed = true; }
			int smoothing = int(curve->Smoothing);
			if (ImGui::Combo("Auto Smoothing", &smoothing, "None\0Continuous Acceleration\0")) { curve->Smoothing = AutoSmoothing(smoothing); changed = true; }
		}

		if (key && ImGui::CollapsingHeader("Active Keyframe", ImGuiTreeNodeFlags_DefaultOpen)) {
			glm::vec2 co = key->Co;
			if (ImGui::DragFloat("Frame", &co.x, 0.1f, -100000.0f, 100000.0f, "%.2f") | ImGui::DragFloat("Value", &co.y, 0.01f, -1e6f, 1e6f, "%.4f")) {
				const glm::vec2 d = co - key->Co;
				key->Co += d; key->HandleLeft += d; key->HandleRight += d;
				changed = true;
			}
			int interp = int(key->Interp);
			const auto& names = InterpolationNames();
			if (ImGui::Combo("Interpolation", &interp, names.data(), int(names.size()))) { key->Interp = Interpolation(interp); changed = true; }
			if (key->Interp != Interpolation::Constant && key->Interp != Interpolation::Linear && key->Interp != Interpolation::Bezier) {
				int ease = int(key->Ease);
				if (ImGui::Combo("Easing", &ease, "Automatic\0Ease In\0Ease Out\0Ease In and Out\0")) { key->Ease = Easing(ease); changed = true; }
				if (key->Interp == Interpolation::Back) changed |= ImGui::DragFloat("Back", &key->Back, 0.01f, 0.0f, 10.0f);
				if (key->Interp == Interpolation::Elastic) {
					changed |= ImGui::DragFloat("Amplitude", &key->Amplitude, 0.01f, 0.0f, 100.0f);
					changed |= ImGui::DragFloat("Period", &key->Period, 0.01f, 0.0f, 100.0f);
				}
			}
			int type = int(key->Type);
			if (ImGui::Combo("Key Type", &type, "Keyframe\0Breakdown\0Moving Hold\0Extreme\0Jitter\0Generated\0")) { key->Type = KeyType(type); changed = true; }
			int left = int(key->LeftType), right = int(key->RightType);
			const char* handles = "Free\0Aligned\0Vector\0Automatic\0Auto Clamped\0";
			if (ImGui::Combo("Left Handle", &left, handles)) { key->LeftType = HandleType(left); changed = true; }
			if (key->LeftType == HandleType::Free || key->LeftType == HandleType::Aligned)
				changed |= ImGui::DragFloat2("##LeftH", &key->HandleLeft.x, 0.01f);
			if (ImGui::Combo("Right Handle", &right, handles)) { key->RightType = HandleType(right); changed = true; }
			if (key->RightType == HandleType::Free || key->RightType == HandleType::Aligned)
				changed |= ImGui::DragFloat2("##RightH", &key->HandleRight.x, 0.01f);
		}

		if (curve && ImGui::CollapsingHeader("Modifiers", ImGuiTreeNodeFlags_DefaultOpen)) {
			if (ImGui::Button("Add Modifier")) ImGui::OpenPopup("##AddMod");
			if (UI::PickerMenu::Begin("##AddMod")) {
				// In the order of FModifierType
				const std::pair<const char*, const char*> types[] = {
					{ "Generator", "A polynomial of the frame, or a product of (a*x + b) factors" },
					{ "Built-In Function", "Sine, cosine, tangent, square root, logarithm or sinc of the frame" },
					{ "Envelope", "Maps a value range to the range of control points over time" },
					{ "Cycles", "Repeats the keyed range before and after it" },
					{ "Noise", "Random variation blended with the curve" },
					{ "Limits", "Clamps the frame and the value to a range" },
					{ "Stepped Interpolation", "Holds the value for a number of frames" },
				};
				std::vector<UI::PickerItem> items;
				for (int i = 0; i < 7; i++)
					items.push_back({ "Modifiers", types[i].first, types[i].second, Icon::Chart, IM_COL32(150, 190, 255, 255), [&curve, &changed, i] {
						FModifier m; m.Type = FModifierType(i);
						if (m.Type == FModifierType::Generator) m.Additive = true;
						curve->Modifiers.push_back(m); changed = true;
					} });
				UI::PickerMenu::Draw("AddModifier", "Which modifier?", items);
				UI::PickerMenu::End();
			}
			int remove = -1;
			for (int i = 0; i < int(curve->Modifiers.size()); i++) {
				ImGui::PushID(i);
				changed |= DrawModifier(curve->Modifiers[i], remove, i);
				ImGui::PopID();
			}
			if (remove >= 0) { curve->Modifiers.erase(curve->Modifiers.begin() + remove); changed = true; }
		}

		if (changed) Commit(t);
	}

}
