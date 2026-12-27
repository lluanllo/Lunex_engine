#include "stpch.h"
#include "UIItems.h"
#include "UILayout.h"
#include "UIText.h"

#include "ImGui/ImGuiLayer.h"
#include "Project/Project.h"
#include "Renderer/Texture.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <unordered_map>

// Layout: from the entities of a scene to a list of rects ready to react and to be drawn

namespace Lunex::GameUI {

	bool Item::Contains(const glm::vec2& screen) const {
		if (screen.x < Clip.x || screen.y < Clip.y || screen.x >= Clip.z || screen.y >= Clip.w) return false;
		const glm::vec2 p = ToLocal(screen);
		return p.x >= Rect.x && p.y >= Rect.y && p.x < Rect.x + Rect.z && p.y < Rect.y + Rect.w;
	}

	// ============================================================================
	// TEXT
	// ============================================================================

	ImFont* FontOf(const Element& e) {
		const InterfaceFonts& fonts = ImGuiLayer::Fonts();
		ImFont* regular = fonts.Regular ? fonts.Regular : ImGui::GetFont();
		if (e.Font.empty()) return regular;
		if (e.Font == "Medium") return fonts.Medium ? fonts.Medium : regular;
		if (e.Font == "SemiBold") return fonts.SemiBold ? fonts.SemiBold : regular;
		if (e.Font == "Mono") return fonts.Mono ? fonts.Mono : regular;
		static std::unordered_map<std::string, ImFont*> loaded;
		const std::string path = Project::ResolveAssetPath(e.Font).string();
		if (auto it = loaded.find(path); it != loaded.end()) return it->second ? it->second : regular;
		std::error_code ec;
		ImFont* font = std::filesystem::is_regular_file(path, ec) ? ImGui::GetIO().Fonts->AddFontFromFileTTF(path.c_str()) : nullptr;
		if (!font) LNX_LOG_WARN("UI: font not found: {0}", path);
		loaded[path] = font;
		return font ? font : regular;
	}

	std::vector<Line> BreakLines(ImFont* font, float size, const std::string& text, float wrap) {
		std::vector<Line> lines;
		const char* s = text.c_str();
		const char* const end = s + text.size();
		while (true) {
			const char* stop = std::find(s, end, '\n');
			do {
				const char* cut = stop;
				if (wrap > 0.0f && s < stop) cut = std::max(font->CalcWordWrapPosition(size, s, stop, wrap), s + 1);
				lines.push_back({ s, cut, font->CalcTextSizeA(size, FLT_MAX, 0.0f, s, cut).x });
				s = cut;
				if (s < stop) while (s < stop && *s == ' ') s++;   // the space where it was cut
			} while (s < stop);
			if (stop >= end) break;
			s = stop + 1;
		}
		return lines;
	}

	glm::vec4 TextMargin(const Element& e) {
		if (e.Padding != glm::vec4(0.0f)) return e.Padding;
		return e.Type == ET::Text ? glm::vec4(0.0f) : glm::vec4(10.0f, 0.0f, 10.0f, 0.0f);
	}

	std::vector<std::string> OptionsOf(const Element& e) {
		std::vector<std::string> options;
		size_t start = 0;
		for (size_t i = 0; i <= e.Options.size(); i++)
			if (i == e.Options.size() || e.Options[i] == '\n') {
				if (i > start) options.push_back(Localization::Show(e.Options.substr(start, i - start)));
				start = i + 1;
			}
		return options;
	}

	namespace {

		// ============================================================================
		// DATA
		// ============================================================================

		bool PlainName(const std::string& s) {
			if (s.empty() || std::isdigit(static_cast<unsigned char>(s[0]))) return false;
			return std::all_of(s.begin(), s.end(), [](unsigned char c) { return std::isalnum(c) || c == '_' || c == '.'; });
		}

		bool Condition(const std::string& expression) {
			bool ok = false;
			const double v = UIData::Evaluate(expression, &ok);
			return !ok || v != 0.0;   // not known yet: as if there was no binding
		}

