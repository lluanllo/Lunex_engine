#include "stpch.h"
#include "CloudLayer.h"

#include "Renderer/Quality.h"
#include "Renderer/Vulkan/SceneRenderer/Resources/GpuBuffer.h"
#include "Renderer/Vulkan/SceneRenderer/Resources/PipelineBuilder.h"
#include "Renderer/Vulkan/SceneRenderer/Resources/ShaderModules.h"
#include "Log/Log.h"

#include <algorithm>
#include <cmath>

namespace Lunex::VulkanScene {

	namespace {
		constexpr uint32_t kShapeSize = 128, kDetailSize = 64, kWeatherSize = 512, kShadowSize = 640, kDomeSize = 642, kDomeSlices = 4, kAmbientSize = 18, kGroup = 8, kNoiseGroup = 4;
		constexpr float kShadowReach = 16000.0f;     // side of the shadow map, meters
		constexpr float kExtinction = 0.035f;        // per meter where a cloud of density 1 is full
		constexpr int kViewSteps = 96, kDomeSteps = 32, kLightSteps = 6;
		constexpr VkPipelineStageFlags2 kCompute = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
		constexpr VkAccessFlags2 kRead = VK_ACCESS_2_SHADER_READ_BIT, kWrite = VK_ACCESS_2_SHADER_WRITE_BIT;

		// Who reads the images: the path tracer too
		VkPipelineStageFlags2 Readers() {
			return kCompute | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | (VulkanContext::Get().HasRayTracing() ? VK_PIPELINE_STAGE_2_RAY_TRACING_SHADER_BIT_KHR : 0);
		}

		// The map moves in whole texels: its shadows do not swim
		glm::vec2 ShadowCenter(const glm::vec3& camera) {
			const float texel = kShadowReach / kShadowSize;
			return glm::floor(glm::vec2(camera.x, camera.z) / texel) * texel;
		}

		// The marches have no use for the place of the shadow map (Push::Shadow): what is lost at each scattering, and the variation
		glm::vec4 MarchShadow(const CloudSettings& c) { return glm::vec4(c.Absorption * c.Absorption * 0.06f * (glm::vec3(1.0f) - c.AbsorptionColor), c.Variation); }

		VkDescriptorSet Allocate(VkDescriptorPool pool, VkDescriptorSetLayout layout) {
			VkDescriptorSet set = VK_NULL_HANDLE;
			VkDescriptorSetAllocateInfo alloc{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
			alloc.descriptorPool = pool;
			alloc.descriptorSetCount = 1;
			alloc.pSetLayouts = &layout;
			return vkAllocateDescriptorSets(VulkanContext::Get().GetDevice(), &alloc, &set) == VK_SUCCESS ? set : VK_NULL_HANDLE;
		}

		VkPipeline ComputePipeline(const char* file, VkPipelineLayout layout) {
			VkShaderModule cs = CompileModule(RasterShaderSource(file), ShaderStage::Compute, file, { "COMPUTE" });
			VkPipeline pipeline = cs ? CreateComputePipeline(cs, layout) : VK_NULL_HANDLE;
			if (cs) DestroyModule(cs);
			if (!pipeline) LNX_LOG_ERROR("Clouds: no pipeline for {0}, they are not drawn", file);
			return pipeline;
		}
	}

	// raster/lib/clouds.glsl
	struct CloudLayer::Push {
		glm::vec4 Layer, Medium, Look, Sun, SunLight, Wind;
		glm::ivec4 Info;
		glm::vec4 Shadow;
	};

	bool CloudLayer::EnsureResources() {
		if (!m_Shadow) m_Shadow = Image3D::Create(kShadowSize, kShadowSize, 1);
		if (!m_Dome) m_Dome = Image3D::Create(kDomeSize, kDomeSize, kDomeSlices);
		if (!m_Ambient) m_Ambient = Image3D::Create(kAmbientSize, kAmbientSize, 1);
		return m_Shadow && m_Dome && m_Ambient;
	}

	bool CloudLayer::EnsurePipelines(VkDescriptorSetLayout frameLayout) {
		static_assert(sizeof(Push) == 128, "the push constants every GPU has");
		if (m_NoisePipeline) return true;
		if (m_Failed) return false;
		m_Failed = true;   // until everything below exists
		VkDescriptorSetLayoutBinding b[8];
		for (uint32_t i = 0; i < 8; i++)
			b[i] = { i, i != 6 ? VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER : VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr };
		m_SetLayout = CreateSetLayout(b, 8);
		m_Layout = CreatePipelineLayout({ frameLayout, m_SetLayout }, sizeof(Push), VK_SHADER_STAGE_COMPUTE_BIT);
		const VkDescriptorSetLayoutBinding out{ 0, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr };
		m_NoiseSetLayout = CreateSetLayout(&out, 1);
		m_NoiseLayout = CreatePipelineLayout({ m_NoiseSetLayout }, sizeof(glm::ivec4), VK_SHADER_STAGE_COMPUTE_BIT);
		const char* files[kSteps] = { "volume/cloud_march.comp", "volume/cloud_resolve.comp", "volume/cloud_shadow.comp", "volume/cloud_dome.comp" };
		for (int i = 0; i < kSteps; i++) if (!(m_Pipelines[i] = ComputePipeline(files[i], m_Layout))) return false;
		if (!(m_NoisePipeline = ComputePipeline("volume/cloud_noise.comp", m_NoiseLayout))) return false;
		m_Failed = false;
		return true;
	}

