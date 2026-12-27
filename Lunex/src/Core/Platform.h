#pragma once

// What differs between Windows and Linux, in one place: executable path, environment,
// user folders, local time, process id, pipes and shared libraries

#include <cstdint>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <string>

namespace Lunex::Platform {

	std::filesystem::path ExecutablePath();
	std::filesystem::path ExecutableDir();

	std::string GetEnv(const char* name);            // "" when not set

	std::filesystem::path HomeDir();                 // USERPROFILE / HOME
	std::filesystem::path RoamingDataDir();          // APPDATA / XDG_CONFIG_HOME or ~/.config
	std::filesystem::path LocalDataDir();            // LOCALAPPDATA / XDG_DATA_HOME or ~/.local/share
	std::string UserName();                          // USERNAME / USER

	std::tm LocalTime(std::time_t time);
	uint32_t ProcessId();

	// popen / pclose; the command runs through the platform shell
	FILE* OpenPipe(const std::string& command);
	int ClosePipe(FILE* pipe);

	// Shared libraries: ".dll" on Windows, ".so" on Linux
	const char* SharedLibraryExtension();
	void* LoadSharedLibrary(const std::filesystem::path& path);
	void* GetSymbol(void* library, const char* name);
	void FreeSharedLibrary(void* library);
	std::string LastLibraryError();

	// Held by one process at a time (the editor and a build from Visual Studio, over the same files). Waits for it.
	// Linux: nothing, there is only one
	class SharedLock {
	public:
		explicit SharedLock(const std::string& name);
		~SharedLock();
		SharedLock(const SharedLock&) = delete;
		SharedLock& operator=(const SharedLock&) = delete;
	private:
		void* m_Handle = nullptr;
	};

}
