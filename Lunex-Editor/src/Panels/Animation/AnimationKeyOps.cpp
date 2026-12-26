#include "stpch.h"
#include "Panels/AnimationEditorPanel.h"
#include "Panels/Animation/AnimEditorCommon.h"

#include "Assets/Animation/ActionAsset.h"
#include "Animation/Curves/Action.h"
#include "UI/Controls/ContextMenu.h"

#include <algorithm>
#include <functional>
#include <cmath>

// Operations on the selected keys of the curves the Animation Editor shows (Dope Sheet and Graph
// Editor share them), and the grab / scale of keys and handles with the mouse or G / S.

namespace Lunex {

	using namespace Anim;
	using namespace AnimEditor;
	namespace Menu = UI::ContextMenu;
	using UI::Icon;

	namespace {
		bool Selected(const Anim::Keyframe& k) { return (k.Select & KeySelect::Key) != 0; }
		bool AnyPart(const Anim::Keyframe& k) { return k.Select != 0; }
		// In the order of KeyChoice
		constexpr Icon kChoiceIcons[] = { Icon::Timeline, Icon::Chart, Icon::Move, Icon::Record };
	}

	bool AnimationEditorPanel::AnySelected(const Target& t) const {
		if (!t.Action || m_Rows.empty()) return false;
		for (int c : RowCurves(m_Rows.front()))
			for (const Anim::Keyframe& k : t.Action->Data.Curves[c].Keys) if (AnyPart(k)) return true;
		return false;
	}

	void AnimationEditorPanel::Commit(Target& t, bool recalc) {
		if (!t.Action) return;
		if (recalc) for (FCurve& c : t.Action->Data.Curves) c.RecalculateHandles();
		t.Action->MarkEdited();
		if (!t.File.empty()) t.Action->SaveToFile(t.File);
	}

	void AnimationEditorPanel::SelectAll(Target& t, int mode) {
		if (!t.Action || m_Rows.empty()) return;
		for (int c : RowCurves(m_Rows.front())) {
			if (!CurveVisible(c)) continue;
			for (Anim::Keyframe& k : t.Action->Data.Curves[c].Keys) {
				if (mode == 0) k.Select = 0;
				else if (mode == 1) k.Select = KeySelect::All;
				else k.Select = Selected(k) ? 0 : KeySelect::All;
			}
		}
	}

	void AnimationEditorPanel::DeleteSelected(Target& t) {
		if (!t.Action || m_Rows.empty()) return;
		Action& action = t.Action->Data;
		bool removed = false;
		for (int c : RowCurves(m_Rows.front())) {
			if (!CurveVisible(c)) continue;
			auto& keys = action.Curves[c].Keys;
			const size_t before = keys.size();
			keys.erase(std::remove_if(keys.begin(), keys.end(), Selected), keys.end());
			removed |= keys.size() != before;
		}
		if (!removed) return;
		// Like Blender, curves left without keys (and without modifiers) go away
		const size_t count = action.Curves.size();
		action.Curves.erase(std::remove_if(action.Curves.begin(), action.Curves.end(),
			[](const FCurve& c) { return c.Keys.empty() && c.Modifiers.empty(); }), action.Curves.end());
		if (action.Curves.size() != count) m_ActiveCurve = -1;
		Commit(t);
	}

	void AnimationEditorPanel::DuplicateSelected(Target& t) {
		if (!t.Action || !AnySelected(t)) return;
		for (int c : RowCurves(m_Rows.front())) {
			if (!CurveVisible(c)) continue;
			auto& keys = t.Action->Data.Curves[c].Keys;
			std::vector<Anim::Keyframe> copies;
			for (Anim::Keyframe& k : keys) if (Selected(k)) { copies.push_back(k); k.Select = 0; }
			for (Anim::Keyframe& k : copies) k.Select = KeySelect::All;
			keys.insert(keys.end(), copies.begin(), copies.end());
			std::stable_sort(keys.begin(), keys.end(), [](const Anim::Keyframe& a, const Anim::Keyframe& b) { return a.Co.x < b.Co.x; });
		}
		t.Action->MarkEdited();
		BeginKeyTransform(t, KeyTransform::Move, true);
	}

