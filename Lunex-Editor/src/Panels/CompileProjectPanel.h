#pragma once

/**
 * @file CompileProjectPanel.h
 * @brief Build > Build Profiles: the project's build profiles (BuildProfiles.yaml) and compiling
 * the open project into a game with one of them (GameExporter).
 *
 * Left, the profiles (add, duplicate, delete); right, the selected one: configuration
 * (Development / Shipping), platform, graphics API, renderer, start scene, window, the settings
 * it overrides and the asset folders it leaves out. Edits are saved as they are made. Build runs
 * in the background with its progress here, then the folder or the game can be opened.
 */

#include "Project/Export/GameExporter.h"

#include <atomic>
#include <filesystem>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace Lunex {

	class CompileProjectPanel {
	public:
		~CompileProjectPanel();

		void Open();
		void OnImGuiRender();
		bool IsRunning() const { return m_Running; }

		// Save what is open before reading it from disk
		std::function<void()> OnSaveBeforeCompile;
		std::function<void(const std::string&, bool error)> OnMessage;

		// Lunex-Editor --compile-project <project.lunex> [--profile <name>] [--out <folder>] [--name <game>]
		// [--scene <scene>] [--pathtracer|--rasterizer] [--configuration Development|Shipping]:
		// exports and returns the process exit code
		static int RunFromCommandLine(int argc, char** argv);
		static bool IsCommandLineRequest(int argc, char** argv);

	private:
		void Refresh();
		void Save();
		void Start();
		void Join();
		void DrawList();
		void DrawProfile(BuildProfile& profile);
		void DrawOverrides(BuildProfile& profile);
		void DrawExcluded(BuildProfile& profile);
		void DrawBuildBar(const BuildProfile& profile);
		void DrawProgress();
		void DrawResult();
		std::string UniqueName(const std::string& base) const;
		BuildProfile* Selected();

		bool m_Open = false;
		bool m_JustOpened = false;
		std::filesystem::path m_ProjectFile;
		std::string m_ProjectName;
		BuildProfiles::List m_Profiles;
		bool m_Dirty = false;
		std::vector<std::string> m_Scenes;
		std::vector<std::string> m_Folders;
		char m_Rename[128] = {};
		bool m_SaveFirst = true;
		bool m_RunWhenDone = false;

		std::thread m_Worker;
		std::atomic<bool> m_Running{ false };
		std::atomic<bool> m_Finished{ false };
		std::mutex m_Lock;
		float m_Progress = 0.0f;
		std::string m_Step;
		std::string m_BuildingProfile;
		GameExportResult m_Result;
		bool m_HasResult = false;
	};

}
