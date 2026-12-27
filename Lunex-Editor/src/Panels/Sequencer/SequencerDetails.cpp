#include "stpch.h"
#include "SequencerPanel.h"
#include "UI/Controls/UIText.h"

#include "UI/Controls/ValueSlider.h"
#include "Cinematics/SequenceProperties.h"
#include "Panels/Animation/AnimEditorCommon.h"
#include "Resources/Mesh/Model.h"
#include "Scene/Components.h"
#include "Scene/Systems/AnimatorClips.h"

#include "UI/UICore.h"

#include <imgui.h>

#include <algorithm>
#include <cstring>

// The settings of what is selected

namespace Lunex {

	using namespace Cinematics;

	namespace {
		bool Text(const char* label, std::string& text, const char* hint = "", bool lines = false) {
			char buffer[1024];
			strncpy_s(buffer, text.c_str(), sizeof(buffer) - 1);
			ImGui::PushID(label);
			ImGui::TextDisabled("%s", label);
			ImGui::SetNextItemWidth(-FLT_MIN);
			const bool changed = lines ? ImGui::InputTextMultiline("##text", buffer, sizeof(buffer), ImVec2(-FLT_MIN, ImGui::GetTextLineHeight() * 3.6f))
				: ImGui::InputTextWithHint("##text", hint, buffer, sizeof(buffer));
			ImGui::PopID();
			if (changed) text = buffer;
			return changed;
		}

		bool Number(const char* label, float& value, float step, float min, float max, const char* format, const char* tip = nullptr) {
			ImGui::PushID(label);
			ImGui::AlignTextToFramePadding();
			ImGui::TextDisabled("%s", label);
			if (tip && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tip);
			ImGui::SameLine(88.0f);
			ImGui::SetNextItemWidth(-FLT_MIN);
			const bool changed = ImGui::DragFloat("##number", &value, step, min, max, format);
			if (changed && max > min) value = std::clamp(value, min, max);
			ImGui::PopID();
			return changed;
		}
	}

	void SequencerPanel::DrawDetails(float) {
		Track* track = nullptr;
		Section* section = nullptr;
		if (m_Sections.size() == 1)
			for (Track& t : m_Sequence->Tracks) if (Section* s = t.Find(*m_Sections.begin())) { track = &t; section = s; }
		if (section) { DrawSectionDetails(*track, *section); return; }
		bool keys = false;
		for (const Track& t : m_Sequence->Tracks) for (const auto& c : t.Curves) for (const auto& k : c.Keys) keys |= k.Select != 0;
		if (keys) { DrawKeyDetails(); return; }
		if (m_Sections.size() > 1) { ImGui::TextDisabled("%d sections selected", static_cast<int>(m_Sections.size())); return; }

		ImGui::TextUnformatted("Sequence");
		ImGui::Separator();
		bool changed = false;
		const float rate = m_Sequence->FrameRate;
		float seconds = m_Sequence->Seconds();
		changed |= Number("Length", m_Sequence->Length, 0.5f, 1.0f, 1000000.0f, "%.0f frames");
		if (Number("", seconds, 0.02f, 1.0f / rate, 100000.0f, "%.2f s")) { m_Sequence->Length = std::max(std::round(seconds * rate), 1.0f); changed = true; }
		float fps = rate;
		if (Number("Frame Rate", fps, 0.1f, 1.0f, 240.0f, "%.0f fps", "The keys stay at their frames")) { m_Sequence->FrameRate = std::round(fps); changed = true; }
		if (changed) Changed();
		ImGui::Spacing();
		ImGui::PushTextWrapPos(0.0f);
		UI::TextWrapped("Play it in the game with a Sequence component, or from a script: sequence.PlayFile(\"...\").", UI::TextVariant::Muted);
		ImGui::Spacing();
		UI::TextWrapped("Wheel: zoom. Middle button: move the view. Double click on a track: a key or a section there. Drag the ends of a section to trim it and its upper corners to blend it.", UI::TextVariant::Muted);
		ImGui::PopTextWrapPos();
	}

