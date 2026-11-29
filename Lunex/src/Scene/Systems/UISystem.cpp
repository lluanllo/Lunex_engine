#include "stpch.h"
#include "UISystem.h"

#include "Scene/Scene.h"
#include "Scene/Entity.h"
#include "Project/Project.h"
#include "Renderer/Texture.h"

#include <imgui.h>

#include <algorithm>
#include <filesystem>
#include <unordered_map>

namespace Lunex {

	namespace {
		using Element = UIElementComponent;

		struct Item {
			entt::entity Handle;
			Element* E;
			glm::vec4 Rect;     // x, y, w, h (screen)
			glm::vec4 Clip;     // x0, y0, x1, y1
		};

		std::vector<UISystem::Action> s_Actions;
		bool s_PointerOver = false;

		ImU32 Col(const glm::vec4& c) { return ImGui::ColorConvertFloat4ToU32(ImVec4(c.r, c.g, c.b, c.a)); }

		// Rect of an element inside its parent
		glm::vec4 Layout(const Element& e, const glm::vec4& parent, float scale) {
			const glm::vec2 size = e.Size * scale, offset = e.Position * scale;
			if (e.Anchor == Element::AnchorPreset::Stretch)
				return { parent.x + offset.x, parent.y + offset.y, std::max(parent.z - offset.x - size.x, 0.0f), std::max(parent.w - offset.y - size.y, 0.0f) };
			const int a = static_cast<int>(e.Anchor);
			const float ax = (a % 3) * 0.5f, ay = (a / 3) * 0.5f;
			// The same point of the element sticks to the anchor of the parent
			return { parent.x + parent.z * ax - size.x * ax + offset.x, parent.y + parent.w * ay - size.y * ay + offset.y, size.x, size.y };
		}

		void Gather(Scene& scene, const std::unordered_map<uint64_t, std::vector<entt::entity>>& children, entt::entity handle, const glm::vec4& parent, float scale, const glm::vec4& clip, std::vector<Item>& out) {
			Entity entity{ handle, &scene };
			Element& e = entity.GetComponent<Element>();
			if (!e.Visible) { e.Hovered = e.Pressed = e.Clicked = e.Changed = false; return; }
			const glm::vec4 rect = Layout(e, parent, scale);
			e.Rect = rect;
			out.push_back({ handle, &e, rect, clip });
			auto it = children.find(static_cast<uint64_t>(entity.GetUUID()));
			if (it == children.end()) return;
			for (entt::entity c : it->second) Gather(scene, children, c, rect, scale, clip, out);
		}

		std::vector<Item> LayoutAll(Scene& scene, const glm::vec2& rectMin, const glm::vec2& rectSize) {
			std::vector<entt::entity> roots;
			std::unordered_map<uint64_t, std::vector<entt::entity>> children;
			auto view = scene.GetAllEntitiesWith<Element>();
			for (auto h : view) {
				Entity entity{ h, &scene };
				uint64_t parent = 0;
				if (entity.HasComponent<RelationshipComponent>()) parent = static_cast<uint64_t>(entity.GetComponent<RelationshipComponent>().ParentID);
				Entity p = parent ? scene.GetEntityByUUID(parent) : Entity{};
				if (p && p.HasComponent<Element>()) children[parent].push_back(h);
				else roots.push_back(h);
			}
			auto byOrder = [&](entt::entity a, entt::entity b) {
				const int oa = Entity{ a, &scene }.GetComponent<Element>().Order, ob = Entity{ b, &scene }.GetComponent<Element>().Order;
				return oa != ob ? oa < ob : a < b;
			};
			std::sort(roots.begin(), roots.end(), byOrder);
			for (auto& [id, list] : children) std::sort(list.begin(), list.end(), byOrder);
			const float scale = std::min(rectSize.x / UISystem::kReferenceWidth, rectSize.y / UISystem::kReferenceHeight);
			std::vector<Item> items;
			const glm::vec4 screen(rectMin.x, rectMin.y, rectSize.x, rectSize.y);
			for (auto h : roots) Gather(scene, children, h, screen, scale, { rectMin.x, rectMin.y, rectMin.x + rectSize.x, rectMin.y + rectSize.y }, items);
			return items;
		}

