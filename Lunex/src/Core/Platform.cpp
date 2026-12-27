#include "stpch.h"
#include "Core/Platform.h"

#include <cstdlib>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#else
#include <dlfcn.h>
#include <sys/wait.h>
#include <limits.h>
#include <unistd.h>
#endif

namespace Lunex::Platform {

	namespace fs = std::filesystem;

	fs::path ExecutablePath() {
#ifdef _WIN32
		std::wstring buffer(MAX_PATH, L'\0');
		for (;;) {
			const DWORD n = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
			if (n == 0) return {};
			if (n < buffer.size()) { buffer.resize(n); return fs::path(buffer); }
			buffer.resize(buffer.size() * 2);
		}
#else
		std::error_code ec;
		const fs::path self = fs::read_symlink("/proc/self/exe", ec);
		return ec ? fs::path() : self;
#endif
	}

	fs::path ExecutableDir() {
		const fs::path exe = ExecutablePath();
		return exe.empty() ? fs::current_path() : exe.parent_path();
	}

	std::string GetEnv(const char* name) {
#ifdef _WIN32
		char* value = nullptr;
		size_t length = 0;
		std::string result;
		if (_dupenv_s(&value, &length, name) == 0 && value) result = value;
		free(value);
		return result;
#else
		const char* value = std::getenv(name);
		return value ? value : "";
#endif
	}

	fs::path HomeDir() {
#ifdef _WIN32
		return fs::path(GetEnv("USERPROFILE"));
#else
		return fs::path(GetEnv("HOME"));
#endif
	}

	fs::path RoamingDataDir() {
#ifdef _WIN32
		const std::string appData = GetEnv("APPDATA");
		return appData.empty() ? fs::path() : fs::path(appData);
#else
		const std::string config = GetEnv("XDG_CONFIG_HOME");
		if (!config.empty()) return fs::path(config);
		const fs::path home = HomeDir();
		return home.empty() ? fs::path() : home / ".config";
#endif
	}

	fs::path LocalDataDir() {
#ifdef _WIN32
		const std::string local = GetEnv("LOCALAPPDATA");
		return local.empty() ? fs::path() : fs::path(local);
#else
		const std::string data = GetEnv("XDG_DATA_HOME");
		if (!data.empty()) return fs::path(data);
		const fs::path home = HomeDir();
		return home.empty() ? fs::path() : home / ".local" / "share";
#endif
	}

	std::string UserName() {
#ifdef _WIN32
		return GetEnv("USERNAME");
#else
		return GetEnv("USER");
#endif
	}

	std::tm LocalTime(std::time_t time) {
		std::tm result{};
#ifdef _WIN32
		localtime_s(&result, &time);
#else
		localtime_r(&time, &result);
#endif
		return result;
	}

	uint32_t ProcessId() {
#ifdef _WIN32
		return static_cast<uint32_t>(GetCurrentProcessId());
#else
		return static_cast<uint32_t>(getpid());
#endif
	}

	FILE* OpenPipe(const std::string& command) {
#ifdef _WIN32
		return _popen(command.c_str(), "r");
#else
		return popen(command.c_str(), "r");
#endif
	}

	int ClosePipe(FILE* pipe) {
#ifdef _WIN32
		return _pclose(pipe);
#else
		const int status = pclose(pipe);
		return (status != -1 && WIFEXITED(status)) ? WEXITSTATUS(status) : status;
#endif
	}

	const char* SharedLibraryExtension() {
#ifdef _WIN32
		return ".dll";
#else
		return ".so";
#endif
	}

	void* LoadSharedLibrary(const fs::path& path) {
#ifdef _WIN32
		return reinterpret_cast<void*>(LoadLibraryW(path.wstring().c_str()));
#else
		return dlopen(path.string().c_str(), RTLD_NOW | RTLD_LOCAL);
#endif
	}

	void* GetSymbol(void* library, const char* name) {
		if (!library) return nullptr;
#ifdef _WIN32
		return reinterpret_cast<void*>(GetProcAddress(static_cast<HMODULE>(library), name));
#else
		return dlsym(library, name);
#endif
	}

	void FreeSharedLibrary(void* library) {
		if (!library) return;
#ifdef _WIN32
		FreeLibrary(static_cast<HMODULE>(library));
#else
		dlclose(library);
#endif
	}

	std::string LastLibraryError() {
#ifdef _WIN32
		return "error " + std::to_string(GetLastError());
#else
		const char* error = dlerror();
		return error ? error : "";
#endif
	}

	SharedLock::SharedLock([[maybe_unused]] const std::string& name) {
#ifdef _WIN32
		m_Handle = CreateMutexA(nullptr, FALSE, ("Local\\" + name).c_str());
		if (m_Handle) WaitForSingleObject(m_Handle, INFINITE);
#endif
	}

	SharedLock::~SharedLock() {
#ifdef _WIN32
		if (!m_Handle) return;
		ReleaseMutex(m_Handle);
		CloseHandle(m_Handle);
#endif
	}

}
