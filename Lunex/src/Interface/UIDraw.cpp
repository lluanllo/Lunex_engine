#include "stpch.h"
#include "UIItems.h"
#include "UIText.h"

#include "Project/Project.h"
#include "Renderer/Texture.h"

#include <algorithm>
#include <cmath>
#include <filesystem>

// Drawing of the items. Each one is drawn at its place and then its vertices are moved by its
// transform and faded by its opacity, so every shape and text can be scaled and rotated

namespace Lunex::GameUI {

	bool ScrollBar(const Item& item, glm::vec4& track, glm::vec4& knob) {
		const Element& e = *item.E;
		const float view = item.Rect.w / std::max(item.Unit, 1e-4f);
		if (e.Type != ET::ScrollView || e.Content.y <= view + 0.5f) return false;
		const float width = 8.0f * item.Unit, margin = 4.0f * item.Unit;
		track = { item.Rect.x + item.Rect.z - width - margin, item.Rect.y + margin, width, item.Rect.w - margin * 2.0f };
		const float height = std::max(track.w * view / e.Content.y, width * 2.0f);
		knob = { track.x, track.y + (track.w - height) * std::clamp(e.Scroll.y / (e.Content.y - view), 0.0f, 1.0f), width, height };
		return true;
	}

	namespace {

		Texture2D* ImageOf(Element& e) {
			if (e.ImagePath.empty()) return nullptr;
			if (e.LoadedImage != e.ImagePath) {
				e.LoadedImage = e.ImagePath;
				const std::filesystem::path path = Project::ResolveAssetPath(e.ImagePath);
				std::error_code ec;
				e.RuntimeImage = std::filesystem::is_regular_file(path, ec) ? Texture2D::Create(path.string()) : nullptr;
			}
			return e.RuntimeImage && e.RuntimeImage->IsLoaded() ? e.RuntimeImage.get() : nullptr;
		}

		ImU32 Col(const glm::vec4& c) { return ImGui::ColorConvertFloat4ToU32(ImVec4(c.r, c.g, c.b, c.a)); }

		struct Painter {
			ImDrawList* dl;
			const Item& I;
			const Element& e;
			float u;                  // pixels per unit
			glm::vec4 r;              // rect, on whole pixels when nothing moves it
			int First;

			Painter(ImDrawList* list, const Item& item) : dl(list), I(item), e(*item.E), u(item.Unit), r(item.Rect), First(list->VtxBuffer.Size) {
				if (!item.Transformed) {
					const glm::vec2 a = glm::round(glm::vec2(r.x, r.y)), b = glm::round(glm::vec2(r.x + r.z, r.y + r.w));
					r = { a, b - a };
				}
			}

			void Finish() {
				if (!I.Transformed && I.Opacity >= 1.0f) return;
				for (int i = First; i < dl->VtxBuffer.Size; i++) {
					ImDrawVert& v = dl->VtxBuffer[i];
					if (I.Transformed) {
						const glm::vec3 p = I.ToScreen * glm::vec3(v.pos.x, v.pos.y, 1.0f);
						v.pos = ImVec2(p.x, p.y);
					}
					const ImU32 alpha = static_cast<ImU32>(static_cast<float>(v.col >> IM_COL32_A_SHIFT) * I.Opacity + 0.5f);
					v.col = (v.col & ~IM_COL32_A_MASK) | (alpha << IM_COL32_A_SHIFT);
				}
			}

			void Box(const glm::vec4& b, const glm::vec4& color, float rounding) {
				if (color.a > 0.0f && b.z > 0.0f && b.w > 0.0f) dl->AddRectFilled(ImVec2(b.x, b.y), ImVec2(b.x + b.z, b.y + b.w), Col(color), rounding);
			}

