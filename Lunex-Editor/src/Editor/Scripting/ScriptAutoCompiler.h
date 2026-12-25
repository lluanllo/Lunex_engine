#pragma once

/**
 * @file ScriptAutoCompiler.h
 * @brief Compile-on-save: once a second it looks at the scripts of the scene (those with
 * Auto Compile on) and compiles in the background the ones whose file changed. In Play the new
 * version then replaces the running one (ScriptingEngine::ReloadRebuilt).
 */

#include <atomic>
#include <filesystem>
#include <memory>
#include <string>
#include <unordered_map>

namespace Lunex {

	class Scene;

	class ScriptAutoCompiler {
	public:
		void Update(float deltaSeconds, Scene* scene, bool playing);

	private:
		// One look at the files at a time, in a job that may outlive this
		struct Look {
			std::atomic<bool> Running = false;
			std::unordered_map<std::string, std::filesystem::file_time_type> Seen;   // newest source time compiled (or tried)
		};
		std::shared_ptr<Look> m_Look = std::make_shared<Look>();
		float m_Timer = 0.0f;
	};

}
