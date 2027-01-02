#pragma once

/**
 * @file SceneResources.h
 * @brief Everything the scene renderer keeps between frames: pipelines, material sets, the
 * images of each view, the shadow maps, default textures, the environment, the light probes
 * and the GPU meshes.
 * Created on first use; leaked on purpose (it outlives static destruction).
 */

#include "Renderer/Vulkan/SceneRenderer/Resources/ScenePipelines.h"
#include "Renderer/Vulkan/SceneRenderer/Resources/MaterialDescriptors.h"
#include "Renderer/Vulkan/SceneRenderer/Resources/ViewTargets.h"
#include "Renderer/Vulkan/SceneRenderer/Resources/EnvironmentTexture.h"
#include "Renderer/Vulkan/SceneRenderer/Resources/GpuMeshCache.h"
#include "Renderer/Vulkan/SceneRenderer/Passes/DrawBatches.h"
#include "Renderer/Vulkan/SceneRenderer/Shadows/LocalShadowCache.h"
#include "Renderer/Vulkan/SceneRenderer/Lighting/TracedLight.h"
#include "Renderer/Vulkan/SceneRenderer/Lighting/TracedReflections.h"
#include "Renderer/Vulkan/SceneRenderer/Gas/GasSimulation.h"
#include "Renderer/Vulkan/SceneRenderer/Liquid/LiquidSimulation.h"
#include "Renderer/Vulkan/SceneRenderer/Water/WaterRenderer.h"
#include "Renderer/Vulkan/SceneRenderer/Particles/GpuParticles.h"
#include "Renderer/Vulkan/SceneRenderer/Volumes/CloudLayer.h"
#include "Renderer/Vulkan/SceneRenderer/Volumes/FroxelFog.h"
#include "Renderer/Vulkan/SceneRenderer/Volumes/LocalVolumes.h"
#include "Renderer/Vulkan/SceneRenderer/Volumes/SmokeShadowMap.h"

namespace Lunex::VulkanScene {

	struct SceneResources {
		bool Initialized = false;
		bool Failed = false;

		ScenePipelines Pipelines;
		MaterialDescriptorCache MaterialSets;
		VkQueryPool Timestamps = VK_NULL_HANDLE;    // 2 per view and frame in flight
		VkDeviceSize StorageAlign = 16;             // of dynamic storage buffer offsets

		ViewTargets Views[kMaxViews];
		Ref<VulkanTexture2D> Shadow;                // sun
		Ref<VulkanTexture2D> LocalShadow;           // point / spot tiles (created with the first such light)
		Ref<VulkanTexture2D> LocalShadowStatic;     // the same tiles with only the casters that keep still
		uint64_t SunShadowFrame = 0, LocalShadowFrame = 0;   // FrameCounter when a view last asked for them
		LocalShadowCache LocalShadowTiles;          // what each tile of both holds
		Buffer QuadIndices;                         // shared by every 2D batch (quads and circles)
		Ref<VulkanTexture2D> White, FlatNormal, Black;

		EnvironmentTexture Environment;
		TracedLight Traced;                         // traced light of the editor view (raster): probes, caustics
		TracedReflections Reflections;              // of the same view
		LocalVolumes Volumes;                       // the media of smoke, clouds and particle volumes (3D atlas)
		FroxelFog Fog;                              // fills the fog grid of each view (ViewTargets::Fog)
		CloudLayer Clouds;                          // the clouds of the sky (ViewTargets::Clouds) and their shadow
		GpuParticles Particles;                     // emitters that live on the GPU
		GasSimulation Gas;                          // fire, smoke and explosions
		LiquidSimulation Liquids;                   // free water, honey, lava
		SmokeShadowMap Smoke;                       // the shadow of both on the scene
		WaterRenderer Water;                        // lakes, rivers and jets
		EyeMeter Eyes;                              // measures how bright each view is (ViewTargets::Eye)
		GpuMeshCache Meshes;
		ClusterCulling Clusters;                    // which clusters of the large ones each view draws
		uint64_t FrameCounter = 0;
		// What the view being rendered draws (here for their memory: views are rendered one at a time)
		SceneFrameData Gathered;
		DrawLists Lists;

		void EnsureSunShadow(uint32_t cascadeSize);   // 2 x 2 cascades
		void EnsureLocalShadowAtlas(uint32_t size);
		// Shadow maps nothing has used for a while (every view is path traced) give their memory back. Once a view
		void ReleaseIdleShadows();
	};

	SceneResources& Resources();

	// Creates the resources on first call; false when the renderer cannot run (logged once)
	bool EnsureResources();

}
