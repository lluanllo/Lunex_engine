#include "stpch.h"
#include "ScriptAutoCompiler.h"

#include "Core/JobSystem/JobSystem.h"
#include "Scene/Scene.h"
#include "Scene/Entity.h"
#include "Scene/Components.h"
#include "Scene/Systems/ScriptSystem.h"
#include "Scripting/ScriptBuild.h"

#include <unordered_set>

namespace Lunex {

	void ScriptAutoCompiler::Update(float deltaSeconds, Scene* scene, bool playing) {
		m_Timer += deltaSeconds;
		if (m_Timer < 1.0f || !scene) return;
		m_Timer = 0.0f;

		if (playing)
			if (auto* scripts = scene->GetSystem<ScriptSystem>()) scripts->ReloadScripts();
		if (m_Look->Running.exchange(true)) return;   // the previous one is still reading files

		std::unordered_set<std::string> sources;   // many entities share a script
		for (auto id : scene->GetAllEntitiesWith<ScriptComponent>()) {
			const auto& script = Entity{ id, scene }.GetComponent<ScriptComponent>();
			if (!script.AutoCompile) continue;
			for (size_t i = 0; i < script.GetScriptCount(); i++) sources.insert(script.GetScriptPath(i));
		}
		std::vector<std::filesystem::path> files;
		for (const std::string& source : sources) files.push_back(ScriptBuild::ResolveScriptPath(source));

		// The times of a script and all its headers: a game with many would stop the frame
		JobSystem::Get().Schedule([look = m_Look, files = std::move(files)]() {
			for (const auto& path : files) {
				std::error_code error;
				if (!std::filesystem::exists(path, error)) continue;
				// Also true for a changed header (NeedsCompile scans them)
				if (!ScriptBuild::NeedsCompile(path)) continue;
				if (ScriptBuild::GetStatus(path).State == ScriptBuildState::Compiling) continue;

				// A failed build stays "needed": tried again only when a source changes
				const auto time = ScriptBuild::NewestSourceTime(path);
				auto& seen = look->Seen[path.string()];
				if (seen == time) continue;
				seen = time;
				ScriptBuild::CompileAsync(path);
			}
			look->Running = false;
		}, nullptr, nullptr, JobPriority::Low);
	}

}