		// The variable gives the element its value. Widgets whose variable does not exist yet create it
		void ApplyBinding(Element& e) {
			const std::string& name = e.ValueBinding;
			if (name.empty()) return;
			if (PlainName(name) && !UIData::Has(name)) {
				if (e.Type == ET::InputField) UIData::Set(name, e.Text);
				else if (e.Type == ET::Toggle) UIData::Set(name, e.Checked ? 1.0 : 0.0);
				else if (e.Type == ET::Dropdown) UIData::Set(name, static_cast<double>(e.Selected));
				else if (e.Type == ET::Slider) UIData::Set(name, static_cast<double>(e.Value));
				return;
			}
			if (e.Type == ET::InputField || e.Type == ET::Text || e.Type == ET::Button) { if (PlainName(name) && !e.Editing) e.Text = UIData::Text(name); return; }
			bool ok = false;
			const double v = UIData::Evaluate(name, &ok);
			if (!ok) return;
			if (e.Type == ET::Toggle) e.Checked = v != 0.0;
			else if (e.Type == ET::Dropdown) e.Selected = static_cast<int>(v);
			else e.Value = static_cast<float>(v);
		}

		// ============================================================================
		// TREE
		// ============================================================================

		struct CanvasFrame {
			const UICanvasComponent* C = nullptr;    // null: the default one
			entt::entity Handle = entt::null;
			std::vector<entt::entity> Roots;
			glm::vec4 Rect{ 0.0f };                  // pixels
			float Unit = 1.0f, Depth = 0.0f, Opacity = 1.0f;
			bool Drawn = true;
		};

		struct Builder {
			Scene& S;
			const UISystem::View& V;
			float Dt;
			std::unordered_map<uint64_t, std::vector<entt::entity>> Children;
			std::vector<CanvasFrame> Canvases;
			std::vector<UILayout::Node> Nodes;
			std::vector<Item> Items;                 // Items[i] is laid out by Nodes[i]

			Element& ElementOf(entt::entity h) { return Entity{ h, &S }.GetComponent<Element>(); }

			void Gather() {
				auto view = S.GetAllEntitiesWith<Element>();
				std::unordered_map<entt::entity, size_t> byCanvas;
				std::unordered_map<uint64_t, std::vector<entt::entity>> loose;
				std::unordered_map<uint64_t, Entity> known;   // looking an entity up by id goes through all of them
				auto parentOf = [&](Entity e) -> Entity {
					const uint64_t id = e && e.HasComponent<RelationshipComponent>() ? static_cast<uint64_t>(e.GetComponent<RelationshipComponent>().ParentID) : 0;
					if (!id) return {};
					auto [it, isNew] = known.try_emplace(id);
					if (isNew) it->second = S.GetEntityByUUID(id);
					return it->second;
				};
				for (auto h : view) {
					Entity entity{ h, &S };
					Entity parent = parentOf(entity);
					if (parent && parent.HasComponent<Element>()) { loose[static_cast<uint64_t>(parent.GetUUID())].push_back(h); continue; }
					// Its canvas: the entity itself or the nearest one above
					entt::entity canvas = entt::null;
					for (Entity e = entity; e; e = parentOf(e)) if (e.HasComponent<UICanvasComponent>()) { canvas = static_cast<entt::entity>(e); break; }
					auto [it, isNew] = byCanvas.try_emplace(canvas, Canvases.size());
					if (isNew) {
						CanvasFrame frame;
						frame.Handle = canvas;
						if (canvas != entt::null) frame.C = &Entity{ canvas, &S }.GetComponent<UICanvasComponent>();
						Canvases.push_back(frame);
					}
					Canvases[it->second].Roots.push_back(h);
				}
				auto byOrder = [&](entt::entity a, entt::entity b) { return ElementOf(a).Order < ElementOf(b).Order; };
				for (CanvasFrame& c : Canvases) {
					std::sort(c.Roots.begin(), c.Roots.end());
					if (c.Handle != entt::null) SortLikeHierarchy(c.Roots, Entity{ c.Handle, &S });
					std::stable_sort(c.Roots.begin(), c.Roots.end(), byOrder);
				}
				for (auto& [id, list] : loose) {
					std::sort(list.begin(), list.end());
					SortLikeHierarchy(list, known[id]);
					std::stable_sort(list.begin(), list.end(), byOrder);
					Children[id] = std::move(list);
				}
			}

