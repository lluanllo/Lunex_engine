#include "stpch.h"
#include "GasSimulation.h"

#include "Core/JobSystem/JobSystem.h"
#include "Log/Log.h"
#include "Renderer/Style/StyleSource.h"
#include "Renderer/Vulkan/SceneRenderer/Passes/PassContext.h"
#include "Renderer/Vulkan/SceneRenderer/Volumes/SmokeShadowMap.h"
#include "Renderer/Vulkan/SceneRenderer/Resources/PipelineBuilder.h"
#include "Renderer/Vulkan/SceneRenderer/Resources/ShaderModules.h"

#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace Lunex::VulkanScene {

	namespace {
		// raster/gas/gas_common.glsl: the domain, its bricks, five images to read, two to write, the solid voxels, the depth,
		// the particles of a source and what they leave
		constexpr uint32_t kBindings = 13, kFirstRead = 2, kFirstWrite = 7, kSolidBits = 9, kDepth = 10, kParticles = 11, kSplats = 12;
		constexpr uint32_t kSetsPerFrame = 4096, kSetsPerStep = 63, kSetsPerSource = 3, kSetsPerLight = 6;
		constexpr VkDeviceSize kBrickHeader = 4 * sizeof(uint32_t) + 2 * sizeof(glm::vec4);
		constexpr uint64_t kForgetAfter = 300;   // frames without being gathered
		constexpr float kShortest = 1.0f / 90.0f, kLongest = 1.0f / 40.0f;   // seconds of a step
		constexpr float kUnseen = 1.0f / 33.0f;  // of one that is out of the view: about half as many
		// What looks small burns as well with half the steps. They take turns, so that they do not all fall in the same frame
		constexpr float kSmall = 0.3f, kSmallPace = 1.0f / 50.0f;
		constexpr uint64_t kRelight = 8;         // frames without a step until its light is worked out again
		constexpr float kJump = 60.0f;           // m/s: what goes faster was put somewhere else
		constexpr int kSmooth = 2, kSmoothCoarsest = 10;

		constexpr VkPipelineStageFlags2 kCompute = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, kTransfer = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
		constexpr VkPipelineStageFlags2 kIndirect = VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT, kFragment = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
		constexpr VkAccessFlags2 kShader = VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT;
		constexpr VkShaderStageFlags kStages = VK_SHADER_STAGE_COMPUTE_BIT | VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;

		struct GasPush { glm::ivec4 P, Q; };

		float NoiseSeed(const GasDomain& domain) { return static_cast<float>(domain.Id % 64) * 7.31f; }

		// Work groups of `side` over `size`
		glm::ivec3 Groups(const glm::ivec3& size, int side = 4) { return (size + side - 1) / side; }

		// The path tracer reads the gas of the last frame
		VkPipelineStageFlags2 Tracing() { return VulkanContext::Get().HasRayTracing() ? VK_PIPELINE_STAGE_2_RAY_TRACING_SHADER_BIT_KHR : 0; }

		void Between(VkCommandBuffer cmd) { GpuBarrier(cmd, kCompute, kShader, kCompute | kIndirect, kShader | VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT); }
	}

	// ============================================================================
	// RESOURCES
	// ============================================================================

	bool GasSimulation::EnsurePipelines(VkDescriptorSetLayout frameLayout) {
		if (m_Draw) return true;
		if (m_Failed) return false;
		m_Failed = true;   // until everything below exists
		VkDescriptorSetLayoutBinding b[kBindings];
		for (uint32_t i = 0; i < kBindings; i++) {
			const VkDescriptorType type = i < kFirstRead || i == kSolidBits || i >= kParticles ? VK_DESCRIPTOR_TYPE_STORAGE_BUFFER :
				i == kFirstWrite || i == kFirstWrite + 1 ? VK_DESCRIPTOR_TYPE_STORAGE_IMAGE : VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
			b[i] = { i, type, 1, kStages, nullptr };
		}
		m_SetLayout = CreateSetLayout(b, kBindings);
		m_Layout = CreatePipelineLayout({ frameLayout, m_SetLayout }, sizeof(GasPush), kStages);
		const VkDescriptorPoolSize sizes[] = { { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 5 * kSetsPerFrame },
			{ VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 6 * kSetsPerFrame }, { VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 2 * kSetsPerFrame } };
		VkDescriptorPoolCreateInfo pool{ VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };
		pool.maxSets = kSetsPerFrame;
		pool.poolSizeCount = 3;
		pool.pPoolSizes = sizes;
		for (VkDescriptorPool& p : m_Pools)
			if (vkCreateDescriptorPool(VulkanContext::Get().GetDevice(), &pool, nullptr, &p) != VK_SUCCESS) { LNX_LOG_ERROR("Gas: no descriptor pool, it is not drawn"); return false; }

		const char* files[kPrograms] = { "gas/bricks.comp", "gas/solids.comp", "gas/faces.comp", "gas/curl.comp", "gas/velocity.comp", "gas/splat.comp", "gas/source.comp", "gas/divergence.comp",
			"gas/pressure.comp", "gas/project.comp", "gas/advect.comp", "gas/glow.comp", "gas/light.comp" };
		for (int i = 0; i < kPrograms; i++) {
			VkShaderModule cs = CompileModule(RasterShaderSource(files[i]), ShaderStage::Compute, files[i], { "COMPUTE" });
			if (cs) { m_Programs[i] = CreateComputePipeline(cs, m_Layout); DestroyModule(cs); }
			if (!m_Programs[i]) { LNX_LOG_ERROR("Gas: no pipeline for {0}, it is not drawn", files[i]); return false; }
		}
		PipelineDesc d;
		d.VS = CompileModule(RasterShaderSource("gas/draw.vert"), ShaderStage::Vertex, "gas/draw.vert");
		d.FS = CompileModule(RasterShaderSource("gas/draw.frag"), ShaderStage::Fragment, "gas/draw.frag");
		d.Colors = { kHDRFormat };
		d.BlendMode = Blend::Premultiplied;
		d.Layout = m_Layout;
		if (d.VS && d.FS) m_Draw = CreatePipeline(d);
		if (d.VS) DestroyModule(d.VS);
		if (d.FS) DestroyModule(d.FS);
		if (!m_Draw) { LNX_LOG_ERROR("Gas: no pipeline to draw it"); return false; }
		d.VS = CompileModule(RasterShaderSource("gas/draw.vert"), ShaderStage::Vertex, "gas/draw.vert", { "SHADOW" });
		d.FS = CompileModule(RasterShaderSource("gas/shadow.frag"), ShaderStage::Fragment, "gas/shadow.frag");
		d.Colors = { SmokeShadowMap::kFormat };
		d.BlendMode = Blend::Additive;
		if (d.VS && d.FS) m_Shadow = CreatePipeline(d);
		if (d.VS) DestroyModule(d.VS);
		if (d.FS) DestroyModule(d.FS);
		if (!m_Shadow) LNX_LOG_ERROR("Gas: no pipeline for its shadow, it casts none");
		m_Failed = false;
		return true;
	}

	bool GasSimulation::Create(Volume& v, const GasGrid& grid) {
		Release(v);
		v = {};
		v.Grid = grid;
		const auto image = [](std::unique_ptr<Image3D>& out, const glm::ivec3& size, VkFormat format = VK_FORMAT_R16G16B16A16_SFLOAT) {
			const glm::uvec3 s(glm::max(size, glm::ivec3(1)));
			out = Image3D::Create(s.x, s.y, s.z, format);
			return out != nullptr;
		};
		bool ok = true;
		for (auto& m : v.Medium) ok = ok && image(m, grid.Voxels());
		for (auto& m : v.Velocity) ok = ok && image(m, grid.Cells);
		ok = ok && image(v.Curl, grid.Cells) && image(v.Solid, grid.Cells) && image(v.Light, grid.Cells) && image(v.Sky, grid.Cells, VK_FORMAT_R32_SFLOAT);
		for (int l = 0; l < kLevels; l++)
			ok = ok && image(v.Pressure[l], grid.Level(l), VK_FORMAT_R32_SFLOAT) && image(v.Right[l], grid.Level(l), VK_FORMAT_R32_SFLOAT) && image(v.Faces[l], grid.Level(l));
		for (int i = 0; i < 3; i++) ok = ok && image(v.Glow[i], grid.Level(i + 1));
		if (!ok) { LNX_LOG_ERROR("Gas: no memory for a domain of {0} x {1} x {2} voxels", grid.Voxels().x, grid.Voxels().y, grid.Voxels().z); return false; }
		v.Bricks = CreateBuffer(kBrickHeader + 3 * sizeof(uint32_t) * grid.BrickCount(), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT |
			VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT | (VulkanContext::Get().HasRayTracing() ? VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT : 0),
			VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
		if (!v.Bricks.Memory.IsValid()) return false;
		for (Buffer& b : v.Readback) b = CreateHostBuffer(kBrickHeader, VK_BUFFER_USAGE_TRANSFER_DST_BIT);
		return true;
	}

	void GasSimulation::Release(Volume& v) {
		if (v.Bricks.Handle) DestroyBuffer(v.Bricks);
		if (v.SolidBits.Handle) DestroyBuffer(v.SolidBits);
		if (v.Splats.Handle) DestroyBuffer(v.Splats);
		for (Buffer& b : v.Readback) if (b.Handle) DestroyBuffer(b);
	}

	// Everything empty (their first use too: into their layout)
	void GasSimulation::Clear(VkCommandBuffer cmd, Volume& v) {
		std::vector<Image3D*> images;
		const auto add = [&](auto& list) { for (auto& image : list) images.push_back(image.get()); };
		add(v.Medium); add(v.Velocity); add(v.Pressure); add(v.Right); add(v.Faces); add(v.Glow);
		for (auto* image : { &v.Curl, &v.Solid, &v.Light, &v.Sky }) images.push_back(image->get());
		for (Image3D* image : images) image->Begin(cmd);
		GpuBarrier(cmd, kCompute | kFragment | kTransfer, kShader | VK_ACCESS_2_TRANSFER_WRITE_BIT, kTransfer, VK_ACCESS_2_TRANSFER_WRITE_BIT);
		const VkClearColorValue zero{};
		const VkImageSubresourceRange range{ VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
		for (Image3D* image : images) vkCmdClearColorImage(cmd, image->GetImage(), VK_IMAGE_LAYOUT_GENERAL, &zero, 1, &range);
		vkCmdFillBuffer(cmd, v.Bricks.Handle, 0, VK_WHOLE_SIZE, 0);
		GpuBarrier(cmd, kTransfer, VK_ACCESS_2_TRANSFER_WRITE_BIT, kCompute | kTransfer | kFragment, kShader | VK_ACCESS_2_TRANSFER_WRITE_BIT);
		v.Fresh = false;
		v.Asleep = true;
		v.Busy = 0;
		v.LastFed = 0;
		v.Steps = 0;
		v.Fire = {};
		v.Placed.clear();
		for (uint64_t& step : v.ReadbackStep) step = 0;
	}

	VkDescriptorSet GasSimulation::MakeSet(PassContext& pc, const Active& a, const Images& images, bool depth) {
		auto& ctx = VulkanContext::Get();
		VkDescriptorSet set = VK_NULL_HANDLE;
		VkDescriptorSetAllocateInfo alloc{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
		alloc.descriptorPool = m_Pools[ctx.GetFrameIndex()];
		alloc.descriptorSetCount = 1;
		alloc.pSetLayouts = &m_SetLayout;
		if (vkAllocateDescriptorSets(ctx.GetDevice(), &alloc, &set) != VK_SUCCESS) return VK_NULL_HANDLE;
		m_SetsUsed++;
		const auto orAny = [&](VkBuffer buffer) { return VkDescriptorBufferInfo{ buffer ? buffer : a.State->Bricks.Handle, 0, VK_WHOLE_SIZE }; };
		const VkDescriptorBufferInfo buffers[5] = {
			{ pc.Frame.Gas.Buf.Handle, a.Offset, sizeof(GPUGasDomain) }, { a.State->Bricks.Handle, 0, VK_WHOLE_SIZE },
			// (a domain without them does not read them)
			orAny(a.State->SolidBits.Handle), orAny(images.Particles), orAny(a.State->Splats.Handle) };
		const VkSampler linear = ctx.GetSampler(VK_FILTER_LINEAR, VK_SAMPLER_MIPMAP_MODE_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
		VkDescriptorImageInfo info[8];
		VkWriteDescriptorSet writes[kBindings];
		uint32_t n = 0, k = 0;
		const auto buffer = [&](uint32_t binding, const VkDescriptorBufferInfo& what) {
			writes[n++] = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, binding, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr, &what, nullptr };
		};
		const auto image = [&](uint32_t binding, VkDescriptorType type, const VkDescriptorImageInfo& what) {
			info[k] = what;
			writes[n++] = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, binding, 0, 1, type, &info[k++], nullptr, nullptr };
		};
		buffer(0, buffers[0]);
		buffer(1, buffers[1]);
		buffer(kSolidBits, buffers[2]);
		buffer(kParticles, buffers[3]);
		buffer(kSplats, buffers[4]);
		// What this mode of a program leaves out still has to be valid: it is declared in the shader
		// (the only second image left out is the one of pressure.comp, r32f as the sky)
		const Image3D* const unread = a.State->Medium[0].get();
		const Image3D* const unwritten[2] = { nullptr, a.State->Sky.get() };
		for (uint32_t i = 0; i < 5; i++) image(kFirstRead + i, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, { linear, (images.Read[i] ? images.Read[i] : unread)->GetView(), VK_IMAGE_LAYOUT_GENERAL });
		for (uint32_t i = 0; i < 2; i++)
			if (const Image3D* out = images.Write[i] ? images.Write[i] : unwritten[i]) image(kFirstWrite + i, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, { VK_NULL_HANDLE, out->GetView(), VK_IMAGE_LAYOUT_GENERAL });
		if (depth) image(kDepth, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, { ctx.GetSampler(VK_FILTER_NEAREST, VK_SAMPLER_MIPMAP_MODE_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE),
			pc.Targets.Depth->GetView(), VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL });
		vkUpdateDescriptorSets(ctx.GetDevice(), n, writes, 0, nullptr);
		return set;
	}

	// ============================================================================
	// SIMULATION
	// ============================================================================

	// groups.x 0: as many as the list of bricks has
	void GasSimulation::Run(PassContext& pc, const Active& a, Program program, const Images& images, const glm::ivec3& groups, const glm::ivec4& p, const glm::ivec4& q) {
		const VkDescriptorSet set = MakeSet(pc, a, images);
		if (!set) return;
		const VkCommandBuffer cmd = pc.Cmd;
		vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, m_Programs[program]);
		const VkDescriptorSet sets[2] = { pc.Frame.Set0, set };
		vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, m_Layout, 0, 2, sets, 0, nullptr);
		const GasPush push{ p, q };
		vkCmdPushConstants(cmd, m_Layout, kStages, 0, sizeof(push), &push);
		if (groups.x == 0) vkCmdDispatchIndirect(cmd, a.State->Bricks.Handle, 0);
		else vkCmdDispatch(cmd, groups.x, groups.y, groups.z);
		Between(cmd);
	}

	void GasSimulation::Step(PassContext& pc, const Active& a, bool first) {
		Volume& v = *a.State;
		const GPUGasDomain& data = a.Source->Data;
		const glm::ivec3 cells = v.Grid.Cells;
		const auto img = [](const std::unique_ptr<Image3D>& image) { return image.get(); };

		// ---- Which bricks have work ----
		const uint32_t arguments[4] = { 0, 1, 1, 0 };
		GpuBarrier(pc.Cmd, kCompute | kIndirect | kTransfer, kShader | VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT | VK_ACCESS_2_TRANSFER_READ_BIT, kTransfer, VK_ACCESS_2_TRANSFER_WRITE_BIT);
		vkCmdUpdateBuffer(pc.Cmd, v.Bricks.Handle, 0, sizeof(arguments), arguments);
		GpuBarrier(pc.Cmd, kTransfer, VK_ACCESS_2_TRANSFER_WRITE_BIT, kCompute, kShader);
		Run(pc, a, Bricks, { { img(v.Medium[0]) } }, Groups(v.Grid.Bricks()), {}, glm::ivec4(0));
		Run(pc, a, Bricks, { { img(v.Medium[0]) } }, Groups(v.Grid.Bricks()), {}, glm::ivec4(1, 0, 0, 0));

		if (first) {
			Run(pc, a, Solids, { {}, { img(v.Solid) } }, Groups(cells));
			for (int l = 0; l < kLevels; l++) Run(pc, a, Faces, { { l == 0 ? img(v.Solid) : img(v.Faces[l - 1]) }, { img(v.Faces[l]) } }, Groups(v.Grid.Level(l)), glm::ivec4(l, 0, 0, 0));
		}

		// ---- Velocity ----
		Run(pc, a, Curl, { { nullptr, img(v.Velocity[0]) }, { img(v.Curl) } }, Groups(cells));
		Run(pc, a, Velocity, { { img(v.Medium[0]), img(v.Velocity[0]), img(v.Curl) }, { img(v.Velocity[1]) } }, Groups(cells));
		for (int s = 0; s < data.Counts.x; s++) {
			const GPUGasSource& source = data.Sources[s];
			if (static_cast<int>(source.Shape.w) == GPUGasSource::Particles) {
				if (source.Noise.y < 1.0f) continue;
				vkCmdFillBuffer(pc.Cmd, v.Splats.Handle, 0, VK_WHOLE_SIZE, 0);
				GpuBarrier(pc.Cmd, kTransfer, VK_ACCESS_2_TRANSFER_WRITE_BIT, kCompute, kShader);
				Images splat;
				splat.Particles = pc.Resources.Particles.GetLiving(a.Source->Emitters[s]).Particles;
				Run(pc, a, Splat, splat, { (static_cast<int>(source.Noise.y) + 63) / 64, 1, 1 }, {}, glm::ivec4(s, 0, 0, 0));
				const Images images{ {}, { img(v.Medium[0]), img(v.Velocity[1]) } };
				Run(pc, a, Source, images, Groups(cells * 2), glm::ivec4(0), glm::ivec4(s, 0, 0, 0));
				Run(pc, a, Source, images, Groups(cells), glm::ivec4(0), glm::ivec4(s, 1, 0, 0));
				GpuBarrier(pc.Cmd, kCompute, kShader, kTransfer, VK_ACCESS_2_TRANSFER_WRITE_BIT);
				continue;
			}
			const glm::mat4 toGrid = glm::inverse(source.ToShape);
			glm::vec3 reach(2.0f);
			for (int axis = 0; axis < 3; axis++) reach += glm::abs(glm::vec3(toGrid[axis])) * source.Shape[axis];
			const glm::ivec3 lo = glm::clamp(glm::ivec3(glm::floor(glm::vec3(toGrid[3]) - reach)), glm::ivec3(0), cells);
			const glm::ivec3 hi = glm::clamp(glm::ivec3(glm::ceil(glm::vec3(toGrid[3]) + reach)), glm::ivec3(0), cells);
			if (glm::any(glm::lessThanEqual(hi, lo))) continue;
			const Images images{ {}, { img(v.Medium[0]), img(v.Velocity[1]) } };
			Run(pc, a, Source, images, Groups((hi - lo) * 2), glm::ivec4(lo * 2, 0), glm::ivec4(s, 0, 0, 0));
			Run(pc, a, Source, images, Groups(hi - lo), glm::ivec4(lo, 0), glm::ivec4(s, 1, 0, 0));
		}

		// ---- Pressure: a V cycle from what it was ----
		Run(pc, a, Divergence, { { img(v.Medium[0]), img(v.Velocity[1]), img(v.Solid) }, { img(v.Right[0]) } }, Groups(cells));
		const auto smooth = [&](int l, int times) {
			const glm::ivec3 n = v.Grid.Level(l);
			for (int i = 0; i < times * 2; i++)
				Run(pc, a, Pressure, { { img(v.Right[l]), img(v.Faces[l]) }, { img(v.Pressure[l]) } }, Groups({ (n.x + 1) / 2, n.y, n.z }), glm::ivec4(0, i & 1, l, 0));
		};
		for (int l = 0; l + 1 < kLevels; l++) {
			smooth(l, kSmooth);
			Run(pc, a, Pressure, { { img(v.Right[l]), img(v.Faces[l]), img(v.Pressure[l]) }, { img(v.Pressure[l + 1]), img(v.Right[l + 1]) } }, Groups(v.Grid.Level(l + 1)), glm::ivec4(1, 0, l, 0));
		}
		smooth(kLevels - 1, kSmoothCoarsest);
		for (int l = kLevels - 2; l >= 0; l--) {
			Run(pc, a, Pressure, { { nullptr, img(v.Faces[l]), img(v.Pressure[l + 1]), img(v.Faces[l + 1]) }, { img(v.Pressure[l]) } }, Groups(v.Grid.Level(l)), glm::ivec4(2, 0, l, 0));
			smooth(l, kSmooth);
		}
		Run(pc, a, Project, { { img(v.Pressure[0]), img(v.Velocity[1]), img(v.Solid) }, { img(v.Velocity[0]) } }, Groups(cells));

		// ---- The medium ----
		Run(pc, a, Advect, { { img(v.Medium[0]), img(v.Velocity[0]), nullptr, img(v.Solid) }, { img(v.Medium[2]) } }, {}, glm::ivec4(0));
		Run(pc, a, Advect, { { img(v.Medium[0]), img(v.Velocity[0]), img(v.Medium[2]), img(v.Solid) }, { img(v.Medium[1]) } }, {}, glm::ivec4(1, 0, 0, 0));
		std::swap(v.Medium[0], v.Medium[1]);
	}

	// The light that reaches the medium, and what the fire gives to the scene (read back when this slot comes again)
	void GasSimulation::LightUp(PassContext& pc, const Active& a, uint32_t slot) {
		Volume& v = *a.State;
		Run(pc, a, Glow, { { v.Medium[0].get() }, { v.Glow[0].get() } }, Groups(v.Grid.Level(1)), glm::ivec4(0));
		Run(pc, a, Glow, { { v.Glow[0].get() }, { v.Glow[1].get() } }, Groups(v.Grid.Level(2)), glm::ivec4(1, 0, 0, 0));
		Run(pc, a, Glow, { { v.Glow[1].get() }, { v.Glow[2].get() } }, Groups(v.Grid.Level(3)), glm::ivec4(1, 0, 0, 0));
		Run(pc, a, Glow, { { v.Glow[2].get() }, { v.Glow[0].get() } }, glm::ivec3(1), glm::ivec4(2, 0, 0, 0));
		Run(pc, a, Light, { { v.Medium[0].get(), v.Glow[0].get(), v.Glow[1].get(), v.Glow[2].get() }, { v.Light.get(), v.Sky.get() } }, Groups(v.Grid.Cells));
		GpuBarrier(pc.Cmd, kCompute, VK_ACCESS_2_SHADER_WRITE_BIT, kTransfer, VK_ACCESS_2_TRANSFER_READ_BIT);
		const VkBufferCopy copy{ 0, 0, kBrickHeader };
		vkCmdCopyBuffer(pc.Cmd, v.Bricks.Handle, v.Readback[slot].Handle, 1, &copy);
		v.ReadbackStep[slot] = v.Steps;
	}

	void GasSimulation::ReadBack(Volume& v, uint32_t slot) {
		if (v.ReadbackStep[slot] == 0) return;
		struct { uint32_t Arguments[4]; glm::vec4 Found[2]; } read;
		static_assert(sizeof(read) == kBrickHeader);
		std::memcpy(&read, v.Readback[slot].Memory.Mapped, sizeof(read));
		v.Busy = read.Arguments[0];
		v.Fire = { glm::vec3(read.Found[0]), glm::vec3(read.Found[1]), read.Found[1].w };
		if (!std::isfinite(glm::dot(read.Found[0] + read.Found[1], glm::vec4(1.0f)))) v.Fire = {};
		// Nothing left since the last time it was fed
		if (v.Busy == 0 && v.ReadbackStep[slot] > v.LastFed) { v.Asleep = true; v.Fire = {}; }
		v.ReadbackStep[slot] = 0;
	}

	void GasSimulation::UpdateSolidVoxels(Volume& v, GasDomain& domain) {
		if (v.Job && v.Job->Done.load(std::memory_order_acquire)) {
			if (v.SolidBits.Handle) DestroyBuffer(v.SolidBits);
			v.SolidBits = UploadStatic(v.Job->Bits.data(), v.Job->Bits.size() * sizeof(uint32_t), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
			v.SolidKey = v.Job->Key;
			v.Job.reset();
		}
		if (domain.MeshKey == 0) { v.SolidKey = 0; return; }
		if (!v.Job && v.SolidKey != domain.MeshKey) {
			v.Job = std::make_shared<VoxelJob>();
			v.Job->Meshes = std::move(domain.Meshes);
			v.Job->KeepAlive = std::move(domain.KeepAlive);
			v.Job->Cells = v.Grid.Cells;
			v.Job->Key = domain.MeshKey;
			const auto work = [job = v.Job] { job->Bits = VoxelizeSolids(job->Meshes, job->Cells); job->Done.store(true, std::memory_order_release); };
			if (JobSystem::IsInitialized()) JobSystem::Get().Schedule(work);
			else work();
		}
		domain.Data.Counts.w = v.SolidKey != 0 && v.SolidBits.Handle ? 1 : 0;
	}

	bool GasSimulation::FindParticles(PassContext& pc, Volume& v, GasDomain& domain) {
		bool feeds = false;
		for (int s = 0; s < domain.Data.Counts.x; s++) {
			GPUGasSource& source = domain.Data.Sources[s];
			if (static_cast<int>(source.Shape.w) != GPUGasSource::Particles) { feeds = true; continue; }
			const GpuParticles::Living living = pc.Resources.Particles.GetLiving(domain.Emitters[s]);
			source.Velocity.y = living.Seconds;
			source.Noise = glm::vec4(static_cast<float>(living.First), static_cast<float>(living.Count), static_cast<float>(std::max(living.Capacity, 1u)), 0.0f);
			if (living.Count == 0) continue;
			feeds = true;
			if (!v.Splats.Handle) v.Splats = CreateBuffer(4 * sizeof(int32_t) * v.Grid.Cells.x * v.Grid.Cells.y * v.Grid.Cells.z,
				VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
		}
		return feeds;
	}

	// How fast the sources and the solids go, from where they were at the last step
	void GasSimulation::Moves(Volume& v, GasDomain& domain, float seconds) {
		const glm::mat3 toGrid = glm::transpose(glm::mat3(domain.Data.ToWorld) / domain.Grid.CellSize);
		std::unordered_map<int, glm::mat4> placed;
		const auto speed = [&](const GasDomain::Mover& m, glm::vec3& linear, glm::vec3& spin) {
			linear = spin = glm::vec3(0.0f);
			placed[m.Entity] = m.Place;
			const auto it = v.Placed.find(m.Entity);
			if (it == v.Placed.end() || it->second == m.Place) return;
			linear = glm::vec3(m.Place[3] - it->second[3]) / seconds;
			if (glm::length(linear) > kJump) { linear = glm::vec3(0.0f); return; }
			glm::quat turn = glm::quat_cast(glm::mat3(m.Place) * glm::transpose(glm::mat3(it->second)));
			if (turn.w < 0.0f) turn = -turn;
			const float angle = glm::angle(turn);
			if (angle > 1e-4f) spin = toGrid * (glm::axis(turn) * std::min(angle / seconds, 60.0f));
			linear = toGrid * linear;
		};
		glm::vec3 linear, spin;
		for (size_t i = 0; i < domain.Sources.size(); i++) {
			if (domain.Emitters[i]) continue;   // (each particle has its own)
			speed(domain.Sources[i], linear, spin);
			domain.Data.Sources[i].Velocity += glm::vec4(linear * domain.Inherit[i], 0.0f);
		}
		int kept = 0;
		for (size_t i = 0; i < domain.Solids.size(); i++) {
			speed(domain.Solids[i], linear, spin);
			GPUGasSolid& solid = domain.Data.Solids[i];
			if (static_cast<int>(solid.Shape.w) == GPUGasSolid::Motion && linear == glm::vec3(0.0f) && spin == glm::vec3(0.0f)) continue;
			solid.Velocity = glm::vec4(linear, 0.0f);
			solid.Spin = glm::vec4(spin, 0.0f);
			domain.Data.Solids[kept++] = solid;
		}
		domain.Data.Counts.y = kept;
		v.Placed = std::move(placed);
	}

	void GasSimulation::BeginSets() {
		auto& ctx = VulkanContext::Get();
		if (m_PoolFrame == ctx.GetFrameNumber()) return;
		m_PoolFrame = ctx.GetFrameNumber();
		m_SetsUsed = 0;
		vkResetDescriptorPool(ctx.GetDevice(), m_Pools[ctx.GetFrameIndex()], 0);
	}

	bool GasSimulation::Update(PassContext& pc, std::vector<GasDomain>& domains) {
		auto& ctx = VulkanContext::Get();
		const uint64_t frame = ctx.GetFrameNumber();
		const uint32_t slot = ctx.GetFrameIndex();
		m_Active.clear();
		if (pc.View.ViewID >= kPreviewFirstView) return false;
		for (auto it = m_Volumes.begin(); it != m_Volumes.end();) {
			if (frame - it->second.LastSeen > kForgetAfter) { Release(it->second); it = m_Volumes.erase(it); }
			else ++it;
		}
		if (domains.empty() || pc.Width() < 16 || pc.Height() < 16 || !EnsurePipelines(pc.Pipelines().Set0Layout)) return false;
		BeginSets();

		const VkCommandBuffer cmd = pc.Cmd;
		pc.Frame.Gas.Ensure(static_cast<VkDeviceSize>(kGasDomainStride) * domains.size(), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
		// (the last view, or frame, may still be reading)
		GpuBarrier(cmd, kFragment | kCompute | kTransfer | Tracing(), kShader | VK_ACCESS_2_TRANSFER_WRITE_BIT, kCompute | kTransfer, kShader | VK_ACCESS_2_TRANSFER_WRITE_BIT);
		bool draws = false;
		for (size_t i = 0; i < domains.size(); i++) {
			GasDomain& domain = domains[i];
			Volume& v = m_Volumes[domain.Id];
			const bool moves = v.LastFrame != frame;   // (the other views show what the first one did)
			const bool small = domain.Size < kSmall;
			const double first = 1.01 * (small ? kUnseen : kShortest);   // a new one steps at once: what lights it now can be over in a few frames
			v.LastSeen = frame;
			if (!v.Medium[0] || !(v.Grid == domain.Grid)) {
				if (v.NoMemory && v.Grid == domain.Grid) continue;
				const bool made = Create(v, domain.Grid);
				if (!made) { Release(v); v = {}; v.Grid = domain.Grid; v.NoMemory = true; }
				v.LastSeen = frame;
				if (!made) continue;
				v.Epoch = domain.Epoch;
				v.Time = domain.Time - first;
			}
			v.Grid.CellSize = domain.Grid.CellSize;
			if (v.Fresh || v.Epoch != domain.Epoch) { v.Epoch = domain.Epoch; v.Time = domain.Time - first; Clear(cmd, v); }
			if (moves) {
				// (where things were a while ago says nothing of how fast they go now)
				if (frame - v.LastFrame > 1 || v.Asleep) v.Placed.clear();
				v.LastFrame = frame;
				ReadBack(v, slot);
			}

			// ---- Its time ----
			const double pending = domain.Time - v.Time;
			int steps = 0;
			float seconds = 0.0f;
			const bool turn = !small || pending > 1.3 * kUnseen || ((frame + domain.Id) & 1) == 0;
			if (moves && turn && pending >= (!domain.Visible ? kUnseen : small ? kSmallPace : kShortest)) {
				steps = domain.Visible && pending > (small ? 1.3f * kUnseen : kLongest) ? 2 : 1;
				seconds = std::min(static_cast<float>(pending) / static_cast<float>(steps), domain.Visible && !small ? kLongest : 1.3f * kUnseen);
				v.Time = domain.Time;
			}
			else if (pending < 0.0) v.Time = domain.Time;
			// (half a step would leave the gas in a state of its own: it waits for the next frame)
			if (m_SetsUsed + steps * (kSetsPerStep + kSetsPerSource * domain.Data.Counts.x) + kSetsPerLight > kSetsPerFrame) steps = 0;
			const bool fed = FindParticles(pc, v, domain);
			if (fed && steps > 0) v.Asleep = false;
			if (v.Asleep) continue;

			if (steps > 0) { UpdateSolidVoxels(v, domain); Moves(v, domain, seconds * static_cast<float>(steps)); }
			else domain.Data.Counts.w = v.SolidKey != 0 && v.SolidBits.Handle ? 1 : 0;
			domain.Data.Step = glm::vec4(seconds, domain.Grid.CellSize, static_cast<float>(std::fmod(domain.Time, 1000.0)), NoiseSeed(domain));
			const Active active{ &domain, &v, static_cast<uint32_t>(i) * kGasDomainStride };
			std::memcpy(static_cast<uint8_t*>(pc.Frame.Gas.Buf.Memory.Mapped) + active.Offset, &domain.Data, sizeof(GPUGasDomain));
			for (int s = 0; s < steps; s++) {
				v.Steps++;
				if (fed) v.LastFed = v.Steps;
				Step(pc, active, s == 0);
			}
			if (moves && (steps > 0 || frame - v.Lit >= kRelight)) { v.Lit = frame; LightUp(pc, active, slot); }
			m_Active.push_back(active);
			draws = draws || domain.Visible;
		}
		GpuBarrier(cmd, kCompute | kTransfer, VK_ACCESS_2_SHADER_WRITE_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT,
			kFragment | kCompute | Tracing() | VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_2_HOST_BIT, VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_HOST_READ_BIT);
		return draws;
	}

	// ============================================================================
	// DRAWING
	// ============================================================================

	void GasSimulation::Draw(PassContext& pc) {
		const VkCommandBuffer cmd = pc.Cmd;
		const ShaderCode* const style = pc.Style();
		vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pc.Pipelines().GetStyled(ScenePipelines::kGas, style && style->Has("smoke") ? style : nullptr, m_Draw, [&](const ShaderCode& code) {
			std::string source = RasterShaderSource("gas/draw.frag");
			StyleSource::Insert(source, code, StyleSource::Api::Vulkan);
			PipelineDesc d;
			d.VS = CompileModule(RasterShaderSource("gas/draw.vert"), ShaderStage::Vertex, "gas/draw.vert");
			d.FS = CompileModule(source, ShaderStage::Fragment, "gas/draw.frag", {}, true);
			d.Colors = { kHDRFormat };
			d.BlendMode = Blend::Premultiplied;
			d.Layout = m_Layout;
			const VkPipeline pipeline = d.VS && d.FS ? CreatePipeline(d) : VK_NULL_HANDLE;
			if (d.VS) DestroyModule(d.VS);
			if (d.FS) DestroyModule(d.FS);
			return pipeline;
		}));
		for (const Active& a : m_Active) {
			if (!a.Source->Visible) continue;
			const Volume& v = *a.State;
			const VkDescriptorSet set = MakeSet(pc, a, { { v.Medium[0].get(), v.Light.get(), v.Sky.get() } }, true);
			if (!set) continue;
			const VkDescriptorSet sets[2] = { pc.Frame.Set0, set };
			vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_Layout, 0, 2, sets, 0, nullptr);
			const GasPush push{ glm::ivec4(static_cast<int>(pc.Resources.FrameCounter & 1023), VulkanContext::Get().HasDepthClipControl() ? 1 : 0, 0, 0), {} };
			vkCmdPushConstants(cmd, m_Layout, kStages, 0, sizeof(push), &push);
			vkCmdDraw(cmd, 36, 1, 0, 0);
			pc.Stats.DrawCalls++;
		}
	}

	void GasSimulation::DrawShadow(PassContext& pc, const std::vector<GasDomain>& domains) {
		if (domains.empty() || !EnsurePipelines(pc.Pipelines().Set0Layout) || !m_Shadow) return;
		BeginSets();
		const VkCommandBuffer cmd = pc.Cmd;
		// (Update writes the same domains in the same places later in this frame)
		pc.Frame.Gas.Ensure(static_cast<VkDeviceSize>(kGasDomainStride) * domains.size(), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
		vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_Shadow);
		for (size_t i = 0; i < domains.size(); i++) {
			const GasDomain& domain = domains[i];
			Volume* const v = domain.CastsShadow && domain.Data.Sun.w >= 0.0f ? Settled(domain) : nullptr;
			if (!v) continue;
			const Active active{ &domain, v, static_cast<uint32_t>(i) * kGasDomainStride };
			GPUGasDomain data = domain.Data;
			data.Step = glm::vec4(0.0f, domain.Grid.CellSize, 0.0f, NoiseSeed(domain));
			std::memcpy(static_cast<uint8_t*>(pc.Frame.Gas.Buf.Memory.Mapped) + active.Offset, &data, sizeof(data));
			const VkDescriptorSet set = MakeSet(pc, active, { { v->Medium[0].get() } });
			if (!set) continue;
			const VkDescriptorSet sets[2] = { pc.Frame.Set0, set };
			vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_Layout, 0, 2, sets, 0, nullptr);
			vkCmdDraw(cmd, 36, 1, 0, 0);
			pc.Stats.DrawCalls++;
		}
	}

	GasSimulation::Volume* GasSimulation::Settled(const GasDomain& domain) {
		const auto it = m_Volumes.find(domain.Id);
		if (it == m_Volumes.end()) return nullptr;
		Volume& v = it->second;
		return v.Medium[0] && !v.Fresh && !v.Asleep && v.Grid == domain.Grid ? &v : nullptr;
	}

	TracedGas GasSimulation::GetTraced(const std::vector<GasDomain>& domains) {
		TracedGas traced;
		auto& ctx = VulkanContext::Get();
		if (!ctx.HasRayTracing()) return traced;
		for (const GasDomain& domain : domains) {
			const Volume* const v = Settled(domain);
			if (!v || traced.Domains.size() >= kMaxGasDomains) continue;
			const GPUGasDomain& d = domain.Data;
			GPUTracedGas g{ d.ToGrid, d.Size, glm::vec4(0.0f, domain.Grid.CellSize, 0.0f, NoiseSeed(domain)), d.Counts, d.Smoke, d.Fire, d.Look, d.Sun, d.Own };
			VkBufferDeviceAddressInfo info{ VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO };
			info.buffer = v->Bricks.Handle;
			g.Bricks = vkGetBufferDeviceAddress(ctx.GetDevice(), &info);
			traced.Domains.push_back(g);
			for (const auto* image : { &v->Medium[0], &v->Light, &v->Sky }) traced.Images.push_back((*image)->GetView());
			traced.State = traced.State * 1099511628211ull + domain.Id * 31ull + v->Steps + 1ull;
		}
		return traced;
	}

	const GasGlow* GasSimulation::GetGlow(uint64_t id) const {
		const auto it = m_Volumes.find(id);
		if (it == m_Volumes.end() || it->second.Asleep) return nullptr;
		const GasGlow& fire = it->second.Fire;
		return fire.Color.r + fire.Color.g + fire.Color.b > 1e-3f ? &fire : nullptr;
	}

	const Image3D* GasSimulation::GetVelocity(uint64_t id) const {
		const auto it = m_Volumes.find(id);
		return it == m_Volumes.end() || it->second.Asleep ? nullptr : it->second.Velocity[0].get();
	}

	bool GasSimulation::IsAwake(uint64_t id) const {
		const auto it = m_Volumes.find(id);
		return it != m_Volumes.end() && !it->second.Asleep;
	}

	glm::ivec2 GasSimulation::GetVoxels(uint64_t id) const {
		const auto it = m_Volumes.find(id);
		if (it == m_Volumes.end()) return glm::ivec2(0);
		const glm::ivec3 v = it->second.Grid.Voxels();
		constexpr int brick = GasGrid::kBrick * GasGrid::kBrick * GasGrid::kBrick;
		return { it->second.Asleep ? 0 : static_cast<int>(it->second.Busy) * brick, v.x * v.y * v.z };
	}

}
