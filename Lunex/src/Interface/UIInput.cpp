#include "stpch.h"
#include "UIItems.h"
#include "UILayout.h"
#include "UIText.h"

#include "Audio/AudioEngine.h"
#include "Core/Input.h"
#include "Input/Gamepad.h"

#include <algorithm>
#include <cmath>

// Reactions: pointer, typing, and moving the focus with the keyboard or a gamepad

namespace Lunex::GameUI {

	Focus& FocusState() { static Focus focus; return focus; }

	PopupBox DropdownBox(const Item& item, const UISystem::View& view) {
		PopupBox box;
		const int count = static_cast<int>(OptionsOf(*item.E).size());
		const float gap = 4.0f * item.Unit, bottom = view.Min.y + view.Size.y;
		box.Row = std::max(item.Rect.w, 1.0f);
		box.Shown = std::min(count, 8);
		const float below = bottom - (item.Rect.y + item.Rect.w + gap), above = item.Rect.y - gap - view.Min.y;
		const bool down = below >= box.Row * static_cast<float>(box.Shown) || below >= above;
		box.Shown = std::clamp(box.Shown, std::min(count, 1), std::max(static_cast<int>((down ? below : above) / box.Row), 1));
		const float height = box.Row * static_cast<float>(box.Shown);
		box.Rect = { item.Rect.x, down ? item.Rect.y + item.Rect.w + gap : item.Rect.y - gap - height, item.Rect.z, height };
		return box;
	}

	namespace {

		constexpr float kFirstRepeat = 0.4f, kRepeat = 0.12f, kDragStart = 5.0f;

		struct Keys { bool Up = false, Down = false, Left = false, Right = false, Submit = false, Cancel = false, Next = false, Previous = false; };

		// A direction of the pad: once, then repeated while it is held
		struct Repeat {
			float Time = -1.0f;
			bool Fire(bool down, float dt) {
				if (!down) { Time = -1.0f; return false; }
				if (Time < 0.0f) { Time = kFirstRepeat; return true; }
				Time -= dt;
				if (Time > 0.0f) return false;
				Time = kRepeat;
				return true;
			}
		};

		Keys ReadKeys(bool reach) {
			static Repeat up, down, left, right, a, b;
			static bool wasA = false, wasB = false;
			const float dt = ImGui::GetIO().DeltaTime;
			const glm::vec2 stick = Gamepad::Stick();
			const bool padA = Gamepad::IsDown(GamepadButton::A), padB = Gamepad::IsDown(GamepadButton::B);
			Keys k;
			k.Up = up.Fire(Gamepad::IsDown(GamepadButton::Up) || stick.y > 0.6f, dt);
			k.Down = down.Fire(Gamepad::IsDown(GamepadButton::Down) || stick.y < -0.6f, dt);
			k.Left = left.Fire(Gamepad::IsDown(GamepadButton::Left) || stick.x < -0.6f, dt);
			k.Right = right.Fire(Gamepad::IsDown(GamepadButton::Right) || stick.x > 0.6f, dt);
			k.Submit = padA && !wasA;
			k.Cancel = padB && !wasB;
			wasA = padA;
			wasB = padB;
			if (!reach) return {};
			k.Up |= ImGui::IsKeyPressed(ImGuiKey_UpArrow);
			k.Down |= ImGui::IsKeyPressed(ImGuiKey_DownArrow);
			k.Left |= ImGui::IsKeyPressed(ImGuiKey_LeftArrow);
			k.Right |= ImGui::IsKeyPressed(ImGuiKey_RightArrow);
			k.Submit |= ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false) || ImGui::IsKeyPressed(ImGuiKey_Space, false);
			k.Cancel |= ImGui::IsKeyPressed(ImGuiKey_Escape, false);
			const bool tab = ImGui::IsKeyPressed(ImGuiKey_Tab) && !ImGui::GetIO().KeyCtrl && !ImGui::GetIO().KeyAlt;
			k.Next = tab && !ImGui::GetIO().KeyShift;
			k.Previous = tab && ImGui::GetIO().KeyShift;
			return k;
		}

		void PlaySoundOf(const std::string& sound) {
			if (sound.empty()) return;
			AudioPlayParams params;
			params.Spatial = AudioSpatial{};   // flat, and heard in a paused game
			params.Bus = "UI";
			AudioEngine::Play(sound, params);
		}

