#include "stpch.h"
#include "FrameUpload.h"

#include "Renderer/Vulkan/SceneRenderer/Resources/SceneResources.h"
#include "Renderer/Vulkan/VulkanSceneRenderer.h"
#include "Renderer/EnvironmentMap.h"
#include "Renderer/SkyboxRenderer.h"
#include "Renderer/PostProcess/PostProcessRenderer.h"
#include "Renderer/VolumeMedium.h"
#include "Renderer/Vulkan/SceneRenderer/Gather/VolumeGatherer.h"

#include <cstring>

namespace Lunex::VulkanScene {

	namespace {
		void PadLists(SceneFrameData& data, LocalShadowLayout& localShadows, LightClusters& clusters, std::vector<uint8_t>& vertices2D, DrawLists& lists) {
			if (lists.Instances.empty()) lists.Instances.push_back({ glm::mat4(1.0f), glm::ivec4(-1, 0, -1, -1) });
			if (lists.Indices.empty()) lists.Indices.push_back(0);
			if (localShadows.Tiles.empty()) localShadows.Tiles.push_back({ glm::mat4(1.0f), glm::vec4(0.0f) });
			if (clusters.Data.empty()) clusters.Data.resize(2, 0);
			if (data.Bones.empty()) data.Bones.push_back(glm::mat4(1.0f));
			if (data.Lights.empty()) data.Lights.push_back({});
			data.GraphParams.resize(data.GraphParams.size() + MaterialGraph::kMaxGraphParams * sizeof(glm::vec4));   // tail: whole binding range valid
			if (vertices2D.empty()) vertices2D.resize(64);
		}

