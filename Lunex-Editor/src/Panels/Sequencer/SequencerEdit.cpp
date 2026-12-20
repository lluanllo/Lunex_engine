#include "stpch.h"
#include "SequencerPanel.h"

#include "Assets/Animation/ActionAsset.h"
#include "Audio/AudioAsset.h"
#include "Cinematics/SequenceProperties.h"
#include "Editor/Selection/EntitySelection.h"
#include "Editor/Viewport/ViewportNavigation.h"
#include "Panels/BehaviorTreePanel.h"
#include "Panels/ContentBrowser/AssetFileTypes.h"
#include "Project/Project.h"
#include "Resources/Mesh/Model.h"
#include "Scene/Camera/EditorCamera.h"
#include "Scene/Components.h"
#include "Scene/Systems/AnimatorClips.h"

#include <algorithm>
#include <cmath>

// What the panel does to the sequence

namespace Lunex {

	using namespace Cinematics;
	using Anim::FCurve;

	namespace {
		constexpr float kSame = 0.01f;   // frames
		bool IsSelected(const Anim::Keyframe& k) { return (k.Select & Anim::KeySelect::Key) != 0; }
	}

	Entity SequencerPanel::EntityOf(uint32_t binding) {
		const auto scene = m_Scene.lock();
		if (!scene || !binding) return {};
		if (Player* player = Now()) return player->EntityOf(*scene, binding);
		const Binding* b = m_Sequence->FindBinding(binding);
		return b && b->Entity ? scene->GetEntityByUUID(UUID(b->Entity)) : Entity{};
	}

	// ============================================================================
	// KEYS
	// ============================================================================

	bool SequencerPanel::CurrentValues(const Track& track, float out[4]) {
		const PropertyDef* def = FindProperty(track.Property);
		if (!def) return false;
		if (!def->OfSequence()) {
			Entity entity = EntityOf(track.Binding);
			if (entity && def->Has(entity) && def->Get(entity, track.Param, out)) return true;
			if (entity && !def->NeedsParam) return false;
		}
		const float frame = Frame();
		const Player* player = Now();
		for (int c = 0; c < def->Count(); c++) {
			out[c] = def->OfSequence() ? def->Usual[static_cast<size_t>(c)] : 0.0f;
			if (const float* held = player ? player->Held(track.ID, c) : nullptr) out[c] = *held;
			else if (static_cast<size_t>(c) < track.Curves.size() && !track.Curves[static_cast<size_t>(c)].Keys.empty()) out[c] = track.Curves[static_cast<size_t>(c)].Evaluate(frame);
		}
		return true;
	}

	void SequencerPanel::KeyTrack(Track& track, int channel) {
		const PropertyDef* def = FindProperty(track.Property);
		float now[4] = {};
		if (!def || !CurrentValues(track, now)) return;
		for (int c = 0; c < def->Count(); c++)
			if (channel < 0 || channel == c) SetValue(track, c, now[c]);
	}

	void SequencerPanel::SetValue(Track& track, int channel, float value) {
		const PropertyDef* def = FindProperty(track.Property);
		if (!def) return;
		if (def->Max > def->Min) value = std::clamp(value, def->Min, def->Max);
		Sequence::SetKey(track, channel, Snapped(Frame()), value, def->Steps());
		if (Player* player = Now()) player->Release(track.ID, channel);
		Changed();
	}

	bool SequencerPanel::HasKeyAt(const Track& track, int channel, float frame) const {
		for (size_t c = 0; c < track.Curves.size(); c++) {
			if (channel >= 0 && static_cast<size_t>(channel) != c) continue;
			for (const Anim::Keyframe& k : track.Curves[c].Keys) if (std::abs(k.Co.x - frame) < 0.5f) return true;
		}
		return false;
	}

	void SequencerPanel::RemoveKeysAt(Track& track, int channel, float frame) {
		for (size_t c = 0; c < track.Curves.size(); c++) {
			if (channel >= 0 && static_cast<size_t>(channel) != c) continue;
			std::erase_if(track.Curves[c].Keys, [frame](const Anim::Keyframe& k) { return std::abs(k.Co.x - frame) < 0.5f; });
			track.Curves[c].RecalculateHandles();
		}
		Changed();
	}

