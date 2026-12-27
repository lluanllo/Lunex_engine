#pragma once

/**
 * @file ScriptBindings.h
 * @brief What the engine gives to scripts: the functions of EngineContext and GameServices
 * (LunexScriptingAPI.h), one file per part of the engine. ScriptingEngine::Initialize only
 * calls the Bind functions.
 *
 * Scripts hold entities as opaque handles (void*): EntityOf turns one back into an Entity of
 * the scene the scripts run in, HandleOf the other way. A handle is the entity's id + 1, so
 * null always means "none" (the first entity of a scene has id 0).
 */

#include "../../../../Lunex-ScriptCore/src/LunexScriptingAPI.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Scene/Components.h"
#include "Scripting/ScriptReload.h"

#include <string>

namespace Lunex::ScriptBindings {

	// What the functions given to scripts read (they are plain function pointers: no captures)
	struct Runtime {
		Scene* CurrentScene = nullptr;   // the scene the scripts run in
		float DeltaTime = 0.016f;        // of the frame being updated
		size_t LoadingScript = 0;        // script of the entity being loaded (its inspector overrides)
		// Only while a script starts, or ends to start again (ScriptReload.h)
		bool Reloading = false;
		const ScriptReload::Values* Carried = nullptr;        // what its earlier version left
		std::vector<ScriptReload::Variable>* Kept = nullptr;  // where its KeepVar go
	};
	Runtime& State();
	inline Scene* CurrentScene() { return State().CurrentScene; }

	// The entity behind a handle; empty when there is no scene, no handle or it was destroyed
	Entity EntityOf(void* handle);
	void* HandleOf(entt::entity entity);
	// Copies `text` into out[size] (cut to fit); returns its full length
	int CopyText(const std::string& text, char* out, int size);

	// ---- EngineContext ----
	void BindCore(EngineContext& context);
	void BindTransform(EngineContext& context);
	void BindInput(EngineContext& context);
	void BindPhysics2D(EngineContext& context);
	void BindPhysics3D(EngineContext& context);
	void BindAnimation(EngineContext& context);
	void BindMaterials(EngineContext& context);
	void BindParticles(EngineContext& context);

	// ---- GameServices ----
	void BindGameServices(GameServices& services);
	void BindAudio(GameServices& services);
	void BindCharacters(GameServices& services);

	// ---- Services by name (LunexServices.h; GameServices::GetService finds them) ----
	void RegisterService(const char* name, const void* table);
	void UnregisterService(const char* name);
	const void* FindService(const char* name);
	void BindSceneService();
	void BindLightService();
	void BindCameraService();
	void BindTextService();
	void BindSpriteService();
	void BindRagdollService();
	void BindDestructionService();
	void BindSoftBodyService();
	void BindCableService();
	void BindFireService();
	void BindForceService();
	void BindPostZoneService();
	void BindDecalService();
	void BindLooseGroundService();
	void BindTerrainService();
	void BindWaterService();
	void BindStyleService();
	void BindRigService();
	void BindShapeKeyService();
	void BindInterfaceService();
	void BindGameplayService();
	void BindBehaviorService();
	void BindSequenceService();
	void BindNavigationService();
	void BindRouteService();
	void BindMusicService();
	void BindNetworkService();
	void BindAnimatorService();
	void BindWorldService();
	void BindSettingsService();
	void BindDataService();
	void BindProfilerService();
	void BindReloadService();

}