	void AnimationEditorPanel::CopySelected(Target& t) {
		if (!t.Action || m_Rows.empty()) return;
		m_Clipboard.clear();
		float first = 1e30f;
		for (int c : RowCurves(m_Rows.front())) {
			if (!CurveVisible(c)) continue;
			const FCurve& curve = t.Action->Data.Curves[c];
			for (const Anim::Keyframe& k : curve.Keys) if (Selected(k)) {
				m_Clipboard.push_back({ curve.DataPath, curve.ArrayIndex, k });
				first = std::min(first, k.Co.x);
			}
		}
		m_ClipboardStart = first;
		m_Message = m_Clipboard.empty() ? "Nothing selected to copy" : (std::to_string(m_Clipboard.size()) + " keys copied");
	}

	void AnimationEditorPanel::Paste(Target& t) {
		if (!t.Action || m_Clipboard.empty()) return;
		SelectAll(t, 0);
		const float offset = std::round(CurrentFrame(t)) - m_ClipboardStart;
		Action& action = t.Action->Data;
		for (const ClipboardKey& ck : m_Clipboard) {
			const PropertyPath path = PropertyPath::Parse(ck.Path);
			FCurve& curve = action.FindOrAdd(ck.Path, ck.Index, path.BoneName);
			Anim::Keyframe k = ck.Key;
			k.Co.x += offset; k.HandleLeft.x += offset; k.HandleRight.x += offset;
			k.Select = KeySelect::All;
			const int i = curve.InsertKey(k.Co.x, k.Co.y);
			curve.Keys[i] = k;
		}
		action.InvalidateBindings();
		Commit(t);
	}

	void AnimationEditorPanel::InsertKeys(Target& t) {
		if (!t.Action || m_Rows.empty()) return;
		float frame = CurrentFrame(t);
		if (m_Snap) frame = std::round(frame);
		int count = 0;
		for (int c : RowCurves(m_Rows.front())) {
			if (!CurveVisible(c)) continue;
			FCurve& curve = t.Action->Data.Curves[c];
			curve.InsertKey(frame, curve.Evaluate(frame));
			count++;
		}
		m_Message = std::to_string(count) + " keys at frame " + std::to_string(int(std::round(frame)));
		Commit(t);
	}

	template<typename F>
	static void ForSelected(AnimationEditorPanel&, Action& action, const std::vector<int>& curves, F&& f) {
		for (int c : curves) for (Anim::Keyframe& k : action.Curves[c].Keys) if (k.Select & KeySelect::Key) f(k);
	}

	void AnimationEditorPanel::SetInterpolation(Target& t, Interpolation interp) {
		if (!t.Action || m_Rows.empty()) return;
		ForSelected(*this, t.Action->Data, RowCurves(m_Rows.front()), [&](Anim::Keyframe& k) { k.Interp = interp; });
		Commit(t);
	}
	void AnimationEditorPanel::SetEasing(Target& t, Easing ease) {
		if (!t.Action || m_Rows.empty()) return;
		ForSelected(*this, t.Action->Data, RowCurves(m_Rows.front()), [&](Anim::Keyframe& k) { k.Ease = ease; });
		Commit(t);
	}
	void AnimationEditorPanel::SetHandleType(Target& t, HandleType type) {
		if (!t.Action || m_Rows.empty()) return;
		ForSelected(*this, t.Action->Data, RowCurves(m_Rows.front()), [&](Anim::Keyframe& k) { k.LeftType = k.RightType = type; });
		Commit(t);
	}
	void AnimationEditorPanel::SetKeyType(Target& t, KeyType type) {
		if (!t.Action || m_Rows.empty()) return;
		ForSelected(*this, t.Action->Data, RowCurves(m_Rows.front()), [&](Anim::Keyframe& k) { k.Type = type; });
		Commit(t, false);
	}

