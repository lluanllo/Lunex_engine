#include "stpch.h"
#include "ScriptAutoCompiler.h"

#include "Scene/Scene.h"
#include "Scene/Entity.h"
#include "Scene/Components.h"
#include "Scripting/ScriptBuild.h"

namespace Lunex {

	void ScriptAutoCompiler::Update(float deltaSeconds, Scene* scene) {
		m_Timer += deltaSeconds;
		if (m_Timer < 1.0f || !scene) return;
		m_Timer = 0.0f;

		for (auto id : scene->GetAllEntitiesWith<ScriptComponent>()) {
			const auto& script = Entity{ id, scene }.GetComponent<ScriptComponent>();
			if (!script.AutoCompile) continue;

			for (size_t i = 0; i < script.GetScriptCount(); i++) {
				const auto path = ScriptBuild::ResolveScriptPath(script.GetScriptPath(i));
				std::error_code error;
				const auto time = std::filesystem::last_write_time(path, error);
				if (error) continue;

				auto& seen = m_Seen[path.string()];
				if (seen == time) continue;   // this version was compiled or tried
				if (!ScriptBuild::NeedsCompile(path)) { seen = time; continue; }
				if (ScriptBuild::GetStatus(path).State == ScriptBuildState::Compiling) continue;

				seen = time;
				ScriptBuild::CompileAsync(path);
			}
		}
	}

}