			// In the order the parent has them
			void SortLikeHierarchy(std::vector<entt::entity>& list, Entity parent) {
				if (!parent || !parent.HasComponent<RelationshipComponent>()) return;
				const auto& ids = parent.GetComponent<RelationshipComponent>().ChildrenIDs;
				auto place = [&](entt::entity h) { return std::find(ids.begin(), ids.end(), Entity{ h, &S }.GetUUID()) - ids.begin(); };
				std::stable_sort(list.begin(), list.end(), [&](entt::entity a, entt::entity b) { return place(a) < place(b); });
			}

			bool IsOnly(entt::entity h) const { return V.Only != 0xFFFFFFFFu && static_cast<uint32_t>(h) == V.Only; }

			// The element is the canvas or something under it
			bool Holds(entt::entity canvas, uint32_t element) {
				if (element == 0xFFFFFFFFu) return false;
				for (Entity e{ static_cast<entt::entity>(element), &S }; e; e = S.GetParent(e)) if (static_cast<entt::entity>(e) == canvas) return true;
				return false;
			}

			void PlaceCanvases() {
				const glm::vec2 reference(UISystem::kReferenceWidth, UISystem::kReferenceHeight);
				for (CanvasFrame& c : Canvases) {
					c.Rect = { V.Min.x, V.Min.y, V.Size.x, V.Size.y };
					c.Unit = UILayout::CanvasScale(UILayout::ScaleMode::Fit, reference, V.Size, 0.0f);
					if (!c.C) continue;
					c.Opacity = c.C->Opacity;
					c.Drawn = (c.C->Visible && c.Opacity > 0.0f && !S.IsHidden(c.Handle)) || IsOnly(c.Handle);
					if (V.ScreenOf && c.C->Space == UICanvasComponent::SpaceType::Screen) c.Drawn = Holds(c.Handle, *V.ScreenOf) && !S.IsHidden(c.Handle);
					if (c.C->Space == UICanvasComponent::SpaceType::Screen) {
						const glm::vec2 margin = V.Size * std::clamp(c.C->SafeArea, 0.0f, 0.4f);
						c.Rect = { V.Min.x + margin.x, V.Min.y + margin.y, V.Size.x - margin.x * 2.0f, V.Size.y - margin.y * 2.0f };
						c.Unit = UILayout::CanvasScale(static_cast<UILayout::ScaleMode>(c.C->Scale), c.C->Reference, glm::vec2(c.Rect.z, c.Rect.w) / V.Zoom, c.C->Blend) * V.Zoom;
						continue;
					}
					if (V.Design) {
						const glm::vec2 size = c.C->Reference * c.Unit, at = V.Min + (V.Size - size) * 0.5f;
						c.Rect = { at.x, at.y, size.x, size.y };
						continue;
					}
					if (!V.ViewProjection) { c.Drawn = false; continue; }
					const glm::vec3 at = glm::vec3(S.GetWorldTransform(Entity{ c.Handle, &S })[3]) + c.C->WorldOffset;
					const glm::vec4 clip = *V.ViewProjection * glm::vec4(at, 1.0f);
					c.Depth = clip.w;
					if (clip.w < 0.01f || (c.C->MaxDistance > 0.0f && clip.w > c.C->MaxDistance)) { c.Drawn = false; continue; }
					if (c.C->ShrinkWithDistance) c.Unit *= c.C->FullSizeDistance / clip.w;
					const glm::vec2 center = V.Min + glm::vec2(clip.x / clip.w * 0.5f + 0.5f, 0.5f - clip.y / clip.w * 0.5f) * V.Size, size = c.C->Reference * c.Unit;
					c.Rect = { center.x - size.x * 0.5f, center.y - size.y * 0.5f, size.x, size.y };
				}
				// The ones in the world first, the far ones behind
				std::stable_sort(Canvases.begin(), Canvases.end(), [](const CanvasFrame& a, const CanvasFrame& b) {
					const bool wa = a.C && a.C->Space == UICanvasComponent::SpaceType::World, wb = b.C && b.C->Space == UICanvasComponent::SpaceType::World;
					if (wa != wb) return wa;
					if (wa) return a.Depth > b.Depth;
					return (a.C ? a.C->Order : 0) < (b.C ? b.C->Order : 0);
				});
			}

			// ============================================================================
			// ITEMS
			// ============================================================================