		size_t PreviousChar(const std::string& s, size_t at) { if (at) do at--; while (at && (static_cast<unsigned char>(s[at]) & 0xC0) == 0x80); return at; }
		size_t NextChar(const std::string& s, size_t at) { if (at < s.size()) do at++; while (at < s.size() && (static_cast<unsigned char>(s[at]) & 0xC0) == 0x80); return at; }
		size_t Length(const std::string& s) { return static_cast<size_t>(std::count_if(s.begin(), s.end(), [](unsigned char c) { return (c & 0xC0) != 0x80; })); }

		struct Reactor {
			Scene& S;
			std::vector<Item>& Items;
			const UISystem::View& V;
			float Dt;
			std::vector<UISystem::Action>& Actions;
			Focus& F = FocusState();
			bool TypingWas = false;

			Item& At(int i) { return Items[static_cast<size_t>(i)]; }
			int Count() const { return static_cast<int>(Items.size()); }
			int Find(uint64_t id) const { for (int i = 0; i < Count(); i++) if (id && Items[static_cast<size_t>(i)].ID == id) return i; return -1; }

			// ---- What an element does ----

			void Changed(Item& item) {
				Element& e = *item.E;
				e.Changed = true;
				const std::string& name = e.ValueBinding;
				if (name.empty() || !UIData::Has(name)) return;
				if (e.Type == ET::InputField) UIData::Set(name, e.Text);
				else UIData::Set(name, e.Type == ET::Toggle ? (e.Checked ? 1.0 : 0.0) : e.Type == ET::Dropdown ? static_cast<double>(e.Selected) : static_cast<double>(e.Value));
			}

			void SetSlider(Item& item, float value) {
				Element& e = *item.E;
				if (e.Step > 0.0f) value = e.MinValue + std::round((value - e.MinValue) / e.Step) * e.Step;
				value = std::clamp(value, std::min(e.MinValue, e.MaxValue), std::max(e.MinValue, e.MaxValue));
				if (value == e.Value) return;
				e.Value = value;
				Changed(item);
			}

			void Click(Item& item) {
				Element& e = *item.E;
				e.Clicked = true;
				PlaySoundOf(e.ClickSound);
				if (e.Type == ET::Toggle) { e.Checked = !e.Checked; Changed(item); }
				using CA = Element::ClickAction;
				Element* target = e.Action == CA::ShowElement || e.Action == CA::HideElement || e.Action == CA::ToggleElement ? UISystem::Find(S, e.ActionTarget) : nullptr;
				// What belongs to the interface is solved here; the rest, by the application
				switch (e.Action) {
					case CA::None: break;
					case CA::ShowElement: if (target) target->Visible = true; break;
					case CA::HideElement: if (target) target->Visible = false; break;
					case CA::ToggleElement: if (target) target->Visible = !target->Visible; break;
					case CA::SetLanguage: Localization::SetLanguage(e.ActionTarget); break;
					case CA::SetVariable: {
						const size_t equal = e.ActionTarget.find('=');
						if (equal == std::string::npos) break;
						std::string name = e.ActionTarget.substr(0, equal);
						name.erase(0, name.find_first_not_of(" \t"));
						name.erase(name.find_last_not_of(" \t") + 1);
						bool ok = false;
						const double v = UIData::Evaluate(e.ActionTarget.substr(equal + 1), &ok);
						if (ok && !name.empty()) UIData::Set(name, v);
						break;
					}
					default: Actions.push_back({ e.Action, e.ActionTarget }); break;
				}
			}

			void Open(Item& item) {
				Element& e = *item.E;
				const int count = static_cast<int>(OptionsOf(e).size());
				if (!count) return;
				e.Editing = true;
				SetHot(item, std::clamp(e.Selected, 0, count - 1));
			}

			// Dropdown: ScrollTo.y is the option under the pointer, Scroll.y the first one shown
			void SetHot(Item& item, int option) {
				const int shown = DropdownBox(item, V).Shown;
				item.E->ScrollTo.y = static_cast<float>(option);
				item.E->Scroll.y = std::clamp(item.E->Scroll.y, static_cast<float>(option - shown + 1), static_cast<float>(option));
			}

			void Choose(Item& item, int option) {
				Element& e = *item.E;
				e.Editing = false;
				PlaySoundOf(e.ClickSound);
				if (option == e.Selected || option < 0 || option >= static_cast<int>(OptionsOf(e).size())) return;
				e.Selected = option;
				Changed(item);
			}

			// ---- Pointer ----

