// Scans made out of pictures: the cuts of a sheet are found and turned upright, and the folders open as scans
#include "../Suite.h"
#include "stpch.h"
#include "Nature/Scan.h"
#include "Nature/ScanMaker.h"

#include "stb_image_write.h"

#include <cstdio>
#include <filesystem>

namespace Suite_ScanMaker {

	using namespace Lunex::Nature;

	int g_Pass = 0, g_Fail = 0;
	void Check(bool ok, const std::string& what) {
		if (ok) { g_Pass++; return; }
		g_Fail++;
		printf("FAIL %s\n", what.c_str());
	}

	constexpr int kSide = 512;

	void Ellipse(std::vector<uint8_t>& rgba, float cx, float cy, float rx, float ry) {
		for (int y = 0; y < kSide; y++) for (int x = 0; x < kSide; x++) {
			const float dx = (x - cx) / rx, dy = (y - cy) / ry;
			if (dx * dx + dy * dy <= 1.0f) rgba[(static_cast<size_t>(y) * kSide + x) * 4 + 3] = 255;
		}
	}
	void Stem(std::vector<uint8_t>& rgba, int x0, int y0, int x1, int y1) {
		for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) rgba[(static_cast<size_t>(y) * kSide + x) * 4 + 3] = 255;
	}

	void Leaves() {
		std::vector<uint8_t> rgba(static_cast<size_t>(kSide) * kSide * 4, 0);
		for (size_t i = 0; i < rgba.size(); i += 4) { rgba[i] = 60; rgba[i + 1] = 140; rgba[i + 2] = 40; }
		Ellipse(rgba, 90, 200, 50, 90); Stem(rgba, 86, 280, 94, 360);     // tip up
		Ellipse(rgba, 360, 90, 90, 45); Stem(rgba, 210, 86, 275, 94);     // tip to the right
		Ellipse(rgba, 360, 350, 50, 90); Stem(rgba, 356, 190, 364, 265);  // tip down
		Check(stbi_write_png("sheet.png", kSide, kSide, 4, rgba.data(), kSide * 4) != 0, "the sheet is written");

		SheetSource source;
		source.Color = "sheet.png";
		Sheet sheet;
		std::string error;
		Check(OpenSheet(source, sheet, error), "the sheet opens: " + error);
		Check(sheet.Cuts.size() == 3, "3 cuts");
		if (sheet.Cuts.size() != 3) return;
		for (const SheetCut& cut : sheet.Cuts) {
			const bool up = cut.Box.x < 0.3f, right = !up && cut.Box.w > 0.8f;   // (from the bottom: the top of the image is near 1)
			const int expected = up ? 0 : right ? 1 : 2;
			Check(cut.Up == expected, "tip " + std::to_string(expected) + " is found as " + std::to_string(cut.Up));
		}

		Check(MakeLeafScan(source, sheet, "made-leaves", error), "leaves are made: " + error);
		const auto scan = OpenScan("made-leaves", "made-leaves");
		Check(scan && !scan->Skin && scan->Mask, "opens as cuts with holes");
		if (!scan) return;
		Check(scan->Cover > 0.05f && scan->Cover <= 1.0f, "cover");
		Check(scan->Cuts.size() == 3, "3 cuts in the file");
		for (const Cut& cut : scan->Cuts) {
			Check(cut.Levels.size() == 3, "3 levels");
			Check(cut.Right - cut.Left < 1.0f, "turned upright: taller than wide");
			for (const Cut::Level& level : cut.Levels) {
				bool inside = true, wound = true;
				for (const glm::vec4& p : level.Points) inside = inside && p.y >= 0.0f && p.y <= 1.0f && p.z >= 0.0f && p.z <= 1.0f && p.w >= 0.0f && p.w <= 1.0f;
				for (size_t i = 0; i + 2 < level.Indices.size(); i += 3) {
					const glm::vec4 &a = level.Points[level.Indices[i]], &b = level.Points[level.Indices[i + 1]], &c = level.Points[level.Indices[i + 2]];
					wound = wound && (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x) < 0.0f;   // (as FirTwig's: clockwise, y up)
				}
				Check(inside, "points in 0..1");
				Check(wound, "winding of the shipped ones");
			}
		}
		for (const char* file : { "color.jpg", "normal.jpg", "surface.jpg", "thumb.jpg" }) Check(std::filesystem::exists(std::filesystem::path("made-leaves") / file), file);
	}

	void Skin() {
		std::vector<uint8_t> rgb(64 * 64 * 3);
		for (size_t i = 0; i < rgb.size(); i++) rgb[i] = static_cast<uint8_t>((i / 3 % 64) * 4);
		Check(stbi_write_png("bark.png", 64, 64, 3, rgb.data(), 64 * 3) != 0, "the bark is written");
		SheetSource source;
		source.Color = "bark.png";
		std::string error;
		Check(MakeSkinScan(source, { 1.5f, 2.0f }, 0.03f, "made-skin", error), "a skin is made: " + error);
		const auto scan = OpenScan("made-skin", "made-skin");
		Check(scan && scan->Skin, "opens as a skin");
		if (!scan) return;
		Check(!scan->Relief.empty() && scan->Width == 16 && scan->Height == 16, "with its relief");
		Check(std::abs(scan->Meters.x - 1.5f) < 1e-3f && std::abs(scan->Meters.y - 2.0f) < 1e-3f && std::abs(scan->Depth - 0.03f) < 1e-4f, "its sizes");
	}

	int Run() {
		Leaves();
		Skin();
		printf("ScanMaker: %d passed, %d failed\n", g_Pass, g_Fail);
		return g_Fail;
	}

	static LunexTests::Registrar s_Registrar("ScanMaker", Run);
}
