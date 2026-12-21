#include "stpch.h"
#include "PlayNetwork.h"

#include "Log/Log.h"
#include "Network/NetSession.h"
#include "Project/Export/GameExporter.h"
#include "Project/Project.h"

#include <Windows.h>

#include <vector>

namespace Lunex::PlayNetwork {

	namespace fs = std::filesystem;

	namespace {
		struct Client { HANDLE Process = nullptr; DWORD Id = 0; };
		std::vector<Client> s_Clients;
		std::string s_Error;

		std::wstring Wide(const std::string& text) {
			if (text.empty()) return {};
			const int n = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0);
			std::wstring out(static_cast<size_t>(n), L'\0');
			MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), out.data(), n);
			return out;
		}

		std::string Quoted(const std::string& text) { return "\"" + text + "\""; }

		std::string Number(float v) { char b[32]; std::snprintf(b, sizeof(b), "%g", v); return b; }
	}

	Options& Get() { static Options options; return options; }
	const std::string& LastError() { return s_Error; }

	int RunningClients() {
		int n = 0;
		for (const Client& c : s_Clients) if (c.Process && WaitForSingleObject(c.Process, 0) == WAIT_TIMEOUT) ++n;
		return n;
	}

	bool Start(const fs::path& scenePath, std::string& error) {
		Stop();
		const Options& o = Get();
		if (o.Players <= 1) return true;
		Ref<Project> project = Project::GetActive();
		if (!project) { error = "no project is open"; s_Error = error; return false; }
		if (scenePath.empty()) { error = "save the scene first: the other players load it from its file"; s_Error = error; return false; }
		const fs::path runtime = GameExporter::FindRuntimeDirectory() / "Lunex-Runtime.exe";
		std::error_code ec;
		if (!fs::exists(runtime, ec)) { error = "Lunex-Runtime.exe was not found next to the editor"; s_Error = error; return false; }

		NetSession::Settings& net = NetSession::GetSettings();
		net.PlayerName = "Host";
		net.BindAddress.clear();
		net.SimulatedLatencyMs = o.LagMs;
		net.SimulatedJitterMs = o.JitterMs;
		net.SimulatedLossPercent = o.LossPercent;
		if (!NetSession::Host(o.Port, &error)) { s_Error = error; return false; }

		const fs::path relative = project->GetAssetRelativePath(scenePath);
		const std::string scene = (relative.empty() ? scenePath : relative).generic_string();
		const fs::path workingFolder = fs::current_path(ec);   // the engine's assets (shaders, fonts)
		for (int i = 1; i < o.Players; ++i) {
			std::string command = Quoted(runtime.string()) + " --project " + Quoted(project->GetProjectPath().string()) + " --scene " + Quoted(scene) +
				" --join 127.0.0.1:" + std::to_string(o.Port) + " --player " + Quoted("Client " + std::to_string(i)) + " --windowed --quit-on-disconnect";
			if (o.LagMs > 0.0f) command += " --net-lag " + Number(o.LagMs);
			if (o.JitterMs > 0.0f) command += " --net-jitter " + Number(o.JitterMs);
			if (o.LossPercent > 0.0f) command += " --net-loss " + Number(o.LossPercent);
			std::wstring line = Wide(command);
			const std::wstring folder = workingFolder.wstring();
			// Its own log: Lunex.log is the editor's
			const std::wstring logFile = L"Lunex-Client" + std::to_wstring(i) + L".log";
			SetEnvironmentVariableW(L"LUNEX_LOG_FILE", logFile.c_str());
			STARTUPINFOW si{};
			si.cb = sizeof(si);
			PROCESS_INFORMATION pi{};
			const BOOL started = CreateProcessW(nullptr, line.data(), nullptr, nullptr, FALSE, 0, nullptr, folder.c_str(), &si, &pi);
			SetEnvironmentVariableW(L"LUNEX_LOG_FILE", nullptr);
			if (!started) {
				LNX_LOG_ERROR("Play: could not open the window of client {0} ({1})", i, GetLastError());
				continue;
			}
			CloseHandle(pi.hThread);
			s_Clients.push_back({ pi.hProcess, pi.dwProcessId });
			LNX_LOG_INFO("Play: client {0} joins on port {1} (process {2}, log Lunex-Client{0}.log)", i, o.Port, pi.dwProcessId);
		}
		s_Error.clear();
		return true;
	}

	void Stop() {
		if (s_Clients.empty()) return;
		// The session closed (SceneSession::Stop): the clients quit by themselves; the late ones are closed
		std::vector<HANDLE> handles;
		for (const Client& c : s_Clients) if (c.Process) handles.push_back(c.Process);
		if (!handles.empty()) WaitForMultipleObjects(static_cast<DWORD>(handles.size()), handles.data(), TRUE, 2000);
		for (Client& c : s_Clients) {
			if (!c.Process) continue;
			if (WaitForSingleObject(c.Process, 0) == WAIT_TIMEOUT) {
				TerminateProcess(c.Process, 0);
				LNX_LOG_WARN("Play: client process {0} did not quit, closed", c.Id);
			}
			CloseHandle(c.Process);
		}
		s_Clients.clear();
	}

}