			int Pointer(bool& over) {
				const ImVec2 m = ImGui::GetIO().MousePos;
				const glm::vec2 mouse(m.x, m.y);
				const bool pressed = ImGui::IsMouseClicked(ImGuiMouseButton_Left), released = ImGui::IsMouseReleased(ImGuiMouseButton_Left), down = ImGui::IsMouseDown(ImGuiMouseButton_Left);
				const float wheel = ImGui::GetIO().MouseWheel;
				if (pressed) F.Show = false;
				if (pressed || ImGui::GetIO().MouseDelta.x != 0.0f || ImGui::GetIO().MouseDelta.y != 0.0f) F.ByKeys = false;

				// An open list takes everything
				for (Item& item : Items) {
					if (item.E->Type != ET::Dropdown || !item.E->Editing) continue;
					over = true;
					const PopupBox box = DropdownBox(item, V);
					const glm::vec2 p = item.ToLocal(mouse);
					const int count = static_cast<int>(OptionsOf(*item.E).size());
					if (wheel != 0.0f) item.E->Scroll.y = std::clamp(item.E->Scroll.y - wheel, 0.0f, static_cast<float>(std::max(count - box.Shown, 0)));
					const bool inside = p.x >= box.Rect.x && p.x < box.Rect.x + box.Rect.z && p.y >= box.Rect.y && p.y < box.Rect.y + box.Rect.w;
					const int option = static_cast<int>(item.E->Scroll.y) + static_cast<int>((p.y - box.Rect.y) / box.Row);
					if (inside && (ImGui::GetIO().MouseDelta.x != 0.0f || ImGui::GetIO().MouseDelta.y != 0.0f || wheel != 0.0f || pressed)) item.E->ScrollTo.y = static_cast<float>(option);
					if (pressed) { if (inside) Choose(item, option); else item.E->Editing = false; }
					return -1;
				}

				// The topmost element under the pointer; what is solid hides what is behind it
				int hot = -1, under = -1;
				for (int i = Count() - 1; i >= 0; i--) {
					Item& item = At(i);
					if (item.Leaving || item.E->Drag != glm::vec2(0.0f) || !item.Contains(mouse)) continue;
					if (under < 0) under = i;
					if (item.Widget()) { hot = i; break; }
					if (item.E->DropTarget && item.Enabled) { hot = i; break; }
					if ((item.E->Type == ET::Panel || item.E->Type == ET::ScrollView) && item.E->Color.a > 0.01f) break;
				}

				Scrolling(mouse, under, wheel, pressed, down);
				over = hot >= 0;
				const bool menu = std::any_of(Items.begin(), Items.end(), [](const Item& i) { return i.E->FocusFirst; });
				if (pressed) for (Item& item : Items) if (item.E->Type == ET::InputField) item.E->Editing = false;

				for (int i = 0; i < Count(); i++) {
					Item& item = At(i);
					Element& e = *item.E;
					e.Hovered = i == hot;
					e.HoverTime = i == under || (under >= 0 && i < under && i == hot) ? e.HoverTime + ImGui::GetIO().DeltaTime : 0.0f;
					if (!item.Widget()) { if (e.Type != ET::ScrollView) e.Pressed = false; continue; }
					if (e.Hovered && pressed) {
						e.Pressed = true;
						if (menu || e.Type == ET::InputField) SetFocus(i);
						if (e.Type == ET::InputField) { e.Editing = true; e.Caret = CaretAt(item, mouse); }
					}
					if (e.Pressed && e.Type == ET::Slider)
						SetSlider(item, e.MinValue + std::clamp((item.ToLocal(mouse).x - item.Rect.x) / std::max(item.Rect.z, 1.0f), 0.0f, 1.0f) * (e.MaxValue - e.MinValue));
					if (e.Pressed && e.Draggable && down) {
						const ImVec2 d = ImGui::GetMouseDragDelta(ImGuiMouseButton_Left, kDragStart);
						if (d.x != 0.0f || d.y != 0.0f) e.Drag = { d.x, d.y };
					}
					if (e.Pressed && released) {
						e.Pressed = false;
						if (e.Drag != glm::vec2(0.0f)) Drop(item, hot);
						else if (e.Hovered) { if (e.Type == ET::Dropdown) Open(item); else Click(item); }
					}
					if (!down) { e.Pressed = false; e.Drag = glm::vec2(0.0f); }
				}
				if (pressed && hot < 0) SetFocus(-1);
				return hot;
			}

