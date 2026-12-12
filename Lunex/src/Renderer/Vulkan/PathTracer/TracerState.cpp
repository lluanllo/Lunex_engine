#include "stpch.h"
#include "TracerState.h"

#include "Renderer/Vulkan/PathTracer/Core/RayTracingFunctions.h"
#include "Log/Log.h"

namespace Lunex::PathTrace {

	bool TracerState::Init() {
		if (!Ext.Load(VulkanContext::Get().GetDevice())) { LNX_LOG_ERROR("Path tracer: ray tracing functions not available"); return false; }
		Pipelines.CreateLayouts();
		if (!Textures.Create(Pipelines.Set1Layout)) return false;
		const bool pipelines = Pipelines.CreatePipelines();
		Paths.Create();
		Cache.Create();
		Caustics.Create();
		if (!pipelines) return false;
		Structures.Create();
		for (TraceView& v : Views)
			if (!v.Create(Pipelines.Set0Layout)) return false;
		if (!ProbeView.Create(Pipelines.Set0Layout)) return false;
		Environment.Create();
		// Ray generation and classic materials first, then whatever the scene uses
		Materials.Start(Pipelines.Layout);
		return true;
	}

	void TracerState::Purge() {
		if ((Tick & 127) != 0) return;
		Structures.Purge(Tick);
		Emitters.Purge(Tick);
		Textures.Purge(Tick);
	}

}
