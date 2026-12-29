#include "stpch.h"
#include "SequencerPanel.h"

#include "UI/Controls/ValueSlider.h"
#include "Audio/AudioAsset.h"
#include "Cinematics/SequenceProperties.h"
#include "Editor/Entities/EntityIcons.h"
#include "Editor/Selection/EntitySelection.h"
#include "Panels/ContentBrowser/ContentBrowserPayload.h"
#include "Resources/Mesh/Model.h"
#include "Scene/Components.h"
#include "Scene/Systems/AnimatorClips.h"

#include "UI/UICore.h"
#include "UI/Icons/Icons.h"
#include "UI/Controls/ContextMenu.h"

#include <imgui.h>

#include <algorithm>
#include <cctype>
#include <filesystem>

// The list of entities and tracks, and the menus that add them

namespace Lunex {

	using namespace Cinematics;
	using UI::Icon;
	namespace Menu = UI::ContextMenu;

	namespace {
		constexpr float kRow = 23.0f, kSections = 28.0f, kIndent = 18.0f;
		ImVec4 WarnColor() { return UI::Colors::Warning().ToImVec4(); }

		bool Contains(const std::string& text, const char* part) {
			if (!part[0]) return true;
			std::string a = text, b = part;
			for (char& c : a) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
			for (char& c : b) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
			return a.find(b) != std::string::npos;
		}

		bool SmallIcon(const char* id, Icon icon, const char* tip, bool selected = false, ImU32 color = UI::Colors::TextPrimary().ToImU32()) {
			UI::IconButtonProps props;
			props.Size = 18.0f;
			props.Selected = selected;
			props.Tooltip = tip;
			props.Color = color;
			return UI::IconButton(id, icon, props);
		}
	}

	std::string SequencerPanel::LabelOf(const Track& track) const {
		switch (track.Type) {
			case TrackType::Camera: return "Camera Cuts";
			case TrackType::Animation: return "Animation";
			case TrackType::Audio: return "Sound";
			case TrackType::Event: return "Events";
			case TrackType::Subtitle: return "Subtitles";
			default: return track.Param.empty() ? track.Property : track.Param;
		}
	}

	void SequencerPanel::BuildRows() {
		m_Rows.clear();
		float y = 0.0f;
		const auto add = [&](Row row, float height) { row.Y = y; row.Height = height; y += height; m_Rows.push_back(row); };
		const auto tracks = [&](uint32_t binding) {
			for (const Track& t : m_Sequence->Tracks) {
				if (t.Binding != binding) continue;
				add({ Row::Kind::Track, binding, t.ID }, t.Type == TrackType::Property ? kRow : kSections);
				const PropertyDef* def = t.Type == TrackType::Property && m_Expanded.count(t.ID) ? FindProperty(t.Property) : nullptr;
				for (int c = 0; def && def->Count() > 1 && c < def->Count(); c++) add({ Row::Kind::Channel, binding, t.ID, c }, kRow);
			}
		};
		tracks(0);
		for (const Binding& b : m_Sequence->Bindings) {
			add({ Row::Kind::Binding, b.ID }, kRow);
			if (!m_Collapsed.count(b.ID)) tracks(b.ID);
		}
	}

	// ============================================================================
	// LIST
	// ============================================================================