	void SequencerPanel::KeyTransform(Entity entity) {
		if (!entity || !m_Editing) return;
		const uint32_t binding = Bind(entity);
		for (const char* property : { "Position", "Rotation" }) {
			Track* track = m_Sequence->FindTrack(binding, property);
			if (!track) AddProperty(binding, property);
			else KeyTrack(*track);
		}
		if (Track* scale = m_Sequence->FindTrack(binding, "Scale")) KeyTrack(*scale);
	}

	void SequencerPanel::JumpToKey(int direction) {
		const float now = Frame();
		float best = direction > 0 ? 1e9f : -1e9f;
		const auto look = [&](float f) { if (direction > 0 ? f > now + kSame && f < best : f < now - kSame && f > best) best = f; };
		const bool one = m_Sequence->FindTrack(m_Active) != nullptr;
		for (const Track& t : m_Sequence->Tracks) {
			if (one && t.ID != m_Active) continue;
			for (const FCurve& c : t.Curves) for (const Anim::Keyframe& k : c.Keys) look(k.Co.x);
			for (const Section& s : t.Sections) { look(s.Start); if (t.Type != TrackType::Event) look(s.End); }
		}
		if (std::abs(best) < 1e8f) Seek(best);
		else Seek(direction > 0 ? m_Sequence->Length : 0.0f);
	}

	// ============================================================================
	// NEW THINGS
	// ============================================================================

	uint32_t SequencerPanel::Bind(Entity entity) {
		if (!entity) return 0;
		const uint64_t id = static_cast<uint64_t>(entity.GetUUID());
		for (const Binding& b : m_Sequence->Bindings) if (b.Entity == id) return b.ID;
		std::string name = entity.GetName();
		for (int i = 2; m_Sequence->FindBinding(name); i++) name = entity.GetName() + " " + std::to_string(i);
		Changed();
		return m_Sequence->AddBinding(name, id).ID;
	}

	SequencerPanel::Track& SequencerPanel::AddProperty(uint32_t binding, const std::string& property, const std::string& param) {
		if (Track* has = m_Sequence->FindTrack(binding, property, param)) return *has;
		Track& track = m_Sequence->AddTrack(binding, TrackType::Property, property, param);
		if (const PropertyDef* def = FindProperty(property)) track.Curves.resize(static_cast<size_t>(def->Count()));
		m_Active = track.ID;
		m_Collapsed.erase(binding);
		KeyTrack(track);   // how it is now
		m_FitCurves = true;
		Changed();
		return track;
	}

	SequencerPanel::Section& SequencerPanel::NewSection(Track& track, float length) {
		const float start = Snapped(Frame());
		Section& s = m_Sequence->AddSection(track, start, start + std::max(length, 1.0f));
		m_Active = track.ID;
		ClearSelection();
		m_Sections = { s.ID };
		Changed();
		return s;
	}

	void SequencerPanel::AddCut(Entity camera) {
		if (!camera || !camera.HasComponent<CameraComponent>()) return;
		const uint32_t binding = Bind(camera);
		Track* track = m_Sequence->FindTrack(0u, TrackType::Camera);
		if (!track) track = &m_Sequence->AddTrack(0, TrackType::Camera);
		const float start = Snapped(Frame());
		// Up to the next cut, or what was left of the one there was
		float end = m_Sequence->Length;
		for (Section& s : track->Sections) {
			if (s.Start > start + kSame) { end = std::min(end, s.Start); continue; }
			if (s.End > start + kSame) { end = std::min(end, s.End); if (s.Start < start - kSame) { s.End = start; s.BlendOut = 0.0f; } else s.End = s.Start - 1.0f; }
		}
		std::erase_if(track->Sections, [](const Section& s) { return s.End < s.Start; });
		Section& s = NewSection(*track, end - start);
		s.Camera = binding;
	}

	void SequencerPanel::NewCamera() {
		const auto scene = m_Scene.lock();
		if (!scene || !m_View || !m_Editing) return;
		std::string name;
		for (int i = 1; name.empty() || m_Sequence->FindBinding(name); i++) name = "Shot Camera " + std::to_string(i);
		Entity camera = scene->CreateEntity(name);
		auto& c = camera.AddComponent<CameraComponent>();
		c.Primary = false;
		c.Camera.SetPerspectiveVerticalFOV(glm::radians(m_View->GetFieldOfView()));
		if (const auto& context = scene->GetContext(); context.ViewportWidth && context.ViewportHeight) c.Camera.SetViewportSize(context.ViewportWidth, context.ViewportHeight);
		ViewportNavigation::PlaceCamera(*m_View, *scene, camera);
		AddCut(camera);
	}

