#include "stpch.h"
#include "RecycleBin.h"

#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>   // FOF_ flags
#include <shobjidl.h>
#include <shlobj.h>
#else
#include <chrono>
#include <cstdlib>
#include <ctime>
#include <fstream>
#endif

namespace Lunex::RecycleBin {

	namespace fs = std::filesystem;

#ifdef _WIN32
	namespace {
		// The shell deletes for good what it cannot recycle (some drives, huge items) without
		// asking when dialogs are off: this vetoes such a delete
		class RecycleOnly final : public IFileOperationProgressSink {
		public:
			IFACEMETHODIMP QueryInterface(REFIID id, void** out) override {
				if (id != __uuidof(IUnknown) && id != __uuidof(IFileOperationProgressSink)) { *out = nullptr; return E_NOINTERFACE; }
				*out = static_cast<IFileOperationProgressSink*>(this);
				return S_OK;
			}
			// Lives on the stack for one operation
			IFACEMETHODIMP_(ULONG) AddRef() override { return 1; }
			IFACEMETHODIMP_(ULONG) Release() override { return 1; }

			IFACEMETHODIMP PreDeleteItem(DWORD flags, IShellItem*) override {
				if (flags & TSF_DELETE_RECYCLE_IF_POSSIBLE) return S_OK;
				Refused = true;
				return E_ABORT;
			}

			IFACEMETHODIMP StartOperations() override { return S_OK; }
			IFACEMETHODIMP FinishOperations(HRESULT) override { return S_OK; }
			IFACEMETHODIMP PreRenameItem(DWORD, IShellItem*, LPCWSTR) override { return S_OK; }
			IFACEMETHODIMP PostRenameItem(DWORD, IShellItem*, LPCWSTR, HRESULT, IShellItem*) override { return S_OK; }
			IFACEMETHODIMP PreMoveItem(DWORD, IShellItem*, IShellItem*, LPCWSTR) override { return S_OK; }
			IFACEMETHODIMP PostMoveItem(DWORD, IShellItem*, IShellItem*, LPCWSTR, HRESULT, IShellItem*) override { return S_OK; }
			IFACEMETHODIMP PreCopyItem(DWORD, IShellItem*, IShellItem*, LPCWSTR) override { return S_OK; }
			IFACEMETHODIMP PostCopyItem(DWORD, IShellItem*, IShellItem*, LPCWSTR, HRESULT, IShellItem*) override { return S_OK; }
			IFACEMETHODIMP PostDeleteItem(DWORD, IShellItem*, HRESULT, IShellItem*) override { return S_OK; }
			IFACEMETHODIMP PreNewItem(DWORD, IShellItem*, LPCWSTR) override { return S_OK; }
			IFACEMETHODIMP PostNewItem(DWORD, IShellItem*, LPCWSTR, LPCWSTR, DWORD, HRESULT, IShellItem*) override { return S_OK; }
			IFACEMETHODIMP UpdateProgress(UINT, UINT) override { return S_OK; }
			IFACEMETHODIMP ResetTimer() override { return S_OK; }
			IFACEMETHODIMP PauseTimer() override { return S_OK; }
			IFACEMETHODIMP ResumeTimer() override { return S_OK; }

			bool Refused = false;
		};
	}

	bool Move(const fs::path& path, std::string& error) {
		std::error_code code;
		const fs::path full = fs::absolute(path, code).lexically_normal().make_preferred();
		const HRESULT initialized = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
		RecycleOnly sink;
		HRESULT result = S_OK;
		{
			IFileOperation* operation = nullptr;
			IShellItem* item = nullptr;
			result = CoCreateInstance(CLSID_FileOperation, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&operation));
			if (SUCCEEDED(result)) result = operation->SetOperationFlags(FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI);
			if (SUCCEEDED(result)) result = SHCreateItemFromParsingName(full.c_str(), nullptr, IID_PPV_ARGS(&item));
			if (SUCCEEDED(result)) result = operation->DeleteItem(item, &sink);
			if (SUCCEEDED(result)) result = operation->PerformOperations();
			if (item) item->Release();
			if (operation) operation->Release();
		}
		if (SUCCEEDED(initialized)) CoUninitialize();

		if (!fs::exists(full, code)) return true;
		if (sink.Refused) error = "it cannot go to the recycle bin (drive without one, or too large)";
		else error = "the system could not move it to the recycle bin (in use?), code " + std::to_string(static_cast<unsigned long>(result));
		return false;
	}
#else
	bool Move(const fs::path& path, std::string& error) {
		const char* data = std::getenv("XDG_DATA_HOME");
		const char* home = std::getenv("HOME");
		if ((!data || !*data) && !home) { error = "no home folder for the trash"; return false; }
		const fs::path trash = (data && *data ? fs::path(data) : fs::path(home) / ".local" / "share") / "Trash";

		std::error_code code;
		fs::create_directories(trash / "files", code);
		fs::create_directories(trash / "info", code);
		if (code) { error = code.message(); return false; }

		const fs::path full = fs::absolute(path, code).lexically_normal();
		std::string name = full.filename().string();
		for (int n = 2; fs::exists(trash / "files" / name, code) || fs::exists(trash / "info" / (name + ".trashinfo"), code); n++)
			name = full.stem().string() + "." + std::to_string(n) + full.extension().string();

		// The original path, percent encoded (freedesktop trash specification)
		std::string encoded;
		for (const unsigned char c : full.generic_string()) {
			if (std::isalnum(c) || c == '/' || c == '-' || c == '_' || c == '.' || c == '~') encoded += static_cast<char>(c);
			else {
				char hex[4];
				std::snprintf(hex, sizeof(hex), "%%%02X", c);
				encoded += hex;
			}
		}
		char date[32];
		const std::time_t now = std::time(nullptr);
		std::strftime(date, sizeof(date), "%Y-%m-%dT%H:%M:%S", std::localtime(&now));

		const fs::path info = trash / "info" / (name + ".trashinfo");
		{
			std::ofstream file(info);
			file << "[Trash Info]\nPath=" << encoded << "\nDeletionDate=" << date << "\n";
			if (!file) { error = "the trash cannot be written"; return false; }
		}
		// A rename: fails across file systems, and then the file stays
		fs::rename(full, trash / "files" / name, code);
		if (!code) return true;
		error = code.message();
		fs::remove(info, code);
		return false;
	}
#endif

}
