#pragma once
// Lunex-Tests: the engine log, quiet (set LUNEX_TESTS_LOG to see it)
#include <cstdio>
#include <cstdlib>
namespace LunexTests { inline bool LogOn() { static const bool on = std::getenv("LUNEX_TESTS_LOG") != nullptr; return on; } }
#define LNX_TESTS_LOG(level, ...) do { if (::LunexTests::LogOn()) { std::printf("[%s] ", level); std::printf("%s\n", #__VA_ARGS__); } } while (0)
#define LNX_LOG_TRACE(...) LNX_TESTS_LOG("trace", __VA_ARGS__)
#define LNX_LOG_INFO(...)  LNX_TESTS_LOG("info", __VA_ARGS__)
#define LNX_LOG_WARN(...)  LNX_TESTS_LOG("warn", __VA_ARGS__)
#define LNX_LOG_ERROR(...) LNX_TESTS_LOG("error", __VA_ARGS__)
#define LNX_LOG_CRITICAL(...) LNX_TESTS_LOG("critical", __VA_ARGS__)
