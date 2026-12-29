#include "stpch.h"
#include "ScanMaker.h"

#include "stb_image.h"
#include "stb_image_write.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <utility>

namespace Lunex::Nature {

	namespace {
		constexpr int kMost = 2048;            // texels of a map
		constexpr int kMask = 512;             // of the mask the cuts are found in
		constexpr int kMostCuts = 64;
		constexpr int kPad = 12;               // around each cut: 1.5 texels of a mip 3
		constexpr int kThumb = 256;
		constexpr float kSolid = 0.35f;

		struct Picture { int W = 0, H = 0; std::vector<uint8_t> Rgba; };   // top row first

		struct Img {
			int W = 0, H = 0, C = 0;
			std::vector<float> P;
			Img() = default;
			Img(int w, int h, int c) : W(w), H(h), C(c), P(static_cast<size_t>(w) * h * c, 0.0f) {}
			float* At(int x, int y) { return &P[(static_cast<size_t>(y) * W + x) * C]; }
			const float* At(int x, int y) const { return &P[(static_cast<size_t>(y) * W + x) * C]; }
		};

		bool Load(const std::filesystem::path& file, Picture& out, std::string& error) {
			// (read by hand: names that are not ASCII)
			std::ifstream in(file, std::ios::binary);
			const std::vector<char> bytes{ std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>() };
			const std::string name = file.filename().string();
			if (bytes.empty() || bytes.size() > 0x7fffffff) { error = "Cannot read " + name; return false; }
			int channels = 0;
			stbi_set_flip_vertically_on_load_thread(0);
			stbi_uc* data = stbi_load_from_memory(reinterpret_cast<const stbi_uc*>(bytes.data()), static_cast<int>(bytes.size()), &out.W, &out.H, &channels, 4);
			stbi_set_flip_vertically_on_load_thread(1);   // (as the engine leaves it)
			if (!data) { error = name + " is not a picture that can be read"; return false; }
			out.Rgba.assign(data, data + static_cast<size_t>(out.W) * out.H * 4);
			stbi_image_free(data);
			return true;
		}

		// The places of a row that each place of another row takes, with their weights
		std::vector<std::vector<std::pair<int, float>>> Taps(int from, int to, bool wrap) {
			std::vector<std::vector<std::pair<int, float>>> taps(to);
			const double step = static_cast<double>(from) / to;
			const auto in = [&](int i) { return wrap ? (i % from + from) % from : std::clamp(i, 0, from - 1); };
			for (int i = 0; i < to; i++) {
				if (step > 1.0) {   // (smaller: the area)
					const double a = i * step, b = a + step;
					for (int j = static_cast<int>(a); j < b && j < from; j++) taps[i].push_back({ j, static_cast<float>((std::min(b, j + 1.0) - std::max(a, static_cast<double>(j))) / step) });
				}
				else {
					const double at = (i + 0.5) * step - 0.5;
					const int j = static_cast<int>(std::floor(at));
					const float f = static_cast<float>(at - j);
					taps[i] = { { in(j), 1.0f - f }, { in(j + 1), f } };
				}
			}
			return taps;
		}

		// `get(x, y, values)` gives the `c` values of a place
		template<typename F>
		Img Resample(int sw, int sh, int c, int w, int h, bool wrap, F get) {
			Img out(w, h, c);
			const auto across = Taps(sw, w, wrap), along = Taps(sh, h, wrap);
			std::vector<float> one(c);
			for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
				float* to = out.At(x, y);
				for (const auto& [j, wy] : along[y]) for (const auto& [i, wx] : across[x]) {
					get(i, j, one.data());
					for (int k = 0; k < c; k++) to[k] += one[k] * wx * wy;
				}
			}
			return out;
		}

		Img Fit(const Picture& p, int w, int h, bool wrap) {
			return Resample(p.W, p.H, 3, w, h, wrap, [&](int x, int y, float* v) {
				const uint8_t* at = &p.Rgba[(static_cast<size_t>(y) * p.W + x) * 4];
				for (int k = 0; k < 3; k++) v[k] = at[k] / 255.0f;
			});
		}
		float Luma(const float* c) { return 0.2126f * c[0] + 0.7152f * c[1] + 0.0722f * c[2]; }

		// One map of the set at this size, or the values it has when there is none
		bool Map(const std::filesystem::path& file, int w, int h, bool wrap, glm::vec3 none, Img& out, std::string& error) {
			if (file.empty()) {
				out = Img(w, h, 3);
				for (size_t i = 0; i < out.P.size(); i++) out.P[i] = none[static_cast<int>(i % 3)];
				return true;
			}
			Picture picture;
			if (!Load(file, picture, error)) return false;
			out = Fit(picture, w, h, wrap);
			return true;
		}