			void Hide(entt::entity h) {
				Element& e = ElementOf(h);
				if (V.Running) {
					e.Hovered = e.Pressed = e.Clicked = e.Changed = e.Editing = e.Submitted = false;
					e.Shown = 0.0f;
					e.HoverTime = 0.0f;
					e.StateColor = glm::vec4(-1.0f);
				}
				e.DrawIndex = -1;
				if (auto it = Children.find(static_cast<uint64_t>(Entity{ h, &S }.GetUUID())); it != Children.end()) for (entt::entity c : it->second) Hide(c);
			}

			// Adds an element and what is below it. Returns its node, -1 when it is not visible
			int Add(entt::entity h, int parent, int canvas) {
				Entity entity{ h, &S };
				Element& e = entity.GetComponent<Element>();
				if (V.Running) ApplyBinding(e);
				const bool visible = ((e.Visible && !S.IsHidden(h)) || IsOnly(h)) && (!V.Running || e.VisibleBinding.empty() || Condition(e.VisibleBinding));
				const bool effect = e.Effect != Element::ShowEffect::None && e.EffectTime > 0.0f;
				if (!V.Running) e.Shown = 1.0f;
				else {
					if (e.Shown < 0.0f) e.Shown = effect ? 0.0f : 1.0f;
					const float step = effect ? Dt / e.EffectTime : 1.0f;
					e.Shown = std::clamp(e.Shown + (visible ? step : -step), 0.0f, 1.0f);
				}
				if (!visible && (!V.Running || !effect || e.Shown <= 0.0f || e.DrawIndex < 0)) { Hide(h); return -1; }

				const int index = static_cast<int>(Items.size());
				Items.emplace_back();
				Nodes.emplace_back();
				{
					Item& item = Items.back();
					item.Handle = h;
					item.E = &e;
					item.ID = static_cast<uint64_t>(entity.GetUUID());
					item.Parent = parent;
					item.Canvas = canvas;
					item.Unit = Canvases[static_cast<size_t>(canvas)].Unit;
					item.Enabled = e.Interactable && (parent < 0 || Items[static_cast<size_t>(parent)].Enabled) && (!V.Running || e.EnabledBinding.empty() || Condition(e.EnabledBinding));
					item.Leaving = !visible || (parent >= 0 && Items[static_cast<size_t>(parent)].Leaving);
					item.Appeared = e.DrawIndex < 0;
					if (e.Type == ET::Dropdown) {
						const auto options = OptionsOf(e);
						if (e.Selected >= 0 && e.Selected < static_cast<int>(options.size())) item.Text = options[static_cast<size_t>(e.Selected)];
					}
					else item.Text = e.Type == ET::InputField ? e.Text : Localization::Show(e.Text);
				}
				Describe(index);

				if (auto it = Children.find(Items[static_cast<size_t>(index)].ID); it != Children.end())
					for (entt::entity c : it->second) {
						const int child = Add(c, index, canvas);
						if (child >= 0) Nodes[static_cast<size_t>(index)].Children.push_back(child);
					}
				Items[static_cast<size_t>(index)].End = static_cast<int>(Items.size());
				return index;
			}