			// Several layers, each a bit wider and all of them faint: they add up to a soft edge
			void Shadow(const glm::vec4& b, float rounding) {
				if (e.ShadowSize <= 0.0f || e.ShadowColor.a <= 0.0f) return;
				const float size = e.ShadowSize * u, alpha = std::min(e.ShadowColor.a, 0.98f);
				// One per pixel of the edge, while each still changes the color (8 bits)
				const int layers = std::clamp(std::min(static_cast<int>(size * 1.5f), static_cast<int>(-std::log(1.0f - alpha) * 80.0f)), 4, 48);
				const glm::vec4 layer(glm::vec3(e.ShadowColor), 1.0f - std::pow(1.0f - alpha, 1.0f / static_cast<float>(layers)));
				for (int i = 0; i < layers; i++) {
					const float t = static_cast<float>(i) / static_cast<float>(layers - 1) * 2.0f - 1.0f;
					const float grow = size * 0.75f * t * (0.5f + 0.5f * std::abs(t));   // more of them in the middle: a soft start and end
					Box({ b.x - grow + e.ShadowOffset.x * u, b.y - grow + e.ShadowOffset.y * u, b.z + grow * 2.0f, b.w + grow * 2.0f }, layer, std::max(rounding + grow, 0.0f));
				}
			}

			// The vertices from `first` on go from their color to the gradient's
			void Shade(int first, const glm::vec4& from) {
				if (!e.Gradient) return;
				for (int i = first; i < dl->VtxBuffer.Size; i++) {
					ImDrawVert& v = dl->VtxBuffer[i];
					const float t = std::clamp(e.Gradient == 2 ? (v.pos.x - r.x) / std::max(r.z, 1.0f) : (v.pos.y - r.y) / std::max(r.w, 1.0f), 0.0f, 1.0f);
					// The edge fades to nothing: keep how much of it there is
					const float cover = static_cast<float>(v.col >> IM_COL32_A_SHIFT) / 255.0f / std::max(from.a, 1.0f / 255.0f);
					glm::vec4 c = glm::mix(from, e.GradientColor, t);
					c.a *= std::min(cover, 1.0f);
					v.col = Col(c);
				}
			}

			void Image(Texture2D* image, const glm::vec4& tint, float rounding) {
				const ImTextureID id = (ImTextureID)(intptr_t)image->GetRendererID();
				const ImU32 color = Col(tint);
				const glm::vec2 size(static_cast<float>(std::max(image->GetWidth(), 1u)), static_cast<float>(std::max(image->GetHeight(), 1u)));
				// Images are stored bottom up: v goes from 1 to 0
				auto part = [&](const glm::vec2& a, const glm::vec2& b, const glm::vec2& ua, const glm::vec2& ub, float round = 0.0f) {
					if (b.x <= a.x || b.y <= a.y) return;
					dl->AddImageRounded(id, ImVec2(a.x, a.y), ImVec2(b.x, b.y), ImVec2(ua.x, 1.0f - ua.y), ImVec2(ub.x, 1.0f - ub.y), color, round);
				};
				const glm::vec2 from(r.x, r.y), to(r.x + r.z, r.y + r.w), box(r.z, r.w);
				if (e.ImageMode == 1) {
					const glm::vec2 shown = size * std::min(box.x / size.x, box.y / size.y), at = from + (box - shown) * 0.5f;
					part(at, at + shown, glm::vec2(0.0f), glm::vec2(1.0f), std::min(rounding, std::min(shown.x, shown.y) * 0.5f));
				}
				else if (e.ImageMode == 2) {
					const glm::vec2 used = box / (size * std::max(box.x / size.x, box.y / size.y)), start = (glm::vec2(1.0f) - used) * 0.5f;
					part(from, to, start, start + used, rounding);
				}
				else if (e.ImageMode == 3) {
					const float scale = std::max(e.ImageScale, 0.01f) * u;
					glm::vec4 border = e.Slice * scale;
					const glm::vec2 fit = glm::min(box / glm::max(glm::vec2(border.x + border.z, border.y + border.w), glm::vec2(1e-3f)), glm::vec2(1.0f));
					border *= std::min(fit.x, fit.y);   // smaller than its corners
					const float x[4] = { from.x, from.x + border.x, to.x - border.z, to.x }, y[4] = { from.y, from.y + border.y, to.y - border.w, to.y };
					const float s[4] = { 0.0f, e.Slice.x / size.x, 1.0f - e.Slice.z / size.x, 1.0f }, t[4] = { 0.0f, e.Slice.y / size.y, 1.0f - e.Slice.w / size.y, 1.0f };
					for (int j = 0; j < 3; j++) for (int i = 0; i < 3; i++) part({ x[i], y[j] }, { x[i + 1], y[j + 1] }, { s[i], t[j] }, { s[i + 1], t[j + 1] });
				}
				else if (e.ImageMode == 4) {
					glm::vec2 tile = size * std::max(e.ImageScale, 0.01f) * u;
					while (box.x / tile.x * box.y / tile.y > 2500.0f) tile *= 2.0f;
					for (float y = from.y; y < to.y; y += tile.y)
						for (float x = from.x; x < to.x; x += tile.x) {
							const glm::vec2 end = glm::min(glm::vec2(x, y) + tile, to);
							part({ x, y }, end, glm::vec2(0.0f), (end - glm::vec2(x, y)) / tile);
						}
				}
				else part(from, to, glm::vec2(0.0f), glm::vec2(1.0f), rounding);
			}