	void SequencerPanel::AddAnimation(Track& track, const std::string& clip) {
		Entity entity = EntityOf(track.Binding);
		float seconds = 1.0f;
		if (entity && entity.HasComponent<AnimatorComponent>() && entity.HasComponent<MeshComponent>())
			if (const auto& model = entity.GetComponent<MeshComponent>().MeshModel)
				if (const AnimatorClip found = AnimatorClips::ResolveName(*model, entity.GetComponent<AnimatorComponent>(), clip)) seconds = found.Duration;
		Section& s = NewSection(track, std::round(seconds * m_Sequence->FrameRate));
		s.Asset = clip;
	}

	void SequencerPanel::AddSound(Track& track, const std::string& sound) {
		float seconds = 0.0f;
		std::filesystem::path file = AudioAsset::Resolve(sound);
		if (AssetFileTypes::Extension(file) == ".luaudio")
			if (const auto asset = AudioAsset::GetOrLoad(file); asset && !asset->Clips.empty()) file = AudioAsset::Resolve(asset->Clips.front().Path);
		std::error_code ec;
		if (std::filesystem::is_regular_file(file, ec)) seconds = AudioDecoder::Duration(file);
		Section& s = NewSection(track, std::round((seconds > 0.0f ? seconds : 2.0f) * m_Sequence->FrameRate));
		s.Asset = sound;
	}

	void SequencerPanel::Drop(const std::filesystem::path& file, uint32_t binding, float frame) {
		const std::string ext = AssetFileTypes::Extension(file), stored = BehaviorTreePanel::Stored(file);
		Seek(std::max(frame, 0.0f));
		if (ext == ".luaudio" || AudioAsset::IsAudioFile(ext)) {
			Track* track = m_Sequence->FindTrack(binding, TrackType::Audio);
			AddSound(track ? *track : m_Sequence->AddTrack(binding, TrackType::Audio), stored);
		}
		else if ((ext == ".luanim" || ext == ".luaction") && binding) {
			Entity entity = EntityOf(binding);
			if (!entity || !entity.HasComponent<AnimatorComponent>()) return;
			Track* track = m_Sequence->FindTrack(binding, TrackType::Animation);
			AddAnimation(track ? *track : m_Sequence->AddTrack(binding, TrackType::Animation), stored);
		}
	}

	// ============================================================================
	// SELECTION
	// ============================================================================

	void SequencerPanel::ClearSelection() {
		m_Sections.clear();
		for (Track& t : m_Sequence->Tracks) for (FCurve& c : t.Curves) for (Anim::Keyframe& k : c.Keys) k.Select = 0;
	}

	void SequencerPanel::SelectAll(bool select) {
		ClearSelection();
		if (!select) return;
		for (Track& t : m_Sequence->Tracks) {
			if (m_Curves && t.ID != m_Active) continue;
			for (FCurve& c : t.Curves) for (Anim::Keyframe& k : c.Keys) k.Select = Anim::KeySelect::All;
			for (const Section& s : t.Sections) m_Sections.insert(s.ID);
		}
	}

	bool SequencerPanel::AnySelected() const {
		if (!m_Sections.empty()) return true;
		for (const Track& t : m_Sequence->Tracks) for (const FCurve& c : t.Curves) for (const Anim::Keyframe& k : c.Keys) if (IsSelected(k)) return true;
		return false;
	}

	void SequencerPanel::SelectKeys(Track& track, int channel, float frame, bool select) {
		for (size_t c = 0; c < track.Curves.size(); c++) {
			if (channel >= 0 && static_cast<size_t>(channel) != c) continue;
			for (Anim::Keyframe& k : track.Curves[c].Keys) if (std::abs(k.Co.x - frame) < kSame) k.Select = select ? static_cast<uint8_t>(Anim::KeySelect::All) : uint8_t(0);
		}
	}