	void SequencerPanel::DrawList(const Rect& area) {
		ImGui::SetCursorScreenPos(ImVec2(area.X0, area.Y0));
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
		const bool visible = ImGui::BeginChild("##tracks", ImVec2(area.X1 - area.X0, area.Y1 - area.Y0), ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground);
		ImGui::PopStyleVar();
		if (visible) {
			const float width = ImGui::GetContentRegionAvail().x;
			const ImVec2 origin = ImGui::GetCursorScreenPos();
			const auto rows = m_Rows;   // (a row can add or take away others)
			for (const Row& row : rows) {
				ImGui::SetCursorScreenPos(ImVec2(origin.x, origin.y + row.Y));
				ImGui::PushID(static_cast<int>(row.What == Row::Kind::Binding ? row.Binding : row.Track));
				ImGui::PushID(row.Channel);
				if (row.What == Row::Kind::Binding) DrawBindingRow(row, width);
				else DrawTrackRow(row, width);
				ImGui::PopID();
				ImGui::PopID();
			}
			const float end = rows.empty() ? 0.0f : rows.back().Y + rows.back().Height;
			ImGui::SetCursorScreenPos(ImVec2(origin.x, origin.y + end));
			if (rows.empty()) {
				ImGui::SetCursorScreenPos(ImVec2(origin.x + 8.0f, origin.y + 8.0f));
				ImGui::PushTextWrapPos(width - 8.0f);
				ImGui::TextDisabled("Drop entities of the Scene Hierarchy here, or press + Add.");
				ImGui::PopTextWrapPos();
			}
			ImGui::Dummy(ImVec2(width, std::max(area.Y1 - area.Y0 - end - 12.0f, 24.0f)));
			m_ScrollY = ImGui::GetScrollY();
		}
		ImGui::EndChild();
		if (ImGui::BeginDragDropTarget()) {
			if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(UI::PAYLOAD_ENTITY_NODE)) {
				Entity entity = *static_cast<const Entity*>(payload->Data);
				if (entity && m_Editing) Bind(entity);
			}
			ImGui::EndDragDropTarget();
		}
	}

	void SequencerPanel::DrawBindingRow(const Row& row, float width) {
		Binding* binding = m_Sequence->FindBinding(row.Binding);
		if (!binding) return;
		ImDrawList* dl = ImGui::GetWindowDrawList();
		const ImVec2 p = ImGui::GetCursorScreenPos();
		Entity entity = EntityOf(row.Binding);
		const bool selected = entity && m_Selection.GetActive() == entity;
		dl->AddRectFilled(p, ImVec2(p.x + width, p.y + row.Height - 1.0f), ImGui::GetColorU32(selected ? UI::Colors::Selected().ToImVec4() : UI::Colors::BgLight().ToImVec4()));

		const bool open = !m_Collapsed.count(row.Binding);
		ImGui::SetNextItemAllowOverlap();
		if (ImGui::InvisibleButton("##row", ImVec2(width, row.Height))) {
			if (ImGui::GetMousePos().x < p.x + 18.0f) { if (open) m_Collapsed.insert(row.Binding); else m_Collapsed.erase(row.Binding); }
			else if (entity) { m_Selection.Clear(); m_Selection.Select(entity); }
		}
		const bool menu = ImGui::IsItemClicked(ImGuiMouseButton_Right);
		if (!entity && ImGui::IsItemHovered()) ImGui::SetTooltip("No entity of this scene has that id or name. Right click: use another one");
		UI::DrawIcon(dl, open ? Icon::ChevronDown : Icon::ChevronRight, ImVec2(p.x + 3.0f, p.y + 5.0f), 12.0f, UI::Colors::TextSecondary().ToImU32());
		const Icon icon = entity ? EntityIcons::IconOf(entity) : Icon::EntityEmpty;
		UI::DrawIcon(dl, icon, ImVec2(p.x + 19.0f, p.y + 4.0f), 14.0f, entity ? EntityIcons::ColorOf(icon) : UI::Colors::TextSecondary().ToImU32());
		dl->PushClipRect(p, ImVec2(p.x + width - 26.0f, p.y + row.Height), true);
		dl->AddText(ImVec2(p.x + 38.0f, p.y + (row.Height - ImGui::GetFontSize()) * 0.5f - 1.0f), ImGui::GetColorU32(entity ? UI::Colors::TextPrimary().ToImVec4() : WarnColor()), binding->Name.c_str());
		dl->PopClipRect();

		ImGui::SetCursorScreenPos(ImVec2(p.x + width - 24.0f, p.y + 2.0f));
		if (SmallIcon("##add", Icon::Plus, "Add a track")) ImGui::OpenPopup("##addtrack");
		if (Menu::Begin("##addtrack")) { AddTrackMenu(row.Binding, entity); Menu::End(); }

		if (menu) ImGui::OpenPopup("##entity");
		if (Menu::Begin("##entity")) {
			char name[128];
			strncpy_s(name, binding->Name.c_str(), sizeof(name) - 1);
			ImGui::SetNextItemWidth(180.0f);
			if (ImGui::InputText("Name", name, sizeof(name))) { binding->Name = name; Changed(); }
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("How scripts call it (sequence.Bind), and how it is found in other scenes");
			Entity active = m_Selection.GetActive();
			const std::string use = active ? "Use " + active.GetName() : "Use the selected entity";
			if (Menu::Item(use.c_str(), Icon::Link, nullptr, active && active != entity)) {
				EndFrame();   // (the one it had goes back to how it was)
				binding->Entity = static_cast<uint64_t>(active.GetUUID());
				binding->Name = active.GetName();
				Changed();
			}
			if (entity && entity.HasComponent<CameraComponent>() && Menu::Item("Cut to this camera here", Icon::EntityCamera)) AddCut(entity);
			ImGui::Separator();
			if (Menu::DangerItem("Remove it and its tracks", Icon::Trash)) { m_Sequence->RemoveBinding(row.Binding); Changed(); }
			Menu::End();
		}
	}

	void SequencerPanel::DrawTrackRow(const Row& row, float width) {
		Track* track = m_Sequence->FindTrack(row.Track);
		if (!track) return;
		const PropertyDef* def = track->Type == TrackType::Property ? FindProperty(track->Property) : nullptr;
		const bool channel = row.What == Row::Kind::Channel;
		ImDrawList* dl = ImGui::GetWindowDrawList();
		const ImVec2 p = ImGui::GetCursorScreenPos();
		const bool active = m_Active == track->ID;
		dl->AddRectFilled(p, ImVec2(p.x + width, p.y + row.Height - 1.0f), active ? ImGui::GetColorU32(UI::Colors::Selected().ToImVec4()) : IM_COL32(0, 0, 0, channel ? 70 : 40));

		ImGui::SetNextItemAllowOverlap();
		const bool many = def && def->Count() > 1 && !channel;
		const float x = p.x + (row.Binding ? kIndent : 4.0f) + (channel ? 22.0f : 0.0f);
		if (ImGui::InvisibleButton("##row", ImVec2(width, row.Height))) {
			if (many && ImGui::GetMousePos().x < x + 14.0f) { if (!m_Expanded.erase(track->ID)) m_Expanded.insert(track->ID); }
			else { if (m_Active != track->ID) m_FitCurves = true; m_Active = track->ID; }
		}
		const bool menu = ImGui::IsItemClicked(ImGuiMouseButton_Right);
		if (many) UI::DrawIcon(dl, m_Expanded.count(track->ID) ? Icon::ChevronDown : Icon::ChevronRight, ImVec2(x, p.y + 6.0f), 10.0f, UI::Colors::TextSecondary().ToImU32());

		const float fields = def ? (channel || def->Count() == 1 || def->What == PropertyDef::Kind::Color ? 74.0f : std::min(def->Count() * 50.0f, width * 0.5f)) : 0.0f;
		const float right = p.x + width - 26.0f, middle = p.y + (row.Height - ImGui::GetFontSize()) * 0.5f - 1.0f;
		const std::string label = channel ? def->Channels[static_cast<size_t>(row.Channel)] : LabelOf(*track);
		dl->PushClipRect(p, ImVec2(right - fields - 4.0f, p.y + row.Height), true);
		dl->AddText(ImVec2(x + 14.0f, middle), ImGui::GetColorU32(track->Muted ? UI::Colors::TextDisabled().ToImVec4() : UI::Colors::TextSecondary().ToImVec4()), label.c_str());
		dl->PopClipRect();

		if (def) {
			ImGui::SetCursorScreenPos(ImVec2(right - fields, p.y + 1.0f));
			DrawValues(*track, channel ? row.Channel : -1, fields);
			// The key of this frame
			ImGui::SetCursorScreenPos(ImVec2(p.x + width - 24.0f, p.y + 2.0f));
			if (ImGui::InvisibleButton("##key", ImVec2(20.0f, 18.0f))) {
				if (HasKeyAt(*track, row.Channel, Frame())) RemoveKeysAt(*track, row.Channel, Frame());
				else KeyTrack(*track, row.Channel);
			}
			const bool keyed = HasKeyAt(*track, row.Channel, Frame());
			const ImVec2 c(p.x + width - 14.0f, p.y + row.Height * 0.5f);
			const ImU32 color = ImGui::IsItemHovered() ? IM_COL32(255, 220, 130, 255) : keyed ? IM_COL32(240, 190, 70, 255) : UI::Colors::TextSecondary().ToImU32();
			if (ImGui::IsItemHovered()) ImGui::SetTooltip(keyed ? "Take away the key of this frame" : "Key it at this frame");
			const ImVec2 d[4] = { ImVec2(c.x, c.y - 5), ImVec2(c.x + 5, c.y), ImVec2(c.x, c.y + 5), ImVec2(c.x - 5, c.y) };
			if (keyed) dl->AddConvexPolyFilled(d, 4, color);
			else dl->AddPolyline(d, 4, color, ImDrawFlags_Closed, 1.3f);
		}
		else if (track->Type != TrackType::Property) {
			ImGui::SetCursorScreenPos(ImVec2(p.x + width - 24.0f, p.y + 4.0f));
			if (SmallIcon("##add", Icon::Plus, "Add one at this frame")) ImGui::OpenPopup("##section");
			if (Menu::Begin("##section")) { AddSectionMenu(*track); Menu::End(); }
		}

		if (menu) ImGui::OpenPopup("##track");
		if (Menu::Begin("##track")) {
			if (Menu::CheckItem("Off", Icon::Eye, track->Muted)) { track->Muted = !track->Muted; Changed(); }
			if (Menu::Item("Select everything in it", Icon::BoxSelect)) {
				ClearSelection();
				for (auto& curve : track->Curves) for (auto& k : curve.Keys) k.Select = Anim::KeySelect::All;
				for (const Section& s : track->Sections) m_Sections.insert(s.ID);
			}
			ImGui::Separator();
			if (Menu::DangerItem("Remove the track", Icon::Trash)) { m_Sequence->RemoveTrack(track->ID); Changed(); }
			Menu::End();
		}
	}

	void SequencerPanel::DrawValues(Track& track, int channel, float width) {
		const PropertyDef* def = FindProperty(track.Property);
		float now[4] = {};
		if (!def) return;
		if (!CurrentValues(track, now)) {
			ImGui::TextDisabled("-");
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("The entity does not have it");
			return;
		}
		ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(3.0f, 1.0f));
		ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(2.0f, 0.0f));
		const Player* player = Now();
		// Changed and not keyed yet
		const auto held = [&](int c) { return player && player->Held(track.ID, c) != nullptr; };
		if (def->Steps()) {
			bool on = now[0] >= 0.5f;
			if (UI::Checkbox("##on", &on)) SetValue(track, 0, on ? 1.0f : 0.0f);
		}
		else if (def->What == PropertyDef::Kind::Color && channel < 0) {
			ImGuiColorEditFlags flags = ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoLabel | ImGuiColorEditFlags_Float;
			const bool changed = def->Count() == 4 ? ImGui::ColorEdit4("##color", now, flags | ImGuiColorEditFlags_AlphaPreviewHalf) : ImGui::ColorEdit3("##color", now, flags);
			if (changed) for (int c = 0; c < def->Count(); c++) SetValue(track, c, now[c]);
		}
		else {
			const int first = channel < 0 ? 0 : channel, last = channel < 0 ? def->Count() - 1 : channel;
			const float each = (width - static_cast<float>(last - first) * 2.0f) / static_cast<float>(last - first + 1);
			for (int c = first; c <= last; c++) {
				ImGui::PushID(c);
				if (c > first) ImGui::SameLine();
				if (held(c)) ImGui::PushStyleColor(ImGuiCol_Text, WarnColor());
				const bool orange = held(c);
				ImGui::SetNextItemWidth(each);
				if (ImGui::DragFloat("##v", &now[c], def->Step, def->Min, def->Max, each < 60.0f ? "%.1f" : "%.2f")) SetValue(track, c, now[c]);
				if (orange) ImGui::PopStyleColor();
				if (ImGui::IsItemHovered() && !ImGui::IsItemActive()) ImGui::SetTooltip(orange ? "%s: %.4f\nChanged and not keyed: it is lost when the time moves" : "%s: %.4f", def->Channels[static_cast<size_t>(c)], now[c]);
				ImGui::PopID();
			}
		}
		ImGui::PopStyleVar(2);
	}

	// ============================================================================
	// MENUS
	// ============================================================================

	void SequencerPanel::AddMenu() {
		if (!Menu::Begin("##add")) return;
		const auto scene = m_Scene.lock();
		Entity active = m_Selection.GetActive();
		const std::string selected = active ? "The selected entity: " + active.GetName() : "The selected entity";
		if (Menu::Item(selected.c_str(), Icon::EntityEmpty, nullptr, static_cast<bool>(active) && m_Editing)) Bind(active);
		if (Menu::BeginSubmenu("Entity", Icon::Hierarchy, scene != nullptr && m_Editing)) {
			static char search[64] = "";
			ImGui::SetNextItemWidth(200.0f);
			if (ImGui::IsWindowAppearing()) { search[0] = 0; ImGui::SetKeyboardFocusHere(); }
			ImGui::InputTextWithHint("##search", "Search...", search, sizeof(search));
			if (ImGui::BeginChild("##entities", ImVec2(230.0f, 260.0f))) {
				for (const auto handle : scene->GetAllEntitiesWith<TagComponent>()) {
					Entity e{ handle, scene.get() };
					if (!Contains(e.GetName(), search)) continue;
					ImGui::PushID(static_cast<int>(static_cast<uint32_t>(handle)));
					if (ImGui::Selectable(e.GetName().c_str())) { Bind(e); ImGui::CloseCurrentPopup(); }
					ImGui::PopID();
				}
			}
			ImGui::EndChild();
			Menu::EndSubmenu();
		}
		ImGui::Separator();
		if (Menu::BeginSubmenu("Camera cut here", Icon::EntityCamera)) {
			Track cameras;
			cameras.Type = TrackType::Camera;
			AddSectionMenu(cameras);
			Menu::EndSubmenu();
		}
		const auto track = [&](const char* label, Icon icon, TrackType type) {
			if (Menu::Item(label, icon, nullptr, !m_Sequence->FindTrack(0u, type))) { m_Active = m_Sequence->AddTrack(0, type).ID; Changed(); }
		};
		track("Subtitles", Icon::AssetFont, TrackType::Subtitle);
		track("Sound (the same everywhere)", Icon::AssetAudio, TrackType::Audio);
		track("Events (to every entity)", Icon::Record, TrackType::Event);
		ImGui::Separator();
		for (const PropertyDef& def : Properties())
			if (def.OfSequence() && Menu::Item(def.Name.c_str(), Icon::Timeline, nullptr, !m_Sequence->FindTrack(0u, def.Name))) AddProperty(0, def.Name);
		Menu::End();
	}

	void SequencerPanel::AddTrackMenu(uint32_t binding, Entity entity) {
		if (!entity) { ImGui::TextDisabled("Its entity is not in this scene"); return; }
		if (entity.HasComponent<AnimatorComponent>() && Menu::Item("Animation", Icon::AssetAnimation, nullptr, !m_Sequence->FindTrack(binding, TrackType::Animation))) {
			m_Active = m_Sequence->AddTrack(binding, TrackType::Animation).ID;
			Changed();
		}
		if (Menu::Item("Sound (from the entity)", Icon::AssetAudio, nullptr, !m_Sequence->FindTrack(binding, TrackType::Audio))) { m_Active = m_Sequence->AddTrack(binding, TrackType::Audio).ID; Changed(); }
		if (Menu::Item("Events (to the entity)", Icon::Record, nullptr, !m_Sequence->FindTrack(binding, TrackType::Event))) { m_Active = m_Sequence->AddTrack(binding, TrackType::Event).ID; Changed(); }
		ImGui::Separator();

		std::vector<std::string> groups;
		for (const PropertyDef& def : Properties())
			if (!def.OfSequence() && def.Has(entity) && std::find(groups.begin(), groups.end(), def.Group) == groups.end()) groups.push_back(def.Group);
		for (const std::string& group : groups) {
			if (group != "Transform" && !Menu::BeginSubmenu(group.c_str(), Icon::Settings)) continue;
			for (const PropertyDef& def : Properties()) {
				if (def.OfSequence() || def.Group != group || !def.Has(entity)) continue;
				if (!def.NeedsParam) {
					if (Menu::Item(def.Name.c_str(), Icon::Timeline, nullptr, !m_Sequence->FindTrack(binding, def.Name))) AddProperty(binding, def.Name);
					continue;
				}
				if (!Menu::BeginSubmenu(def.Name.c_str(), Icon::Timeline)) continue;
				const auto names = def.Params(entity);
				for (const std::string& name : names) if (Menu::Item(name.c_str(), Icon::Timeline, nullptr, !m_Sequence->FindTrack(binding, def.Name, name))) AddProperty(binding, def.Name, name);
				static char other[64] = "";
				ImGui::SetNextItemWidth(160.0f);
				if (ImGui::InputTextWithHint("##name", "Another name, Enter", other, sizeof(other), ImGuiInputTextFlags_EnterReturnsTrue) && other[0]) {
					AddProperty(binding, def.Name, other);
					other[0] = 0;
					ImGui::CloseCurrentPopup();
				}
				Menu::EndSubmenu();
			}
			if (group != "Transform") Menu::EndSubmenu();
			else ImGui::Separator();
		}
	}

	void SequencerPanel::AddSectionMenu(Track& track) {
		const auto scene = m_Scene.lock();
		switch (track.Type) {
			case TrackType::Camera:
				if (Menu::Item("New camera, from this view", Icon::Plus, nullptr, m_Editing && m_View)) NewCamera();
				ImGui::Separator();
				if (scene) for (const auto handle : scene->GetAllEntitiesWith<CameraComponent>()) {
					Entity camera{ handle, scene.get() };
					ImGui::PushID(static_cast<int>(static_cast<uint32_t>(handle)));
					if (Menu::Item(camera.GetName().c_str(), Icon::EntityCamera)) { AddCut(camera); ImGui::PopID(); return; }
					ImGui::PopID();
				}
				break;
			case TrackType::Animation: {
				Entity entity = EntityOf(track.Binding);
				if (!entity || !entity.HasComponent<AnimatorComponent>() || !entity.HasComponent<MeshComponent>() || !entity.GetComponent<MeshComponent>().MeshModel) { ImGui::TextDisabled("The entity has no Animator with a rigged mesh"); break; }
				const Model& model = *entity.GetComponent<MeshComponent>().MeshModel;
				auto& animator = entity.GetComponent<AnimatorComponent>();
				const int count = AnimatorClips::Count(model, animator);
				if (count == 0) ImGui::TextDisabled("It has no clips. Drop a .luaction or .luanim on the track");
				const int own = model.IsSkinned() ? static_cast<int>(model.GetAnimations().size()) : 0;
				for (int i = 0; i < count; i++) {
					// Of the model by name, the rest by their file
					const std::string clip = i < own ? AnimatorClips::Resolve(model, animator, i).Name : animator.AnimationAssets[static_cast<size_t>(i - own)];
					ImGui::PushID(i);
					if (Menu::Item(std::filesystem::path(clip).stem().string().c_str(), Icon::AssetAnimation)) { AddAnimation(track, clip); ImGui::PopID(); return; }
					ImGui::PopID();
				}
				break;
			}
			case TrackType::Audio: {
				ImGui::TextDisabled("Drop a sound of the Content Browser on the track, or write its file or event:");
				static char sound[256] = "";
				ImGui::SetNextItemWidth(260.0f);
				if (ImGui::InputTextWithHint("##sound", "Audio/Music.luaudio, Enter", sound, sizeof(sound), ImGuiInputTextFlags_EnterReturnsTrue) && sound[0]) { AddSound(track, sound); sound[0] = 0; ImGui::CloseCurrentPopup(); }
				break;
			}
			case TrackType::Event:
				if (Menu::Item("Event here", Icon::Record)) { Section& s = NewSection(track, 1.0f); s.End = s.Start; s.Asset = "Event"; }
				break;
			case TrackType::Subtitle:
				if (Menu::Item("Subtitle here", Icon::AssetFont)) {
					Section& s = NewSection(track, m_Sequence->FrameRate * 2.0f);
					s.Text = "Text";
					s.BlendIn = s.BlendOut = std::round(m_Sequence->FrameRate * 0.2f);
				}
				break;
			default: break;
		}
	}

}
