#include "stpch.h"
#include "UILayout.h"

#include <algorithm>
#include <cmath>

namespace Lunex::UILayout {

	namespace {
		using Nodes = std::vector<Node>;

		const Node& At(const Nodes& nodes, int i) { return nodes[static_cast<size_t>(i)]; }
		bool Stretched(const Node& n, int axis) { return n.AnchorMax[axis] > n.AnchorMin[axis] + 1e-5f; }
		bool InFlow(const Nodes& nodes, const Node& parent, int child) { return parent.Layout != Container::None && !At(nodes, child).IgnoreLayout; }
		float GrowOf(const Nodes& nodes, int i) { return std::max(At(nodes, i).Grow, 0.0f); }

		std::vector<int> Flow(const Nodes& nodes, const Node& n) {
			std::vector<int> flow;
			for (int c : n.Children) if (InFlow(nodes, n, c)) flow.push_back(c);
			return flow;
		}

		// Width an element takes by itself (in a container, or to fit its content)
		float WidthOf(const Nodes& nodes, int index) {
			const Node& n = At(nodes, index);
			if (!n.FitWidth) return Stretched(n, 0) ? std::max(n.Size.x, n.Natural.x + n.Padding.x + n.Padding.z) : n.Size.x;
			float content = n.Natural.x;
			if (n.FitWidth) {
				float sum = 0.0f, widest = 0.0f;
				int count = 0;
				for (int c : n.Children) {
					if (!InFlow(nodes, n, c)) continue;
					const float w = WidthOf(nodes, c);
					sum += w;
					widest = std::max(widest, w);
					count++;
				}
				if (n.Layout == Container::Horizontal && count) content = std::max(content, sum + n.Spacing.x * static_cast<float>(count - 1));
				else if (n.Layout == Container::Vertical) content = std::max(content, widest);
				else if (n.Layout == Container::Grid && count) {
					const int columns = std::min(std::max(n.Columns, 1), count);
					content = std::max(content, widest * static_cast<float>(columns) + n.Spacing.x * static_cast<float>(columns - 1));
				}
			}
			return content + n.Padding.x + n.Padding.z;
		}

		// Widths of the flow children of a horizontal container of this inner width
		std::vector<float> RowWidths(const Nodes& nodes, const std::vector<int>& flow, float inner, float spacing) {
			std::vector<float> widths;
			float used = flow.empty() ? 0.0f : spacing * static_cast<float>(flow.size() - 1), grow = 0.0f;
			for (int c : flow) {
				widths.push_back(WidthOf(nodes, c));
				used += widths.back();
				grow += GrowOf(nodes, c);
			}
			if (grow > 0.0f)
				for (size_t i = 0; i < flow.size(); i++) widths[i] = std::max(widths[i] + (inner - used) * GrowOf(nodes, flow[i]) / grow, 0.0f);
			return widths;
		}

		// Width of a child across a vertical container or in a grid cell
		float CrossWidth(const Nodes& nodes, int c, float inner) { return Stretched(At(nodes, c), 0) ? inner : WidthOf(nodes, c); }

		float CellWidth(const Node& n, float inner) {
			const float columns = static_cast<float>(std::max(n.Columns, 1));
			return std::max((inner - n.Spacing.x * (columns - 1.0f)) / columns, 0.0f);
		}

		// Height of an element whose width is already decided
		float HeightOf(const Nodes& nodes, int index, float width) {
			const Node& n = At(nodes, index);
			if (!n.FitHeight && !Stretched(n, 1)) return n.Size.y;
			const float inner = std::max(width - n.Padding.x - n.Padding.z, 0.0f);
			float content = n.HeightForWidth ? n.HeightForWidth(inner) : n.Natural.y;
			if (!n.FitHeight) return std::max(n.Size.y, content + n.Padding.y + n.Padding.w);   // stretched, in a container
			const std::vector<int> flow = Flow(nodes, n);
			if (!flow.empty()) {
				float height = 0.0f;
				if (n.Layout == Container::Horizontal) {
					const auto widths = RowWidths(nodes, flow, inner, n.Spacing.x);
					for (size_t i = 0; i < flow.size(); i++) height = std::max(height, HeightOf(nodes, flow[i], widths[i]));
				}
				else if (n.Layout == Container::Vertical) {
					for (int c : flow) height += HeightOf(nodes, c, CrossWidth(nodes, c, inner));
					height += n.Spacing.y * static_cast<float>(flow.size() - 1);
				}
				else {
					const size_t columns = static_cast<size_t>(std::max(n.Columns, 1));
					const float cell = CellWidth(n, inner);
					for (size_t i = 0; i < flow.size(); i += columns) {
						float row = 0.0f;
						for (size_t k = i; k < std::min(flow.size(), i + columns); k++) row = std::max(row, HeightOf(nodes, flow[k], CrossWidth(nodes, flow[k], cell)));
						height += row + (i ? n.Spacing.y : 0.0f);
					}
				}
				content = std::max(content, height);
			}
			return content + n.Padding.y + n.Padding.w;
		}

