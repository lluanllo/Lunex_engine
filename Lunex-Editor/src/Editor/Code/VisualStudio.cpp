#include "stpch.h"
#include "VisualStudio.h"

#include "CodeWorkspace.h"
#include "Core/Platform.h"
#include "Log/Log.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <objbase.h>
#include <oleauto.h>
#include <wrl/client.h>

#include <condition_variable>
#include <deque>
#include <fstream>
#include <mutex>
#include <optional>
#include <stop_token>
#include <thread>

namespace Lunex::VisualStudio {

	namespace {
		namespace fs = std::filesystem;
		using Microsoft::WRL::ComPtr;

		// (.string() throws with a name that Windows cannot write in its code page)
		std::string Utf8(const fs::path& path) {
			const auto text = path.u8string();
			return std::string(text.begin(), text.end());
		}

		// ---- Which one ----
		fs::path ChoiceFile() { return Platform::RoamingDataDir() / "Lunex" / "VisualStudio.txt"; }

		int& Chosen() {
			static int s_Major = [] {
				int major = 0;
				std::ifstream(ChoiceFile()) >> major;
				return major;
			}();
			return s_Major;
		}

		std::vector<Install> Find() {
			std::vector<Install> found;
			std::string programs = Platform::GetEnv("ProgramFiles(x86)");
			if (programs.empty()) programs = "C:\\Program Files (x86)";
			const fs::path vswhere = fs::path(programs) / "Microsoft Visual Studio" / "Installer" / "vswhere.exe";
			std::error_code error;
			if (!fs::exists(vswhere, error)) return found;
			FILE* pipe = Platform::OpenPipe("\"\"" + vswhere.string() + "\" -products * -sort -utf8 -format text\"");
			if (!pipe) return found;
			char line[1024];
			Install one;
			const auto close = [&] {
				if (one.Major > 0 && one.Program.filename() == "devenv.exe" && fs::exists(one.Program, error)) found.push_back(one);
				one = {};
			};
			while (std::fgets(line, sizeof(line), pipe)) {
				std::string text = line;
				while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) text.pop_back();
				const auto value = [&](const char* key) -> const char* { const size_t n = std::strlen(key); return text.compare(0, n, key) == 0 ? text.c_str() + n : nullptr; };
				if (value("instanceId: ")) close();
				else if (const char* v = value("installationVersion: ")) one.Major = std::atoi(v);
				else if (const char* p = value("productPath: ")) one.Program = fs::u8path(p);
				else if (const char* d = value("displayName: ")) one.Name = d;
			}
			close();
			Platform::ClosePipe(pipe);
			return found;
		}

		// ---- Its automation (DTE), by name: no type library to build with ----
		class Object {
		public:
			Object() = default;
			explicit Object(ComPtr<IDispatch> p) : m_P(std::move(p)) {}
			explicit operator bool() const { return m_P != nullptr; }

			// A busy Visual Studio refuses calls: asked again for a while
			bool Call(const wchar_t* name, WORD kind, std::vector<VARIANT> args, VARIANT* out = nullptr) const {
				if (!m_P) return false;
				DISPID id = 0;
				LPOLESTR text = const_cast<LPOLESTR>(name);
				const auto busy = [](HRESULT hr) { return hr == RPC_E_CALL_REJECTED || hr == RPC_E_SERVERCALL_RETRYLATER; };
				HRESULT hr = E_FAIL;
				for (int i = 0; i < 100; i++) {
					hr = m_P->GetIDsOfNames(IID_NULL, &text, 1, LOCALE_USER_DEFAULT, &id);
					if (!busy(hr)) break;
					Sleep(200);
				}
				if (FAILED(hr)) return false;
				std::reverse(args.begin(), args.end());   // (the last one first)
				DISPPARAMS p{ args.data(), nullptr, static_cast<UINT>(args.size()), 0 };
				DISPID put = DISPID_PROPERTYPUT;
				if (kind == DISPATCH_PROPERTYPUT) { p.cNamedArgs = 1; p.rgdispidNamedArgs = &put; }
				for (int i = 0; i < 100; i++) {
					hr = m_P->Invoke(id, IID_NULL, LOCALE_USER_DEFAULT, kind, &p, out, nullptr, nullptr);
					if (!busy(hr)) break;
					Sleep(200);
				}
				return SUCCEEDED(hr);
			}
			Object Get(const wchar_t* name) const { return Take(name, DISPATCH_PROPERTYGET, {}); }
			Object Take(const wchar_t* name, WORD kind, std::vector<VARIANT> args) const {
				VARIANT v;
				VariantInit(&v);
				Object made;
				if (Call(name, kind, std::move(args), &v) && v.vt == VT_DISPATCH && v.pdispVal) made = Object(ComPtr<IDispatch>(v.pdispVal));
				VariantClear(&v);
				return made;
			}
			std::wstring Text(const wchar_t* name) const {
				VARIANT v;
				VariantInit(&v);
				std::wstring text;
				if (Call(name, DISPATCH_PROPERTYGET, {}, &v) && v.vt == VT_BSTR && v.bstrVal) text = v.bstrVal;
				VariantClear(&v);
				return text;
			}
			long long Number(const wchar_t* name) const {
				VARIANT v;
				VariantInit(&v);
				long long number = 0;
				if (Call(name, DISPATCH_PROPERTYGET, {}, &v) && SUCCEEDED(VariantChangeType(&v, &v, 0, VT_I8))) number = v.llVal;
				VariantClear(&v);
				return number;
			}