			void Letters(ImFont* font, float size, const glm::vec2& at, const glm::vec4& color, const char* begin, const char* end) {
				if (color.a <= 0.0f || begin == end) return;
				// (a text about to be moved by its transform is not where the clip says yet)
				const ImVec4 clip = I.Transformed ? ImVec4(-1e9f, -1e9f, 1e9f, 1e9f) : ImVec4(I.Clip.x, I.Clip.y, I.Clip.z, I.Clip.w);
				font->RenderText(dl, size, ImVec2(at.x, at.y), Col(color), clip, begin, end);
			}

			// `margin` in units. Returns where the last line ends
			glm::vec2 Text(const std::string& text, const glm::vec4& box, int align, int valign, const glm::vec4& margin, const glm::vec4& color) {
				const glm::vec4 in(box.x + margin.x * u, box.y + margin.y * u, box.z - (margin.x + margin.z) * u, box.w - (margin.y + margin.w) * u);
				if (text.empty()) return { in.x, in.y };
				ImFont* font = FontOf(e);
				float size = std::max(e.FontSize * u, 1.0f);
				std::vector<Line> lines = BreakLines(font, size, text, e.TextWrap ? std::max(in.z, 1.0f) : 0.0f);
				auto fits = [&] {
					if (size * e.LineHeight * static_cast<float>(lines.size()) > in.w + 0.5f) return false;
					return std::all_of(lines.begin(), lines.end(), [&](const Line& l) { return l.Width <= in.z + 0.5f; });
				};
				if (e.TextShrink)
					for (const float smallest = size * 0.3f; size > smallest && !fits();) {
						size = std::max(size * 0.94f, 1.0f);
						lines = BreakLines(font, size, text, e.TextWrap ? std::max(in.z, 1.0f) : 0.0f);
						if (size <= 1.0f) break;
					}
				const float step = size * e.LineHeight;
				float y = in.y + (in.w - step * static_cast<float>(lines.size())) * static_cast<float>(valign) * 0.5f;
				glm::vec2 end(in.x, y);
				for (const Line& l : lines) {
					const glm::vec2 at(in.x + (in.z - l.Width) * static_cast<float>(align) * 0.5f, y + (step - size) * 0.5f);
					if (e.TextOutline > 0.0f) {
						const float o = std::max(e.TextOutline * u, 1.0f);
						for (int i = 0; i < 8; i++) {
							const float a = static_cast<float>(i) * 0.7853982f;
							Letters(font, size, at + glm::vec2(std::cos(a), std::sin(a)) * o, glm::vec4(glm::vec3(e.TextOutlineColor), e.TextOutlineColor.a * color.a), l.Begin, l.End);
						}
					}
					Letters(font, size, at, color, l.Begin, l.End);
					end = { at.x + l.Width, at.y };
					y += step;
				}
				return end;
			}