		Texture2D* ImageOf(Element& e) {
			if (e.ImagePath.empty()) return nullptr;
			if (e.LoadedImage != e.ImagePath) {
				e.LoadedImage = e.ImagePath;
				std::filesystem::path path(e.ImagePath);
				if (path.is_relative() && Project::GetActive()) path = Project::GetActiveAssetDirectory() / path;
				e.RuntimeImage = std::filesystem::exists(path) ? Texture2D::Create(path.string()) : nullptr;
			}
			return e.RuntimeImage && e.RuntimeImage->IsLoaded() ? e.RuntimeImage.get() : nullptr;
		}

		void DrawText(ImDrawList* dl, const Element& e, const glm::vec4& rect, float scale, const std::string& text, int align, float padding = 10.0f) {
			if (text.empty()) return;
			ImFont* font = ImGui::GetFont();
			const float size = std::max(e.FontSize * scale, 1.0f);
			const float pad = padding * scale;
			// One line at a time so every line gets the alignment
			std::vector<std::string> lines;
			size_t start = 0;
			for (size_t i = 0; i <= text.size(); i++)
				if (i == text.size() || text[i] == '\n') { lines.push_back(text.substr(start, i - start)); start = i + 1; }
			const float height = size * 1.2f * lines.size();
			float y = rect.y + (rect.w - height) * 0.5f;
			for (const auto& line : lines) {
				const ImVec2 extent = font->CalcTextSizeA(size, FLT_MAX, 0.0f, line.c_str());
				float x = rect.x + pad;
				if (align == 1) x = rect.x + (rect.z - extent.x) * 0.5f;
				else if (align == 2) x = rect.x + rect.z - extent.x - pad;
				dl->AddText(font, size, ImVec2(x, y + size * 0.1f), Col(e.TextColor), line.c_str());
				y += size * 1.2f;
			}
		}
	}

