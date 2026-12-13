#pragma once

/**
 * @file ScriptAutoCompiler.h
 * @brief Compile-on-save: once a second it looks at the scripts of the scene (those with
 * Auto Compile on) and compiles in the background the ones whose file changed.
 */

#include <filesystem>
#include <string>
#include <unordered_map>

namespace Lunex {

	class Scene;

	class ScriptAutoCompiler {
	public:
		void Update(float deltaSeconds, Scene* scene);

	private:
		// Last modification time compiled (or tried) per script
		std::unordered_map<std::string, std::filesystem::file_time_type> m_Seen;
		float m_Timer = 0.0f;
	};

}
