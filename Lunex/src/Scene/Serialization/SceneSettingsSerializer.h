#pragma once

/**
 * @file SceneSettingsSerializer.h
 * @brief The settings a scene file stores outside its entities: the global sky (HDRI or
 * background colour) and the shadow configuration. They live in the renderers, so reading
 * a scene applies them there.
 */

namespace YAML {
	class Emitter;
	class Node;
}

namespace Lunex::SceneSettingsSerializer {

	// Adds the GlobalSkybox and GlobalShadows maps to the scene's root map
	void Write(YAML::Emitter& out);
	// The scene's root node; missing maps leave the defaults
	void Read(const YAML::Node& scene);

}