		void ArrangeChildren(Nodes& nodes, int index);

		void Place(Nodes& nodes, int index, const glm::vec4& rect) {
			nodes[static_cast<size_t>(index)].Rect = rect;
			ArrangeChildren(nodes, index);
		}

		void PlaceByAnchors(Nodes& nodes, int index, const glm::vec4& parent) {
			const Node& n = At(nodes, index);
			const glm::vec2 from(parent.x, parent.y), extent(parent.z, parent.w);
			glm::vec2 at(0.0f), size(0.0f);
			for (int a = 0; a < 2; a++)
				if (Stretched(n, a)) {
					at[a] = from[a] + extent[a] * n.AnchorMin[a] + n.Position[a];
					size[a] = std::max(from[a] + extent[a] * n.AnchorMax[a] - n.Size[a] - at[a], 0.0f);
				}
			if (!Stretched(n, 0)) size.x = WidthOf(nodes, index);
			if (!Stretched(n, 1)) size.y = HeightOf(nodes, index, size.x);
			for (int a = 0; a < 2; a++)
				if (!Stretched(n, a)) at[a] = from[a] + extent[a] * n.AnchorMin[a] + n.Position[a] - size[a] * n.Pivot[a];
			Place(nodes, index, { at.x, at.y, size.x, size.y });
		}

		void ArrangeChildren(Nodes& nodes, int index) {
			const Node n = At(nodes, index);
			const glm::vec4 inner(n.Rect.x + n.Padding.x - n.Scroll.x, n.Rect.y + n.Padding.y - n.Scroll.y,
				std::max(n.Rect.z - n.Padding.x - n.Padding.z, 0.0f), std::max(n.Rect.w - n.Padding.y - n.Padding.w, 0.0f));
			const std::vector<int> flow = Flow(nodes, n);
			const float ax = static_cast<float>(n.ChildAlign % 3) * 0.5f, ay = static_cast<float>(n.ChildAlign / 3) * 0.5f;

			if (n.Layout == Container::Horizontal && !flow.empty()) {
				const auto widths = RowWidths(nodes, flow, inner.z, n.Spacing.x);
				float total = n.Spacing.x * static_cast<float>(flow.size() - 1);
				for (float w : widths) total += w;
				float x = inner.x + std::max(inner.z - total, 0.0f) * ax;
				for (size_t i = 0; i < flow.size(); i++) {
					const float h = Stretched(At(nodes, flow[i]), 1) ? inner.w : HeightOf(nodes, flow[i], widths[i]);
					Place(nodes, flow[i], { x, inner.y + (inner.w - h) * ay, widths[i], h });
					x += widths[i] + n.Spacing.x;
				}
			}
			else if (n.Layout == Container::Vertical && !flow.empty()) {
				std::vector<glm::vec2> sizes;
				float total = n.Spacing.y * static_cast<float>(flow.size() - 1), grow = 0.0f;
				for (int c : flow) {
					const float w = CrossWidth(nodes, c, inner.z);
					sizes.push_back({ w, HeightOf(nodes, c, w) });
					total += sizes.back().y;
					grow += GrowOf(nodes, c);
				}
				const float free = inner.w - total;
				if (grow > 0.0f)
					for (size_t i = 0; i < flow.size(); i++) sizes[i].y = std::max(sizes[i].y + free * GrowOf(nodes, flow[i]) / grow, 0.0f);
				float y = inner.y + (grow > 0.0f ? 0.0f : std::max(free, 0.0f) * ay);
				for (size_t i = 0; i < flow.size(); i++) {
					Place(nodes, flow[i], { inner.x + (inner.z - sizes[i].x) * ax, y, sizes[i].x, sizes[i].y });
					y += sizes[i].y + n.Spacing.y;
				}
			}
			else if (n.Layout == Container::Grid && !flow.empty()) {
				const size_t columns = static_cast<size_t>(std::max(n.Columns, 1));
				const float cell = CellWidth(n, inner.z);
				float y = inner.y;
				for (size_t i = 0; i < flow.size(); i += columns) {
					float row = 0.0f;
					std::vector<glm::vec2> sizes;
					for (size_t k = i; k < std::min(flow.size(), i + columns); k++) {
						const float w = CrossWidth(nodes, flow[k], cell);
						sizes.push_back({ w, HeightOf(nodes, flow[k], w) });
						row = std::max(row, sizes.back().y);
					}
					for (size_t k = 0; k < sizes.size(); k++) {
						const int c = flow[i + k];
						const float h = Stretched(At(nodes, c), 1) ? row : sizes[k].y;
						const float x = inner.x + static_cast<float>(k) * (cell + n.Spacing.x);
						Place(nodes, c, { x + (cell - sizes[k].x) * ax, y + (row - h) * ay, sizes[k].x, h });
					}
					y += row + n.Spacing.y;
				}
			}
			for (int c : n.Children) if (!InFlow(nodes, n, c)) PlaceByAnchors(nodes, c, inner);

			glm::vec2 extent(0.0f);
			for (int c : n.Children) {
				const glm::vec4& r = At(nodes, c).Rect;
				extent = glm::max(extent, glm::vec2(r.x + r.z - inner.x, r.y + r.w - inner.y));
			}
			nodes[static_cast<size_t>(index)].Content = extent + glm::vec2(n.Padding.x + n.Padding.z, n.Padding.y + n.Padding.w);
		}
	}