			void Drop(Item& item, int hot) {
				item.E->Drag = glm::vec2(0.0f);
				// The target under the pointer, or the one that holds what is under it
				for (int i = hot; i >= 0; i = At(i).Parent) {
					if (!At(i).E->DropTarget || At(i).ID == item.ID) continue;
					At(i).E->Dropped = Entity{ item.Handle, &S }.GetComponent<TagComponent>().Tag;
					return;
				}
			}

			void Scrolling(const glm::vec2& mouse, int under, float wheel, bool pressed, bool down) {
				static uint64_t dragged = 0;
				static float grab = 0.0f;
				if (!down) dragged = 0;
				for (Item& item : Items) {
					glm::vec4 track, knob;
					if (!ScrollBar(item, track, knob)) continue;
					Element& e = *item.E;
					const glm::vec2 p = item.ToLocal(mouse);
					const float room = std::max(track.w - knob.w, 1.0f), range = e.Content.y - item.Rect.w / item.Unit;
					if (pressed && item.Contains(mouse) && p.x >= track.x - 4.0f * item.Unit && p.y >= track.y && p.y < track.y + track.w) {
						dragged = item.ID;
						const bool onKnob = p.y >= knob.y && p.y < knob.y + knob.w;
						grab = onKnob ? p.y - knob.y : knob.w * 0.5f;
					}
					e.Pressed = dragged == item.ID;
					if (e.Pressed) e.Scroll.y = e.ScrollTo.y = std::clamp((p.y - grab - track.y) / room, 0.0f, 1.0f) * range;
				}
				if (wheel == 0.0f) return;
				for (int i = under; i >= 0; i = At(i).Parent) {
					Element& e = *At(i).E;
					const float range = e.Content.y - At(i).Rect.w / At(i).Unit;
					if (e.Type != ET::ScrollView || range <= 0.5f) continue;
					e.ScrollTo.y = std::clamp(e.ScrollTo.y - wheel * 90.0f, 0.0f, range);
					return;
				}
			}

			int CaretAt(const Item& item, const glm::vec2& mouse) {
				const Element& e = *item.E;
				ImFont* font = FontOf(e);
				const float size = std::max(e.FontSize * item.Unit, 1.0f), width = item.Rect.z - 20.0f * item.Unit, all = font->CalcTextSizeA(size, FLT_MAX, 0.0f, e.Text.c_str()).x;
				const float x = item.ToLocal(mouse).x - item.Rect.x - TextMargin(e).x * item.Unit - std::max(width - all, 0.0f) * static_cast<float>(e.TextAlign) * 0.5f;
				size_t at = 0;
				while (at < e.Text.size() && font->CalcTextSizeA(size, FLT_MAX, 0.0f, e.Text.c_str(), e.Text.c_str() + NextChar(e.Text, at)).x <= x + size * 0.2f) at = NextChar(e.Text, at);
				return static_cast<int>(at);
			}

			// ---- Typing ----

			void Insert(Element& e, const std::string& text, bool& changed) {
				for (size_t i = 0; i < text.size();) {
					const size_t end = NextChar(text, i);
					const std::string c = text.substr(i, end - i);
					i = end;
					if (c.size() == 1 && static_cast<unsigned char>(c[0]) < 32) continue;
					if (e.NumbersOnly && (c.size() > 1 || !(std::isdigit(static_cast<unsigned char>(c[0])) || c[0] == '.' || c[0] == '-'))) continue;
					if (e.MaxLength > 0 && Length(e.Text) >= static_cast<size_t>(e.MaxLength)) return;
					e.Text.insert(static_cast<size_t>(e.Caret), c);
					e.Caret += static_cast<int>(c.size());
					changed = true;
				}
			}