			// What the layout needs to know of an element
			void Describe(int index) {
				const Item& item = Items[static_cast<size_t>(index)];
				const Element& e = *item.E;
				UILayout::Node& n = Nodes[static_cast<size_t>(index)];
				if (e.Anchor == Element::AnchorPreset::Custom) { n.AnchorMin = e.AnchorMin; n.AnchorMax = e.AnchorMax; n.Pivot = e.Pivot; }
				else UILayout::Preset(static_cast<int>(e.Anchor), n.AnchorMin, n.AnchorMax, n.Pivot);
				n.Position = e.Position;
				n.Size = e.Size;
				n.FitWidth = e.FitWidth;
				n.FitHeight = e.FitHeight;
				n.Grow = e.Grow;
				n.IgnoreLayout = e.IgnoreLayout;
				n.Layout = static_cast<UILayout::Container>(std::clamp(e.Layout, 0, 3));
				n.Padding = e.Padding;
				n.Spacing = e.Spacing;
				n.ChildAlign = std::clamp(e.ChildAlign, 0, 8);
				n.Columns = e.Columns;
				if (e.Type == ET::ScrollView) n.Scroll = e.Scroll;

				if (e.Type == ET::Image && e.RuntimeImage && e.RuntimeImage->IsLoaded()) {
					n.Natural = glm::vec2(static_cast<float>(e.RuntimeImage->GetWidth()), static_cast<float>(e.RuntimeImage->GetHeight())) * e.ImageScale;
					// As high as its shape asks for once the width is known
					const float ratio = n.Natural.y / std::max(n.Natural.x, 1.0f);
					if (e.FitHeight && !e.FitWidth) n.HeightForWidth = [ratio](float width) { return width * ratio; };
					return;
				}
				const bool stretched = n.AnchorMax != n.AnchorMin;
				if (item.Text.empty() || (!e.FitWidth && !e.FitHeight && !(stretched && item.Parent >= 0))) return;
				const float unit = std::max(item.Unit, 1e-4f), size = std::max(e.FontSize * unit, 1.0f);
				ImFont* font = FontOf(e);
				const glm::vec4 extra = TextMargin(e) - e.Padding;
				const float line = e.FontSize * e.LineHeight, around = extra.y + extra.w, sides = extra.x + extra.z;
				float widest = 0.0f;
				const auto lines = BreakLines(font, size, item.Text, 0.0f);
				for (const Line& l : lines) widest = std::max(widest, l.Width);
				n.Natural = { std::ceil(widest) / unit + 0.5f + sides, line * static_cast<float>(lines.size()) + around };
				if (e.TextWrap)
					n.HeightForWidth = [font, size, unit, line, around, sides, text = item.Text](float width) {
						return line * static_cast<float>(BreakLines(font, size, text, std::max((width - sides) * unit, 1.0f)).size()) + around;
					};
			}

			// ============================================================================
			// RESULT
			// ============================================================================

			void Resolve() {
				for (size_t i = 0; i < Items.size(); i++) {
					Item& item = Items[i];
					Element& e = *item.E;
					const CanvasFrame& canvas = Canvases[static_cast<size_t>(item.Canvas)];
					const Item* parent = item.Parent >= 0 ? &Items[static_cast<size_t>(item.Parent)] : nullptr;
					const glm::vec4 units = Nodes[i].Rect;
					item.Rect = { canvas.Rect.x + units.x * item.Unit, canvas.Rect.y + units.y * item.Unit, units.z * item.Unit, units.w * item.Unit };
					item.Opacity = (parent ? parent->Opacity : canvas.Opacity) * std::clamp(e.Opacity, 0.0f, 1.0f);
					item.Clip = parent ? ChildClip(*parent) : glm::vec4(V.Min, V.Min + V.Size);
					item.ToScreen = parent ? parent->ToScreen : glm::mat3(1.0f);
					item.Transformed = parent && parent->Transformed;
					Transform(item, canvas);

					e.Rect = item.Rect;
					e.ParentRect = canvas.Rect;
					if (parent) {
						const Element& p = *parent->E;
						const glm::vec2 scroll = p.Type == ET::ScrollView ? p.Scroll : glm::vec2(0.0f);
						e.ParentRect = { parent->Rect.x + (p.Padding.x - scroll.x) * item.Unit, parent->Rect.y + (p.Padding.y - scroll.y) * item.Unit,
							std::max(parent->Rect.z - (p.Padding.x + p.Padding.z) * item.Unit, 0.0f), std::max(parent->Rect.w - (p.Padding.y + p.Padding.w) * item.Unit, 0.0f) };
					}
					e.ClipRect = item.Clip;
					e.ToScreen = item.ToScreen;
					e.UnitScale = item.Unit;
					e.DrawIndex = static_cast<int>(i);
					e.Content = Nodes[i].Content;
				}
			}

			static glm::vec4 ChildClip(const Item& item) {
				if (!item.E->ClipChildren && item.E->Type != ET::ScrollView) return item.Clip;
				glm::vec2 lo(1e9f), hi(-1e9f);
				for (int c = 0; c < 4; c++) {
					glm::vec2 p(item.Rect.x + (c & 1 ? item.Rect.z : 0.0f), item.Rect.y + (c & 2 ? item.Rect.w : 0.0f));
					if (item.Transformed) p = glm::vec2(item.ToScreen * glm::vec3(p, 1.0f));
					lo = glm::min(lo, p);
					hi = glm::max(hi, p);
				}
				const glm::vec2 a = glm::max(lo, glm::vec2(item.Clip.x, item.Clip.y));
				return { a, glm::max(glm::min(hi, glm::vec2(item.Clip.z, item.Clip.w)), a) };
			}