	void AnimationEditorPanel::SetExtrapolation(Target& t, Extrapolation extrap, bool cyclic) {
		if (!t.Action || m_Rows.empty()) return;
		// The curves with selected keys, or the active one
		std::vector<int> curves;
		for (int c : RowCurves(m_Rows.front()))
			for (const Anim::Keyframe& k : t.Action->Data.Curves[c].Keys) if (Selected(k)) { curves.push_back(c); break; }
		if (curves.empty() && m_ActiveCurve >= 0) curves.push_back(m_ActiveCurve);
		for (int c : curves) {
			FCurve& curve = t.Action->Data.Curves[c];
			const bool hasCycles = !curve.Modifiers.empty() && curve.Modifiers.front().Type == FModifierType::Cycles;
			if (cyclic && !hasCycles) { FModifier m; m.Type = FModifierType::Cycles; curve.Modifiers.insert(curve.Modifiers.begin(), m); }
			if (!cyclic) {
				if (hasCycles) curve.Modifiers.erase(curve.Modifiers.begin());
				curve.Extrap = extrap;
			}
		}
		Commit(t);
	}

	void AnimationEditorPanel::KeyItems(Target& t, KeyChoice choice) {
		const Icon icon = kChoiceIcons[int(choice)];
		switch (choice) {
		case KeyChoice::Interpolation: for (auto i : AllInterpolations()) if (Menu::Item(InterpolationName(i), icon)) SetInterpolation(t, i); break;
		case KeyChoice::Easing: for (int i = 0; i < 4; i++) if (Menu::Item(EasingName(Easing(i)), icon)) SetEasing(t, Easing(i)); break;
		case KeyChoice::Handle: for (int i = 0; i < 5; i++) if (Menu::Item(HandleTypeName(HandleType(i)), icon)) SetHandleType(t, HandleType(i)); break;
		case KeyChoice::Type: for (int i = 0; i < 6; i++) if (Menu::Item(KeyTypeName(KeyType(i)), icon)) SetKeyType(t, KeyType(i)); break;
		}
	}

	void AnimationEditorPanel::KeySubmenu(Target& t, KeyChoice choice, const char* label) {
		if (!Menu::BeginSubmenu(label, kChoiceIcons[int(choice)])) return;
		KeyItems(t, choice);
		Menu::EndSubmenu();
	}

	void AnimationEditorPanel::KeyMenus(Target& t) {
		const auto menu = [&](const char* id, const char* title, KeyChoice choice) {
			if (!Menu::Begin(id)) return;
			Menu::Section(title);
			KeyItems(t, choice);
			Menu::End();
		};
		menu("##KeyInterp", "Interpolation", KeyChoice::Interpolation);
		menu("##KeyEase", "Easing", KeyChoice::Easing);
		menu("##KeyHandles", "Handle Type", KeyChoice::Handle);
		menu("##KeyType", "Keyframe Type", KeyChoice::Type);
		if (Menu::Begin("##KeyExtrap")) {
			Menu::Section("Extrapolation");
			if (Menu::Item("Constant Extrapolation", Icon::JumpEnd)) SetExtrapolation(t, Extrapolation::Constant, false);
			if (Menu::Item("Linear Extrapolation", Icon::Forward)) SetExtrapolation(t, Extrapolation::Linear, false);
			if (Menu::Item("Make Cyclic (F-Modifier)", Icon::Loop)) SetExtrapolation(t, Extrapolation::Constant, true);
			if (Menu::Item("Clear Cyclic (F-Modifier)", Icon::Close)) SetExtrapolation(t, Extrapolation::Constant, false);
			Menu::End();
		}
	}

	// ============================================================================
	// GRAB / SCALE
	// ============================================================================