	void Arrange(std::vector<Node>& nodes, int root, const glm::vec4& parent) { PlaceByAnchors(nodes, root, parent); }

	void Preset(int preset, glm::vec2& min, glm::vec2& max, glm::vec2& pivot) {
		if (preset >= 9) { min = glm::vec2(0.0f); max = glm::vec2(1.0f); pivot = glm::vec2(0.5f); return; }
		min = max = pivot = glm::vec2(static_cast<float>(preset % 3), static_cast<float>(preset / 3)) * 0.5f;
	}

	void KeepRect(const glm::vec4& rect, const glm::vec4& parent, const glm::vec2& min, const glm::vec2& max, const glm::vec2& pivot, glm::vec2& position, glm::vec2& size) {
		for (int a = 0; a < 2; a++) {
			const float from = parent[a], extent = parent[a + 2];
			if (max[a] > min[a] + 1e-5f) {
				position[a] = rect[a] - (from + extent * min[a]);
				size[a] = from + extent * max[a] - (rect[a] + rect[a + 2]);
			}
			else {
				size[a] = rect[a + 2];
				position[a] = rect[a] + rect[a + 2] * pivot[a] - (from + extent * min[a]);
			}
		}
	}

	float CanvasScale(ScaleMode mode, const glm::vec2& reference, const glm::vec2& screen, float blend) {
		const glm::vec2 s = screen / glm::max(reference, glm::vec2(1.0f));
		switch (mode) {
			case ScaleMode::MatchWidth: return s.x;
			case ScaleMode::MatchHeight: return s.y;
			// Halfway in powers of two, so twice as wide and half as high cancel out
			case ScaleMode::Blend: return std::exp2(glm::mix(std::log2(std::max(s.x, 1e-6f)), std::log2(std::max(s.y, 1e-6f)), blend));
			case ScaleMode::Pixels: return 1.0f;
			default: return std::min(s.x, s.y);
		}
	}

	int Navigate(const std::vector<glm::vec4>& rects, int from, const glm::vec2& direction, bool wrap) {
		if (from < 0 || from >= static_cast<int>(rects.size())) return rects.empty() ? -1 : 0;
		const int axis = std::abs(direction.x) > std::abs(direction.y) ? 0 : 1;
		const float sign = direction[axis] >= 0.0f ? 1.0f : -1.0f;
		const glm::vec4& a = rects[static_cast<size_t>(from)];
		const float centerA = a[axis] + a[axis + 2] * 0.5f, crossA = a[1 - axis] + a[3 - axis] * 0.5f;
		int best = -1, other = -1;
		float bestScore = 1e30f, otherScore = 1e30f;
		for (int i = 0; i < static_cast<int>(rects.size()); i++) {
			if (i == from) continue;
			const glm::vec4& b = rects[static_cast<size_t>(i)];
			const float along = (b[axis] + b[axis + 2] * 0.5f - centerA) * sign;
			// Across: nothing while the two overlap on that side, else the gap between them
			const float lo = std::max(a[1 - axis], b[1 - axis]), hi = std::min(a[1 - axis] + a[3 - axis], b[1 - axis] + b[3 - axis]);
			const float gap = std::max(lo - hi, 0.0f), offset = std::abs(b[1 - axis] + b[3 - axis] * 0.5f - crossA);
			const float score = along + gap * 3.0f + offset * 0.1f;
			if (along > 1.0f && score < bestScore) { bestScore = score; best = i; }
			// The other way round, the farthest one (for wrapping), in the same row or column only
			else if (along < -1.0f && gap <= 0.0f && score < otherScore) { otherScore = score; other = i; }
		}
		return best >= 0 ? best : (wrap ? other : -1);
	}
}
