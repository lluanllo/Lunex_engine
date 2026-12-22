// Lunex-Tests [filter...] [--list]
// Runs every suite (or those whose name contains one of the filters) in an empty temporary folder,
// and exits with the number of suites that failed. No window, no GPU: CI runs it on every platform.

#include "Suite.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <system_error>

int main(int argc, char** argv) {
	using namespace LunexTests;
	std::vector<std::string> filters;
	bool list = false;
	for (int i = 1; i < argc; ++i) {
		if (std::strcmp(argv[i], "--list") == 0) list = true;
		else filters.push_back(argv[i]);
	}
	if (list) {
		for (const SuiteInfo& s : Suites()) std::printf("%s\n", s.Name);
		return 0;
	}

	// Suites may write files: in a folder of their own, removed afterwards
	namespace fs = std::filesystem;
	std::error_code ec;
	const fs::path previous = fs::current_path(ec);
	const fs::path scratch = fs::temp_directory_path(ec) / ("lunex-tests-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
	fs::create_directories(scratch, ec);
	if (!ec) fs::current_path(scratch, ec);

	int ran = 0, failed = 0;
	for (const SuiteInfo& s : Suites()) {
		if (!filters.empty()) {
			bool match = false;
			for (const std::string& f : filters) match = match || std::string(s.Name).find(f) != std::string::npos;
			if (!match) continue;
		}
		std::printf("==== %s\n", s.Name);
		std::fflush(stdout);
		const auto start = std::chrono::steady_clock::now();
		const int result = s.Run();
		const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
		std::printf("%s %s (%.0f ms)\n", result == 0 ? "[PASS]" : "[FAIL]", s.Name, ms);
		std::fflush(stdout);
		++ran;
		if (result != 0) ++failed;
	}

	fs::current_path(previous, ec);
	fs::remove_all(scratch, ec);
	std::printf("\n%d suite(s), %d failed\n", ran, failed);
	if (ran == 0) { std::printf("no suite matched\n"); return 1; }
	return failed;
}
