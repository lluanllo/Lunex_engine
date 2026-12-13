#pragma once

/**
 * @file EngineSettings.h
 * @brief The engine's sections of the project settings: post processing with the path tracer
 * ("PostProcessPreferences", the key older projects already have), rendering quality and physics.
 * Scene-wide options (sky, shadows) live in the scene files instead.
 */

namespace Lunex::EngineSettings {

	void RegisterSections();

}