		private:
			ComPtr<IDispatch> m_P;
		};

		VARIANT Of(long number) { VARIANT v; VariantInit(&v); v.vt = VT_I4; v.lVal = number; return v; }
		VARIANT Of(bool yes) { VARIANT v; VariantInit(&v); v.vt = VT_BOOL; v.boolVal = yes ? VARIANT_TRUE : VARIANT_FALSE; return v; }

		struct Running { Object Dte; DWORD Process = 0; };

		// The Visual Studio windows that are open. They tell that they are there in the table of running objects:
		// "!VisualStudio.DTE.18.0:<process>"
		std::vector<Running> AllRunning() {
			std::vector<Running> all;
			ComPtr<IRunningObjectTable> table;
			ComPtr<IEnumMoniker> names;
			ComPtr<IBindCtx> context;
			if (FAILED(GetRunningObjectTable(0, &table)) || FAILED(table->EnumRunning(&names)) || FAILED(CreateBindCtx(0, &context))) return all;
			ComPtr<IMoniker> name;
			while (names->Next(1, name.ReleaseAndGetAddressOf(), nullptr) == S_OK) {
				LPOLESTR text = nullptr;
				if (FAILED(name->GetDisplayName(context.Get(), nullptr, &text)) || !text) continue;
				const std::wstring shown = text;
				CoTaskMemFree(text);
				if (shown.rfind(L"!VisualStudio.DTE.", 0) != 0) continue;
				const size_t colon = shown.rfind(L':');
				ComPtr<IUnknown> object;
				ComPtr<IDispatch> dispatch;
				if (colon == std::wstring::npos || FAILED(table->GetObject(name.Get(), &object)) || FAILED(object.As(&dispatch))) continue;
				all.push_back({ Object(dispatch), static_cast<DWORD>(std::wcstoul(shown.c_str() + colon + 1, nullptr, 10)) });
			}
			return all;
		}

		bool HasSolution(const Object& dte, const fs::path& solution) {
			const std::wstring open = dte.Get(L"Solution").Text(L"FullName");
			return !open.empty() && _wcsicmp(fs::path(open).lexically_normal().c_str(), solution.lexically_normal().c_str()) == 0;
		}

		// ---- What was asked, one after another ----
		struct Request { fs::path Solution, File, Program; std::string Name; int Line = 0; bool Debug = false; };

		class Link {
		public:
			void Ask(Request request) {
				std::scoped_lock lock(m_Mutex);
				m_Asked.push_back(std::move(request));
				if (!m_Thread.joinable()) m_Thread = std::jthread([this](std::stop_token stop) { Work(stop); });
				m_Wake.notify_all();
			}
			void End() {
				if (!m_Thread.joinable()) return;
				m_Thread.request_stop();
				m_Wake.notify_all();
				m_Thread.join();
			}
			~Link() { End(); }

		private:
			void Work(std::stop_token stop) {
				if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return;
				for (;;) {
					Request request;
					{
						std::unique_lock lock(m_Mutex);
						if (!m_Wake.wait(lock, stop, [this] { return !m_Asked.empty(); })) break;
						request = std::move(m_Asked.front());
						m_Asked.pop_front();
					}
					Do(request, stop);
				}
				CoUninitialize();
			}

			static Running WithSolution(const fs::path& solution) {
				for (Running& r : AllRunning()) if (HasSolution(r.Dte, solution)) return r;
				return {};
			}