		// Which region each place of the small mask is in (-1: none)
		struct Regions {
			int W = 0, H = 0, Count = 0;
			std::vector<int> Of;
			std::vector<uint8_t> Solid;
			int At(const Sheet& s, int x, int y) const { return Of[static_cast<size_t>(y * H / s.Height) * W + x * W / s.Width]; }
		};

		Regions FindRegions(const Sheet& sheet, float alpha, int radius) {
			Regions r;
			const float scale = std::max(1.0f, std::max(sheet.Width, sheet.Height) / static_cast<float>(kMask));
			r.W = std::max(1, static_cast<int>(sheet.Width / scale));
			r.H = std::max(1, static_cast<int>(sheet.Height / scale));
			r.Solid.assign(static_cast<size_t>(r.W) * r.H, 0);
			// (any pixel of the block: thin stems stay)
			for (int y = 0; y < sheet.Height; y++) for (int x = 0; x < sheet.Width; x++)
				if (sheet.Rgba[(static_cast<size_t>(y) * sheet.Width + x) * 4 + 3] > alpha * 255.0f) r.Solid[static_cast<size_t>(y * r.H / sheet.Height) * r.W + x * r.W / sheet.Width] = 1;
			std::vector<uint8_t> wide = r.Solid, next = r.Solid;
			for (int pass = 0; pass < 2; pass++) {
				for (int y = 0; y < r.H; y++) for (int x = 0; x < r.W; x++)
					for (int d = -radius; d <= radius; d++) {
						const int i = pass ? x : x + d, j = pass ? y + d : y;
						if (i >= 0 && j >= 0 && i < r.W && j < r.H && wide[static_cast<size_t>(j) * r.W + i]) { next[static_cast<size_t>(y) * r.W + x] = 1; break; }
					}
				wide = next;
			}
			r.Of.assign(wide.size(), -1);
			std::vector<int> open;
			for (int start = 0; start < static_cast<int>(wide.size()); start++) {
				if (!wide[start] || r.Of[start] >= 0) continue;
				r.Of[start] = r.Count;
				open.push_back(start);
				while (!open.empty()) {
					const int at = open.back();
					open.pop_back();
					for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) {
						const int x = at % r.W + dx, y = at / r.W + dy;
						if (x < 0 || y < 0 || x >= r.W || y >= r.H) continue;
						const int to = y * r.W + x;
						if (wide[to] && r.Of[to] < 0) { r.Of[to] = r.Count; open.push_back(to); }
					}
				}
				r.Count++;
			}
			return r;
		}

		bool Opaque(const Sheet& sheet) {
			for (size_t i = 3; i < sheet.Rgba.size(); i += 4) if (sheet.Rgba[i] < 255) return false;
			return true;
		}

		// A box in pixels, from the top: x0, y0, x1, y1 (the ends not included)
		glm::ivec4 Pixels(const Sheet& s, const glm::vec4& box) {
			const int x0 = std::clamp(static_cast<int>(std::floor(std::min(box.x, box.z) * s.Width + 0.01f)), 0, s.Width - 1);
			const int y0 = std::clamp(static_cast<int>(std::floor((1.0f - std::max(box.y, box.w)) * s.Height + 0.01f)), 0, s.Height - 1);
			const int x1 = std::clamp(static_cast<int>(std::ceil(std::max(box.x, box.z) * s.Width - 0.01f)), x0 + 1, s.Width);
			const int y1 = std::clamp(static_cast<int>(std::ceil((1.0f - std::min(box.y, box.w)) * s.Height - 0.01f)), y0 + 1, s.Height);
			return { x0, y0, x1, y1 };
		}

		// Texels that are not solid take what the nearest solid one has, so that no mip gets a halo
		void Bleed(Img& img, int alpha) {
			const int w = img.W, h = img.H;
			std::vector<int> closest(static_cast<size_t>(w) * h, -1);
			for (int i = 0; i < w * h; i++) if (img.P[static_cast<size_t>(i) * img.C + alpha] > kSolid) closest[i] = i;
			const auto away = [&](int x, int y, int from) { const int dx = x - from % w, dy = y - from / w; return dx * dx + dy * dy; };
			const auto take = [&](int x, int y, int dx, int dy) {
				const int i = x + dx, j = y + dy;
				if (i < 0 || j < 0 || i >= w || j >= h) return;
				const int from = closest[j * w + i];
				int& mine = closest[y * w + x];
				if (from >= 0 && (mine < 0 || away(x, y, from) < away(x, y, mine))) mine = from;
			};
			for (int y = 0; y < h; y++) {
				for (int x = 0; x < w; x++) { take(x, y, -1, 0); take(x, y, 0, -1); take(x, y, -1, -1); take(x, y, 1, -1); }
				for (int x = w - 1; x >= 0; x--) take(x, y, 1, 0);
			}
			for (int y = h - 1; y >= 0; y--) {
				for (int x = w - 1; x >= 0; x--) { take(x, y, 1, 0); take(x, y, 0, 1); take(x, y, 1, 1); take(x, y, -1, 1); }
				for (int x = 0; x < w; x++) take(x, y, -1, 0);
			}
			for (int i = 0; i < w * h; i++) {
				if (closest[i] < 0 || closest[i] == i) continue;
				for (int k = 0; k < img.C; k++) if (k != alpha) img.P[static_cast<size_t>(i) * img.C + k] = img.P[static_cast<size_t>(closest[i]) * img.C + k];
			}
		}

		uint8_t Byte(float v) { return static_cast<uint8_t>(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); }

		std::string Jpg(int w, int h, const std::vector<uint8_t>& rgb) {
			std::string out;
			stbi_write_jpg_to_func([](void* to, void* data, int size) { static_cast<std::string*>(to)->append(static_cast<const char*>(data), size); }, &out, w, h, 3, rgb.data(), 92);
			return out;
		}
		// Three channels of a picture from `first` on
		std::string Jpg(const Img& img, int first) {
			std::vector<uint8_t> rgb(static_cast<size_t>(img.W) * img.H * 3);
			for (size_t i = 0; i < rgb.size() / 3; i++) for (int k = 0; k < 3; k++) rgb[i * 3 + k] = Byte(img.P[i * img.C + first + k]);
			return Jpg(img.W, img.H, rgb);
		}
		std::string NormalJpg(const Img& img, int first) {
			std::vector<uint8_t> rgb(static_cast<size_t>(img.W) * img.H * 3);
			for (size_t i = 0; i < rgb.size() / 3; i++) {
				const float* p = &img.P[i * img.C + first];
				glm::vec3 n(p[0], p[1], p[2]);
				n = glm::length(n) > 1e-5f ? glm::normalize(n) : glm::vec3(0, 0, 1);
				for (int k = 0; k < 3; k++) rgb[i * 3 + k] = Byte(n[k] * 0.5f + 0.5f);
			}
			return Jpg(img.W, img.H, rgb);
		}

		std::string Triple(const glm::dvec3& v) {
			char text[96];
			std::snprintf(text, sizeof(text), "[%.4f, %.4f, %.4f]", v.x, v.y, v.z);
			return text;
		}

		using Files = std::vector<std::pair<std::string, std::string>>;

		// Written aside first and then moved in, scan.yaml last: a folder is never half a scan
		bool Commit(const std::filesystem::path& folder, const Files& files, const char* stale, std::string& error) {
			std::filesystem::path aside = folder;
			aside += ".making";
			std::error_code ec;
			std::filesystem::remove_all(aside, ec);
			std::filesystem::create_directories(aside, ec);
			bool ok = !ec;
			for (const auto& [name, bytes] : files) {
				std::ofstream out(aside / name, std::ios::binary);
				out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
				out.close();
				ok = ok && !bytes.empty() && !out.fail();
			}
			if (ok) { std::filesystem::create_directories(folder, ec); ok = !ec; }
			for (const auto& [name, bytes] : files) if (ok) { std::filesystem::rename(aside / name, folder / name, ec); ok = !ec; }
			if (ok) std::filesystem::remove(folder / stale, ec);
			std::filesystem::remove_all(aside, ec);
			if (!ok) error = "Cannot write " + folder.string();
			return ok;
		}

		struct Piece {
			Img Of;                            // color, alpha, normal, occlusion, roughness
			int X = 0, Y = 0;                  // in the sheet that is made
		};
		constexpr int kChannels = 9, kAlpha = 3;

		// Turned upright, with what belongs to other cuts left out
		Img Upright(const Img& all, const Sheet& sheet, const Regions& regions, const std::vector<std::vector<int>>& inside, const std::vector<int>& total, size_t cut) {
			const glm::ivec4 box = Pixels(sheet, sheet.Cuts[cut].Box);
			const auto mine = [&](int x, int y) {
				const int r = regions.At(sheet, x, y);
				if (r < 0 || inside[cut][r] * 2 >= total[r]) return true;
				for (size_t o = 0; o < sheet.Cuts.size(); o++) if (o != cut && sheet.Cuts[o].On && inside[o][r] * 2 >= total[r]) return false;
				return true;
			};
			glm::ivec4 tight(box.z, box.w, box.x, box.y);
			for (int y = box.y; y < box.w; y++) for (int x = box.x; x < box.z; x++)
				if (all.At(x, y)[kAlpha] > kSolid && mine(x, y)) tight = { std::min(tight.x, x), std::min(tight.y, y), std::max(tight.z, x + 1), std::max(tight.w, y + 1) };
			if (tight.z <= tight.x || tight.w <= tight.y) return {};
			const int w = tight.z - tight.x, h = tight.w - tight.y, up = sheet.Cuts[cut].Up & 3;
			Img out(up & 1 ? h : w, up & 1 ? w : h, kChannels);
			for (int v = 0; v < out.H; v++) for (int u = 0; u < out.W; u++) {
				const int sx = up == 0 ? u : up == 1 ? w - 1 - v : up == 2 ? w - 1 - u : v;
				const int sy = up == 0 ? v : up == 1 ? u : up == 2 ? h - 1 - v : h - 1 - u;
				const int x = tight.x + sx, y = tight.y + sy;
				float* to = out.At(u, v);
				std::copy_n(all.At(x, y), kChannels, to);
				if (!mine(x, y)) to[kAlpha] = 0.0f;
				const float nx = to[4], ny = to[5];   // (x right, y up in the picture)
				if (up == 1) { to[4] = -ny; to[5] = nx; }
				else if (up == 2) { to[4] = -nx; to[5] = -ny; }
				else if (up == 3) { to[4] = ny; to[5] = -nx; }
			}
			return out;
		}

		// On shelves, the tallest first. False: they do not fit
		bool Shelves(std::vector<Piece>& pieces, double k, int& width, int& height) {
			double area = 0.0;
			int widest = 0;
			for (const Piece& p : pieces) {
				const int w = std::max(1, static_cast<int>(p.Of.W * k)) + 2 * kPad, h = std::max(1, static_cast<int>(p.Of.H * k)) + 2 * kPad;
				area += static_cast<double>(w) * h;
				widest = std::max(widest, w);
			}
			if (widest > kMost) return false;
			width = std::min(kMost, (std::max(widest, static_cast<int>(std::sqrt(area) * 1.15)) + 7) / 8 * 8);
			int x = 0, y = 0, tall = 0;
			for (Piece& p : pieces) {
				const int w = std::max(1, static_cast<int>(p.Of.W * k)) + 2 * kPad, h = std::max(1, static_cast<int>(p.Of.H * k)) + 2 * kPad;
				if (x + w > width) { x = 0; y += tall; tall = 0; }
				p.X = x + kPad; p.Y = y + kPad;
				x += w; tall = std::max(tall, h);
			}
			height = (y + tall + 7) / 8 * 8;
			return height <= kMost;
		}

		struct Level { std::vector<glm::vec4> Points; std::vector<glm::uvec3> Triangles; };

		// A strip that can bend, from the base of a piece to its tip, fitted to what it has
		Level Strip(const Piece& piece, int sheetWidth, int sheetHeight, int rows, int columns, float base) {
			const Img& img = piece.Of;
			const float bottom = piece.Y + img.H + 2.0f, top = piece.Y - 2.0f, length = bottom - top;
			std::vector<glm::vec2> slabs(rows, glm::vec2(1e9f, -1e9f));
			for (int i = 0; i < rows; i++) {
				const int from = std::max(0, static_cast<int>(std::floor(bottom - length * (i + 1) / rows - kPad)) - piece.Y);
				const int to = std::min(img.H, static_cast<int>(std::ceil(bottom - length * i / rows + kPad)) - piece.Y);
				for (int y = from; y < to; y++) for (int x = 0; x < img.W; x++)
					if (img.At(x, y)[kAlpha] > 0.1f) slabs[i] = { std::min(slabs[i].x, static_cast<float>(piece.X + x)), std::max(slabs[i].y, static_cast<float>(piece.X + x + 1)) };
				if (slabs[i].x > slabs[i].y) slabs[i] = glm::vec2(base);
			}
			Level level;
			for (int i = 0; i <= rows; i++) {
				const glm::vec2 a = slabs[std::max(i - 1, 0)], b = slabs[std::min(i, rows - 1)];
				const float left = std::max(std::min(a.x, b.x) - kPad, static_cast<float>(piece.X - kPad)), right = std::min(std::max(a.y, b.y) + kPad, static_cast<float>(piece.X + img.W + kPad));
				const float py = bottom - length * i / rows;
				for (int c = 0; c <= columns; c++) {
					const float px = glm::mix(left, right, static_cast<float>(c) / columns);
					level.Points.push_back({ (px - base) / length, static_cast<float>(i) / rows, px / sheetWidth, 1.0f - py / sheetHeight });
				}
			}
			// (the winding of the shipped ones: clockwise with x right and y up)
			for (int i = 0; i < rows; i++) for (int c = 0; c < columns; c++) {
				const uint32_t a = i * (columns + 1) + c, b = a + 1, d = a + columns + 1, e = d + 1;
				level.Triangles.push_back({ a, e, b });
				level.Triangles.push_back({ a, d, e });
			}
			return level;
		}

		// Over the dark of the editor, in a square
		std::string Thumb(const Img& img, int x0, int y0, int w, int h, bool masked) {
			const int side = std::max(w, h);
			Img square(side, side, 3);
			const float dark[3] = { 38 / 255.0f, 38 / 255.0f, 41 / 255.0f };
			for (int y = 0; y < side; y++) for (int x = 0; x < side; x++) {
				const int u = x - (side - w) / 2, v = y - (side - h) / 2;
				const bool there = u >= 0 && v >= 0 && u < w && v < h && (!masked || img.At(x0 + u, y0 + v)[kAlpha] > 0.5f);
				std::copy_n(there ? img.At(x0 + u, y0 + v) : dark, 3, square.At(x, y));
			}
			return Jpg(Resample(side, side, 3, kThumb, kThumb, false, [&](int x, int y, float* v) { std::copy_n(square.At(x, y), 3, v); }), 0);
		}
	}

	bool OpenSheet(const SheetSource& source, Sheet& sheet, std::string& error) {
		Picture color;
		if (!Load(source.Color, color, error)) return false;
		if (!source.Opacity.empty()) {
			Picture opacity;
			if (!Load(source.Opacity, opacity, error)) return false;
			const Img a = Fit(opacity, color.W, color.H, false);
			for (int i = 0; i < color.W * color.H; i++) color.Rgba[static_cast<size_t>(i) * 4 + 3] = Byte(Luma(&a.P[static_cast<size_t>(i) * 3]));
		}
		const float k = std::min(1.0f, kMost / static_cast<float>(std::max(color.W, color.H)));
		sheet.Width = std::max(1, static_cast<int>(std::round(color.W * k)));
		sheet.Height = std::max(1, static_cast<int>(std::round(color.H * k)));
		if (sheet.Width == color.W && sheet.Height == color.H) sheet.Rgba = std::move(color.Rgba);
		else {
			// (by their alpha: what is under the holes does not count)
			const Img small = Resample(color.W, color.H, 4, sheet.Width, sheet.Height, false, [&](int x, int y, float* v) {
				const uint8_t* at = &color.Rgba[(static_cast<size_t>(y) * color.W + x) * 4];
				v[3] = std::max(at[3] / 255.0f, 1.0f / 1024.0f);
				for (int c = 0; c < 3; c++) v[c] = at[c] / 255.0f * v[3];
			});
			sheet.Rgba.resize(static_cast<size_t>(sheet.Width) * sheet.Height * 4);
			for (size_t i = 0; i < sheet.Rgba.size(); i += 4) {
				for (int c = 0; c < 3; c++) sheet.Rgba[i + c] = Byte(small.P[i + c] / std::max(small.P[i + 3], 1e-6f));
				sheet.Rgba[i + 3] = Byte(small.P[i + 3] < 1.5f / 1024.0f ? 0.0f : small.P[i + 3]);
			}
		}
		FindCuts(sheet, kSolid, 3, 0.002f);
		return true;
	}

	int GuessUp(const Sheet& sheet, const glm::vec4& box, float alpha) {
		if (sheet.Rgba.empty()) return 0;
		const glm::ivec4 b = Pixels(sheet, box);
		const auto solid = [&](int x, int y) { return sheet.Rgba[(static_cast<size_t>(y) * sheet.Width + x) * 4 + 3] > alpha * 255.0f; };
		glm::ivec4 t(b.z, b.w, b.x, b.y);
		for (int y = b.y; y < b.w; y++) for (int x = b.x; x < b.z; x++) if (solid(x, y)) t = { std::min(t.x, x), std::min(t.y, y), std::max(t.z, x + 1), std::max(t.w, y + 1) };
		if (t.z <= t.x || t.w <= t.y) return 0;
		const int w = t.z - t.x, h = t.w - t.y;
		// The base is where it is narrowest next to a border (a stalk). Sides in the order of Up: bottom, left, top, right
		int best = 0;
		float least = 1e9f;
		for (int side = 0; side < 4; side++) {
			const bool upright = !(side & 1);
			const int along = upright ? w : h, deep = std::max(1, static_cast<int>((upright ? h : w) * 0.08f));
			int taken = 0;
			for (int i = 0; i < along; i++)
				for (int d = 0; d < deep; d++)
					if (solid(upright ? t.x + i : side == 1 ? t.x + d : t.z - 1 - d, upright ? (side == 0 ? t.w - 1 - d : t.y + d) : t.y + i)) { taken++; break; }
			// (more often than not it stands along its longer way)
			const float score = static_cast<float>(taken) / along * ((upright ? h >= w : w >= h) ? 1.0f : 1.3f);
			if (score < least - 1e-4f) { least = score; best = side; }
		}
		return best;
	}

	void FindCuts(Sheet& sheet, float alpha, int gap, float least) {
		sheet.Cuts.clear();
		if (sheet.Rgba.empty()) return;
		if (Opaque(sheet)) { sheet.Cuts.push_back({}); return; }
		const Regions r = FindRegions(sheet, alpha, (std::max(gap, 0) + 1) / 2);
		std::vector<glm::ivec4> boxes(r.Count, glm::ivec4(r.W, r.H, 0, 0));
		std::vector<int> areas(r.Count, 0), order;
		for (int i = 0; i < r.W * r.H; i++) {
			if (!r.Solid[i] || r.Of[i] < 0) continue;
			glm::ivec4& b = boxes[r.Of[i]];
			const int x = i % r.W, y = i / r.W;
			b = { std::min(b.x, x), std::min(b.y, y), std::max(b.z, x + 1), std::max(b.w, y + 1) };
			areas[r.Of[i]]++;
		}
		for (int i = 0; i < r.Count; i++) if (areas[i] > 0 && areas[i] >= least * r.W * r.H) order.push_back(i);
		std::sort(order.begin(), order.end(), [&](int a, int b) { return areas[a] > areas[b]; });
		if (order.size() > kMostCuts) order.resize(kMostCuts);
		// (as they are read)
		const auto place = [&](int i) { return std::pair((boxes[i].y + boxes[i].w) * 2 / r.H, boxes[i].x); };
		std::sort(order.begin(), order.end(), [&](int a, int b) { return place(a) < place(b); });
		for (int i : order) {
			const glm::ivec4& b = boxes[i];
			SheetCut cut;
			cut.Box = { b.x / static_cast<float>(r.W), 1.0f - b.w / static_cast<float>(r.H), b.z / static_cast<float>(r.W), 1.0f - b.y / static_cast<float>(r.H) };
			cut.Up = GuessUp(sheet, cut.Box, alpha);
			sheet.Cuts.push_back(cut);
		}
	}

	bool MakeLeafScan(const SheetSource& source, const Sheet& sheet, const std::filesystem::path& folder, std::string& error) {
		if (sheet.Rgba.empty() || std::none_of(sheet.Cuts.begin(), sheet.Cuts.end(), [](const SheetCut& c) { return c.On; })) { error = "There is no cut to make"; return false; }
		const int width = sheet.Width, height = sheet.Height;
		Img all(width, height, kChannels);
		{
			Img normal, rough, occlusion;
			if (!Map(source.Normal, width, height, false, { 0.5f, 0.5f, 1.0f }, normal, error) || !Map(source.Roughness, width, height, false, glm::vec3(0.7f), rough, error) ||
				!Map(source.Occlusion, width, height, false, glm::vec3(1.0f), occlusion, error)) return false;
			for (size_t i = 0; i < static_cast<size_t>(width) * height; i++) {
				float* to = &all.P[i * kChannels];
				for (int c = 0; c < 4; c++) to[c] = sheet.Rgba[i * 4 + c] / 255.0f;
				for (int c = 0; c < 3; c++) to[4 + c] = source.Normal.empty() ? (c == 2 ? 1.0f : 0.0f) : normal.P[i * 3 + c] * 2.0f - 1.0f;
				if (source.NormalFlipped) to[5] = -to[5];
				to[7] = occlusion.P[i * 3];
				to[8] = rough.P[i * 3];
			}
		}

		const Regions regions = FindRegions(sheet, kSolid, 1);
		std::vector<int> total(regions.Count, 0);
		std::vector<std::vector<int>> inside(sheet.Cuts.size(), std::vector<int>(regions.Count, 0));
		std::vector<glm::ivec4> boxes;
		for (const SheetCut& cut : sheet.Cuts) boxes.push_back(Pixels(sheet, cut.Box));
		for (int y = 0; y < height; y++) for (int x = 0; x < width; x++) {
			if (all.At(x, y)[kAlpha] <= kSolid) continue;
			const int r = regions.At(sheet, x, y);
			if (r < 0) continue;
			total[r]++;
			for (size_t c = 0; c < boxes.size(); c++) if (x >= boxes[c].x && y >= boxes[c].y && x < boxes[c].z && y < boxes[c].w) inside[c][r]++;
		}

		std::vector<Piece> pieces;
		for (size_t c = 0; c < sheet.Cuts.size(); c++) {
			if (!sheet.Cuts[c].On) continue;
			Piece piece;
			piece.Of = Upright(all, sheet, regions, inside, total, c);
			if (piece.Of.W > 0) pieces.push_back(std::move(piece));
		}
		all = {};
		if (pieces.empty()) { error = "The cuts have nothing in them: everything is transparent"; return false; }
		std::stable_sort(pieces.begin(), pieces.end(), [](const Piece& a, const Piece& b) { return a.Of.H > b.Of.H; });

		double k = 1.0;
		int wide = 0, tall = 0;
		while (!Shelves(pieces, k, wide, tall)) {
			k *= 0.95;
			if (k < 0.01) { error = "The cuts do not fit in one picture"; return false; }
		}
		Img out(wide, tall, kChannels);
		for (size_t i = 0; i < static_cast<size_t>(wide) * tall; i++) { out.P[i * kChannels + 6] = 1.0f; out.P[i * kChannels + 7] = 1.0f; out.P[i * kChannels + 8] = 0.7f; }
		for (Piece& p : pieces) {
			const int w = std::max(1, static_cast<int>(p.Of.W * k)), h = std::max(1, static_cast<int>(p.Of.H * k));
			if (w != p.Of.W || h != p.Of.H) {
				Img small = Resample(p.Of.W, p.Of.H, kChannels, w, h, false, [&](int x, int y, float* v) {
					std::copy_n(p.Of.At(x, y), kChannels, v);
					v[kAlpha] = std::max(v[kAlpha], 1.0f / 1024.0f);
					for (int c = 0; c < 3; c++) v[c] *= v[kAlpha];
				});
				for (size_t i = 0; i < small.P.size(); i += kChannels) for (int c = 0; c < 3; c++) small.P[i + c] /= std::max(small.P[i + kAlpha], 1e-6f);
				p.Of = std::move(small);
			}
			for (int y = 0; y < h; y++) std::copy_n(p.Of.At(0, y), static_cast<size_t>(w) * kChannels, out.At(p.X, p.Y + y));
		}

		std::string cuts = "cuts " + std::to_string(pieces.size()) + "\n";
		double area = 0.0;
		for (const Piece& p : pieces) {
			// (the base: the middle of what is lowest)
			const int low = std::max(3, p.Of.H / 40);
			double sum = 0.0;
			int count = 0;
			for (int y = std::max(0, p.Of.H - low); y < p.Of.H; y++) for (int x = 0; x < p.Of.W; x++) if (p.Of.At(x, y)[kAlpha] > kSolid) { sum += x + 0.5; count++; }
			const float base = p.X + (count ? static_cast<float>(sum / count) : p.Of.W * 0.5f);
			char line[128];
			std::snprintf(line, sizeof(line), "cut %.4f 3\n", p.Of.W / (p.Of.H + 4.0f));
			cuts += line;
			constexpr int kRows[3] = { 12, 6, 3 }, kColumns[3] = { 5, 3, 2 };
			for (int l = 0; l < 3; l++) {
				const Level level = Strip(p, wide, tall, kRows[l], kColumns[l], base);
				std::snprintf(line, sizeof(line), "level %zu %zu\n", level.Points.size(), level.Triangles.size());
				cuts += line;
				for (const glm::vec4& v : level.Points) { std::snprintf(line, sizeof(line), "%.4f %.4f %.4f %.4f\n", v.x, v.y, v.z, v.w); cuts += line; }
				for (const glm::uvec3& t : level.Triangles) { std::snprintf(line, sizeof(line), "%u %u %u\n", t.x, t.y, t.z); cuts += line; }
				if (l == 0) for (const glm::uvec3& t : level.Triangles) {
					const glm::vec4 &a = level.Points[t.x], &b = level.Points[t.y], &c = level.Points[t.z];
					area += std::abs((b.z - a.z) * (c.w - a.w) - (b.w - a.w) * (c.z - a.z)) * 0.5;
				}
			}
		}

		Bleed(out, kAlpha);
		glm::dvec3 mean(0.0);
		size_t solid = 0;
		std::vector<uint8_t> surface(static_cast<size_t>(wide) * tall * 3);
		for (size_t i = 0; i < static_cast<size_t>(wide) * tall; i++) {
			const float* p = &out.P[i * kChannels];
			surface[i * 3] = Byte(p[7]); surface[i * 3 + 1] = Byte(p[8]); surface[i * 3 + 2] = Byte(p[kAlpha]);
			if (p[kAlpha] > 0.5f) { for (int c = 0; c < 3; c++) mean[c] += std::pow(static_cast<double>(p[c]), 2.2); solid++; }
		}
		mean /= static_cast<double>(std::max<size_t>(solid, 1));
		const double cover = std::min(solid / (static_cast<double>(wide) * tall) / std::max(area, 1e-9), 1.0);
		char text[64];
		std::snprintf(text, sizeof(text), "Cover: %.2f\n", std::max(cover, 0.01));
		const Piece& first = pieces.front();
		const Files files = {
			{ "color.jpg", Jpg(out, 0) }, { "normal.jpg", NormalJpg(out, 4) }, { "surface.jpg", Jpg(wide, tall, surface) },
			{ "thumb.jpg", Thumb(out, first.X, first.Y, first.Of.W, first.Of.H, true) }, { "cuts.txt", std::move(cuts) },
			{ "scan.yaml", "Scan: Cuts\nMean: " + Triple(mean) + "\nMask: true\n" + text },
		};
		return Commit(folder, files, "relief.pgm", error);
	}

	bool MakeSkinScan(const SheetSource& source, glm::vec2 meters, float depth, const std::filesystem::path& folder, std::string& error) {
		Picture picture;
		if (!Load(source.Color, picture, error)) return false;
		const float k = std::min(1.0f, kMost / static_cast<float>(std::max(picture.W, picture.H)));
		const int w = std::max(1, static_cast<int>(std::round(picture.W * k / 8))) * 8, h = std::max(1, static_cast<int>(std::round(picture.H * k / 8))) * 8;
		const Img color = Fit(picture, w, h, true);
		Img normal, rough, occlusion, high;
		if (!Map(source.Normal, w, h, true, { 0.5f, 0.5f, 1.0f }, normal, error) || !Map(source.Roughness, w / 2, h / 2, true, glm::vec3(0.8f), rough, error) ||
			!Map(source.Occlusion, w / 2, h / 2, true, glm::vec3(1.0f), occlusion, error)) return false;
		for (float& v : normal.P) v = v * 2.0f - 1.0f;
		if (source.NormalFlipped && !source.Normal.empty()) for (size_t i = 1; i < normal.P.size(); i += 3) normal.P[i] = -normal.P[i];
		if (source.Normal.empty()) for (size_t i = 0; i < normal.P.size(); i += 3) { normal.P[i] = 0.0f; normal.P[i + 1] = 0.0f; normal.P[i + 2] = 1.0f; }

		const int hw = w / 2, hh = h / 2;
		std::vector<float> height(static_cast<size_t>(hw) * hh);
		if (!source.Height.empty()) {
			if (!Map(source.Height, hw, hh, true, {}, high, error)) return false;
			for (size_t i = 0; i < height.size(); i++) height[i] = Luma(&high.P[i * 3]);
		}
		else {
			high = Resample(w, h, 3, hw, hh, true, [&](int x, int y, float* v) { std::copy_n(color.At(x, y), 3, v); });
			for (size_t i = 0; i < height.size(); i++) height[i] = Luma(&high.P[i * 3]);
			std::vector<float> next(height.size());
			for (int pass = 0; pass < 4; pass++) {   // (softened; it repeats)
				for (int y = 0; y < hh; y++) for (int x = 0; x < hw; x++) {
					float sum = 0.0f;
					for (int d = -2; d <= 2; d++) sum += height[pass & 1 ? static_cast<size_t>((y + d + hh) % hh) * hw + x : static_cast<size_t>(y) * hw + (x + d + hw) % hw];
					next[static_cast<size_t>(y) * hw + x] = sum / 5.0f;
				}
				height.swap(next);
			}
		}
		std::vector<float> sorted = height;
		std::sort(sorted.begin(), sorted.end());
		const float low = sorted[static_cast<size_t>((sorted.size() - 1) * 0.005)], top = sorted[static_cast<size_t>((sorted.size() - 1) * 0.995)];
		for (float& v : height) v = top - low < 1e-3f ? 0.5f : std::clamp((v - low) / (top - low), 0.0f, 1.0f);

		Img surface(hw, hh, 3);
		for (size_t i = 0; i < height.size(); i++) { surface.P[i * 3] = occlusion.P[i * 3]; surface.P[i * 3 + 1] = rough.P[i * 3]; surface.P[i * 3 + 2] = height[i]; }

		// (the relief counts its rows from the bottom, as ReliefAt does)
		const int rw = std::max(1, hw / 2), rh = std::max(1, hh / 2);
		const Img relief = Resample(hw, hh, 1, rw, rh, true, [&](int x, int y, float* v) { *v = height[static_cast<size_t>(y) * hw + x]; });
		std::string pgm = "P5 " + std::to_string(rw) + " " + std::to_string(rh) + " 255\n";
		for (int y = rh - 1; y >= 0; y--) for (int x = 0; x < rw; x++) pgm += static_cast<char>(Byte(*relief.At(x, y)));

		glm::dvec3 mean(0.0);
		for (size_t i = 0; i < color.P.size(); i += 3) for (int c = 0; c < 3; c++) mean[c] += std::pow(static_cast<double>(color.P[i + c]), 2.2);
		mean /= static_cast<double>(w) * h;
		meters = glm::clamp(meters, 0.01f, 100.0f);
		char text[128];
		std::snprintf(text, sizeof(text), "Meters: [%.3f, %.3f]\nDepth: %.4f\n", meters.x, meters.y, std::clamp(depth, 0.0f, 1.0f));
		const int side = std::min(w, h);
		const Files files = {
			{ "color.jpg", Jpg(color, 0) }, { "normal.jpg", NormalJpg(normal, 0) }, { "surface.jpg", Jpg(surface, 0) },
			{ "thumb.jpg", Thumb(color, (w - side) / 2, (h - side) / 2, side, side, false) }, { "relief.pgm", std::move(pgm) },
			{ "scan.yaml", "Scan: Skin\nMean: " + Triple(mean) + "\n" + text },
		};
		return Commit(folder, files, "cuts.txt", error);
	}

}