			void Type(Item& item) {
				Element& e = *item.E;
				ImGuiIO& io = ImGui::GetIO();
				io.WantTextInput = true;
				if (e.Caret < 0 || e.Caret > static_cast<int>(e.Text.size())) e.Caret = static_cast<int>(e.Text.size());
				size_t at = static_cast<size_t>(e.Caret);
				bool changed = false;
				if (!io.KeyCtrl || io.KeyAlt)
					for (ImWchar c : io.InputQueueCharacters) {
						if (c < 32 || c == 127) continue;
						char utf8[5] = {};
						if (c < 0x80) utf8[0] = static_cast<char>(c);
						else if (c < 0x800) { utf8[0] = static_cast<char>(0xC0 | (c >> 6)); utf8[1] = static_cast<char>(0x80 | (c & 0x3F)); }
						else { utf8[0] = static_cast<char>(0xE0 | (c >> 12)); utf8[1] = static_cast<char>(0x80 | ((c >> 6) & 0x3F)); utf8[2] = static_cast<char>(0x80 | (c & 0x3F)); }
						Insert(e, utf8, changed);
					}
				else if (ImGui::IsKeyPressed(ImGuiKey_V)) { if (const char* clip = ImGui::GetClipboardText()) Insert(e, clip, changed); }
				else if (!e.Password && (ImGui::IsKeyPressed(ImGuiKey_C, false) || ImGui::IsKeyPressed(ImGuiKey_X, false))) {
					ImGui::SetClipboardText(e.Text.c_str());
					if (ImGui::IsKeyPressed(ImGuiKey_X, false)) { e.Text.clear(); e.Caret = 0; changed = true; }
				}
				at = static_cast<size_t>(e.Caret);
				if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow)) at = PreviousChar(e.Text, at);
				if (ImGui::IsKeyPressed(ImGuiKey_RightArrow)) at = NextChar(e.Text, at);
				if (ImGui::IsKeyPressed(ImGuiKey_Home)) at = 0;
				if (ImGui::IsKeyPressed(ImGuiKey_End)) at = e.Text.size();
				if (ImGui::IsKeyPressed(ImGuiKey_Backspace) && at > 0) { const size_t from = PreviousChar(e.Text, at); e.Text.erase(from, at - from); at = from; changed = true; }
				if (ImGui::IsKeyPressed(ImGuiKey_Delete) && at < e.Text.size()) { e.Text.erase(at, NextChar(e.Text, at) - at); changed = true; }
				e.Caret = static_cast<int>(at);
				item.Text = e.Text;
				if (changed) Changed(item);
				if (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false)) { e.Editing = false; e.Submitted = true; }
				if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) e.Editing = false;
			}

			// ---- Focus ----

			void SetFocus(int index) {
				F.ID = index >= 0 ? At(index).ID : 0;
				for (int i = 0; i < Count(); i++) {
					Element& e = *At(i).E;
					if (e.Focused && i != index && e.Type != ET::Dropdown) e.Editing = false;
					e.Focused = i == index;
				}
			}

			void Reveal(int index) {
				const Item& item = At(index);
				for (int i = item.Parent; i >= 0; i = At(i).Parent) {
					Element& e = *At(i).E;
					if (e.Type != ET::ScrollView) continue;
					const float view = At(i).Rect.w / At(i).Unit, top = (item.Rect.y - At(i).Rect.y) / item.Unit + e.Scroll.y, bottom = top + item.Rect.w / item.Unit;
					const float range = std::max(e.Content.y - view, 0.0f);
					if (top - 10.0f < e.ScrollTo.y) e.ScrollTo.y = std::clamp(top - 10.0f, 0.0f, range);
					else if (bottom + 10.0f > e.ScrollTo.y + view) e.ScrollTo.y = std::clamp(bottom + 10.0f - view, 0.0f, range);
				}
			}

			void MoveFocus(const Keys& k) {
				int focused = Find(F.ID);
				Element& e = *At(focused).E;
				const std::string& named = k.Up ? e.NavUp : k.Down ? e.NavDown : k.Left ? e.NavLeft : e.NavRight;
				int next = -1;
				const bool tab = k.Next || k.Previous;
				if (!tab && !named.empty())
					for (int i = 0; i < Count(); i++) if (At(i).Widget() && Entity{ At(i).Handle, &S }.GetComponent<TagComponent>().Tag == named) { next = i; break; }
				if (next < 0) {
					// The widgets of its canvas
					std::vector<int> list;
					std::vector<glm::vec4> rects;
					int from = -1;
					for (int i = 0; i < Count(); i++) {
						if (!At(i).Enabled || At(i).Leaving || !At(i).E->IsWidget() || At(i).Canvas != At(focused).Canvas) continue;
						if (i == focused) from = static_cast<int>(list.size());
						list.push_back(i);
						rects.push_back(At(i).Rect);
					}
					if (list.empty()) return;
					const int n = static_cast<int>(list.size());
					const int to = tab ? (from + (k.Next ? 1 : n - 1)) % n
						: UILayout::Navigate(rects, from, k.Up ? glm::vec2(0, -1) : k.Down ? glm::vec2(0, 1) : k.Left ? glm::vec2(-1, 0) : glm::vec2(1, 0));
					if (to >= 0) next = list[static_cast<size_t>(to)];
				}
				if (next < 0 || next == focused) return;
				SetFocus(next);
				Reveal(next);
				PlaySoundOf(At(next).E->HoverSound);
			}

			void Navigate() {
				const Keys k = ReadKeys(V.Keys);
				// The focus went away with its menu, or a new menu asks for it
				int focused = Find(F.ID);
				if (focused >= 0 && (!At(focused).Enabled || At(focused).Leaving)) focused = -1;
				for (int i = 0; i < Count(); i++)
					if (At(i).E->FocusFirst && At(i).Widget() && (At(i).Appeared || focused < 0)) { focused = i; break; }
				SetFocus(focused);
				if (focused < 0 || !V.Keys) return;
				Item& item = At(focused);
				Element& e = *item.E;

				if (e.Type == ET::InputField && e.Editing) {
					Type(item);
					if (k.Next || k.Previous) { e.Editing = false; MoveFocus(k); F.Show = true; StartTyping(); }
					return;
				}
				const bool vertical = k.Up || k.Down, any = vertical || k.Left || k.Right || k.Next || k.Previous;
				if (e.Type == ET::Dropdown && e.Editing) {
					const int count = static_cast<int>(OptionsOf(e).size()), hot = static_cast<int>(e.ScrollTo.y);
					if (vertical) SetHot(item, std::clamp(hot + (k.Down ? 1 : -1), 0, std::max(count - 1, 0)));
					if (k.Submit) Choose(item, hot);
					if (k.Cancel || k.Next || k.Previous) e.Editing = false;
					return;
				}
				if (TypingWas) return;   // the Enter that closed the text is not a click
				if (any) F.ByKeys = true;
				// The first key only shows where the focus is
				if (!F.Show) { if (any) { F.Show = true; Reveal(focused); } return; }
				if (e.Type == ET::Slider && (k.Left || k.Right)) {
					SetSlider(item, e.Value + (k.Right ? 1.0f : -1.0f) * (e.Step > 0.0f ? e.Step : (e.MaxValue - e.MinValue) * 0.05f));
					return;
				}
				if (k.Submit) {
					if (e.Type == ET::InputField) { e.Editing = true; e.Caret = static_cast<int>(e.Text.size()); }
					else if (e.Type == ET::Dropdown) Open(item);
					else if (e.Type != ET::Slider) Click(item);
				}
				else if (any) MoveFocus(k);
			}

			// Tab goes from a text to the next one ready to type
			void StartTyping() {
				const int i = Find(F.ID);
				if (i >= 0 && At(i).E->Type == ET::InputField) { At(i).E->Editing = true; At(i).E->Caret = static_cast<int>(At(i).E->Text.size()); }
			}
		};
	}

	Input React(Scene& scene, std::vector<Item>& items, const UISystem::View& view, float dt, std::vector<UISystem::Action>& actions) {
		Reactor r{ scene, items, view, dt, actions };
		std::vector<uint64_t> hovered;
		for (Item& item : items) {
			Element& e = *item.E;
			if (e.Hovered) hovered.push_back(item.ID);
			r.TypingWas |= e.Editing;
			e.Clicked = e.Changed = e.Submitted = false;
			e.Dropped.clear();
		}
		Input result;
		if (view.Pointer && !Lunex::Input::IsCursorLocked()) r.Pointer(result.OverWidget);
		else for (Item& item : items) {
			item.E->Hovered = item.E->Pressed = false;
			item.E->HoverTime = 0.0f;
			item.E->Drag = glm::vec2(0.0f);
		}
		r.Navigate();

		for (Item& item : items) {
			Element& e = *item.E;
			result.Typing |= e.Editing;
			if (e.Hovered && e.IsWidget() && std::find(hovered.begin(), hovered.end(), item.ID) == hovered.end()) PlaySoundOf(e.HoverSound);
			// Scrolling goes smoothly to where it was asked
			if (e.Type == ET::ScrollView) {
				const float range = std::max(e.Content.y - item.Rect.w / std::max(item.Unit, 1e-4f), 0.0f);
				e.ScrollTo.y = std::clamp(e.ScrollTo.y, 0.0f, range);
				e.Scroll.y = std::abs(e.ScrollTo.y - e.Scroll.y) < 0.5f ? e.ScrollTo.y : glm::mix(e.Scroll.y, e.ScrollTo.y, 1.0f - std::exp(-18.0f * dt));
			}
		}
		return result;
	}
}