	void SequencerPanel::DrawSectionDetails(Track& track, Section& s) {
		const auto scene = m_Scene.lock();
		bool changed = false;
		ImGui::TextUnformatted(track.Type == TrackType::Camera ? "Camera Cut" : track.Type == TrackType::Subtitle ? "Subtitle" : track.Type == TrackType::Event ? "Event" : track.Type == TrackType::Audio ? "Sound" : "Animation");
		ImGui::Separator();

		const float snap = m_Snap ? 1.0f : 0.1f;
		float start = s.Start, length = s.Length();
		if (track.Type == TrackType::Event) {
			if (Number("Frame", start, 0.25f * snap, 0.0f, 1000000.0f, "%.0f")) { s.Start = s.End = Snapped(start); changed = true; }
		}
		else {
			if (Number("Start", start, 0.25f * snap, 0.0f, 1000000.0f, "%.0f")) { s.Start = Snapped(start); s.End = s.Start + length; changed = true; }
			if (Number("Length", length, 0.25f * snap, 1.0f, 1000000.0f, "%.0f")) { s.End = s.Start + std::max(Snapped(length), 1.0f); changed = true; }
			changed |= Number("Blend In", s.BlendIn, 0.25f, 0.0f, s.Length(), "%.0f", track.Type == TrackType::Camera ? "Frames that the view takes to go from the camera before to this one" : "Frames");
			changed |= Number("Blend Out", s.BlendOut, 0.25f, 0.0f, s.Length(), "%.0f", track.Type == TrackType::Camera ? "Frames that the view takes to go back to the camera of the game, when no other cut follows" : "Frames");
		}

		switch (track.Type) {
			case TrackType::Camera: {
				ImGui::TextDisabled("Camera");
				ImGui::SetNextItemWidth(-FLT_MIN);
				const Binding* now = m_Sequence->FindBinding(s.Camera);
				if (ImGui::BeginCombo("##camera", now ? now->Name.c_str() : "None")) {
					if (scene) for (const auto handle : scene->GetAllEntitiesWith<CameraComponent>()) {
						Entity camera{ handle, scene.get() };
						ImGui::PushID(static_cast<int>(static_cast<uint32_t>(handle)));
						if (ImGui::Selectable(camera.GetName().c_str(), now && now->Entity == static_cast<uint64_t>(camera.GetUUID()))) { s.Camera = Bind(camera); changed = true; }
						ImGui::PopID();
					}
					ImGui::EndCombo();
				}
				break;
			}
			case TrackType::Animation: {
				changed |= Text("Clip", s.Asset, "Name or file");
				changed |= Number("From", s.Offset, 0.01f, 0.0f, 100000.0f, "%.2f s", "Where the clip starts");
				changed |= Number("Speed", s.Rate, 0.01f, -20.0f, 20.0f, "%.2f x");
				changed |= UI::Checkbox("Loop", &s.Loop);
				Entity entity = EntityOf(track.Binding);
				if (entity && entity.HasComponent<AnimatorComponent>() && entity.HasComponent<MeshComponent>() && entity.GetComponent<MeshComponent>().MeshModel &&
					!AnimatorClips::ResolveName(*entity.GetComponent<MeshComponent>().MeshModel, entity.GetComponent<AnimatorComponent>(), s.Asset))
					ImGui::TextColored(UI::Colors::Warning().ToImVec4(), "The entity has no such clip");
				break;
			}
			case TrackType::Audio:
				changed |= Text("Sound", s.Asset, "File or event");
				changed |= Number("Volume", s.Volume, 0.01f, 0.0f, 4.0f, "%.2f");
				changed |= Number("From", s.Offset, 0.01f, 0.0f, 100000.0f, "%.2f s", "Where the sound starts");
				changed |= Number("Pitch", s.Rate, 0.01f, 0.05f, 8.0f, "%.2f x");
				changed |= UI::Checkbox("Loop", &s.Loop);
				break;
			case TrackType::Event:
				changed |= Text("Name", s.Asset, "OpenDoor");
				if (ImGui::IsItemHovered()) ImGui::SetTooltip("OnEvent of the scripts, Custom Event of the blueprints");
				changed |= Text("Text", s.Text);
				changed |= Number("Value", s.Value.x, 0.05f, 0.0f, 0.0f, "%.2f");
				if (track.Binding) changed |= UI::Checkbox("To every entity", &s.Everyone);
				changed |= UI::Checkbox("Also when skipped", &s.Always);
				if (ImGui::IsItemHovered()) ImGui::SetTooltip("It happens too when the player skips the sequence before it");
				break;
			case TrackType::Subtitle:
				changed |= Text("Speaker", s.Speaker, "Nobody");
				changed |= Text("Text", s.Text, "", true);
				ImGui::PushTextWrapPos(0.0f);
				UI::TextWrapped("#key takes it from the translations, {name} from the variables of the interface.", UI::TextVariant::Muted);
				ImGui::PopTextWrapPos();
				break;
			default: break;
		}
		if (changed) {
			const uint32_t id = track.ID;
			Changed();
			if (Track* t = m_Sequence->FindTrack(id); t && !ImGui::IsAnyItemActive()) t->SortSections();
		}
	}