			static void Do(const Request& request, const std::stop_token& stop) {
				Running there = WithSolution(request.Solution);
				if (!there.Dte) {
					LNX_LOG_INFO("Opening {0} in {1}...", Utf8(request.Solution.filename()), request.Name);
					std::wstring command = L"\"" + request.Program.wstring() + L"\" \"" + request.Solution.wstring() + L"\"";
					STARTUPINFOW start{ sizeof(start) };
					PROCESS_INFORMATION process{};
					if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, 0, nullptr, request.Solution.parent_path().c_str(), &start, &process)) {
						LNX_LOG_ERROR("{0} could not be started", request.Name);
						return;
					}
					CloseHandle(process.hThread);
					CloseHandle(process.hProcess);
					for (int i = 0; i < 240 && !there.Dte && !stop.stop_requested(); i++) {
						Sleep(500);
						there = WithSolution(request.Solution);
					}
					if (!there.Dte) { if (!stop.stop_requested()) LNX_LOG_WARN("{0} does not answer: open the file from its window", request.Name); return; }
				}
				if (!request.File.empty()) {
					VARIANT file;
					VariantInit(&file);
					file.vt = VT_BSTR;
					file.bstrVal = SysAllocString(fs::path(request.File).make_preferred().c_str());
					const Object window = there.Dte.Get(L"ItemOperations").Take(L"OpenFile", DISPATCH_METHOD, { file });
					VariantClear(&file);
					if (!window) LNX_LOG_WARN("Visual Studio could not open {0}", Utf8(request.File.filename()));
					else if (request.Line > 0) there.Dte.Get(L"ActiveDocument").Get(L"Selection").Call(L"GotoLine", DISPATCH_METHOD, { Of(static_cast<long>(request.Line)), Of(false) });
				}
				if (request.Debug) Attach(there.Dte);
				const Object window = there.Dte.Get(L"MainWindow");
				window.Call(L"Activate", DISPATCH_METHOD, {});
				if (const HWND handle = reinterpret_cast<HWND>(window.Number(L"HWnd"))) {
					if (IsIconic(handle)) ShowWindow(handle, SW_RESTORE);
					SetForegroundWindow(handle);
				}
			}

			static void Attach(const Object& dte) {
				const Object processes = dte.Get(L"Debugger").Get(L"LocalProcesses");
				const long long count = processes.Number(L"Count");
				for (long i = 1; i <= count; i++) {
					const Object process = processes.Take(L"Item", DISPATCH_METHOD, { Of(i) });
					if (process.Number(L"ProcessID") != GetCurrentProcessId()) continue;
					if (process.Call(L"Attach", DISPATCH_METHOD, {})) LNX_LOG_INFO("Visual Studio is debugging this editor: breakpoints of scripts and plugins stop here");
					else LNX_LOG_WARN("Visual Studio could not attach to this editor (is it debugging something else?)");
					return;
				}
				LNX_LOG_WARN("Visual Studio does not see this editor: was one of them started as administrator?");
			}

			std::mutex m_Mutex;
			std::condition_variable_any m_Wake;
			std::deque<Request> m_Asked;
			std::jthread m_Thread;
		};

		Link& TheLink() { static Link s_Link; return s_Link; }

		bool Ask(const fs::path& file, int line, bool debug) {
			const Install* use = Current();
			if (!use) return false;
			const fs::path solution = CodeWorkspace::Write();
			if (solution.empty()) return false;
			AllowSetForegroundWindow(ASFW_ANY);   // (from here, which has the focus: else its window only blinks)
			TheLink().Ask({ solution, file, use->Program, use->Name, line, debug });
			return true;
		}
	}

	const std::vector<Install>& Installed() {
		static const std::vector<Install> s_Installed = Find();
		return s_Installed;
	}

	const Install* Current() {
		const auto& all = Installed();
		for (const Install& i : all) if (i.Major == Chosen()) return &i;
		return all.empty() ? nullptr : &all.front();
	}

	void Choose(int major) {
		Chosen() = major;
		std::error_code error;
		fs::create_directories(ChoiceFile().parent_path(), error);
		std::ofstream(ChoiceFile()) << major;
	}

	bool Open(const fs::path& file, int line) { return Ask(file, line, false); }
	bool Debug() { return Ask({}, 0, true); }
	void Shutdown() { TheLink().End(); }

}
