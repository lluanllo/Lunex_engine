// The palette of the scatter brush, kept as text (Lunex-Editor, Viewport/ScatterPalette)

#include "../Suite.h"
#include "../../../Lunex-Editor/src/Viewport/ScatterPalette.h"

#include <cstdio>

using namespace Lunex;

namespace Suite_ScatterPalette {

	static int g_Pass = 0, g_Fail = 0;
	static void Check(bool ok, const char* what) { if (ok) g_Pass++; else { g_Fail++; printf("FAIL %s\n", what); } }

	static int Run() {
		g_Pass = g_Fail = 0;
		const std::filesystem::path root = "C:/Games/Mine";
		ScatterPalette p;
		p.Group = "Small Stones";
		p.Settings.Radius = 3.7f;
		p.Settings.Scale = { 0.31f, 2.5f };
		p.Settings.Single = true;
		p.Settings.FromBase = false;
		ScatterBrush stone;
		stone.Name = "Stone big";
		stone.File = stone.Picture = root / "Assets/Stones/Stone big.lumesh";
		stone.Weight = 2.4f;
		stone.Use = false;
		p.Brushes.push_back(stone);
		ScatterBrush lamp;
		lamp.Name = "Lamp";
		lamp.Base = -0.25f;
		lamp.Width = 0.8f;
		ClipboardEntity e;
		e.ID = 12345678901234567890ull;
		e.Name = "Lamp of the hall";
		e.World[3] = { 1.1f, -2.2f, 3.3f, 1.0f };
		e.Text = "Entity: 1\nbrush not a brush\n  Tag: \"entity 4\"\n";   // (lines like those of the file)
		lamp.Copy.push_back(e);
		e.ID = 7; e.Parent = 0; e.Name.clear(); e.Text.clear();
		lamp.Copy.push_back(e);
		p.Brushes.push_back(lamp);
		stone.File = stone.Picture = "D:/Library/Rock.luprefab";
		p.Brushes.push_back(stone);

		const std::string text = p.ToText(root);
		Check(text.find("C:/Games") == std::string::npos, "files of the project have no place of this computer");
		const ScatterPalette q = ScatterPalette::FromText(text, root);
		Check(q.Group == p.Group && q.Settings.Radius == p.Settings.Radius && q.Settings.Scale == p.Settings.Scale && q.Settings.Single && !q.Settings.FromBase, "its settings");
		Check(q.Brushes.size() == 3, "every brush");
		if (q.Brushes.size() == 3) {
			Check(q.Brushes[0].File == p.Brushes[0].File && q.Brushes[0].Weight == 2.4f && !q.Brushes[0].Use && q.Brushes[0].Name == "Stone big", "one of a file");
			const ScatterBrush& l = q.Brushes[1];
			Check(l.Copy.size() == 2 && l.Base == lamp.Base && l.Width == lamp.Width, "one of the scene");
			Check(l.Copy.size() == 2 && l.Copy[0].ID == lamp.Copy[0].ID && l.Copy[0].Text == lamp.Copy[0].Text && l.Copy[0].Name == lamp.Copy[0].Name && l.Copy[0].World == lamp.Copy[0].World && l.Copy[1].Parent == 0, "with its entities, to the letter");
			Check(q.Brushes[2].File == std::filesystem::path("D:/Library/Rock.luprefab"), "and one from out of the project");
		}
		Check(q.ToText(root) == text, "read and written, it is the same");
		Check(ScatterPalette::FromText("", root).Brushes.empty() && ScatterPalette::FromText("nonsense\nbrush a\n", root).Brushes.empty(), "what is not one gives an empty one");
		for (size_t cut = 0; cut < text.size(); cut += 7) (void)ScatterPalette::FromText(text.substr(0, cut), root);
		Check(true, "a file cut anywhere is read without harm");
		printf("ScatterPalette: %d passed, %d failed\n", g_Pass, g_Fail);
		return g_Fail;
	}

	static LunexTests::Registrar s_Registrar("ScatterPalette", Run);
}