	bool SequencerPanel::KeysSelected(const Track& track, int channel, float frame) const {
		for (size_t c = 0; c < track.Curves.size(); c++) {
			if (channel >= 0 && static_cast<size_t>(channel) != c) continue;
			for (const Anim::Keyframe& k : track.Curves[c].Keys) if (std::abs(k.Co.x - frame) < kSame && IsSelected(k)) return true;
		}
		return false;
	}

	void SequencerPanel::ForSelectedKeys(const std::function<void(FCurve&, Anim::Keyframe&)>& apply) {
		for (Track& t : m_Sequence->Tracks)
			for (FCurve& c : t.Curves) {
				bool any = false;
				for (Anim::Keyframe& k : c.Keys) if (IsSelected(k)) { apply(c, k); any = true; }
				if (any) c.RecalculateHandles();
			}
		Changed();
	}

	// ============================================================================
	// OPERATIONS
	// ============================================================================

	void SequencerPanel::DeleteSelected() {
		if (!AnySelected()) return;
		for (Track& t : m_Sequence->Tracks) {
			for (FCurve& c : t.Curves) if (std::erase_if(c.Keys, IsSelected)) c.RecalculateHandles();
			std::erase_if(t.Sections, [this](const Section& s) { return m_Sections.count(s.ID) > 0; });
		}
		m_Sections.clear();
		Changed();
	}

	void SequencerPanel::DuplicateSelected() {
		// The copies are the ones selected, a little later, ready to be dragged
		const float by = std::max(std::round(10.0f / std::max(m_Zoom, 0.1f)), 1.0f);
		bool any = false;
		std::set<uint32_t> copies;
		for (Track& t : m_Sequence->Tracks) {
			for (FCurve& c : t.Curves) {
				std::vector<Anim::Keyframe> added;
				for (Anim::Keyframe& k : c.Keys) {
					if (!IsSelected(k)) continue;
					Anim::Keyframe copy = k;
					copy.Co.x += by; copy.HandleLeft.x += by; copy.HandleRight.x += by;
					added.push_back(copy);
					k.Select = 0;
				}
				if (added.empty()) continue;
				any = true;
				c.Keys.insert(c.Keys.end(), added.begin(), added.end());
				c.SortKeys();
				c.RecalculateHandles();
			}
			const auto sections = t.Sections;
			for (const Section& s : sections) {
				if (!m_Sections.count(s.ID)) continue;
				Section copy = s;
				copy.ID = m_Sequence->NewID();
				const float move = t.Type == TrackType::Event ? by : s.Length();
				copy.Start += move; copy.End += move;
				copies.insert(copy.ID);
				t.Sections.push_back(copy);
				any = true;
			}
			t.SortSections();
		}
		m_Sections = copies;
		MergeKeys();
		if (any) Changed();
	}

	void SequencerPanel::CopySelected() {
		m_Clipboard.clear();
		m_ClipboardStart = 1e9f;
		for (const Track& t : m_Sequence->Tracks) {
			Track copy = t;
			bool any = false;
			for (FCurve& c : copy.Curves) {
				std::erase_if(c.Keys, [](const Anim::Keyframe& k) { return !IsSelected(k); });
				for (const Anim::Keyframe& k : c.Keys) { m_ClipboardStart = std::min(m_ClipboardStart, k.Co.x); any = true; }
			}
			std::erase_if(copy.Sections, [this](const Section& s) { return !m_Sections.count(s.ID); });
			for (const Section& s : copy.Sections) { m_ClipboardStart = std::min(m_ClipboardStart, s.Start); any = true; }
			if (any) m_Clipboard.push_back(std::move(copy));
		}
	}

