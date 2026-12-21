#pragma once

// Lunex-Tests: each suite is a function that prints what fails and returns non-zero when anything
// did. Suites register themselves (a static Registrar in their file); Main.cpp runs them all, or
// the ones whose name contains a filter given on the command line.

#include <vector>

namespace LunexTests {

	struct SuiteInfo {
		const char* Name;
		int (*Run)();
	};

	inline std::vector<SuiteInfo>& Suites() { static std::vector<SuiteInfo> suites; return suites; }

	struct Registrar {
		Registrar(const char* name, int (*run)()) { Suites().push_back({ name, run }); }
	};

}
