#pragma once

/**
 * @file StyleControl.h
 * @brief The Render Style of a scene changed while it plays: scripts and blueprints go through here.
 *
 * A shader is named by its path in the assets or by its file name without extension ("outline").
 */

#include "Renderer/Style/ShaderUse.h"
#include "Scene/Entity.h"

namespace Lunex {

	struct RenderStyleComponent;

	namespace StyleControl {
		// That of `of`, or the one the scene is drawn with when it has none. Null: there is none
		RenderStyleComponent* Find(Scene& scene, Entity of = {});
		// The same, but there is one after it
		RenderStyleComponent& FindOrMake(Scene& scene, Entity of = {});

		// One that is in it; "" is the lighting
		ShaderUse* Use(RenderStyleComponent& style, const std::string& shader);
		// On: added at the end when it is a file of the project that was not there. False: there is no such shader
		bool Enable(RenderStyleComponent& style, const std::string& shader, bool on);
		// "": the light of the engine. The values are those of its file
		bool SetLighting(RenderStyleComponent& style, const std::string& shader);

		// shader "": every one that has a value with that name. False: none has
		bool SetValue(RenderStyleComponent& style, const std::string& shader, const std::string& name, const glm::vec4& value);
		bool SetImage(RenderStyleComponent& style, const std::string& shader, const std::string& name, const std::string& path);
		glm::vec4 GetValue(RenderStyleComponent& style, const std::string& shader, const std::string& name);
	}

}
