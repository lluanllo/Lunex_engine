#include "stpch.h"
#include "ScriptBindings.h"
#include "ScriptWarnings.h"
#include "Scene/Systems/TerrainSystem.h"

// "Lunex.Terrain": the sculpted ground (TerrainComponent)

namespace Lunex::ScriptBindings {

	namespace {
		glm::vec3 V3(const float* p) { return { p[0], p[1], p[2] }; }
	}

	void BindTerrainService() {
		static TerrainService t{};
		t.Size = sizeof(TerrainService);
		t.At = [](const float* point, float* surface, float* normal, void** entity) {
			TerrainSystem::Place place;
			Scene* scene = CurrentScene();
			if (!scene || !point || !TerrainSystem::Find(*scene, V3(point), place)) return false;
			for (int i = 0; i < 3; i++) {
				if (surface) surface[i] = place.Surface[i];
				if (normal) normal[i] = place.Normal[i];
			}
			if (entity) *entity = HandleOf(place.Of);
			return true;
		};
		t.Dig = [](const float* p, float radius, float depth) { return p && CurrentScene() && TerrainSystem::Dig(*CurrentScene(), V3(p), radius, depth); };
		t.Smooth = [](const float* p, float radius, float strength) { return p && CurrentScene() && TerrainSystem::Smooth(*CurrentScene(), V3(p), radius, strength); };
		t.Level = [](const float* p, float radius) { return p && CurrentScene() && TerrainSystem::Level(*CurrentScene(), V3(p), radius); };
		RegisterService("Lunex.Terrain", &t);
	}

}