			void Field() {
				const glm::vec4 margin = TextMargin(e);
				std::string shown = I.Text;
				int caret = e.Caret < 0 ? static_cast<int>(shown.size()) : std::min(e.Caret, static_cast<int>(shown.size()));
				if (e.Password) {
					std::string dots;
					int at = 0;
					for (int i = 0; i < static_cast<int>(shown.size()); i++) {
						if ((static_cast<unsigned char>(shown[static_cast<size_t>(i)]) & 0xC0) == 0x80) continue;
						if (i < caret) at += 3;
						dots += "\xE2\x80\xA2";
					}
					shown = dots;
					caret = at;
				}
				if (shown.empty() && !e.Editing) {
					Text(Localization::Show(e.Placeholder), r, e.TextAlign, 1, margin, e.TextColor * glm::vec4(1.0f, 1.0f, 1.0f, 0.45f));
					return;
				}
				// One line that moves so the caret is always seen
				ImFont* font = FontOf(e);
				const float size = std::max(e.FontSize * u, 1.0f), left = r.x + margin.x * u, width = r.z - (margin.x + margin.z) * u;
				const char* text = shown.c_str();
				const float all = font->CalcTextSizeA(size, FLT_MAX, 0.0f, text).x, before = font->CalcTextSizeA(size, FLT_MAX, 0.0f, text, text + caret).x;
				float x = left + std::max(width - all, 0.0f) * static_cast<float>(e.TextAlign) * 0.5f;
				if (all > width) x -= e.Editing ? std::clamp(before - width * 0.8f, 0.0f, all - width) : 0.0f;
				const float y = r.y + (r.w - size) * 0.5f;
				if (!I.Transformed) dl->PushClipRect(ImVec2(left - 1.0f, r.y), ImVec2(left + width + 2.0f, r.y + r.w), true);
				Letters(font, size, { x, y }, e.TextColor, text, text + shown.size());
				if (e.Editing && std::fmod(ImGui::GetTime(), 1.0) < 0.6) Box({ std::round(x + before), y, std::max(2.0f * u, 1.0f), size }, e.TextColor, 0.0f);
				if (!I.Transformed) dl->PopClipRect();
			}

			void Bar(float t, Texture2D* image, float rounding) {
				if (e.Fill == 4) {
					const glm::vec2 c(r.x + r.z * 0.5f, r.y + r.w * 0.5f);
					const float outer = std::min(r.z, r.w) * 0.5f, thick = (e.BorderSize > 0.0f ? e.BorderSize * u : outer * 0.28f), radius = outer - thick * 0.5f;
					auto ring = [&](float part, const glm::vec4& color) {
						if (part <= 0.0f) return;
						dl->PathClear();
						const bool closed = part >= 0.9995f;   // without its last point, which is the first one
						dl->PathArcTo(ImVec2(c.x, c.y), radius, -1.5707963f, -1.5707963f + 6.2831853f * (closed ? 63.0f / 64.0f : part), closed ? 63 : 64);
						dl->PathStroke(Col(color), closed ? ImDrawFlags_Closed : 0, thick);
					};
					ring(1.0f, e.Color);
					ring(t, e.AccentColor);
					return;
				}
				Box(r, e.Color, rounding);
				if (t <= 0.0f) return;
				glm::vec4 full = r;
				if (e.Fill == 0) full.z *= t;
				else if (e.Fill == 1) { full.x += full.z * (1.0f - t); full.z *= t; }
				else if (e.Fill == 2) { full.y += full.w * (1.0f - t); full.w *= t; }
				else full.w *= t;
				const bool clip = !I.Transformed;
				if (clip) dl->PushClipRect(ImVec2(full.x, full.y), ImVec2(full.x + full.z, full.y + full.w), true);
				const int first = dl->VtxBuffer.Size;
				if (image && clip) Image(image, e.AccentColor, rounding);
				else {
					Box(clip ? r : full, e.AccentColor, std::min(rounding, std::min(full.z, full.w) * 0.5f + (clip ? rounding : 0.0f)));
					Shade(first, e.AccentColor);
				}
				if (clip) dl->PopClipRect();
			}

