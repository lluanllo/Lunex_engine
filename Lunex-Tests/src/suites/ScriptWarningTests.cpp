// The warnings of the script functions: each one once, forgotten at a new play, and bounded
#include "../Suite.h"
#include "stpch.h"
#include "Scripting/Bindings/ScriptWarningLog.h"

#include <cstdio>

namespace Suite_ScriptWarnings {

	using Lunex::ScriptBindings::WarningLog;
	using Answer = WarningLog::Answer;

	int Run() {
		int pass = 0, fail = 0;
		auto check = [&](bool ok, const char* what) {
			if (ok) { pass++; return; }
			fail++;
			printf("FAIL %s\n", what);
		};

		WarningLog log;
		check(log.Add("light.SetColor", 1, "has no Light component") == Answer::Say, "said the first time");
		check(log.Add("light.SetColor", 1, "has no Light component") == Answer::Quiet, "not the second");
		check(log.Add("light.SetRange", 1, "has no Light component") == Answer::Say, "another function");
		check(log.Add("light.SetColor", 2, "has no Light component") == Answer::Say, "another entity");
		check(log.Add("shapes.Set", 1, "has no shape key", "Smile") == Answer::Say, "a name that was not found");
		check(log.Add("shapes.Set", 1, "has no shape key", "Frown") == Answer::Say, "another name");
		check(log.Add("shapes.Set", 1, "has no shape key", "Smile") == Answer::Quiet, "the same name again");

		log.Clear();
		check(log.Add("light.SetColor", 1, "has no Light component") == Answer::Say, "said again in a new play");

		log.Clear();
		bool all = true;
		for (uint64_t i = 0; i < WarningLog::Limit; i++) all = log.Add("ui.Show", i, "x") == Answer::Say && all;
		check(all, "up to the limit");
		check(log.Add("ui.Show", WarningLog::Limit, "x") == Answer::SayNoMore, "then one says that the rest are kept quiet");
		check(log.Add("ui.Show", WarningLog::Limit + 1, "x") == Answer::Quiet && log.Add("ui.Show", WarningLog::Limit, "x") == Answer::Quiet, "and nothing else");
		check(log.Add("ui.Show", 0, "x") == Answer::Quiet, "what was said stays said");
		log.Clear();
		check(log.Add("ui.Show", WarningLog::Limit + 1, "x") == Answer::Say, "the limit starts over");

		printf("%d checks, %d failed\n", pass + fail, fail);
		return fail;
	}

	const LunexTests::Registrar registrar("ScriptWarnings", Run);

}
