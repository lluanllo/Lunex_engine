// What the search of the editor's menus finds (header only)
#include "../Suite.h"
#include "../../../Lunex-Editor/src/UI/Controls/FuzzyMatch.h"

#include <cstdio>

namespace Suite_FuzzyMatch {

	using Lunex::UI::FuzzyMatch;

	static int g_Pass = 0, g_Fail = 0;
	static void Check(bool ok, const char* what) { if (ok) g_Pass++; else { g_Fail++; printf("FAIL %s\n", what); } }

	static int Run() {
		Check(FuzzyMatch("", "Cube") > 0, "nothing typed: everything");
		Check(FuzzyMatch("cube", "Cube") > FuzzyMatch("cu", "Cube"), "the whole name before its beginning");
		Check(FuzzyMatch("li", "Light Probe") > FuzzyMatch("li", "Point Light"), "the beginning of the name before that of a word");
		Check(FuzzyMatch("li", "Point Light") > FuzzyMatch("li", "Slider"), "the beginning of a word before the middle");
		Check(FuzzyMatch("ptl", "Point Light") > 0, "letters in order");
		Check(FuzzyMatch("lgt", "Slight") == 0, "they start at a word");
		Check(FuzzyMatch("tlp", "Point Light") == 0, "and not in another order");
		Check(FuzzyMatch("torch", "Spot Light", "Light A torch or a lamp: a cone") > 0, "found by what it is for");
		Check(FuzzyMatch("spot", "Spot Light") > FuzzyMatch("spot", "Lamp", "a spot of light"), "the name before the help");
		Check(FuzzyMatch("light spot", "Spot Light") > 0, "words in any order");
		Check(FuzzyMatch("light sound", "Spot Light") == 0, "every word counts");
		Check(FuzzyMatch("a", "Box", "a box") == 0, "one letter does not look in the help");
		Check(FuzzyMatch("too long for it", "Box") == 0, "longer than the name");
		printf("FuzzyMatch: %d passed, %d failed\n", g_Pass, g_Fail);
		return g_Fail;
	}

	static LunexTests::Registrar s_Registrar("FuzzyMatch", Run);
}
