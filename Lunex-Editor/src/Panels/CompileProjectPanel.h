#pragma once

/**
 * @file CompileProjectPanel.h
 * @brief Build > Compile Project: the open project into a game that runs on its own
 * (GameExporter). Name, folder, start scene and renderer; the export runs in the
 * background with its progress here, then the folder or the game can be opened.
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

		// Lunex-Editor --compile-project <project.lunex> [--out <folder>] [--name <game>]
		// [--scene <scene>] [--pathtracer]: exports and returns the process exit code
		static int RunFromCommandLine(int argc, char** argv);
		static bool IsCommandLineRequest(int argc, char** argv);

	private:
		void FillFromProject();
		static int RenderEngineFromName(const std::string& name);
		void Start();
		void Join();
		void DrawForm();
		void DrawProgress();
		void DrawResult();

		bool m_Open = false;
		bool m_JustOpened = false;
		std::filesystem::path m_ProjectFile;
		char m_GameName[128] = {};
		char m_Output[512] = {};
		std::vector<std::string> m_Scenes;
		int m_Scene = 0;
		int m_Renderer = 0;            // 0 rasterizer, 1 path tracer
		bool m_SaveFirst = true;
		bool m_RunWhenDone = false;

		std::thread m_Worker;
		std::atomic<bool> m_Running{ false };
		std::atomic<bool> m_Finished{ false };
		std::mutex m_Lock;
		float m_Progress = 0.0f;
		std::string m_Step;
		GameExportResult m_Result;
		bool m_HasResult = false;
	};

}