			void Arrow(const glm::vec2& c, float size, bool up, const glm::vec4& color) {
				const float d = up ? -size * 0.5f : size * 0.5f;
				dl->AddTriangleFilled(ImVec2(c.x - size, c.y - d), ImVec2(c.x + size, c.y - d), ImVec2(c.x, c.y + d), Col(color));
			}
		};

		void DrawItem(ImDrawList* dl, Item& item) {
			Element& e = *item.E;
			Texture2D* image = ImageOf(e);
			Painter p(dl, item);
			const glm::vec4 r = p.r;
			const float u = item.Unit, rounding = std::min(e.Rounding * u, std::min(r.z, r.w) * 0.5f);
			const bool button = e.Type == ET::Button || e.Type == ET::InputField || e.Type == ET::Dropdown;
			const float dim = item.Enabled ? 1.0f : 0.5f;
			glm::vec4 background = e.StateColor.a >= 0.0f ? e.StateColor : e.Color;
			if (!item.Enabled && button) background.a *= 0.5f;
			glm::vec4 text = e.TextColor;
			text.a *= e.IsWidget() ? dim : 1.0f;
			const float t = std::clamp((e.Value - e.MinValue) / std::max(e.MaxValue - e.MinValue, 1e-6f), 0.0f, 1.0f);

			if (e.Type != ET::Text && e.Type != ET::Toggle && e.Type != ET::Slider && !(e.Type == ET::ProgressBar && e.Fill == 4)) p.Shadow(r, rounding);
			switch (e.Type) {
				case ET::Panel:
				case ET::Button:
				case ET::Image:
				case ET::InputField:
				case ET::ScrollView:
				case ET::Dropdown: {
					const int first = dl->VtxBuffer.Size;
					if (image) p.Image(image, e.Type == ET::Image && background.a == 0.0f ? glm::vec4(1.0f) : background, rounding);
					else { p.Box(r, background, rounding); p.Shade(first, background); }
					if (e.Type == ET::InputField) p.Field();
					else if (e.Type == ET::Dropdown) {
						glm::vec4 margin = TextMargin(e);
						margin.z += e.FontSize;
						p.Text(item.Text.empty() ? Localization::Show(e.Placeholder) : item.Text, r, e.TextAlign, 1, margin, item.Text.empty() ? text * glm::vec4(1.0f, 1.0f, 1.0f, 0.5f) : text);
						p.Arrow({ r.x + r.z - e.FontSize * 0.7f * u, r.y + r.w * 0.5f }, e.FontSize * 0.22f * u, e.Editing, text);
					}
					else if (e.Type != ET::Image) p.Text(item.Text, r, e.TextAlign, e.TextVAlign, TextMargin(e), text);
					break;
				}
				case ET::Text:
					p.Text(item.Text, r, e.TextAlign, e.TextVAlign, TextMargin(e), text);
					break;
				case ET::Toggle: {
					const float box = std::min(r.w, r.z) * 0.8f, inset = (r.w - box) * 0.5f, round = std::min(rounding, box * 0.3f);
					const glm::vec4 b(r.x + inset, r.y + inset, box, box);
					p.Box(b, background, round);
					dl->AddRect(ImVec2(b.x, b.y), ImVec2(b.x + box, b.y + box), Col(e.BorderColor), round, 0, std::max(1.0f, 2.0f * u));
					if (e.Checked) p.Box({ b.x + box * 0.2f, b.y + box * 0.2f, box * 0.6f, box * 0.6f }, e.AccentColor * glm::vec4(1.0f, 1.0f, 1.0f, dim), std::min(rounding, box * 0.2f));
					p.Text(item.Text, { r.x + r.w + 6.0f * u, r.y, std::max(r.z - r.w, 0.0f), r.w }, 0, 1, TextMargin(e), text);
					break;
				}
				case ET::Slider: {
					const float bar = r.w * 0.35f, cy = r.y + r.w * 0.5f, knob = r.w * 0.4f * (e.Hovered || e.Pressed ? 1.15f : 1.0f);
					p.Box({ r.x, cy - bar * 0.5f, r.z, bar }, e.Color, bar * 0.5f);
					if (t > 0.0f) p.Box({ r.x, cy - bar * 0.5f, r.z * t, bar }, e.AccentColor * glm::vec4(1.0f, 1.0f, 1.0f, dim), bar * 0.5f);
					dl->AddCircleFilled(ImVec2(r.x + r.z * t, cy), knob, Col(text));
					break;
				}
				case ET::ProgressBar:
					p.Bar(t, image, rounding);
					p.Text(item.Text, r, e.TextAlign, e.TextVAlign, TextMargin(e), text);
					break;
			}
			if (e.BorderSize > 0.0f && e.Type != ET::Text && e.Type != ET::Toggle && !(e.Type == ET::ProgressBar && e.Fill == 4)) {
				const float width = e.BorderSize * u, half = width * 0.5f - 0.5f;   // inside the rect
				dl->AddRect(ImVec2(r.x + half, r.y + half), ImVec2(r.x + r.z - half, r.y + r.w - half), Col(e.BorderColor), std::max(rounding - half, 0.0f), 0, width);
			}
			if (e.Focused && FocusState().Show && !item.Leaving) {
				const float gap = 4.0f * u;
				dl->AddRect(ImVec2(r.x - gap, r.y - gap), ImVec2(r.x + r.z + gap, r.y + r.w + gap), Col(e.AccentColor), rounding + gap, 0, std::max(3.0f * u, 1.5f));
			}
			p.Finish();
		}