	void AnimationEditorPanel::BeginKeyTransform(Target& t, KeyTransform mode, bool modal) {
		if (!t.Action || m_Rows.empty()) return;
		m_TransformStart.clear();
		glm::vec2 lo(1e30f), hi(-1e30f);
		for (int c : RowCurves(m_Rows.front())) {
			if (!CurveVisible(c)) continue;
			const FCurve& curve = t.Action->Data.Curves[c];
			bool any = false;
			float scale = 1.0f, offset = 0.0f;
			if (m_Normalize && m_View == View::Graph) CurveNormalization(curve, scale, offset);
			for (const Anim::Keyframe& k : curve.Keys) if (AnyPart(k)) {
				any = true;
				const glm::vec2 p(k.Co.x, k.Co.y * scale + offset);
				lo = glm::min(lo, p); hi = glm::max(hi, p);
			}
			if (any || (mode == KeyTransform::MoveHandle && c == m_DragHandleCurve)) m_TransformStart.push_back({ c, curve.Keys });
		}
		if (m_TransformStart.empty()) return;
		m_Transform = mode;
		m_TransformModal = modal;
		m_TransformStartMouse = ImGui::GetIO().MousePos;
		m_AxisLock = m_View == View::Graph ? 0 : 1;
		// Scale: about the current frame in the Dope Sheet, about the selection's middle in the Graph Editor
		m_TransformPivot = m_View == View::Graph ? (lo + hi) * 0.5f : glm::vec2(CurrentFrame(t), 0.0f);
	}