			void Transform(Item& item, const CanvasFrame& canvas) {
				Element& e = *item.E;
				glm::vec2 move = e.Offset * item.Unit + e.Drag;
				float scale = e.Scale * e.StateScale;
				if (e.Shown < 1.0f) {
					const float t = Ease(static_cast<UIEase>(e.EffectEase), e.Shown);
					using SE = Element::ShowEffect;
					const glm::vec4 c = canvas.Rect, r = item.Rect;
					switch (e.Effect) {
						case SE::Zoom: scale *= 0.7f + 0.3f * t; [[fallthrough]];
						case SE::Fade: item.Opacity *= std::clamp(t, 0.0f, 1.0f); break;
						case SE::SlideLeft: move.x -= (r.x + r.z - c.x) * (1.0f - t); break;
						case SE::SlideRight: move.x += (c.x + c.z - r.x) * (1.0f - t); break;
						case SE::SlideUp: move.y -= (r.y + r.w - c.y) * (1.0f - t); break;
						case SE::SlideDown: move.y += (c.y + c.w - r.y) * (1.0f - t); break;
						default: break;
					}
				}
				if (scale == 1.0f && e.Rotation == 0.0f && move == glm::vec2(0.0f)) return;
				const glm::vec2 pivot = e.Anchor == Element::AnchorPreset::Custom ? e.Pivot : glm::vec2(0.5f);
				const glm::vec2 center(item.Rect.x + item.Rect.z * pivot.x, item.Rect.y + item.Rect.w * pivot.y);
				const float angle = glm::radians(e.Rotation), c = std::cos(angle) * scale, s = std::sin(angle) * scale;
				glm::mat3 m(1.0f);
				m[0] = { c, s, 0.0f };
				m[1] = { -s, c, 0.0f };
				m[2] = { center + move - glm::vec2(c * center.x - s * center.y, s * center.x + c * center.y), 1.0f };
				item.ToScreen = item.ToScreen * m;
				item.Transformed = true;
			}

			// The element being dragged goes over the rest
			void RaiseDragged() {
				for (size_t i = 0; i < Items.size(); i++) {
					if (Items[i].E->Drag == glm::vec2(0.0f)) continue;
					const int from = static_cast<int>(i), to = Items[i].End, count = static_cast<int>(Items.size());
					const glm::vec4 all(V.Min, V.Min + V.Size);
					for (int k = from; k < to; k++) Items[static_cast<size_t>(k)].Clip = all;
					std::rotate(Items.begin() + from, Items.begin() + to, Items.end());
					auto moved = [&](int k) { return k < from ? k : k < to ? k + count - to : k - (to - from); };
					for (int k = 0; k < count; k++) {
						Item& item = Items[static_cast<size_t>(k)];
						if (k >= count - (to - from)) item.End += count - to;
						else if (item.End >= to) item.End -= to - from;   // (its old parents end before it now)
						if (item.Parent >= 0) item.Parent = moved(item.Parent);
						item.E->DrawIndex = k;
					}
					return;
				}
			}
		};
	}

	std::vector<Item> Build(Scene& scene, const UISystem::View& view, float dt) {
		Builder b{ scene, view, dt };
		b.Gather();
		b.PlaceCanvases();
		for (size_t c = 0; c < b.Canvases.size(); c++) {
			const CanvasFrame& canvas = b.Canvases[c];
			if (!canvas.Drawn || canvas.Unit <= 0.0f) { for (entt::entity h : canvas.Roots) b.Hide(h); continue; }
			for (entt::entity h : canvas.Roots) {
				if (view.Only != 0xFFFFFFFFu && !b.IsOnly(h) && !b.IsOnly(canvas.Handle)) { b.Hide(h); continue; }
				const int root = b.Add(h, -1, static_cast<int>(c));
				if (root >= 0) UILayout::Arrange(b.Nodes, root, { 0.0f, 0.0f, canvas.Rect.z / canvas.Unit, canvas.Rect.w / canvas.Unit });
			}
		}
		b.Resolve();
		if (view.Running) b.RaiseDragged();
		return std::move(b.Items);
	}
}