	void CloudLayer::Noise(VkCommandBuffer cmd, VkDescriptorPool pool, Image3D& image, int kind, int seed) {
		const VkDescriptorSet set = Allocate(pool, m_NoiseSetLayout);
		if (!set) return;
		const VkDescriptorImageInfo info{ VK_NULL_HANDLE, image.GetView(), VK_IMAGE_LAYOUT_GENERAL };
		const VkWriteDescriptorSet write{ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 0, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &info, nullptr, nullptr };
		vkUpdateDescriptorSets(VulkanContext::Get().GetDevice(), 1, &write, 0, nullptr);
		image.Begin(cmd);
		GpuBarrier(cmd, kCompute, kRead | kWrite, kCompute, kWrite);   // (the frame before may read it)
		const glm::ivec4 push(kind, seed, 0, 0);
		vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, m_NoisePipeline);
		vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, m_NoiseLayout, 0, 1, &set, 0, nullptr);
		vkCmdPushConstants(cmd, m_NoiseLayout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(push), &push);
		const auto groups = [](uint32_t side) { return (side + kNoiseGroup - 1) / kNoiseGroup; };
		vkCmdDispatch(cmd, groups(image.GetWidth()), groups(image.GetHeight()), groups(image.GetDepth()));
		GpuBarrier(cmd, kCompute, kWrite, kCompute, kRead);
	}

	bool CloudLayer::EnsureNoise(VkCommandBuffer cmd, VkDescriptorPool pool, int seed) {
		if (!m_Weather) {
			m_Shape = Image3D::Create(kShapeSize, kShapeSize, kShapeSize);
			m_Detail = Image3D::Create(kDetailSize, kDetailSize, kDetailSize);
			m_Weather = Image3D::Create(kWeatherSize, kWeatherSize, 1);
			if (!m_Shape || !m_Detail || !m_Weather) {
				m_Weather.reset();
				m_Failed = true;
				LNX_LOG_ERROR("Clouds: no memory for their noise, they are not drawn");
				return false;
			}
			Noise(cmd, pool, *m_Shape, 0, 0);
			Noise(cmd, pool, *m_Detail, 1, 0);
		}
		else if (m_Seed == seed) return true;
		m_Seed = seed;
		Noise(cmd, pool, *m_Weather, 2, seed);
		return true;
	}

	void CloudLayer::EnsureMap(const CloudSettings& c) {
		const uint64_t version = c.Map ? c.Map->Version : 0;
		if (m_Painted && version == m_PaintedVersion) return;
		// (without a map any image serves: nobody reads it)
		const CloudMap none;
		const CloudMap& map = c.Map ? *c.Map : none;
		std::vector<uint8_t> pixels(map.Pixels.size() * 4, 255);
		for (size_t i = 0; i < map.Pixels.size(); i++) { pixels[i * 4] = map.Pixels[i].r; pixels[i * 4 + 1] = map.Pixels[i].g; }
		if (!m_Painted) m_Painted = std::make_unique<VulkanTexture2D>(RHI::TextureDesc(CloudMap::kSize, CloudMap::kSize), pixels.data(), pixels.size());
		else m_Painted->SetData(pixels.data(), pixels.size(), RHI::TextureRegion{});
		m_PaintedVersion = version;
	}

	CloudLayer::Push CloudLayer::MakePush(const CloudSettings& c, const glm::vec3& camera) {
		Push p{};
		p.Layer = glm::vec4(c.Base, c.Thickness, c.Coverage, c.Type);
		p.Medium = glm::vec4(c.Density * kExtinction, 1.0f / c.ShapeSize, 1.0f / c.WeatherSize, c.Detail);
		p.Look = glm::vec4(c.Color, c.Cirrus);
		p.Sun = glm::vec4(c.ToSun, c.Haze);
		p.SunLight = glm::vec4(c.SunColor, c.Ground);
		p.Wind = glm::vec4(c.Wind, 0.0f, 0.0f);
		p.Shadow = glm::vec4(ShadowCenter(camera), kShadowReach, 0.0f);
		return p;
	}

	VkDescriptorSet CloudLayer::MakeSet(const CloudInput& in, const Image3D* traced, const Image3D* history, const Image3D& out) const {
		auto& ctx = VulkanContext::Get();
		const VkDescriptorSet set = Allocate(in.Pool, m_SetLayout);
		if (!set) return VK_NULL_HANDLE;
		const VkSampler repeat = ctx.GetSampler(VK_FILTER_LINEAR, VK_SAMPLER_MIPMAP_MODE_NEAREST, VK_SAMPLER_ADDRESS_MODE_REPEAT);
		const VkSampler clamp = ctx.GetSampler(VK_FILTER_LINEAR, VK_SAMPLER_MIPMAP_MODE_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
		const VkSampler nearest = ctx.GetSampler(VK_FILTER_NEAREST, VK_SAMPLER_MIPMAP_MODE_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
		// (a step that does not read the traced rays or the history gets any image of the kind)
		const VkDescriptorImageInfo images[8] = {
			{ repeat, m_Shape->GetView(), VK_IMAGE_LAYOUT_GENERAL },
			{ repeat, m_Detail->GetView(), VK_IMAGE_LAYOUT_GENERAL },
			{ repeat, m_Weather->GetView(), VK_IMAGE_LAYOUT_GENERAL },
			{ nearest, in.Depth->GetView(), VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL },
			{ clamp, (traced ? traced : m_Shape.get())->GetView(), VK_IMAGE_LAYOUT_GENERAL },
			{ clamp, (history ? history : m_Shape.get())->GetView(), VK_IMAGE_LAYOUT_GENERAL },
			{ VK_NULL_HANDLE, out.GetView(), VK_IMAGE_LAYOUT_GENERAL },
			{ clamp, m_Painted->GetView(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL },
		};
		VkWriteDescriptorSet writes[8];
		for (uint32_t i = 0; i < 8; i++)
			writes[i] = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, i, 0, 1,
				i != 6 ? VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER : VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &images[i], nullptr, nullptr };
		vkUpdateDescriptorSets(ctx.GetDevice(), 8, writes, 0, nullptr);
		return set;
	}

	void CloudLayer::Run(VkCommandBuffer cmd, Step step, const CloudInput& in, VkDescriptorSet set, const Push& push, uint32_t width, uint32_t height) const {
		const VkDescriptorSet sets[2] = { in.FrameSet, set };
		vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, m_Pipelines[step]);
		vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, m_Layout, 0, 2, sets, 0, nullptr);
		vkCmdPushConstants(cmd, m_Layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(push), &push);
		vkCmdDispatch(cmd, (width + kGroup - 1) / kGroup, (height + kGroup - 1) / kGroup, 1);
		GpuBarrier(cmd, kCompute, kWrite, Readers(), kRead | kWrite);
	}

	void CloudLayer::Place(const CloudSettings& c, const glm::vec3& camera, FrameUBO& frame) const {
		frame.CloudInfo.z = c.Enabled && m_DomeFilled ? 1.0f : 0.0f;
		if (c.Enabled && c.Map) frame.CloudPainted = glm::vec4(c.MapCenter, 1.0f / c.MapSize, 1.0f);
		if (!c.Enabled || c.SunLight < 0 || c.ToSun.y <= 0.02f || c.Shadow <= 0.0f || m_Failed || !m_Shadow) return;
		frame.CloudMap = glm::vec4(ShadowCenter(camera), 1.0f / kShadowReach, c.Base);
		// (a sun on the horizon: its light goes under the clouds)
		frame.CloudSun = glm::vec4(c.ToSun, c.Shadow * glm::smoothstep(0.02f, 0.12f, c.ToSun.y));
		frame.CloudInfo = glm::vec4(static_cast<float>(c.SunLight), c.Base + c.Thickness, frame.CloudInfo.z, 0.0f);
	}

	void CloudLayer::UpdateShadow(VkCommandBuffer cmd, VkDescriptorSetLayout frameLayout, const CloudSettings& c, const glm::vec3& camera, const CloudInput& in) {
		for (Image3D* image : { m_Shadow.get(), m_Dome.get(), m_Ambient.get() }) image->Begin(cmd);   // (in every frame's descriptors, clouds or not)
		if (!c.Enabled || !EnsurePipelines(frameLayout) || !EnsureNoise(cmd, in.Pool, c.Seed)) return;
		EnsureMap(c);   // (first of the steps of a frame)
		m_Painted->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		const VkDescriptorSet set = MakeSet(in, nullptr, nullptr, *m_Shadow);
		if (!set) return;
		GpuBarrier(cmd, Readers(), kRead | kWrite, kCompute, kWrite);
		Run(cmd, Shadow, in, set, MakePush(c, camera), kShadowSize, kShadowSize);
	}

	void CloudLayer::UpdateDome(VkCommandBuffer cmd, VkDescriptorSetLayout frameLayout, const CloudSettings& c, const glm::vec3& camera, const CloudInput& in) {
		if (!c.Enabled || !EnsurePipelines(frameLayout) || !EnsureNoise(cmd, in.Pool, c.Seed)) { m_DomeFilled = false; return; }
		const VkDescriptorSet dome = MakeSet(in, nullptr, m_Dome.get(), *m_Dome), ambient = MakeSet(in, nullptr, m_Dome.get(), *m_Ambient);
		if (!dome || !ambient) return;
		Push push = MakePush(c, camera);
		push.Shadow = MarchShadow(c);
		const bool all = !m_DomeFilled;
		const auto step = [&](int kind, int slice, VkDescriptorSet set, uint32_t size) {
			push.Info = glm::ivec4(static_cast<int>(m_DomeFrame % 3072), all ? 4 : 0, std::clamp(Quality::Scaled(kDomeSteps, Quality::Get().VolumeSteps), 16, 96), kind == 0 ? kLightSteps : slice | kind << 8);
			Run(cmd, Dome, in, set, push, size, size);
		};
		GpuBarrier(cmd, Readers(), kRead | kWrite, kCompute, kRead | kWrite);
		// A frame for the rays, the next one for what comes out of them: clouds are slow
		const bool rays = all || !m_DomeRays;
		m_DomeRays = rays;
		if (rays) step(0, 0, dome, all ? kDomeSize : (kDomeSize + 3) / 4);
		if (rays && !all) return;
		// (a slice a frame: they follow each other)
		for (int slice = 1; slice < static_cast<int>(kDomeSlices); slice++)
			if (all || static_cast<int>(m_DomeFrame % (kDomeSlices - 1)) == slice - 1) step(1, slice, dome, all ? kDomeSize : (kDomeSize + 1) / 2);
		step(2, 0, ambient, kAmbientSize);
		m_DomeFrame++;
		m_DomeFilled = true;
	}

	bool CloudLayer::Update(VkCommandBuffer cmd, VkDescriptorSetLayout frameLayout, CloudView& view, const CloudSettings& c, uint32_t width, uint32_t height, const CloudInput& in) {
		if (!EnsurePipelines(frameLayout) || !EnsureNoise(cmd, in.Pool, c.Seed)) return false;
		const uint32_t w = std::max((width + 3) / 4, 1u), h = std::max((height + 3) / 4, 1u);
		if (!view.Traced || view.Traced->GetWidth() != w || view.Traced->GetHeight() != h) {
			view = {};
			view.Traced = Image3D::Create(w, h, 2);
			for (auto& image : view.History) image = Image3D::Create(w * 2, h * 2, 2);
			if (!view.Traced || !view.History[0] || !view.History[1]) { view = {}; LNX_LOG_ERROR("Clouds: no images"); return false; }
		}
		std::swap(view.History[0], view.History[1]);   // [1] last frame's now, [0] is written
		const VkDescriptorSet march = MakeSet(in, nullptr, nullptr, *view.Traced);
		const VkDescriptorSet resolve = MakeSet(in, view.Traced.get(), view.History[1].get(), *view.History[0]);
		if (!march || !resolve) { view.Valid = false; return false; }
		for (Image3D* image : { view.Traced.get(), view.History[0].get(), view.History[1].get() }) image->Begin(cmd);
		GpuBarrier(cmd, kCompute | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, kRead | kWrite, kCompute, kRead | kWrite);

		Push push = MakePush(c, glm::vec3(0.0f));
		const glm::vec2 moved = c.Wind - view.Wind;
		push.Wind.z = moved.x; push.Wind.w = moved.y;
		// (a jump of the wind is another sky)
		const bool history = in.KeepHistory && view.Valid && glm::length(moved) < 500.0f;
		push.Shadow = MarchShadow(c);
		view.FlashFrames = c.Flash == view.Flash ? std::min(view.FlashFrames + 1, 255) : 0;
		view.Flash = c.Flash;
		push.Info = glm::ivec4(static_cast<int>(view.Frame++ & 1023), (VulkanContext::Get().HasDepthClipControl() ? 1 : 0) | (history ? 2 : 0) | view.FlashFrames << 8,
			std::clamp(Quality::Scaled(kViewSteps, Quality::Get().VolumeSteps), 16, 160), kLightSteps);
		Run(cmd, March, in, march, push, w, h);
		Run(cmd, Resolve, in, resolve, push, w * 2, h * 2);
		view.Valid = true;
		view.Wind = c.Wind;
		return true;
	}

}