	void AnimationEditorPanel::UpdateKeyTransform(Target& t) {
		if (!t.Action) { m_Transform = KeyTransform::None; return; }
		ImGuiIO& io = ImGui::GetIO();
		// End: release of the drag, or a click / Enter for G and S; cancel: Esc or right click
		if (m_TransformModal) {
			if (ImGui::IsKeyPressed(ImGuiKey_Escape) || ImGui::IsMouseClicked(ImGuiMouseButton_Right)) { EndKeyTransform(t, false); return; }
			if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) || ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter)) { EndKeyTransform(t, true); return; }
			if (m_View == View::Graph) {
				if (ImGui::IsKeyPressed(ImGuiKey_X)) m_AxisLock = m_AxisLock == 1 ? 0 : 1;
				if (ImGui::IsKeyPressed(ImGuiKey_Y)) m_AxisLock = m_AxisLock == 2 ? 0 : 2;
			}
		}
		else if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) { EndKeyTransform(t, true); return; }

		const ImVec2 mouse = io.MousePos;
		float dx = (mouse.x - m_TransformStartMouse.x) / m_PixelsPerFrame;
		float dy = -(mouse.y - m_TransformStartMouse.y) / m_PixelsPerValue;
		if (m_AxisLock == 1) dy = 0.0f;
		if (m_AxisLock == 2) dx = 0.0f;
		const bool snap = m_Snap && !io.KeyCtrl;
		if (snap && m_Transform == KeyTransform::Move) dx = std::round(dx);

		// Scale factors from the mouse's distance to the pivot
		float sx = 1.0f, sy = 1.0f;
		if (m_Transform == KeyTransform::Scale) {
			const float px = FrameToX(m_TransformPivot.x), py = ValueToY(m_TransformPivot.y);
			const float startX = m_TransformStartMouse.x - px, startY = m_TransformStartMouse.y - py;
			if (std::abs(startX) > 2.0f && m_AxisLock != 2) sx = (mouse.x - px) / startX;
			if (m_View == View::Graph && std::abs(startY) > 2.0f && m_AxisLock != 1) sy = (mouse.y - py) / startY;
			if (m_View != View::Graph) sy = 1.0f;
		}

		for (const KeySnapshot& snap0 : m_TransformStart) {
			FCurve& curve = t.Action->Data.Curves[snap0.Curve];
			curve.Keys = snap0.Keys;
			float scale = 1.0f, offset = 0.0f;
			if (m_Normalize && m_View == View::Graph) CurveNormalization(curve, scale, offset);
			const float dv = m_View == View::Graph ? dy / scale : 0.0f;
			if (m_Transform == KeyTransform::MoveHandle) {
				if (snap0.Curve != m_DragHandleCurve || m_DragHandleKey < 0 || m_DragHandleKey >= int(curve.Keys.size())) continue;
				Anim::Keyframe& k = curve.Keys[m_DragHandleKey];
				glm::vec2 h(XToFrame(mouse.x), (YToValue(mouse.y) - offset) / scale);
				// A dragged automatic handle becomes aligned, a vector one free (like Blender)
				auto convert = [](HandleType& type) {
					if (type == HandleType::Auto || type == HandleType::AutoClamped) type = HandleType::Aligned;
					else if (type == HandleType::Vector) type = HandleType::Free;
				};
				glm::vec2& moved = m_DragHandleSide == 1 ? k.HandleLeft : k.HandleRight;
				glm::vec2& other = m_DragHandleSide == 1 ? k.HandleRight : k.HandleLeft;
				HandleType& movedType = m_DragHandleSide == 1 ? k.LeftType : k.RightType;
				HandleType& otherType = m_DragHandleSide == 1 ? k.RightType : k.LeftType;
				// The left handle stays left of its key, the right one right of it
				if (m_DragHandleSide == 1) h.x = std::min(h.x, k.Co.x); else h.x = std::max(h.x, k.Co.x);
				convert(movedType);
				if (movedType == HandleType::Aligned) convert(otherType);
				moved = h;
				if (movedType == HandleType::Aligned && otherType == HandleType::Aligned) {
					const glm::vec2 dir = k.Co - h;
					const float len = glm::length(other - k.Co);
					if (glm::length(dir) > 1e-6f) other = k.Co + glm::normalize(dir) * len;
				}
				curve.RecalculateHandles();
				continue;
			}
			for (Anim::Keyframe& k : curve.Keys) {
				if (!AnyPart(k)) continue;
				const bool whole = Selected(k);
				auto move = [&](glm::vec2& p) {
					if (m_Transform == KeyTransform::Move) { p.x += dx; p.y += dv; }
					else {
						p.x = m_TransformPivot.x + (p.x - m_TransformPivot.x) * sx;
						if (m_View == View::Graph) {
							const float shown = p.y * scale + offset;
							p.y = ((m_TransformPivot.y + (shown - m_TransformPivot.y) * sy) - offset) / scale;
						}
					}
				};
				if (whole) {
					move(k.Co); move(k.HandleLeft); move(k.HandleRight);
					if (snap && m_Transform == KeyTransform::Scale) {
						const float d = std::round(k.Co.x) - k.Co.x;
						k.Co.x += d; k.HandleLeft.x += d; k.HandleRight.x += d;
					}
				}
				else {
					if (k.Select & KeySelect::Left) move(k.HandleLeft);
					if (k.Select & KeySelect::Right) move(k.HandleRight);
				}
			}
			curve.RecalculateHandles();
		}
		t.Action->MarkEdited();
	}

	void AnimationEditorPanel::EndKeyTransform(Target& t, bool apply) {
		if (t.Action) {
			if (!apply) {
				for (const KeySnapshot& s : m_TransformStart) t.Action->Data.Curves[s.Curve].Keys = s.Keys;
				t.Action->MarkEdited();
			}
			else {
				// Keys moved onto others replace them (Blender merges keys on the same frame)
				for (const KeySnapshot& s : m_TransformStart) {
					auto& keys = t.Action->Data.Curves[s.Curve].Keys;
					std::vector<Anim::Keyframe> kept;
					for (const Anim::Keyframe& k : keys) {
						if (!Selected(k)) {
							const bool covered = std::any_of(keys.begin(), keys.end(), [&](const Anim::Keyframe& o) { return Selected(o) && std::abs(o.Co.x - k.Co.x) < 0.01f; });
							if (covered) continue;
						}
						kept.push_back(k);
					}
					keys = std::move(kept);
				}
				Commit(t);
			}
		}
		m_Transform = KeyTransform::None;
		m_TransformStart.clear();
		m_DragHandleCurve = m_DragHandleKey = -1;
	}

}
