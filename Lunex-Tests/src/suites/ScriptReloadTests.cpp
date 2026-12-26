// What a script compiled again during Play receives from its earlier version
#include "../Suite.h"
#include "stpch.h"
#include "Scripting/ScriptReload.h"

#include <cstdio>
#include <string>

namespace Suite_ScriptReload {

	using namespace Lunex;
	using namespace Lunex::ScriptReload;
	int g_Pass = 0, g_Fail = 0;

	void Check(bool ok, const char* what) {
		if (ok) { g_Pass++; return; }
		g_Fail++;
		printf("FAIL %s\n", what);
	}

	struct Vec3 { float x, y, z; };   // as the script API's

	int RunSuite() {
		float speed = 5.0f; int points = 100; bool open = false; Vec3 home{ 1, 2, 3 }; std::string name = "Toll"; int round = 1;
		const std::vector<Variable> variables = {
			{ "Speed", ScriptFieldType::Float, &speed }, { "Points", ScriptFieldType::Int, &points }, { "Open", ScriptFieldType::Bool, &open },
			{ "Home", ScriptFieldType::Vec3, &home }, { "Name", ScriptFieldType::String, &name } };
		Memory memory;
		memory.AtStart = ReadAll(variables);
		memory.Kept = { { "Round", ScriptFieldType::Int, &round } };

		std::unordered_set<std::string> changed;
		Values values = Carry(variables, memory, changed);
		Check(changed.empty() && values.size() == 1 && std::get<int>(values.at("Round")) == 1, "untouched public variables stay behind, kept ones pass");

		points = 16777217;   // not a float
		home.z = 9.0f;
		name = std::string(2000, 'x');
		values = Carry(variables, memory, changed);
		Check(changed == std::unordered_set<std::string>{ "Points", "Home", "Name" }, "the changed ones pass");

		int newPoints = 0; Vec3 newHome{}; std::string newName; float asFloat = 7.0f;
		Check(Write({ "Points", ScriptFieldType::Int, &newPoints }, values.at("Points")) && newPoints == points, "whole numbers are exact");
		Check(Write({ "Home", ScriptFieldType::Vec3, &newHome }, values.at("Home")) && newHome.x == 1.0f && newHome.z == 9.0f, "vectors");
		Check(Write({ "Name", ScriptFieldType::String, &newName }, values.at("Name")) && newName == name, "long texts are not cut");
		Check(!Write({ "Points", ScriptFieldType::Float, &asFloat }, values.at("Points")) && asFloat == 7.0f, "a variable of another type now keeps its own value");

		// The next version starts with those values: a second reload must not take them for the code's
		Memory second;
		second.Changed = changed;
		second.AtStart = ReadAll(variables);
		std::unordered_set<std::string> again;
		values = Carry(variables, second, again);
		Check(again == changed && values.count("Points") && !values.count("Speed"), "a value that passed once goes on passing");

		printf("%d passed, %d failed\n", g_Pass, g_Fail);
		return g_Fail ? 1 : 0;
	}

}

static LunexTests::Registrar s_Register("ScriptReload", &Suite_ScriptReload::RunSuite);