		void DrawScrollBar(ImDrawList* dl, const Item& item) {
			glm::vec4 track, knob;
			if (!ScrollBar(item, track, knob)) return;
			Painter p(dl, item);
			p.Box(track, glm::vec4(1.0f, 1.0f, 1.0f, 0.06f), track.z * 0.5f);
			p.Box(knob, item.E->AccentColor * glm::vec4(1.0f, 1.0f, 1.0f, item.E->Pressed ? 1.0f : 0.7f), knob.z * 0.5f);
			p.Finish();
		}

		void DrawPopup(ImDrawList* dl, const Item& item, const UISystem::View& view) {
			const Element& e = *item.E;
			const auto options = OptionsOf(e);
			const PopupBox box = DropdownBox(item, view);
			Painter p(dl, item);
			const float u = item.Unit;
			p.Box({ box.Rect.x, box.Rect.y + 4.0f * u, box.Rect.z, box.Rect.w + 4.0f * u }, glm::vec4(0.0f, 0.0f, 0.0f, 0.35f), e.Rounding * u);
			glm::vec4 color = e.Color;
			color.a = std::max(color.a, 0.97f);
			p.Box(box.Rect, color, e.Rounding * u);
			const int first = std::clamp(static_cast<int>(e.Scroll.y), 0, std::max(static_cast<int>(options.size()) - box.Shown, 0));
			for (int i = 0; i < box.Shown && first + i < static_cast<int>(options.size()); i++) {
				const int option = first + i;
				const glm::vec4 row(box.Rect.x, box.Rect.y + box.Row * static_cast<float>(i), box.Rect.z, box.Row);
				if (option == static_cast<int>(e.ScrollTo.y)) p.Box({ row.x + 3.0f * u, row.y + 3.0f * u, row.z - 6.0f * u, row.w - 6.0f * u }, e.HoverColor, std::max(e.Rounding - 3.0f, 0.0f) * u);
				p.Text(options[static_cast<size_t>(option)], row, e.TextAlign, 1, TextMargin(e), option == e.Selected ? e.AccentColor : e.TextColor);
			}
			p.Finish();
		}

