// Data tables: what a cell gives by its type, changes that keep rows and columns together, the file
// and the spreadsheet text there and back
#include "../Suite.h"
#include "stpch.h"
#include "Assets/Data/DataTableAsset.h"

#include <cstdio>
#include <filesystem>
#include <string>
#include <thread>

namespace Suite_DataTable {

	using namespace Lunex;
	int g_Pass = 0, g_Fail = 0;

	void Check(bool ok, const char* what) {
		if (ok) { g_Pass++; return; }
		g_Fail++;
		printf("FAIL %s\n", what);
	}

	std::string Cell(const DataTableAsset& t, const char* row, const char* column) { const std::string* c = t.Find(row, column); return c ? *c : "(none)"; }

	int RunSuite() {
		DataTableAsset t;
		Check(t.AddColumn({ "Damage", "Float", "10" }) && t.AddColumn({ "Automatic", "Bool", "" }) && t.AddColumn({ "Tint", "Color", "" }) && t.AddColumn({ "Sound", "Asset", "" }), "columns");
		Check(!t.AddColumn({ "Damage", "Float", "" }) && !t.AddColumn({ "", "Float", "" }) && !t.AddColumn({ "X", "Potato", "" }), "columns that cannot be");
		Check(t.AddRow("Pistol") && t.AddRow("Rifle") && !t.AddRow("Pistol") && !t.AddRow(""), "rows by name, once each");

		// ---- Cells ----
		float v[4];
		Check(t.Numbers("Pistol", "Damage", v) == 1 && v[0] == 10.0f, "a new row has the defaults");
		Check(t.Numbers("Pistol", "Tint", v) == 4 && v[3] == 1.0f, "a color has four numbers");
		Check(t.Numbers("Pistol", "Sound", v) == 0 && t.Numbers("Knife", "Damage", v) == -1 && t.Numbers("Pistol", "Price", v) == -1, "text, and cells that do not exist");
		Check(t.SetCell(0, 0, "25.5") && t.SetCell(0, 1, "true") && t.SetCell(0, 2, "0.5, 0.25, 1"), "cells");
		Check(Cell(t, "Pistol", "Damage") == "25.5" && Cell(t, "Pistol", "Automatic") == "1" && Cell(t, "Pistol", "Tint") == "0.5 0.25 1 1", "as its column keeps it");
		t.SetCell(0, 0, "a lot");
		Check(Cell(t, "Pistol", "Damage") == "25.5", "what is not a number leaves the cell as it was");
		t.SetCell(0, 0, "nan");
		Check(Cell(t, "Pistol", "Damage") == "25.5", "neither does one that is not finite");
		Check(!t.SetCell(5, 0, "1") && !t.SetCell(0, 9, "1") && !t.SetCell(-1, 0, "1"), "cells outside");

		// ---- Rows and columns move together ----
		t.SetCell(0, 3, "Audio/Pistol.wav");
		Check(t.MoveColumn(3, 0) && t.Columns()[0].Name == "Sound" && t.Rows()[0].Cells[0] == "Audio/Pistol.wav" && Cell(t, "Pistol", "Damage") == "25.5", "a column takes its cells with it");
		Check(t.DuplicateRow(0) && t.Rows()[1].Name == "Pistol 2" && Cell(t, "Pistol 2", "Damage") == "25.5", "a copy under a free name");
		Check(t.MoveRow(1, 2) && t.Rows()[2].Name == "Pistol 2" && !t.MoveRow(0, 3), "rows move");
		Check(!t.RenameRow(2, "Rifle") && t.RenameRow(2, "Heavy Pistol") && t.FindRow("Heavy Pistol") == 2, "a taken name is refused");
		Check(t.SetColumnType(t.FindColumn("Damage"), "Int") && Cell(t, "Pistol", "Damage") == "26" && t.SetColumnType(t.FindColumn("Damage"), "Float"), "another type converts what it can");
		Check(t.SetColumnType(0, "Vector") && Cell(t, "Pistol", "Sound") == "0 0 0" && t.SetColumnType(0, "Text"), "and what it cannot becomes the default");
		Check(t.RemoveColumn(0) && t.Rows()[0].Cells.size() == t.Columns().size() && Cell(t, "Pistol", "Damage") == "26", "a column leaves with its cells");

		// ---- File ----
		t.AddColumn({ "Note", "Text", "" });
		const std::string odd = "a: \"b\" #c, \xC3\xB1 - 007\nsecond line";
		t.SetCell(0, t.FindColumn("Note"), odd);
		DataTableAsset back;
		Check(back.FromText(t.ToText()) && back.ToText() == t.ToText() && Cell(back, "Pistol", "Note") == odd, "there and back, with any text");
		const std::string before = back.ToText();
		Check(!back.FromText("Scene: Other") && !back.FromText("{ broken") && back.ToText() == before, "what is not a table changes nothing");
		DataTableAsset older;
		Check(older.FromText("DataTable: 1\nColumns:\n  - {Name: A, Type: Int, Default: \"3\"}\nRows:\n  - Row: One\n    Values:\n      Gone: 5\n  - Row: One\n  - Row: Two\n    Values:\n      A: 8\n")
			&& older.Rows().size() == 2 && Cell(older, "One", "A") == "3" && Cell(older, "Two", "A") == "8", "values of a column that is gone, rows twice and rows without values");

		// ---- Spreadsheet ----
		DataTableAsset sheet;
		sheet.AddColumn({ "Price", "Int", "100" });
		sheet.AddRow("Pistol");
		Check(sheet.FromTabs("Name\tPrice\tNote\r\nPistol\t500\tstarter\r\nRifle\t1200\t\r\n\r\n") == 2, "lines read");
		Check(Cell(sheet, "Pistol", "Price") == "500" && Cell(sheet, "Rifle", "Price") == "1200" && Cell(sheet, "Pistol", "Note") == "starter", "changed, added, and a new column as text");
		DataTableAsset copy;
		copy.AddColumn({ "Price", "Int", "0" });
		Check(copy.FromTabs(sheet.ToTabs()) == 2 && copy.ToTabs() == sheet.ToTabs(), "copied and pasted");
		Check(sheet.FromTabs("just words") == 0 && sheet.FromTabs("") == 0, "text without a table");

		// ---- Disk ----
		const auto path = std::filesystem::temp_directory_path() / "LunexDataTableTest" / "Weapons.ludata";
		std::error_code ec;
		std::filesystem::remove(path, ec);
		Check(!DataTableAsset::GetOrLoad(path), "a file that is not there");
		t.Path = path;
		Check(t.Save() && !t.IsDirty(), "saved");
		std::this_thread::sleep_for(std::chrono::milliseconds(520));   // (the disk is asked every half second)
		const auto shared = DataTableAsset::GetOrLoad(path);
		Check(shared && shared->ToText() == t.ToText() && DataTableAsset::GetOrLoad(path) == shared, "loaded once, and shared");
		std::filesystem::remove_all(path.parent_path(), ec);

		printf("%d passed, %d failed\n", g_Pass, g_Fail);
		return g_Fail ? 1 : 0;
	}

}

static LunexTests::Registrar s_Register("DataTable", &Suite_DataTable::RunSuite);