	void SequencerPanel::Paste() {
		if (m_Clipboard.empty()) return;
		const float by = Snapped(Frame()) - m_ClipboardStart;
		ClearSelection();
		for (const Track& from : m_Clipboard) {
			Track* to = m_Sequence->FindTrack(from.ID);
			// One track copied, another of the same kind active: there
			if (Track* active = m_Sequence->FindTrack(m_Active); m_Clipboard.size() == 1 && active && active->Type == from.Type &&
				(from.Type != TrackType::Property || active->Curves.size() == from.Curves.size())) to = active;
			if (!to) continue;
			for (size_t c = 0; c < from.Curves.size(); c++) {
				if (to->Curves.size() <= c) to->Curves.resize(c + 1);
				for (Anim::Keyframe k : from.Curves[c].Keys) {
					k.Co.x += by; k.HandleLeft.x += by; k.HandleRight.x += by;
					k.Select = Anim::KeySelect::All;
					to->Curves[c].Keys.push_back(k);
				}
				to->Curves[c].SortKeys();
				to->Curves[c].RecalculateHandles();
			}
			for (Section s : from.Sections) {
				s.ID = m_Sequence->NewID();
				s.Start += by; s.End += by;
				m_Sections.insert(s.ID);
				to->Sections.push_back(s);
			}
			to->SortSections();
		}
		MergeKeys();
		Changed();
	}

	void SequencerPanel::SplitSections() {
		const float frame = Snapped(Frame());
		bool any = false;
		for (Track& t : m_Sequence->Tracks) {
			if (t.Type == TrackType::Event) continue;
			const auto sections = t.Sections;
			for (const Section& s : sections) {
				const bool wanted = m_Sections.empty() ? t.ID == m_Active : m_Sections.count(s.ID) > 0;
				if (!wanted || frame <= s.Start + kSame || frame >= s.End - kSame) continue;
				Section second = s;
				second.ID = m_Sequence->NewID();
				second.Start = frame;
				second.Offset += (frame - s.Start) / m_Sequence->FrameRate * s.Rate;
				second.BlendIn = 0.0f;
				if (Section* first = t.Find(s.ID)) { first->End = frame; first->BlendOut = 0.0f; }
				t.Sections.push_back(second);
				any = true;
			}
			t.SortSections();
		}
		if (any) Changed();
	}

	void SequencerPanel::MoveSelected(const std::vector<Track>& from, float frames) {
		// Nothing before frame 0
		float first = 1e9f;
		for (const Track& t : from) {
			for (const FCurve& c : t.Curves) for (const Anim::Keyframe& k : c.Keys) if (IsSelected(k)) first = std::min(first, k.Co.x);
			for (const Section& s : t.Sections) if (m_Sections.count(s.ID)) first = std::min(first, s.Start);
		}
		if (first > 1e8f) return;
		frames = std::max(Snapped(frames), -first);
		m_Sequence->Tracks = from;
		for (Track& t : m_Sequence->Tracks) {
			for (FCurve& c : t.Curves) {
				bool any = false;
				for (Anim::Keyframe& k : c.Keys) if (IsSelected(k)) { k.Co.x += frames; k.HandleLeft.x += frames; k.HandleRight.x += frames; any = true; }
				if (any) { c.SortKeys(); c.RecalculateHandles(); }
			}
			for (Section& s : t.Sections) if (m_Sections.count(s.ID)) { s.Start += frames; s.End += frames; }
			t.SortSections();
		}
		Changed();
	}

	void SequencerPanel::MergeKeys() {
		for (Track& t : m_Sequence->Tracks)
			for (FCurve& c : t.Curves) {
				std::vector<float> taken;
				for (const Anim::Keyframe& k : c.Keys) if (IsSelected(k)) taken.push_back(k.Co.x);
				if (taken.empty()) continue;
				const size_t before = c.Keys.size();
				std::erase_if(c.Keys, [&](const Anim::Keyframe& k) { return !IsSelected(k) && std::any_of(taken.begin(), taken.end(), [&](float f) { return std::abs(f - k.Co.x) < kSame; }); });
				if (c.Keys.size() != before) c.RecalculateHandles();
			}
	}

	// ============================================================================
	// VIEW
	// ============================================================================

	void SequencerPanel::FrameAll() {
		const float width = std::max(m_Canvas.X1 - m_Canvas.X0, 50.0f);
		const float length = std::max(m_Sequence->Length, 1.0f);
		m_Zoom = std::clamp(width / (length * 1.08f), 0.02f, 200.0f);
		m_ViewStart = -length * 0.04f;
	}

	void SequencerPanel::ZoomAt(float x, float factor) {
		const float frame = ToFrame(x);
		m_Zoom = std::clamp(m_Zoom * factor, 0.02f, 200.0f);
		m_ViewStart = frame - (x - m_Canvas.X0) / m_Zoom;
	}

}