		void DrawTooltip(ImDrawList* dl, const Item& item, const UISystem::View& view) {
			const std::string text = Localization::Show(item.E->Tooltip);
			if (text.empty()) return;
			ImFont* font = FontOf(*item.E);
			const float u = item.Unit, size = std::max(22.0f * u, 10.0f), pad = 10.0f * u;
			float width = 0.0f;
			const auto lines = BreakLines(font, size, text, 480.0f * u);
			for (const Line& l : lines) width = std::max(width, l.Width);
			const glm::vec2 extent(width + pad * 2.0f, size * 1.2f * static_cast<float>(lines.size()) + pad * 2.0f);
			const ImVec2 mouse = ImGui::GetIO().MousePos;
			glm::vec2 at(mouse.x + 16.0f * u, mouse.y + 24.0f * u);
			at = glm::max(glm::min(at, view.Min + view.Size - extent), view.Min);
			dl->AddRectFilled(ImVec2(at.x, at.y), ImVec2(at.x + extent.x, at.y + extent.y), IM_COL32(18, 19, 23, 245), 6.0f * u);
			dl->AddRect(ImVec2(at.x, at.y), ImVec2(at.x + extent.x, at.y + extent.y), IM_COL32(255, 255, 255, 40), 6.0f * u);
			for (size_t i = 0; i < lines.size(); i++)
				if (lines[i].Begin != lines[i].End) dl->AddText(font, size, ImVec2(at.x + pad, at.y + pad + size * 1.2f * static_cast<float>(i)), IM_COL32(235, 237, 242, 255), lines[i].Begin, lines[i].End);
		}
	}

	void Draw(ImDrawList* dl, std::vector<Item>& items, const UISystem::View& view) {
		dl->PushClipRect(ImVec2(view.Min.x, view.Min.y), ImVec2(view.Min.x + view.Size.x, view.Min.y + view.Size.y), true);
		const Item* popup = nullptr;
		const Item* tip = nullptr;
		std::vector<int> scrolls;   // the bar of a ScrollView goes over its children
		auto close = [&](int index) {
			while (!scrolls.empty() && items[static_cast<size_t>(scrolls.back())].End <= index) {
				const Item& s = items[static_cast<size_t>(scrolls.back())];
				dl->PushClipRect(ImVec2(s.Clip.x, s.Clip.y), ImVec2(s.Clip.z, s.Clip.w), true);
				DrawScrollBar(dl, s);
				dl->PopClipRect();
				scrolls.pop_back();
			}
		};
		for (int i = 0; i < static_cast<int>(items.size()); i++) {
			close(i);
			Item& item = items[static_cast<size_t>(i)];
			if (item.E->Type == ET::ScrollView) scrolls.push_back(i);
			if (item.E->Type == ET::Dropdown && item.E->Editing && view.Running) popup = &item;
			if (item.E->HoverTime > 0.5f && !FocusState().ByKeys && !item.E->Tooltip.empty() && !item.E->Pressed) tip = &item;
			const bool clipped = item.Clip.z <= item.Clip.x || item.Clip.w <= item.Clip.y;
			const bool outside = !item.Transformed && (item.Rect.y > item.Clip.w || item.Rect.y + item.Rect.w < item.Clip.y) && item.E->ShadowSize <= 0.0f && item.E->Type != ET::Text;
			if (clipped || outside || item.Opacity <= 0.0f) continue;
			dl->PushClipRect(ImVec2(item.Clip.x, item.Clip.y), ImVec2(item.Clip.z, item.Clip.w), true);
			DrawItem(dl, item);
			dl->PopClipRect();
		}
		close(static_cast<int>(items.size()));
		if (popup) DrawPopup(dl, *popup, view);
		else if (tip && view.Running) DrawTooltip(dl, *tip, view);
		for (const Item& item : items)
			if (static_cast<uint32_t>(item.Handle) == view.Highlight) {
				ImVec2 corner[4];
				for (int c = 0; c < 4; c++) {
					const glm::vec3 p = item.ToScreen * glm::vec3(item.Rect.x + (c == 1 || c == 2 ? item.Rect.z : 0.0f), item.Rect.y + (c >= 2 ? item.Rect.w : 0.0f), 1.0f);
					corner[c] = ImVec2(p.x, p.y);
				}
				dl->AddPolyline(corner, 4, IM_COL32(255, 150, 30, 255), ImDrawFlags_Closed, 2.0f);
			}
		dl->PopClipRect();
	}
}