	void UISystem::Render(Scene& scene, ImDrawList* dl, const glm::vec2& rectMin, const glm::vec2& rectSize, bool interactive, uint32_t highlight) {
		s_PointerOver = false;
		if (!dl || rectSize.x < 1.0f || rectSize.y < 1.0f) return;
		std::vector<Item> items = LayoutAll(scene, rectMin, rectSize);
		if (items.empty()) return;
		const float scale = std::min(rectSize.x / kReferenceWidth, rectSize.y / kReferenceHeight);
		ImGuiIO& io = ImGui::GetIO();
		const ImVec2 mouse = io.MousePos;

		// ---- Input: the topmost interactive element under the pointer ----
		int hot = -1;
		if (interactive) {
			for (int i = static_cast<int>(items.size()) - 1; i >= 0; i--) {
				const Item& item = items[i];
				const bool widget = item.E->Type == Element::ElementType::Button || item.E->Type == Element::ElementType::Toggle ||
					item.E->Type == Element::ElementType::Slider || item.E->Type == Element::ElementType::InputField;
				const bool inside = mouse.x >= item.Rect.x && mouse.y >= item.Rect.y && mouse.x < item.Rect.x + item.Rect.z && mouse.y < item.Rect.y + item.Rect.w;
				if (!inside) continue;
				if (widget && item.E->Interactable) { hot = i; break; }
				// Opaque panels block what is behind them
				if (item.E->Type == Element::ElementType::Panel && item.E->Color.a > 0.01f) break;
			}
			s_PointerOver = hot >= 0;
			for (int i = 0; i < static_cast<int>(items.size()); i++) {
				Element& e = *items[i].E;
				const bool hovered = i == hot;
				e.Hovered = hovered;
				e.Clicked = e.Changed = false;
				if (!e.Interactable) { e.Pressed = e.Focused = false; continue; }
				if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) e.Pressed = true;
				if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) e.Focused = hovered && e.Type == Element::ElementType::InputField;
				if (e.Pressed && e.Type == Element::ElementType::Slider) {
					const float t = std::clamp((mouse.x - items[i].Rect.x) / std::max(items[i].Rect.z, 1.0f), 0.0f, 1.0f);
					const float v = e.MinValue + t * (e.MaxValue - e.MinValue);
					if (v != e.Value) { e.Value = v; e.Changed = true; }
				}
				if (e.Pressed && ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
					e.Pressed = false;
					if (hovered) {
						e.Clicked = true;
						if (e.Type == Element::ElementType::Toggle) { e.Checked = !e.Checked; e.Changed = true; }
						if (e.Action != Element::ClickAction::None) {
							// Element actions are solved here; the rest belongs to the application
							Element* target = nullptr;
							switch (e.Action) {
								case Element::ClickAction::ShowElement: if ((target = Find(scene, e.ActionTarget))) target->Visible = true; break;
								case Element::ClickAction::HideElement: if ((target = Find(scene, e.ActionTarget))) target->Visible = false; break;
								case Element::ClickAction::ToggleElement: if ((target = Find(scene, e.ActionTarget))) target->Visible = !target->Visible; break;
								default: s_Actions.push_back({ e.Action, e.ActionTarget }); break;
							}
						}
					}
				}
				if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) e.Pressed = false;
				if (e.Focused && e.Type == Element::ElementType::InputField) {
					io.WantTextInput = true;
					for (ImWchar c : io.InputQueueCharacters) {
						if (c < 32 || c == 127) continue;
						char utf8[5] = {};
						if (c < 0x80) utf8[0] = static_cast<char>(c);
						else if (c < 0x800) { utf8[0] = static_cast<char>(0xC0 | (c >> 6)); utf8[1] = static_cast<char>(0x80 | (c & 0x3F)); }
						else { utf8[0] = static_cast<char>(0xE0 | (c >> 12)); utf8[1] = static_cast<char>(0x80 | ((c >> 6) & 0x3F)); utf8[2] = static_cast<char>(0x80 | (c & 0x3F)); }
						e.Text += utf8;
						e.Changed = true;
					}
					if (ImGui::IsKeyPressed(ImGuiKey_Backspace) && !e.Text.empty()) {
						// Whole UTF-8 character
						do { const unsigned char last = static_cast<unsigned char>(e.Text.back()); e.Text.pop_back(); if ((last & 0xC0) != 0x80) break; } while (!e.Text.empty());
						e.Changed = true;
					}
					if (ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_Escape)) e.Focused = false;
				}
			}
		}

		// ---- Drawing ----
		dl->PushClipRect(ImVec2(rectMin.x, rectMin.y), ImVec2(rectMin.x + rectSize.x, rectMin.y + rectSize.y), true);
		for (const Item& item : items) {
			Element& e = *item.E;
			const ImVec2 a(item.Rect.x, item.Rect.y), b(item.Rect.x + item.Rect.z, item.Rect.y + item.Rect.w);
			const float rounding = std::min(e.Rounding * scale, std::min(item.Rect.z, item.Rect.w) * 0.5f);
			const bool button = e.Type == Element::ElementType::Button || e.Type == Element::ElementType::InputField;
			glm::vec4 background = e.Color;
			if (button && e.Pressed) background = e.PressedColor;
			else if (button && (e.Hovered || e.Focused)) background = e.HoverColor;
			if (!e.Interactable && button) background.a *= 0.5f;

			Texture2D* image = ImageOf(e);
			switch (e.Type) {
				case Element::ElementType::Panel:
				case Element::ElementType::Button:
				case Element::ElementType::Image:
				case Element::ElementType::InputField:
					if (image) dl->AddImageRounded((ImTextureID)(intptr_t)image->GetRendererID(), a, b, ImVec2(0, 1), ImVec2(1, 0), Col(e.Type == Element::ElementType::Image && background.a == 0.0f ? glm::vec4(1.0f) : background), rounding);
					else if (background.a > 0.0f) dl->AddRectFilled(a, b, Col(background), rounding);
					if (e.Type == Element::ElementType::InputField) {
						std::string text = e.Text;
						if (e.Focused && std::fmod(ImGui::GetTime(), 1.0) < 0.5) text += "|";
						DrawText(dl, e, item.Rect, scale, text, e.TextAlign);
					}
					else if (e.Type != Element::ElementType::Image) DrawText(dl, e, item.Rect, scale, e.Text, e.TextAlign);
					break;
				case Element::ElementType::Text:
					DrawText(dl, e, item.Rect, scale, e.Text, e.TextAlign, 0.0f);
					break;
				case Element::ElementType::Toggle: {
					const float box = std::min(item.Rect.w, item.Rect.z) * 0.8f;
					const ImVec2 p(a.x + (item.Rect.w - box) * 0.5f, a.y + (item.Rect.w - box) * 0.5f), q(p.x + box, p.y + box);
					dl->AddRectFilled(p, q, Col(e.Hovered ? e.HoverColor : e.Color), std::min(rounding, box * 0.3f));
					dl->AddRect(p, q, Col(e.BorderColor), std::min(rounding, box * 0.3f), 0, std::max(1.0f, 2.0f * scale));
					if (e.Checked) dl->AddRectFilled(ImVec2(p.x + box * 0.2f, p.y + box * 0.2f), ImVec2(q.x - box * 0.2f, q.y - box * 0.2f), Col(e.AccentColor), std::min(rounding, box * 0.2f));
					DrawText(dl, e, { item.Rect.x + item.Rect.w + 6.0f * scale, item.Rect.y, std::max(item.Rect.z - item.Rect.w, 0.0f), item.Rect.w }, scale, e.Text, 0);
					break;
				}
				case Element::ElementType::Slider: {
					const float t = std::clamp((e.Value - e.MinValue) / std::max(e.MaxValue - e.MinValue, 1e-6f), 0.0f, 1.0f);
					const float bar = item.Rect.w * 0.35f, cy = item.Rect.y + item.Rect.w * 0.5f, knob = item.Rect.w * 0.4f;
					dl->AddRectFilled(ImVec2(a.x, cy - bar * 0.5f), ImVec2(b.x, cy + bar * 0.5f), Col(e.Color), bar * 0.5f);
					if (t > 0.0f) dl->AddRectFilled(ImVec2(a.x, cy - bar * 0.5f), ImVec2(a.x + item.Rect.z * t, cy + bar * 0.5f), Col(e.AccentColor), bar * 0.5f);
					dl->AddCircleFilled(ImVec2(a.x + item.Rect.z * t, cy), e.Hovered || e.Pressed ? knob * 1.15f : knob, Col(e.TextColor));
					break;
				}
				case Element::ElementType::ProgressBar: {
					const float t = std::clamp((e.Value - e.MinValue) / std::max(e.MaxValue - e.MinValue, 1e-6f), 0.0f, 1.0f);
					dl->AddRectFilled(a, b, Col(e.Color), rounding);
					if (t > 0.0f) {
						dl->PushClipRect(a, ImVec2(a.x + item.Rect.z * t, b.y), true);
						dl->AddRectFilled(a, b, Col(e.AccentColor), rounding);
						dl->PopClipRect();
					}
					DrawText(dl, e, item.Rect, scale, e.Text, e.TextAlign);
					break;
				}
			}
			if (e.BorderSize > 0.0f && e.Type != Element::ElementType::Text && e.Type != Element::ElementType::Toggle)
				dl->AddRect(a, b, Col(e.BorderColor), rounding, 0, e.BorderSize * scale);
			if (static_cast<uint32_t>(item.Handle) == highlight) dl->AddRect(ImVec2(a.x - 1, a.y - 1), ImVec2(b.x + 1, b.y + 1), IM_COL32(255, 150, 30, 255), 0.0f, 0, 2.0f);
		}
		dl->PopClipRect();
	}

	Entity UISystem::Pick(Scene& scene, const glm::vec2& mouse) {
		Entity best;
		int order = INT_MIN;
		for (auto h : scene.GetAllEntitiesWith<Element>()) {
			Entity entity{ h, &scene };
			const Element& e = entity.GetComponent<Element>();
			if (!e.Visible || mouse.x < e.Rect.x || mouse.y < e.Rect.y || mouse.x > e.Rect.x + e.Rect.z || mouse.y > e.Rect.y + e.Rect.w) continue;
			// Smaller elements are usually on top of their panels
			const int rank = e.Order * 100000 - static_cast<int>(std::min(e.Rect.z * e.Rect.w * 0.01f, 99999.0f));
			if (rank >= order) { order = rank; best = entity; }
		}
		return best;
	}

	std::vector<UISystem::Action> UISystem::ConsumeActions() {
		std::vector<Action> actions;
		actions.swap(s_Actions);
		return actions;
	}

	bool UISystem::IsPointerOverUI() { return s_PointerOver; }

	UIElementComponent* UISystem::Find(Scene& scene, const std::string& name) {
		for (auto h : scene.GetAllEntitiesWith<Element, TagComponent>()) {
			Entity entity{ h, &scene };
			if (entity.GetComponent<TagComponent>().Tag == name) return &entity.GetComponent<Element>();
		}
		return nullptr;
	}

}
