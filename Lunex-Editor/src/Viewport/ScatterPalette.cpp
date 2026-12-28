#include "stpch.h"
#include "ScatterPalette.h"

#include <iomanip>
#include <limits>
#include <sstream>

// A line for each thing: its name, a space, its values. The text of an entity goes after its line, with its length

namespace Lunex {

	namespace {
		constexpr size_t kMostEntities = 4096;

		std::string Stored(const std::filesystem::path& path, const std::filesystem::path& root) {
			if (path.empty()) return {};
			const std::filesystem::path inside = path.lexically_relative(root);
			const bool in = !root.empty() && !inside.empty() && *inside.begin() != "..";
			const std::u8string text = (in ? inside : path).generic_u8string();
			return { text.begin(), text.end() };
		}
		std::filesystem::path Found(const std::string& text, const std::filesystem::path& root) {
			if (text.empty()) return {};
			const std::filesystem::path path(std::u8string(text.begin(), text.end()));
			return path.is_absolute() ? path : (root / path).lexically_normal();
		}
	}

	std::string ScatterPalette::ToText(const std::filesystem::path& root) const {
		std::ostringstream out;
		out.imbue(std::locale::classic());
		out << std::setprecision(std::numeric_limits<float>::max_digits10);
		const ScatterSettings& s = Settings;
		out << "scatter 1\ngroup " << Group << "\nradius " << s.Radius << "\nspacing " << s.Spacing << "\nscale " << s.Scale.x << ' ' << s.Scale.y
			<< "\nturn " << s.Turn << "\ntilt " << s.Tilt << "\nalign " << s.Align << "\nsink " << s.Sink << "\nslope " << s.MaxSlope << "\nkinds " << s.Kinds
			<< "\nbase " << s.FromBase << "\none " << s.OneSurface << "\nsingle " << s.Single << '\n';
		for (const ScatterBrush& b : Brushes) {
			out << "brush " << b.Name << "\nuse " << b.Use << "\nweight " << b.Weight << '\n';
			if (!b.Picture.empty()) out << "picture " << Stored(b.Picture, root) << '\n';
			// (one of a file is made again from it: it may have changed)
			if (!b.File.empty()) { out << "file " << Stored(b.File, root) << '\n'; continue; }
			out << "size " << b.Base << ' ' << b.Width << '\n';
			for (const ClipboardEntity& e : b.Copy) {
				out << "entity " << e.ID << ' ' << e.Parent << ' ' << e.OriginalParent;
				for (int i = 0; i < 16; i++) out << ' ' << e.World[i / 4][i % 4];
				out << ' ' << e.Text.size() << ' ' << e.Name << '\n' << e.Text << '\n';
			}
		}
		return out.str();
	}

	ScatterPalette ScatterPalette::FromText(const std::string& text, const std::filesystem::path& root) {
		ScatterPalette p;
		std::istringstream in(text);
		in.imbue(std::locale::classic());
		std::string line;
		if (!std::getline(in, line) || line.rfind("scatter ", 0) != 0) return p;
		ScatterBrush* brush = nullptr;
		while (std::getline(in, line)) {
			if (!line.empty() && line.back() == '\r') line.pop_back();
			const size_t space = line.find(' ');
			const std::string what = line.substr(0, space), rest = space == std::string::npos ? std::string() : line.substr(space + 1);
			std::istringstream values(rest);
			values.imbue(std::locale::classic());
			const auto number = [&](float& to, float least, float most) { if (float v; values >> v && v >= least && v <= most) to = v; };
			const auto yes = [&](bool& to) { if (int v; values >> v) to = v != 0; };
			ScatterSettings& s = p.Settings;
			if (what == "group") { if (!rest.empty()) p.Group = rest; }
			else if (what == "radius") number(s.Radius, 0.05f, 200.0f);
			else if (what == "spacing") number(s.Spacing, 0.05f, 200.0f);
			else if (what == "scale") { number(s.Scale.x, 0.01f, 100.0f); number(s.Scale.y, 0.01f, 100.0f); }
			else if (what == "turn") number(s.Turn, 0.0f, 180.0f);
			else if (what == "tilt") number(s.Tilt, 0.0f, 90.0f);
			else if (what == "align") number(s.Align, 0.0f, 1.0f);
			else if (what == "sink") number(s.Sink, -100.0f, 100.0f);
			else if (what == "slope") number(s.MaxSlope, 0.0f, 180.0f);
			else if (what == "kinds") number(s.Kinds, 1.0f, 16.0f);
			else if (what == "base") yes(s.FromBase);
			else if (what == "one") yes(s.OneSurface);
			else if (what == "single") yes(s.Single);
			else if (what == "brush") { p.Brushes.emplace_back(); brush = &p.Brushes.back(); brush->Name = rest; }
			else if (!brush) continue;
			else if (what == "use") yes(brush->Use);
			else if (what == "weight") number(brush->Weight, 0.1f, 5.0f);
			else if (what == "picture") brush->Picture = Found(rest, root);
			else if (what == "file") brush->File = Found(rest, root);
			else if (what == "size") { values >> brush->Base >> brush->Width; }
			else if (what == "entity") {
				ClipboardEntity e;
				size_t length = 0;
				values >> e.ID >> e.Parent >> e.OriginalParent;
				for (int i = 0; i < 16; i++) values >> e.World[i / 4][i % 4];
				values >> length;
				// (its parent goes before it)
				if (!values || length > text.size() || brush->Copy.size() >= kMostEntities || e.Parent < -1 || e.Parent >= static_cast<int>(brush->Copy.size())) break;
				values.get();
				std::getline(values, e.Name);
				e.Text.resize(length);
				if (!in.read(e.Text.data(), static_cast<std::streamsize>(length))) break;
				std::getline(in, line);
				brush->Copy.push_back(std::move(e));
			}
		}
		std::erase_if(p.Brushes, [](const ScatterBrush& b) { return b.File.empty() && b.Copy.empty(); });
		return p;
	}

}