	void SequencerPanel::DrawKeyDetails() {
		struct Found { Track* T; int Channel; Anim::Keyframe* Key; };
		std::vector<Found> keys;
		for (Track& t : m_Sequence->Tracks)
			for (size_t c = 0; c < t.Curves.size(); c++)
				for (Anim::Keyframe& k : t.Curves[c].Keys) if (k.Select & Anim::KeySelect::Key) keys.push_back({ &t, static_cast<int>(c), &k });
		if (keys.empty()) { ImGui::TextDisabled("A handle is selected"); return; }
		ImGui::Text(keys.size() == 1 ? "Key" : "%d keys", static_cast<int>(keys.size()));
		ImGui::Separator();
		Anim::Keyframe& first = *keys.front().Key;

		// Same frame and track: each channel has its value
		const bool together = std::all_of(keys.begin(), keys.end(), [&](const Found& f) { return f.T == keys.front().T && std::abs(f.Key->Co.x - first.Co.x) < 0.01f; });
		float frame = first.Co.x;
		if (Number("Frame", frame, 0.25f, 0.0f, 1000000.0f, "%.1f")) {
			const std::vector<Track> from = m_Sequence->Tracks;
			MoveSelected(from, Snapped(frame) - first.Co.x);
			return;
		}
		if (together) {
			const PropertyDef* def = FindProperty(keys.front().T->Property);
			for (const Found& f : keys) {
				float value = f.Key->Co.y;
				ImGui::PushID(f.Channel);
				const char* name = def && f.Channel < def->Count() ? def->Channels[static_cast<size_t>(f.Channel)] : "Value";
				if (Number(name, value, def ? def->Step : 0.05f, def ? def->Min : 0.0f, def ? def->Max : 0.0f, "%.3f")) { Sequence::SetKey(*f.T, f.Channel, f.Key->Co.x, value, def && def->Steps()); Changed(); }
				ImGui::PopID();
			}
		}

		ImGui::TextDisabled("Interpolation");
		ImGui::SetNextItemWidth(-FLT_MIN);
		if (ImGui::BeginCombo("##interpolation", AnimEditor::InterpolationName(first.Interp))) {
			for (const auto i : AnimEditor::AllInterpolations())
				if (ImGui::Selectable(AnimEditor::InterpolationName(i), i == first.Interp)) ForSelectedKeys([i](Anim::FCurve&, Anim::Keyframe& k) { k.Interp = i; });
			ImGui::EndCombo();
		}
		if (first.Interp == Anim::Interpolation::Bezier) {
			ImGui::TextDisabled("Handles");
			ImGui::SetNextItemWidth(-FLT_MIN);
			if (ImGui::BeginCombo("##handles", AnimEditor::HandleTypeName(first.RightType))) {
				for (int i = 0; i <= static_cast<int>(Anim::HandleType::AutoClamped); i++) {
					const auto type = static_cast<Anim::HandleType>(i);
					if (ImGui::Selectable(AnimEditor::HandleTypeName(type), type == first.RightType)) ForSelectedKeys([type](Anim::FCurve&, Anim::Keyframe& k) { k.LeftType = k.RightType = type; });
				}
				ImGui::EndCombo();
			}
		}
		else if (first.Interp > Anim::Interpolation::Bezier) {
			ImGui::TextDisabled("Easing");
			ImGui::SetNextItemWidth(-FLT_MIN);
			if (ImGui::BeginCombo("##easing", AnimEditor::EasingName(first.Ease))) {
				for (int i = 0; i <= static_cast<int>(Anim::Easing::InOut); i++) {
					const auto ease = static_cast<Anim::Easing>(i);
					if (ImGui::Selectable(AnimEditor::EasingName(ease), ease == first.Ease)) ForSelectedKeys([ease](Anim::FCurve&, Anim::Keyframe& k) { k.Ease = ease; });
				}
				ImGui::EndCombo();
			}
		}
	}

}