		void WriteDescriptorSets(SceneResources& r, FrameResources& fr, const StyleStage& lighting, VulkanTexture2D* sceneColor) {
			auto& ctx = VulkanContext::Get();
			const VkDevice dev = ctx.GetDevice();
			const VkDescriptorSetLayout layouts[2] = { r.Pipelines.Set0Layout, r.Pipelines.GraphSetLayout };
			VkDescriptorSet sets[2] = {};
			VkDescriptorSetAllocateInfo alloc{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
			alloc.descriptorPool = fr.Pool;
			alloc.descriptorSetCount = 2;
			alloc.pSetLayouts = layouts;
			vkAllocateDescriptorSets(dev, &alloc, sets);
			fr.Set0 = sets[0];
			fr.GraphSet = sets[1];
			VkDescriptorBufferInfo bufs[5] = {
				{ fr.Frame.Buf.Handle, 0, sizeof(FrameUBO) },
				{ fr.Lights.Buf.Handle, 0, VK_WHOLE_SIZE },
				{ fr.Bones.Buf.Handle, 0, VK_WHOLE_SIZE },
				{ fr.Materials.Buf.Handle, 0, VK_WHOLE_SIZE },
				{ fr.GraphParams.Buf.Handle, 0, MaterialGraph::kMaxGraphParams * sizeof(glm::vec4) },
			};
			const VkSampler shadowSampler = ctx.GetSampler(VK_FILTER_LINEAR, VK_SAMPLER_MIPMAP_MODE_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, true);
			VulkanTexture2D* envTex = r.Environment.GetTexture() ? r.Environment.GetTexture() : r.Black.get();
			VkDescriptorImageInfo envInfo{ ctx.GetSampler(VK_FILTER_LINEAR, VK_SAMPLER_MIPMAP_MODE_LINEAR, VK_SAMPLER_ADDRESS_MODE_REPEAT), envTex->GetView(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
			VkDescriptorImageInfo shadowInfo{ shadowSampler, r.Shadow->GetView(), VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL };
			VkDescriptorImageInfo shadowDepthInfo{ ctx.GetSampler(VK_FILTER_NEAREST, VK_SAMPLER_MIPMAP_MODE_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE),
				r.Shadow->GetView(), VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL };
			VulkanTexture2D* sceneTex = sceneColor ? sceneColor : r.Black.get();
			VkDescriptorImageInfo sceneInfo{ ctx.GetSampler(VK_FILTER_LINEAR, VK_SAMPLER_MIPMAP_MODE_LINEAR, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE),
				sceneTex->GetView(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
			VkDescriptorBufferInfo localBuf{ fr.LocalShadows.Buf.Handle, 0, VK_WHOLE_SIZE };
			VulkanTexture2D* localTex = r.LocalShadow ? r.LocalShadow.get() : r.Shadow.get();   // placeholder until a light needs it
			VkDescriptorImageInfo localInfo{ shadowSampler, localTex->GetView(), VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL };
			VkDescriptorBufferInfo clusterBuf{ fr.LightClusters.Buf.Handle, 0, VK_WHOLE_SIZE };
			// Light probes (placeholders until they were updated once: the frame constants leave them off then)
			const ProbeVolume& probes = r.Traced.GetProbes();
			const bool probesReady = probes.IsReady();
			const VkSampler probeSampler = ctx.GetSampler(VK_FILTER_LINEAR, VK_SAMPLER_MIPMAP_MODE_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
			auto probeImage = [&](VulkanTexture2D* t) {
				return VkDescriptorImageInfo{ probeSampler, (probesReady ? t : r.Black.get())->GetView(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
			};
			const VkDescriptorImageInfo probeImages[3] = { probeImage(probes.GetIrradiance()), probeImage(probes.GetDistance()), probeImage(probes.GetRadiance()) };
			VkDescriptorBufferInfo probeStates{ probesReady ? probes.GetStates() : fr.LightClusters.Buf.Handle, 0, VK_WHOLE_SIZE };
			// Caustic photons (placeholders when off: the frame constants leave them off then)
			const CausticMap& caustics = r.Traced.GetCaustics();
			const bool causticsOn = caustics.IsValid();
			const VkDescriptorBufferInfo causticBufs[3] = {
				{ causticsOn ? caustics.Heads : fr.LightClusters.Buf.Handle, 0, VK_WHOLE_SIZE },
				{ causticsOn ? caustics.Photons : fr.LightClusters.Buf.Handle, 0, VK_WHOLE_SIZE },
				{ causticsOn ? caustics.Params : fr.LightClusters.Buf.Handle, 0, VK_WHOLE_SIZE },
			};
			// Local volumes (the atlas is a single empty voxel until one exists)
			const VkDescriptorBufferInfo volumeBuf{ fr.Volumes.Buf.Handle, 0, VK_WHOLE_SIZE };
			const VkDescriptorImageInfo volumeAtlas{ r.Volumes.GetSampler(), r.Volumes.GetAtlasView(), VK_IMAGE_LAYOUT_GENERAL };
			const VkDescriptorBufferInfo instanceBuf{ fr.Instances.Buf.Handle, 0, VK_WHOLE_SIZE };
			const VkDescriptorBufferInfo drawListBuf{ fr.DrawList.Buf.Handle, 0, VK_WHOLE_SIZE };
			const VkDescriptorImageInfo smokeShadow{ probeSampler, r.Smoke.GetView(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
			const VkDescriptorImageInfo cloudShadow{ probeSampler, r.Clouds.GetShadowView(), VK_IMAGE_LAYOUT_GENERAL };
			const VkDescriptorImageInfo cloudDome{ probeSampler, r.Clouds.GetDomeView(), VK_IMAGE_LAYOUT_GENERAL }, cloudAmbient{ probeSampler, r.Clouds.GetAmbientView(), VK_IMAGE_LAYOUT_GENERAL };
			auto buffer = [](VkDescriptorSet set, uint32_t binding, VkDescriptorType type, const VkDescriptorBufferInfo* info) {
				return VkWriteDescriptorSet{ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, binding, 0, 1, type, nullptr, info, nullptr };
			};
			auto image = [](VkDescriptorSet set, uint32_t binding, const VkDescriptorImageInfo* info) {
				return VkWriteDescriptorSet{ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, binding, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, info, nullptr, nullptr };
			};
			const VkDescriptorBufferInfo styleValues{ fr.Style.Buf.Handle, 0, sizeof(StyleStage::Values) };
			VkDescriptorImageInfo styleTextures[ShaderCode::kMaxTextures];
			for (int i = 0; i < ShaderCode::kMaxTextures; i++) styleTextures[i] = StyleTexture(r, lighting, i);
			const VkWriteDescriptorSet writes[32] = {
				buffer(fr.Set0, 0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, &bufs[0]),
				buffer(fr.Set0, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, &bufs[1]),
				buffer(fr.Set0, 2, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, &bufs[2]),
				buffer(fr.Set0, 3, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, &bufs[3]),
				image(fr.Set0, 4, &envInfo),
				image(fr.Set0, 5, &shadowInfo),
				image(fr.Set0, 6, &sceneInfo),
				buffer(fr.GraphSet, 0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC, &bufs[4]),
				buffer(fr.Set0, 7, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, &localBuf),
				image(fr.Set0, 8, &localInfo),
				image(fr.Set0, 9, &shadowDepthInfo),
				buffer(fr.Set0, 10, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, &clusterBuf),
				image(fr.Set0, 11, &probeImages[0]),
				image(fr.Set0, 12, &probeImages[1]),
				image(fr.Set0, 13, &probeImages[2]),
				buffer(fr.Set0, 14, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, &probeStates),
				buffer(fr.Set0, 15, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, &causticBufs[0]),
				buffer(fr.Set0, 16, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, &causticBufs[1]),
				buffer(fr.Set0, 17, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, &causticBufs[2]),
				buffer(fr.Set0, 18, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, &volumeBuf),
				image(fr.Set0, 19, &volumeAtlas),
				buffer(fr.Set0, 20, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, &instanceBuf),
				buffer(fr.Set0, 21, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, &drawListBuf),
				image(fr.Set0, 22, &cloudShadow),
				buffer(fr.Set0, 23, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, &styleValues),
				image(fr.Set0, 24, &styleTextures[0]),
				image(fr.Set0, 25, &styleTextures[1]),
				image(fr.Set0, 26, &styleTextures[2]),
				image(fr.Set0, 27, &styleTextures[3]),
				image(fr.Set0, 28, &smokeShadow),
				image(fr.Set0, 29, &cloudDome),
				image(fr.Set0, 30, &cloudAmbient),
			};
			vkUpdateDescriptorSets(dev, 32, writes, 0, nullptr);
		}
	}

	FrameUBO MakeFrameUBO(const VulkanRenderView& view, const glm::mat4& viewProj, const SceneResources& r,
		const SceneFrameData& data, bool sunShadow, const SunShadowFit& sun, const glm::mat4& prevViewProj, bool reflections) {
		FrameUBO frame{};
		frame.View = view.View;
		frame.Proj = view.Projection;
		frame.ViewProj = viewProj;
		frame.InvViewProj = glm::inverse(viewProj);
		frame.CamPos = glm::vec4(view.CameraPosition, 1.0f);
		// A baked World graph already holds its final light; an HDRI file gets the sky renderer's strength and turn
		Ref<EnvironmentMap> envMap = r.Environment.IsBaked() ? nullptr : SkyboxRenderer::GetGlobalEnvironment();
		frame.EnvParams = glm::vec4(envMap ? envMap->GetIntensity() : 1.0f, envMap ? glm::radians(envMap->GetRotation()) : 0.0f,
			r.Environment.GetTexture() ? 1.0f : 0.0f, r.Environment.GetMipCount());
		frame.Counts = glm::ivec4(static_cast<int>(data.Lights.size()), view.DrawSky ? 0 : 1, sunShadow ? data.SunIndex : -1,
			view.PostProcess && (PostProcessRenderer::ForView().EnableSSR || reflections) ? 1 : 0);
		for (int i = 0; i < kSunCascades; i++) frame.SunCascades[i] = sun.ViewProj[i];
		frame.CascadeFar = sun.Far;
		frame.CascadeTexel = sun.Texel;
		frame.CascadeDepth = sun.Depth;
		// The sun's size softens its shadows: the same angle the path tracer uses
		const float sunRadius = std::tan(glm::radians(PostProcessRenderer::ForView().PathTracer.SunAngle) * 0.5f);
		frame.ShadowParams = glm::vec4(sunShadow ? static_cast<float>(sun.Count) : 0.0f, 1.0f / static_cast<float>(r.Shadow->GetWidth()), 1.0f, sunRadius);
		frame.OutlineColor = glm::vec4(1.0f, 0.55f, 0.1f, 1.0f);
		frame.Viewport = glm::vec4(static_cast<float>(view.Width), static_cast<float>(view.Height), 1.0f / view.Width, 1.0f / view.Height);
		frame.PrevViewProj = prevViewProj;
		const IrradianceSH& sh = r.Environment.GetIrradiance();
		for (int i = 0; i < 9; i++) frame.EnvSH[i] = glm::vec4(sh.Coefficients[i], 0.0f);
		const PostProcessConfig& pp = PostProcessRenderer::ForView();
		if (view.PostProcess && pp.EnableContactShadows)
			frame.ContactShadow = glm::vec4(pp.ContactShadowLength, pp.ContactShadowThickness, pp.ContactShadowStrength, pp.ContactShadowThin ? 1.0f : 0.0f);
		const VolumeMedium& volume = WorldVolume::Get();
		if (volume.Enabled && view.PostProcess) {
			frame.VolScatter = glm::vec4(volume.Scattering, volume.Anisotropy);
			frame.VolAbsorb = glm::vec4(volume.Absorption, 1.0f);
			frame.VolEmission = glm::vec4(volume.Emission, volume.Distance);
			frame.VolHeight = glm::vec4(volume.Height, volume.Falloff, 0.0f, 0.0f);
		}
		frame.VolHeight.z = static_cast<float>(data.Volumes.size());   // local volumes
		r.Clouds.Place(data.Clouds, view.CameraPosition, frame);
		frame.Flash = data.Flash; frame.FlashAt = data.FlashAt; frame.FlashFoot = data.FlashFoot;
		return frame;
	}

	void UploadFrame(SceneResources& r, FrameResources& fr, const FrameUBO& ubo, SceneFrameData& data,
		LocalShadowLayout& localShadows, LightClusters& clusters, std::vector<uint8_t>& vertices2D, DrawLists& lists, VulkanTexture2D* sceneColor) {
		PadLists(data, localShadows, clusters, vertices2D, lists);
		const VkBufferUsageFlags addressable = VulkanContext::Get().HasRayTracing()
			? VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT : VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
		fr.Frame.Ensure(sizeof(FrameUBO), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
		fr.Lights.Ensure(data.Lights.size() * sizeof(GPULight), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
		data.FirstCrowdMatrix = static_cast<uint32_t>(data.Bones.size());
		fr.Bones.Ensure((data.Bones.size() + data.CrowdInstances) * sizeof(glm::mat4), addressable);
		fr.Materials.Ensure(data.Materials.size() * sizeof(GPUMaterial), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
		fr.GraphParams.Ensure(data.GraphParams.size(), addressable);
		fr.Vertices2D.Ensure(vertices2D.size(), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
		fr.LocalShadows.Ensure(localShadows.Tiles.size() * sizeof(GPULocalShadow), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
		std::memcpy(fr.LocalShadows.Buf.Memory.Mapped, localShadows.Tiles.data(), localShadows.Tiles.size() * sizeof(GPULocalShadow));
		fr.LightClusters.Ensure(clusters.Data.size() * sizeof(uint32_t), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
		std::memcpy(fr.LightClusters.Buf.Memory.Mapped, clusters.Data.data(), clusters.Data.size() * sizeof(uint32_t));
		fr.Instances.Ensure((lists.Instances.size() + data.CrowdInstances) * sizeof(GPUInstance), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
		std::memcpy(fr.Instances.Buf.Memory.Mapped, lists.Instances.data(), lists.Instances.size() * sizeof(GPUInstance));
		fr.DrawList.Ensure(lists.Indices.size() * sizeof(uint32_t), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
		std::memcpy(fr.DrawList.Buf.Memory.Mapped, lists.Indices.data(), lists.Indices.size() * sizeof(uint32_t));
		PackVolumes(data, data.VolumeBytes);
		fr.Volumes.Ensure(data.VolumeBytes.size(), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
		std::memcpy(fr.Volumes.Buf.Memory.Mapped, data.VolumeBytes.data(), data.VolumeBytes.size());
		std::memcpy(fr.Frame.Buf.Memory.Mapped, &ubo, sizeof(ubo));
		std::memcpy(fr.Lights.Buf.Memory.Mapped, data.Lights.data(), data.Lights.size() * sizeof(GPULight));
		std::memcpy(fr.Bones.Buf.Memory.Mapped, data.Bones.data(), data.Bones.size() * sizeof(glm::mat4));
		std::memcpy(fr.Materials.Buf.Memory.Mapped, data.Materials.data(), data.Materials.size() * sizeof(GPUMaterial));
		std::memcpy(fr.GraphParams.Buf.Memory.Mapped, data.GraphParams.data(), data.GraphParams.size());
		std::memcpy(fr.Vertices2D.Buf.Memory.Mapped, vertices2D.data(), vertices2D.size());
		UploadStyle(r, fr, data.Style);
		WriteDescriptorSets(r, fr, data.Style.Lighting, sceneColor);
	}

}
