#include "stpch.h"
#include "TraceStages.h"

#include "Renderer/PostProcess/PostProcessRenderer.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace Lunex::PathTrace::Stages {

	namespace {
		// The buffer of shared/local_volumes.glsl: header (16 bytes), majorants (8 uints), then the volumes and particles
		constexpr VkDeviceSize kVolumeMajorantOffset = 16, kVolumeListOffset = 48;

		// Flags of GPUFrame::Quality.z (with kFlagTintedShadows and kFlagNoEmissiveLight)
		int QualityFlags(const PathTracerConfig& cfg, const PathTraceInput& in, const FramePlan& p, bool useTree) {
			return (cfg.TintedShadows ? kFlagTintedShadows : 0) | (in.EmissiveLighting ? 0 : kFlagNoEmissiveLight) |
				(cfg.FilterTemporal ? 256 : 0) | (cfg.FilterReproject ? 512 : 0) | (cfg.FilterReject ? 1024 : 0) | (cfg.FilterSpatial ? 2048 : 0) | (cfg.FilterVariance ? 4096 : 0) |
				(cfg.FilterTaa ? 8192 : 0) | (cfg.AntiLag ? 16384 : 0) | (cfg.StrictHistory ? 32768 : 0) | (p.UseCache ? 65536 : 0) | (cfg.CacheSkipShading ? 131072 : 0) |
				(p.Caustics ? 262144 : 0) | (p.Through ? 524288 : 0) | (p.Direct ? 1048576 : 0) | (p.Reuse ? 2097152 : 0) | (useTree ? 4194304 : 0) |
				(cfg.DenoiseGuides < 2 ? kFlagGuideNoNormal : 0) | (cfg.DenoiseGuides < 1 ? kFlagGuideNoAlbedo : 0);
		}
	}

	GPUFrame MakeFrameData(FrameContext& fc, const SceneInstances& scene, const FramePlan& p) {
		const PathTraceInput& in = fc.In;
		const PathTracerConfig& cfg = fc.Cfg;
		const TracerState& r = fc.State;
		TraceView& v = fc.View;
		const uint32_t W = p.W, H = p.H;
		const float exposure = std::clamp(PostProcessRenderer::ForView().Exposure, 1e-6f, 1e6f);
		const glm::mat4 viewProj = in.Projection * in.ViewMatrix;

		GPUFrame f{};
		f.View = in.ViewMatrix;
		f.Proj = in.Projection;
		f.ViewProj = viewProj;
		f.InvViewProj = glm::inverse(viewProj);
		f.PrevViewProj = v.HistoryValid || v.TaaValid ? v.PrevViewProj : viewProj;
		const bool ortho = in.Projection[3][3] > 0.5f;
		const glm::mat4 camera = glm::inverse(in.ViewMatrix);
		f.CamPos = glm::vec4(in.CameraPosition, ortho ? 1.0f : 0.0f);
		f.CamRight = glm::vec4(glm::normalize(glm::vec3(camera[0])), in.LensRadius);
		f.CamUp = glm::vec4(glm::normalize(glm::vec3(camera[1])), std::max(in.FocusDistance, 0.01f));
		f.CamForward = glm::vec4(-glm::normalize(glm::vec3(camera[2])), static_cast<float>(in.Blades));
		f.PrevCamPos = glm::vec4(v.HistoryValid ? v.PrevCamPos : in.CameraPosition, 0.0f);
		const bool env = in.Environment != nullptr;
		const EnvironmentSampling& sky = r.Environment;
		f.Env = glm::vec4(in.EnvIntensity, in.EnvRotation, env ? 1.0f : 0.0f, in.EnvMips);
		f.EnvDist = glm::vec4(static_cast<float>(sky.GetWidth()), static_cast<float>(sky.GetHeight()), env && in.EnvIntensity > 0.0f ? sky.GetIntegral() : 0.0f, env ? 1.0f : 0.6f);   // a black sky gets no rays
		if (!p.Done) v.FrameIndex++;
		const int parity = static_cast<int>(v.FrameIndex & 1);
		f.Counts = glm::ivec4(static_cast<int>(in.PunctualCount), static_cast<int>(scene.EmissiveCount), static_cast<int>(in.LightCount), parity);
		f.Quality = glm::ivec4(std::clamp(p.Accumulate ? cfg.MaxBounces : std::min(cfg.MaxBounces, cfg.RealtimeBounces), 1, 32), static_cast<int>(p.Spp), QualityFlags(cfg, in, p, scene.UseTree), cfg.DebugView);
		// The limit is of the picture: the same scene ten times brighter with a tenth of the exposure is the same picture.
		// It grows with the samples of a still image: what it takes away tends to nothing
		const float unit = 1.0f / exposure;
		const float clampIndirect = cfg.ClampIndirect * unit * (p.Accumulate ? std::max(std::sqrt(static_cast<float>(v.Accumulated) / 64.0f), 1.0f) : 1.0f);
		f.Params = glm::vec4(clampIndirect, std::cos(glm::radians(std::max(cfg.SunAngle, 0.0f) * 0.5f)), std::max(cfg.LightRadius, 0.0f), in.EmissiveIntensity);
		f.Size = glm::vec4(static_cast<float>(W), static_cast<float>(H), 1.0f / W, 1.0f / H);
		f.Out = glm::vec4(static_cast<float>(in.Width), static_cast<float>(in.Height), 1.0f / in.Width, 1.0f / in.Height);
		// (ray reconstruction learns more of the pixel from a longer sequence)
		const uint32_t phase = static_cast<uint32_t>(v.FrameIndex % (p.Reconstruct ? 64 : 16)) + 1;
		const bool jitter = cfg.Denoise && !p.Debug;
		f.Jitter = glm::vec4(jitter ? Halton(phase, 2) - 0.5f : 0.0f, jitter ? Halton(phase, 3) - 0.5f : 0.0f, in.Seconds, p.TracedScale);
		f.Background = glm::vec4(glm::vec3(in.Background), in.DrawSky ? 1.0f : 0.0f);
		if (in.Medium.Enabled) {
			const VolumeMedium& m = in.Medium;
			f.VolScatter = glm::vec4(m.Scattering, m.Anisotropy);
			f.VolAbsorb = glm::vec4(m.Absorption, 1.0f);
			f.VolEmission = glm::vec4(m.Emission, m.Distance);
			f.VolHeight = glm::vec4(m.Height, m.Falloff, 0.0f, 0.0f);
		}
		f.VolHeight.z = in.Volumes && in.VolumeAtlas ? static_cast<float>(in.VolumeCount) : 0.0f;   // local volumes
		f.VolHeight.w = static_cast<float>(scene.Decals);
		if (in.CloudShadow && in.CloudDome) { f.CloudMap = in.CloudMap; f.CloudSun = in.CloudSun; f.CloudInfo = in.CloudInfo; }
		if (in.SmokeShadow) { f.SmokeMap = in.SmokeMap; f.SmokeInfo = in.SmokeInfo; }
		f.SmokeInfo.w = static_cast<float>(in.GasCount);
		const uint32_t sampleIndex = p.Accumulate ? v.Accumulated : static_cast<uint32_t>(v.FrameIndex * p.Spp);
		f.Accum = glm::ivec4(static_cast<int>(sampleIndex & 0xFFFF), static_cast<int>(v.Accumulated), p.Accumulate ? 1 : 0, p.LensTrace ? 1 : 0);
		f.Adapt = glm::vec4(v.AdaptScale, p.Adaptive ? static_cast<float>(p.MostMore) : 0.0f, static_cast<float>((v.FrameIndex * 3) % 65520), v.HistoryValid ? 1.0f : 0.0f);
		f.Adapt2 = glm::vec4(static_cast<float>(p.Extra), 1.0f / exposure, p.Seconds ? 1.0f : 0.0f, static_cast<float>(p.Ways));
		f.Adapt3 = glm::vec4(static_cast<float>(p.Jobs), p.One ? static_cast<float>(kOneThreads) : 0.0f, static_cast<float>(p.WaveHits), p.WaveHits > 0 ? static_cast<float>(p.Waves) : 0.0f);
		const float pixel = 2.0f / (std::abs(in.Projection[1][1]) * static_cast<float>(in.Height));   // texture detail of the final image
		f.PixelCone = ortho ? glm::vec4(pixel, 0.0f, 0.0f, 0.0f) : glm::vec4(0.0f, pixel, 0.0f, 0.0f);
		{
			auto direction = [&](float x, float y) {
				const glm::vec4 a = f.InvViewProj * glm::vec4(x * f.Size.z * 2.0f - 1.0f, y * f.Size.w * 2.0f - 1.0f, 1.0f, 1.0f);
				return glm::vec3(a) / a.w - in.CameraPosition;
			};
			// Same depth for every pixel (the far plane): linear in x and y
			f.Ray0 = glm::vec4(direction(0.0f, 0.0f), 0.0f);
			f.RayDX = glm::vec4((direction(static_cast<float>(W), 0.0f) - glm::vec3(f.Ray0)) / static_cast<float>(W), 0.0f);
			f.RayDY = glm::vec4((direction(0.0f, static_cast<float>(H)) - glm::vec3(f.Ray0)) / static_cast<float>(H), 0.0f);
			const bool known = v.HistoryValid || v.TaaValid;
			f.PrevRay0 = known ? v.PrevRay[0] : f.Ray0;
			f.PrevRayDX = known ? v.PrevRay[1] : f.RayDX;
			f.PrevRayDY = known ? v.PrevRay[2] : f.RayDY;
			f.Filter = glm::vec4(cfg.AntiLagThreshold, cfg.AntiLagThreshold, cfg.OneShadowRay ? 1.0f : 0.0f, cfg.FilterDetail);
			f.Cache = glm::vec4(std::max(f.PixelCone.y, 1e-5f) * std::max(cfg.CacheVoxelPixels, 1.0f), 0.02f, static_cast<float>(cfg.CacheMinSamples), static_cast<float>(cfg.CacheHistory));
		}
		f.Caustic2.z = static_cast<float>(scene.Tree.Cut);
		f.Caustic2.y = p.Reuse && v.ReservoirsValid && v.HistoryValid ? 1.0f : 0.0f;
		if (!p.Done) v.ReservoirsValid = p.Reuse;
		return f;
	}

	void UploadFrame(FrameContext& fc, const SceneInstances& scene, const GPUFrame& f, CausticPlan& caustics) {
		const PathTraceInput& in = fc.In;
		FrameSlot& slot = fc.Slot;
		const VkCommandBuffer cmd = fc.Cmd;
		std::vector<GPUCausticPair>& pairs = caustics.Pairs;
		if (pairs.empty()) pairs.emplace_back();
		EnsureHost(slot.Pairs, pairs.size() * sizeof(GPUCausticPair), VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
		std::memcpy(slot.Pairs.Memory.Mapped, pairs.data(), pairs.size() * sizeof(GPUCausticPair));
		fc.State.Caustics.Reserve(caustics.Photons);
		if (!slot.Seen.Handle || slot.Seen.Size < scene.Instances.size() * 8) {
			Drop(slot.Seen);
			Drop(slot.SeenRead);
			const VkDeviceSize size = std::max<VkDeviceSize>(scene.Instances.size() * 12, 4096);
			slot.Seen = MakeBuffer(size, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
			slot.SeenRead = MakeBuffer(size, VK_BUFFER_USAGE_TRANSFER_DST_BIT, kHost);
		}
		const std::vector<GPUInstance>& instances = scene.Instances;
		const std::vector<GPUEmissive>& emissive = scene.Emissive.Lights;
		const std::vector<GPULightNode>& lightTree = scene.Tree.Nodes;
		EnsureHost(slot.Frame, sizeof(GPUFrame), VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
		EnsureHost(slot.Instances, instances.size() * sizeof(GPUInstance), VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
		EnsureHost(slot.Emissive, emissive.size() * sizeof(GPUEmissive), VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
		EnsureHost(slot.LightTree, lightTree.size() * sizeof(GPULightNode), VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
		std::memcpy(slot.LightTree.Memory.Mapped, lightTree.data(), lightTree.size() * sizeof(GPULightNode));
		std::memcpy(slot.Frame.Memory.Mapped, &f, sizeof(f));
		std::memcpy(slot.Instances.Memory.Mapped, instances.data(), instances.size() * sizeof(GPUInstance));
		std::memcpy(slot.Emissive.Memory.Mapped, emissive.data(), emissive.size() * sizeof(GPUEmissive));
		auto copy = [&](VkBuffer from, Buf& to, VkDeviceSize size) {
			if (!from || size == 0) return;
			EnsureGpu(to, size);
			VkBufferCopy c{ 0, 0, size };
			vkCmdCopyBuffer(cmd, from, to.Handle, 1, &c);
		};
		copy(slot.Frame.Handle, slot.GpuFrame, sizeof(GPUFrame));
		copy(slot.Instances.Handle, slot.GpuInstances, instances.size() * sizeof(GPUInstance));
		copy(slot.Emissive.Handle, slot.GpuEmissive, emissive.size() * sizeof(GPUEmissive));
		copy(slot.LightTree.Handle, slot.GpuLightTree, lightTree.size() * sizeof(GPULightNode));
		copy(slot.Pairs.Handle, slot.GpuPairs, pairs.size() * sizeof(GPUCausticPair));
		copy(in.Lights, slot.GpuLights, in.LightsSize);
		// (they stay while no light moves)
		if (const LightLists& lists = fc.State.Lights; slot.LightListsVersion != lists.GetVersion()) {
			const VkDeviceSize size = lists.GetData().size() * sizeof(uint32_t);
			EnsureHost(slot.LightLists, size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
			std::memcpy(slot.LightLists.Memory.Mapped, lists.GetData().data(), size);
			copy(slot.LightLists.Handle, slot.GpuLightLists, size);
			slot.LightListsVersion = lists.GetVersion();
		}
		copy(in.Materials, slot.GpuMaterials, in.MaterialsSize);
		copy(in.GraphParams, slot.GpuParams, in.GraphParamsSize);
		// Local volumes: their list, then the majorants of this frame's bake into its header
		if (in.Volumes && in.VolumesSize >= kVolumeListOffset) {
			EnsureGpu(slot.GpuVolumes, in.VolumesSize);
			const VkBufferCopy pieces[2] = { { 0, 0, kVolumeMajorantOffset }, { kVolumeListOffset, kVolumeListOffset, in.VolumesSize - kVolumeListOffset } };
			vkCmdCopyBuffer(cmd, in.Volumes, slot.GpuVolumes.Handle, 2, pieces);
			if (in.VolumeMajorants) {
				const VkBufferCopy majorants{ 0, kVolumeMajorantOffset, kVolumeListOffset - kVolumeMajorantOffset };
				vkCmdCopyBuffer(cmd, in.VolumeMajorants, slot.GpuVolumes.Handle, 1, &majorants);
			}
		}
		if (in.GasCount > 0) {
			EnsureHost(slot.Gas, in.GasData.size(), VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
			std::memcpy(slot.Gas.Memory.Mapped, in.GasData.data(), in.GasData.size());
			copy(slot.Gas.Handle, slot.GpuGas, in.GasData.size());
		}
		MemoryBarrier(cmd, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
			VK_PIPELINE_STAGE_2_RAY_TRACING_SHADER_BIT_KHR | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT);
	}

	void WriteDescriptors(FrameContext& fc, const MicromapBake& baking) {
		TracerState& r = fc.State;
		FrameSlot& slot = fc.Slot;
		TraceView& v = fc.View;
		auto& ctx = VulkanContext::Get();
		VkWriteDescriptorSetAccelerationStructureKHR as{ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET_ACCELERATION_STRUCTURE_KHR };
		as.accelerationStructureCount = 1;
		as.pAccelerationStructures = &slot.Top.Handle;
		if (!slot.Counters.Handle) {
			slot.Counters = MakeBuffer(kCounters * 4, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
			slot.CountersRead = MakeBuffer(kCounters * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT, kHost);
		}
		// Unused bindings point at the photons (never read then)
		const VkBuffer photons = r.Caustics.GetPhotons().Handle;
		const VkBuffer probePoints = fc.ProbePoints ? fc.ProbePoints : photons, probeRays = fc.ProbeRays ? fc.ProbeRays : photons;
		VkDescriptorBufferInfo bufs[28] = {
			{ slot.GpuFrame.Handle, 0, VK_WHOLE_SIZE }, { slot.GpuLights.Handle, 0, VK_WHOLE_SIZE }, { slot.GpuInstances.Handle, 0, VK_WHOLE_SIZE },
			{ slot.GpuMaterials.Handle, 0, VK_WHOLE_SIZE }, { slot.GpuEmissive.Handle, 0, VK_WHOLE_SIZE }, { r.Environment.GetBuffer().Handle, 0, VK_WHOLE_SIZE }, { slot.Counters.Handle, 0, VK_WHOLE_SIZE },
			{ r.Cache.GetKeys().Handle, 0, VK_WHOLE_SIZE }, { r.Cache.GetAccumulated().Handle, 0, VK_WHOLE_SIZE }, { r.Cache.GetData().Handle, 0, VK_WHOLE_SIZE },
			{ r.Caustics.GetHeads().Handle, 0, VK_WHOLE_SIZE }, { photons, 0, VK_WHOLE_SIZE }, { slot.GpuPairs.Handle, 0, VK_WHOLE_SIZE }, { slot.Seen.Handle, 0, VK_WHOLE_SIZE },
			{ v.Reservoirs.Handle ? v.Reservoirs.Handle : photons, 0, VK_WHOLE_SIZE },
			{ r.Paths.GetRecords().Handle, 0, VK_WHOLE_SIZE }, { r.Paths.GetQueue().Handle, 0, VK_WHOLE_SIZE }, { r.Paths.GetVisible().Handle, 0, VK_WHOLE_SIZE }, { slot.GpuLightTree.Handle, 0, VK_WHOLE_SIZE },
			{ baking.Data.Handle ? baking.Data.Handle : photons, 0, VK_WHOLE_SIZE }, { baking.Params.Handle ? baking.Params.Handle : photons, 0, VK_WHOLE_SIZE },
			{ probePoints, 0, VK_WHOLE_SIZE }, { probeRays, 0, VK_WHOLE_SIZE }, { slot.GpuVolumes.Handle, 0, VK_WHOLE_SIZE }, { slot.GpuLightLists.Handle, 0, VK_WHOLE_SIZE },
			{ fc.ReflectRays ? fc.ReflectRays : photons, 0, VK_WHOLE_SIZE }, { fc.ReflectHits ? fc.ReflectHits : photons, 0, VK_WHOLE_SIZE }, { slot.GpuGas.Handle, 0, VK_WHOLE_SIZE } };
		const uint32_t bindings[28] = { 1, 2, 3, 4, 5, 7, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 23, 24, 21, 22, 25, 26, 27, 29, 32, 33, 35 };
		// Buffers of passes this tracer never ran (probes of a raster view: no split paths, cache or photons yet)
		for (VkDescriptorBufferInfo& b : bufs) if (!b.buffer) b.buffer = slot.GpuFrame.Handle;
		VulkanTexture2D* envTex = fc.In.Environment ? fc.In.Environment : r.Textures.GetBlack();
		VkDescriptorImageInfo envInfo{ ctx.GetSampler(VK_FILTER_LINEAR, VK_SAMPLER_MIPMAP_MODE_LINEAR, VK_SAMPLER_ADDRESS_MODE_REPEAT), envTex->GetView(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
		VkDescriptorImageInfo storage[kImageSlots], sampled[kImageSlots];
		const VkSampler linear = ctx.GetSampler(VK_FILTER_LINEAR, VK_SAMPLER_MIPMAP_MODE_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
		for (uint32_t i = 0; i < kImageSlots; i++) {
			VulkanTexture2D* t = v.Images[std::min<uint32_t>(i, ImageCount - 1)].get();
			storage[i] = { VK_NULL_HANDLE, t->GetView(), VK_IMAGE_LAYOUT_GENERAL };
			sampled[i] = { linear, t->GetView(), VK_IMAGE_LAYOUT_GENERAL };
		}
		// Local volumes: the atlas (the shaders only read it when the frame says there are volumes)
		const VkDescriptorImageInfo volumeInfo{ fc.In.VolumeSampler ? fc.In.VolumeSampler : linear, fc.In.VolumeAtlas, VK_IMAGE_LAYOUT_GENERAL };
		const VkDescriptorImageInfo clouds[2] = { { linear, fc.In.CloudDome, VK_IMAGE_LAYOUT_GENERAL }, { linear, fc.In.CloudShadow, VK_IMAGE_LAYOUT_GENERAL } };
		VkWriteDescriptorSet writes[40];
		uint32_t n = 0;
		writes[n++] = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, &as, slot.Set, 0, 0, 1, VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, nullptr, nullptr, nullptr };
		for (int i = 0; i < 28; i++) writes[n++] = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, slot.Set, bindings[i], 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr, &bufs[i], nullptr };
		writes[n++] = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, slot.Set, 6, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &envInfo, nullptr, nullptr };
		writes[n++] = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, slot.Set, 8, 0, kImageSlots, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, storage, nullptr, nullptr };
		writes[n++] = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, slot.Set, 9, 0, kImageSlots, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, sampled, nullptr, nullptr };
		if (fc.In.VolumeAtlas) writes[n++] = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, slot.Set, 28, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &volumeInfo, nullptr, nullptr };
		if (fc.In.CloudShadow && fc.In.CloudDome)
			for (uint32_t i = 0; i < 2; i++) writes[n++] = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, slot.Set, 30 + i, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &clouds[i], nullptr, nullptr };
		const VkDescriptorImageInfo smoke{ linear, fc.In.SmokeShadow, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
		if (fc.In.SmokeShadow) writes[n++] = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, slot.Set, 34, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &smoke, nullptr, nullptr };
		// (places without a domain hold any other volume: they are not read)
		VkDescriptorImageInfo gas[kGasImages];
		for (uint32_t i = 0; i < kGasImages; i++) gas[i] = { linear, i < fc.In.GasImages.size() ? fc.In.GasImages[i] : fc.In.VolumeAtlas, VK_IMAGE_LAYOUT_GENERAL };
		if (fc.In.VolumeAtlas) writes[n++] = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, slot.Set, 36, 0, kGasImages, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, gas, nullptr, nullptr };
		vkUpdateDescriptorSets(ctx.GetDevice(), n, writes, 0, nullptr);
		for (auto& image : v.Images) image->Transition(fc.Cmd, VK_IMAGE_LAYOUT_GENERAL);
	}

}
