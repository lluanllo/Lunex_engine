#include "stpch.h"
#include "LiquidSimulation.h"

#include "Log/Log.h"
#include "Renderer/Vulkan/SceneRenderer/Passes/PassContext.h"
#include "Renderer/Vulkan/SceneRenderer/Resources/PipelineBuilder.h"
#include "Renderer/Vulkan/SceneRenderer/Resources/ShaderModules.h"
#include "Renderer/Vulkan/SceneRenderer/Volumes/SmokeShadowMap.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace Lunex::VulkanScene {

	namespace {
		constexpr uint32_t kBindings = 25;
		enum Binding : uint32_t { kDomain = 0, kSolid = 6, kSolidOut = 7, kSolidBits = 9, kDepth = 10, kDrops = 13, kDistance = 21, kThickness = 22, kPushes = 23, kLive = 24 };
		constexpr uint32_t kSetsPerFrame = 128;
		constexpr uint64_t kForgetAfter = 240;             // frames
		constexpr double kShortest = 1.0 / 90.0, kUnseen = 1.0 / 30.0;   // seconds between steps
		constexpr float kLongest = 1.0f / 50.0f;
		constexpr int kPressureSteps = 36, kViscositySteps = 12;
		constexpr float kOverRelax = 1.82f;
		constexpr VkDeviceSize kDropBytes = 64, kStateBytes = 112, kPushBytes = 48 * kMaxGasSolids;
		constexpr VkDeviceSize kDrawArgs = 16, kWetArgs = 48, kShadowArgs = 64;   // in the state (liquid_common.glsl)
		const glm::ivec3 kSlots{ 0, 0, 0 }, kWet{ -1, 0, 0 };

		constexpr VkPipelineStageFlags2 kCompute = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, kTransfer = VK_PIPELINE_STAGE_2_TRANSFER_BIT,
			kIndirect = VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT, kDrawing = VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
		constexpr VkAccessFlags2 kShader = VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT;
		constexpr VkShaderStageFlags kStages = VK_SHADER_STAGE_COMPUTE_BIT | VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;

		struct LiquidPassPush { glm::ivec4 P{ 0 }, Q{ 0 }; };

		// Its graph has obstacles that are drawn
		bool HasObstacles(const GasDomain& d) { return d.Data.Counts.y > 0 && static_cast<int>(d.Data.Solids[0].Shape.w) == GPUGasSolid::Graph && d.Data.Liquid[5].w > 0.0f; }

		glm::ivec3 Groups(const glm::ivec3& size, int side = 4) { return (size + side - 1) / side; }
		// (only the sweep writes what the indirect ones read: the others do not make it wait)
		void Between(VkCommandBuffer cmd, bool arguments) {
			GpuBarrier(cmd, kCompute, kShader, kCompute | (arguments ? kIndirect : 0), kShader | (arguments ? VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT : 0));
		}
		// (drawing again over what the last pass left there, in the same layout)
		void AfterDrawing(VkCommandBuffer cmd) {
			constexpr VkPipelineStageFlags2 stages = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
			constexpr VkAccessFlags2 writes = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
			GpuBarrier(cmd, stages, writes, stages, writes | VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT);
		}
		// Where its box is in an image of w x h
		VkRect2D OnScreen(const GasDomain& d, const glm::mat4& viewProjection, uint32_t w, uint32_t h) {
			const VkRect2D whole{ { 0, 0 }, { w, h } };
			glm::vec2 lo(1.0f), hi(-1.0f);
			for (int i = 0; i < 8; i++) {
				const glm::vec4 p = viewProjection * d.Data.ToWorld * glm::vec4(glm::mix(glm::vec3(-3.0f), glm::vec3(d.Grid.Cells) + 3.0f, glm::vec3(i & 1, i >> 1 & 1, i >> 2)), 1.0f);
				if (p.w < 0.05f) return whole;
				lo = glm::min(lo, glm::vec2(p) / p.w);
				hi = glm::max(hi, glm::vec2(p) / p.w);
			}
			const glm::vec2 size(w, h), a = glm::clamp((lo * 0.5f + 0.5f) * size - 40.0f, glm::vec2(0.0f), size), b = glm::clamp((hi * 0.5f + 0.5f) * size + 40.0f, glm::vec2(0.0f), size);
			if (b.x <= a.x || b.y <= a.y) return { { 0, 0 }, { 0, 0 } };
			return { { static_cast<int32_t>(a.x), static_cast<int32_t>(a.y) }, { static_cast<uint32_t>(b.x - a.x) + 1, static_cast<uint32_t>(b.y - a.y) + 1 } };
		}

		VkPipeline DrawPipeline(PipelineDesc d, VkPipelineLayout layout, const char* vertex, const char* fragment, const std::vector<const char*>& defines = {}) {
			d.VS = CompileModule(RasterShaderSource(vertex), ShaderStage::Vertex, vertex, defines);
			d.FS = CompileModule(RasterShaderSource(fragment), ShaderStage::Fragment, fragment, defines);
			d.Layout = layout;
			const VkPipeline pipeline = d.VS && d.FS ? CreatePipeline(d) : VK_NULL_HANDLE;
			if (d.VS) DestroyModule(d.VS);
			if (d.FS) DestroyModule(d.FS);
			if (!pipeline) LNX_LOG_ERROR("Liquid: no pipeline for {0}, it is not drawn", fragment);
			return pipeline;
		}
	}

	// ============================================================================
	// RESOURCES
	// ============================================================================

	bool LiquidSimulation::EnsurePipelines(VkDescriptorSetLayout frameLayout) {
		if (m_Surface) return true;
		if (m_Failed) return false;
		m_Failed = true;   // until everything below exists
		VkDescriptorSetLayoutBinding b[kBindings];
		for (uint32_t i = 0; i < kBindings; i++) {
			const bool sampled = i == kSolid || i == kDepth || i == kDistance || i == kThickness;
			b[i] = { i, sampled ? VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER : i == kSolidOut ? VK_DESCRIPTOR_TYPE_STORAGE_IMAGE : VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, kStages, nullptr };
		}
		m_SetLayout = CreateSetLayout(b, kBindings);
		m_Layout = CreatePipelineLayout({ frameLayout, m_SetLayout }, sizeof(LiquidPassPush), kStages);
		const VkDescriptorPoolSize sizes[] = { { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, (kBindings - 5) * kSetsPerFrame }, { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 4 * kSetsPerFrame },
			{ VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, kSetsPerFrame } };
		VkDescriptorPoolCreateInfo pool{ VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };
		pool.maxSets = kSetsPerFrame;
		pool.poolSizeCount = 3;
		pool.pPoolSizes = sizes;
		for (VkDescriptorPool& p : m_Sets)
			if (vkCreateDescriptorPool(VulkanContext::Get().GetDevice(), &pool, nullptr, &p) != VK_SUCCESS) { LNX_LOG_ERROR("Liquid: no descriptor pool, it is not drawn"); return false; }

		struct { const char* File; const char* Define; } const programs[kPrograms] = { { "gas/solids.comp", "COMPUTE" }, { "liquid/grid.comp", "STEP_KIND" }, { "liquid/grid.comp", "STEP_SPEED" },
			{ "liquid/grid.comp", "STEP_THICK" }, { "liquid/grid.comp", "STEP_DIVERGENCE" }, { "liquid/grid.comp", "STEP_PRESSURE" }, { "liquid/grid.comp", "STEP_PROJECT" }, { "liquid/emit.comp", "COMPUTE" },
			{ "liquid/splat.comp", "COMPUTE" }, { "liquid/sweep.comp", "COMPUTE" }, { "liquid/move.comp", "COMPUTE" }, { "liquid/push.comp", "COMPUTE" } };
		for (int i = 0; i < kPrograms; i++) {
			VkShaderModule cs = CompileModule(RasterShaderSource(programs[i].File), ShaderStage::Compute, programs[i].File, { programs[i].Define });
			if (cs) { m_Programs[i] = CreateComputePipeline(cs, m_Layout); DestroyModule(cs); }
			if (!m_Programs[i]) { LNX_LOG_ERROR("Liquid: no pipeline for {0}, it is not drawn", programs[i].File); return false; }
		}
		PipelineDesc drops;
		drops.Colors = { VK_FORMAT_R32_SFLOAT };
		drops.Depth = kDepthFormat;
		drops.DepthTest = drops.DepthWrite = true;
		drops.ClipControl = true;
		m_Drops = DrawPipeline(drops, m_Layout, "liquid/drop.vert", "liquid/drop.frag");
		PipelineDesc thick;
		thick.Colors = { VK_FORMAT_R16G16_SFLOAT };
		thick.BlendMode = Blend::Additive;
		thick.ClipControl = true;
		m_Thickness = DrawPipeline(thick, m_Layout, "liquid/drop.vert", "liquid/drop.frag", { "THICK" });
		PipelineDesc smooth;
		smooth.Colors = { VK_FORMAT_R32_SFLOAT };
		m_Smooth = DrawPipeline(smooth, m_Layout, "scene/fullscreen.vert", "liquid/smooth.frag");
		PipelineDesc surface;
		surface.Colors = { kHDRFormat, kEntityFormat };
		surface.WriteEntity = true;
		surface.Depth = kDepthFormat;
		surface.DepthTest = surface.DepthWrite = true;
		PipelineDesc solid = surface;
		solid.BlendMode = Blend::Premultiplied;
		m_Solid = DrawPipeline(solid, m_Layout, "scene/fullscreen.vert", "liquid/solid.frag");
		PipelineDesc shadow;
		shadow.Colors = { SmokeShadowMap::kFormat };
		shadow.BlendMode = Blend::Additive;
		m_Shadow = DrawPipeline(shadow, m_Layout, "liquid/drop.vert", "liquid/shadow.frag", { "SHADOW" });
		m_SolidShadow = DrawPipeline(shadow, m_Layout, "gas/draw.vert", "liquid/shadow.frag", { "SHADOW", "SOLIDS" });
		if (!m_Drops || !m_Thickness || !m_Smooth || !m_Solid || !m_Shadow || !m_SolidShadow) return false;
		m_Surface = DrawPipeline(surface, m_Layout, "scene/fullscreen.vert", "liquid/surface.frag");
		m_Failed = !m_Surface;
		return m_Surface != VK_NULL_HANDLE;
	}

	bool LiquidSimulation::Create(Pool& p, const GasGrid& grid, uint32_t most) {
		Release(p);
		p = {};
		p.Grid = grid;
		p.Most = most;
		const glm::uvec3 n = grid.Cells + 1, s(grid.Cells);
		const VkDeviceSize cells = static_cast<VkDeviceSize>(n.x) * n.y * n.z;
		const auto make = [](Buffer& b, VkDeviceSize size, VkBufferUsageFlags more = 0) {
			b = CreateBuffer(size, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT | more, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
			return b.Memory.IsValid();
		};
		p.Solid = Image3D::Create(s.x, s.y, s.z, VK_FORMAT_R16G16B16A16_SFLOAT);
		if (!p.Solid || !make(p.Drops, kDropBytes * most) || !make(p.Left, 32 * cells) || !make(p.Speed, 16 * cells) || !make(p.Other, 16 * cells) || !make(p.Pressure, 4 * cells) ||
			!make(p.Cells, 8 * cells) || !make(p.Free, 4ull * most) || !make(p.Live, 4ull * most) || !make(p.State, kStateBytes, VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT) ||
			!make(p.Pushes, kPushBytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT)) {
			LNX_LOG_ERROR("Liquid: no memory for {0} drops in {1} x {2} x {3} cells", most, s.x, s.y, s.z);
			return false;
		}
		for (Buffer& b : p.Readback) b = CreateHostBuffer(kStateBytes + kPushBytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT);
		return true;
	}

	void LiquidSimulation::Release(Pool& p) {
		for (Buffer* b : { &p.Drops, &p.Left, &p.Speed, &p.Other, &p.Pressure, &p.Cells, &p.State, &p.Free, &p.Live, &p.Pushes }) if (b->Handle) DestroyBuffer(*b);
		for (Buffer& b : p.Readback) if (b.Handle) DestroyBuffer(b);
		p.Obstacles.Release();
	}

	void LiquidSimulation::Clear(VkCommandBuffer cmd, Pool& p) {
		p.Solid->Begin(cmd);
		GpuBarrier(cmd, kCompute | kTransfer | kDrawing | kIndirect, kShader | VK_ACCESS_2_TRANSFER_WRITE_BIT, kTransfer, VK_ACCESS_2_TRANSFER_WRITE_BIT);
		const VkClearColorValue zero{};
		const VkImageSubresourceRange range{ VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
		vkCmdClearColorImage(cmd, p.Solid->GetImage(), VK_IMAGE_LAYOUT_GENERAL, &zero, 1, &range);
		for (const Buffer* b : { &p.Left, &p.Pressure, &p.Cells, &p.Pushes }) vkCmdFillBuffer(cmd, b->Handle, 0, VK_WHOLE_SIZE, 0);
		uint32_t state[kStateBytes / 4] = { 0, 1, 1, 0, 0, 1, 0, 0 };
		state[13] = state[14] = state[17] = 1;   // (groups and instances)
		vkCmdUpdateBuffer(cmd, p.State.Handle, 0, sizeof(state), state);
		GpuBarrier(cmd, kTransfer, VK_ACCESS_2_TRANSFER_WRITE_BIT, kCompute | kTransfer | kIndirect, kShader | VK_ACCESS_2_TRANSFER_WRITE_BIT | VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT);
		p.Fresh = false;
		p.Asleep = true;
		p.Alive = p.Slots = 0;
		p.Steps = p.LastFed = 0;
		p.Obstacles.Forget();
		p.Pushed.clear();
		for (uint64_t& step : p.ReadbackStep) step = 0;
	}

	VkDescriptorSet LiquidSimulation::MakeSet(PassContext& pc, const Active& a, const Images& images) {
		auto& ctx = VulkanContext::Get();
		VkDescriptorSet set = VK_NULL_HANDLE;
		VkDescriptorSetAllocateInfo alloc{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
		alloc.descriptorPool = m_Sets[ctx.GetFrameIndex()];
		alloc.descriptorSetCount = 1;
		alloc.pSetLayouts = &m_SetLayout;
		if (vkAllocateDescriptorSets(ctx.GetDevice(), &alloc, &set) != VK_SUCCESS) return VK_NULL_HANDLE;
		const Pool& p = *a.State;
		VkDescriptorBufferInfo buffers[12];
		VkDescriptorImageInfo pictures[5];
		VkWriteDescriptorSet writes[17];
		uint32_t n = 0, nb = 0, ni = 0;
		const auto buffer = [&](uint32_t binding, VkBuffer handle, VkDeviceSize offset = 0, VkDeviceSize size = VK_WHOLE_SIZE) {
			buffers[nb] = { handle, offset, size };
			writes[n++] = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, binding, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr, &buffers[nb++], nullptr };
		};
		const auto image = [&](uint32_t binding, VkDescriptorType type, VkSampler sampler, VkImageView view, VkImageLayout layout) {
			pictures[ni] = { sampler, view, layout };
			writes[n++] = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, binding, 0, 1, type, &pictures[ni++], nullptr, nullptr };
		};
		buffer(kDomain, pc.Frame.Liquid.Buf.Handle, a.Offset, sizeof(GPUGasDomain));
		buffer(kSolidBits, p.Obstacles.Cells() ? p.Obstacles.Cells() : p.State.Handle);   // (not read when there are none)
		uint32_t binding = kDrops;
		for (const Buffer* b : { &p.Drops, &p.Left, &p.Speed, &p.Other, &p.Pressure, &p.Cells, &p.State, &p.Free }) buffer(binding++, b->Handle);
		buffer(kPushes, p.Pushes.Handle);
		buffer(kLive, p.Live.Handle);
		const VkSampler linear = ctx.GetSampler(VK_FILTER_LINEAR, VK_SAMPLER_MIPMAP_MODE_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
		const VkSampler nearest = ctx.GetSampler(VK_FILTER_NEAREST, VK_SAMPLER_MIPMAP_MODE_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
		image(kSolid, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, linear, p.Solid->GetView(), VK_IMAGE_LAYOUT_GENERAL);
		image(kSolidOut, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, VK_NULL_HANDLE, p.Solid->GetView(), VK_IMAGE_LAYOUT_GENERAL);
		if (images.Depth) image(kDepth, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, nearest, images.Depth->GetView(), VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);
		if (images.Distance) image(kDistance, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, nearest, images.Distance->GetView(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		if (images.Thickness) image(kThickness, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, linear, images.Thickness->GetView(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		vkUpdateDescriptorSets(ctx.GetDevice(), n, writes, 0, nullptr);
		return set;
	}

	// ============================================================================
	// SIMULATION
	// ============================================================================

	void LiquidSimulation::Run(PassContext& pc, const Active& a, Program program, const glm::ivec3& groups, const glm::ivec4& p, const glm::ivec4& q) {
		const VkCommandBuffer cmd = pc.Cmd;
		vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, m_Programs[program]);
		const LiquidPassPush push{ p, q };
		vkCmdPushConstants(cmd, m_Layout, kStages, 0, sizeof(push), &push);
		if (groups.x <= 0) vkCmdDispatchIndirect(cmd, a.State->State.Handle, groups == kWet ? kWetArgs : 0);
		else vkCmdDispatch(cmd, groups.x, groups.y, groups.z);
		Between(cmd, program == Sweep);
	}

	void LiquidSimulation::Step(PassContext& pc, const Active& a, bool first) {
		Pool& p = *a.State;
		const GPUGasDomain& data = a.Source->Data;
		const glm::ivec3 cells = p.Grid.Cells, all = Groups(cells + 1);
		const VkDescriptorSet sets[2] = { pc.Frame.Set0, a.Set };
		vkCmdBindDescriptorSets(pc.Cmd, VK_PIPELINE_BIND_POINT_COMPUTE, m_Layout, 0, 2, sets, 0, nullptr);

		if (first) Run(pc, a, Solids, Groups(cells));
		// ---- From the drops to the grid, and the new ones ----
		GpuBarrier(pc.Cmd, kCompute, kShader, kTransfer, VK_ACCESS_2_TRANSFER_WRITE_BIT);
		vkCmdFillBuffer(pc.Cmd, p.Left.Handle, 0, VK_WHOLE_SIZE, 0);
		GpuBarrier(pc.Cmd, kTransfer, VK_ACCESS_2_TRANSFER_WRITE_BIT, kCompute, kShader);
		Run(pc, a, Splat, kSlots);
		for (int s = 0; s < data.Counts.x; s++) {
			const GPUGasSource& source = data.Sources[s];
			const glm::mat4 toGrid = glm::inverse(source.ToShape);
			glm::vec3 reach(1.0f);
			for (int axis = 0; axis < 3; axis++) reach += glm::abs(glm::vec3(toGrid[axis])) * source.Shape[axis];
			const glm::ivec3 lo = glm::clamp(glm::ivec3(glm::floor(glm::vec3(toGrid[3]) - reach)), glm::ivec3(0), cells);
			const glm::ivec3 hi = glm::clamp(glm::ivec3(glm::ceil(glm::vec3(toGrid[3]) + reach)), glm::ivec3(0), cells);
			if (glm::any(glm::lessThanEqual(hi, lo))) continue;
			Run(pc, a, Emit, Groups(hi - lo), glm::ivec4(lo, 0), glm::ivec4(s, 0, 0, 0));
		}
		Run(pc, a, Sweep, glm::ivec3(1), {}, glm::ivec4(1, 0, 0, 0));

		// ---- On the grid ----
		Run(pc, a, Kind, all);
		Run(pc, a, Sweep, glm::ivec3(1), {}, glm::ivec4(2, 0, 0, 0));
		Run(pc, a, Speed, all);
		if (data.Liquid[0].y > 0.0f) for (int i = 0; i < kViscositySteps; i++) Run(pc, a, Thick, all, {}, glm::ivec4(i & 1, 0, 0, 0));
		Run(pc, a, Divergence, Groups(cells));
		// (the last ones without going too far: it ends smooth)
		for (int i = 0; i < kPressureSteps * 2; i++) Run(pc, a, Pressure, kWet, {}, glm::ivec4(i & 1, static_cast<int>((i < kPressureSteps * 2 - 8 ? kOverRelax : 1.0f) * 1000.0f), 0, 0));
		Run(pc, a, Project, all);

		// ---- Back to the drops ----
		Run(pc, a, Move, kSlots);
		Run(pc, a, Sweep, glm::ivec3(1), {}, glm::ivec4(0));
	}

	void LiquidSimulation::ReadBack(Pool& p, const GasDomain& domain, uint32_t slot) {
		if (p.ReadbackStep[slot] == 0) return;
		const uint8_t* const mapped = static_cast<const uint8_t*>(p.Readback[slot].Memory.Mapped);
		uint32_t state[kStateBytes / 4];
		std::memcpy(state, mapped, sizeof(state));
		p.Slots = state[3];
		p.Alive = state[9];
		p.Pushed.clear();
		const glm::mat3 toWorld = glm::mat3(domain.Data.ToWorld) / domain.Grid.CellSize;
		for (size_t i = 0; i < p.ReadbackSolids[slot].size(); i++) {
			glm::vec4 on[3];
			std::memcpy(on, mapped + kStateBytes + i * sizeof(on), sizeof(on));
			if (!(on[0].w > 0.0f) || p.ReadbackSolids[slot][i] < 0 || !std::isfinite(glm::dot(on[0] + on[1] + on[2], glm::vec4(1.0f)))) continue;
			p.Pushed.push_back({ p.ReadbackSolids[slot][i], toWorld * glm::vec3(on[0]), toWorld * glm::vec3(on[1]), on[0].w, toWorld * glm::vec3(on[2]) });
		}
		p.PushedFrame = VulkanContext::Get().GetFrameNumber();
		if (p.Alive == 0 && p.ReadbackStep[slot] > p.LastFed) p.Asleep = true;
		p.ReadbackStep[slot] = 0;
	}

	void LiquidSimulation::BeginSets() {
		auto& ctx = VulkanContext::Get();
		if (m_SetsFrame == ctx.GetFrameNumber()) return;
		m_SetsFrame = ctx.GetFrameNumber();
		vkResetDescriptorPool(ctx.GetDevice(), m_Sets[ctx.GetFrameIndex()], 0);
	}

	bool LiquidSimulation::Update(PassContext& pc, std::vector<GasDomain>& domains) {
		auto& ctx = VulkanContext::Get();
		const uint64_t frame = ctx.GetFrameNumber();
		const uint32_t slot = ctx.GetFrameIndex();
		m_Active.clear();
		if (pc.View.ViewID >= kPreviewFirstView && !pc.View.Simulates) return false;
		for (auto it = m_Pools.begin(); it != m_Pools.end();) {
			if (frame - it->second.LastSeen > kForgetAfter) { Release(it->second); it = m_Pools.erase(it); }
			else ++it;
		}
		if (domains.empty() || pc.Width() < 16 || pc.Height() < 16 || !EnsurePipelines(pc.Pipelines().Set0Layout)) return false;
		BeginSets();

		const VkCommandBuffer cmd = pc.Cmd;
		pc.Frame.Liquid.Ensure(static_cast<VkDeviceSize>(kGasDomainStride) * domains.size(), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
		// (the last view, or frame, may still be reading)
		GpuBarrier(cmd, kDrawing | kCompute | kTransfer | kIndirect, kShader | VK_ACCESS_2_TRANSFER_WRITE_BIT, kCompute | kTransfer | kIndirect, kShader | VK_ACCESS_2_TRANSFER_WRITE_BIT | VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT);
		bool draws = false;
		for (size_t i = 0; i < domains.size(); i++) {
			GasDomain& domain = domains[i];
			const uint32_t most = static_cast<uint32_t>(domain.Data.Liquid[0].w);
			Pool& p = m_Pools[domain.Id];
			p.LastSeen = frame;
			if (!p.Drops.Handle || !(p.Grid == domain.Grid) || p.Most != most) {
				if (p.NoMemory && p.Grid == domain.Grid && p.Most == most) continue;
				const bool made = Create(p, domain.Grid, most);
				if (!made) { Release(p); p = {}; p.Grid = domain.Grid; p.Most = most; p.NoMemory = true; }
				p.LastSeen = frame;
				if (!made) continue;
			}
			p.Grid.CellSize = domain.Grid.CellSize;
			if (p.Fresh || p.Epoch != domain.Epoch) { p.Epoch = domain.Epoch; p.Time = domain.Time - 1.01 * kUnseen; Clear(cmd, p); }
			if (domain.Visible) p.SeenFrame = frame;
			const bool seen = frame - p.SeenFrame <= 1;   // (by any view)
			const bool moves = p.LastFrame != frame;   // (the other views show what the first one did)
			if (moves) {
				if (frame - p.LastFrame > 1 || p.Asleep) p.Obstacles.Forget();
				p.LastFrame = frame;
				ReadBack(p, domain, slot);
			}
			const bool fed = domain.Data.Counts.x > 0;
			if (fed) p.Asleep = false;
			const double pending = domain.Time - p.Time;
			int steps = 0;
			float seconds = 0.0f;
			if (moves && !p.Asleep && pending >= (seen ? kShortest : kUnseen)) {
				steps = pending > kLongest && seen ? 2 : 1;
				seconds = std::min(static_cast<float>(pending) / static_cast<float>(steps), 1.3f * (seen ? kLongest : static_cast<float>(kUnseen)));
				p.Time = domain.Time;
			}
			else if (pending < 0.0 || p.Asleep) p.Time = domain.Time;
			if (p.Asleep) continue;

			if (steps > 0) { p.Obstacles.Update(domain); p.Obstacles.Move(domain, seconds * static_cast<float>(steps), true); }
			else p.Obstacles.Mark(domain);
			domain.Data.Step = glm::vec4(seconds, domain.Grid.CellSize, static_cast<float>(std::fmod(domain.Time, 1000.0)), static_cast<float>(domain.Id % 64) * 7.31f + static_cast<float>(p.Steps % 1024));
			Active active{ &domain, &p, static_cast<uint32_t>(i) * kGasDomainStride, VK_NULL_HANDLE };
			std::memcpy(static_cast<uint8_t*>(pc.Frame.Liquid.Buf.Memory.Mapped) + active.Offset, &domain.Data, sizeof(GPUGasDomain));
			if (steps > 0) {
				active.Set = MakeSet(pc, active, {});
				if (!active.Set) continue;
				for (int s = 0; s < steps; s++) { p.Steps++; if (fed) p.LastFed = p.Steps; Step(pc, active, s == 0); }
				const int solids = domain.Data.Counts.y;
				if (solids > 0) Run(pc, active, Push, { solids, 1, 1 });
				GpuBarrier(cmd, kCompute, VK_ACCESS_2_SHADER_WRITE_BIT, kTransfer, VK_ACCESS_2_TRANSFER_READ_BIT);
				const VkBufferCopy state{ 0, 0, kStateBytes }, pushes{ 0, kStateBytes, kPushBytes };
				vkCmdCopyBuffer(cmd, p.State.Handle, p.Readback[slot].Handle, 1, &state);
				vkCmdCopyBuffer(cmd, p.Pushes.Handle, p.Readback[slot].Handle, 1, &pushes);
				p.ReadbackSolids[slot].clear();
				for (int s = 0; s < solids; s++) p.ReadbackSolids[slot].push_back(domain.Solids[s].Entity);
				p.ReadbackStep[slot] = p.Steps;
			}
			m_Active.push_back(active);
			draws = draws || domain.Visible;
		}
		GpuBarrier(cmd, kCompute | kTransfer, VK_ACCESS_2_SHADER_WRITE_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT, kDrawing | kCompute | kIndirect | VK_PIPELINE_STAGE_2_HOST_BIT,
			VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_HOST_READ_BIT | VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT);
		return draws;
	}

	// ============================================================================
	// DRAWING
	// ============================================================================

	void LiquidSimulation::Draw(PassContext& pc) {
		const VkCommandBuffer cmd = pc.Cmd;
		ViewTargets& vt = pc.Targets;
		vt.EnsureLiquid();
		const uint32_t w = pc.Width(), h = pc.Height();
		const auto bind = [&](VkPipeline pipeline, VkDescriptorSet set, int what, int more = 0) {
			vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
			const VkDescriptorSet sets[2] = { pc.Frame.Set0, set };
			vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_Layout, 0, 2, sets, 0, nullptr);
			const LiquidPassPush push{ glm::ivec4(VulkanContext::Get().HasDepthClipControl() ? 1 : 0, w, h, what), glm::ivec4(more, 0, 0, 0) };
			vkCmdPushConstants(cmd, m_Layout, kStages, 0, sizeof(push), &push);
			pc.Stats.DrawCalls++;
		};
		constexpr VkImageLayout kColor = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, kNear = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
		// The farthest first: each one sees the ones behind it
		for (const Active& a : m_Active) {
			if (!a.Source->Visible) continue;
			const VkRect2D where = OnScreen(*a.Source, pc.View.Projection * pc.View.View, w, h);
			if (where.extent.width == 0) continue;
			const auto obstacles = [&](bool glass) {
				if (!HasObstacles(*a.Source) || (a.Source->Data.Liquid[5].w < 0.99f) != glass) return;
				const VkDescriptorSet set = MakeSet(pc, a, {});
				if (!set) return;
				vt.HDR->Transition(cmd, kColor);
				vt.Entity->Transition(cmd, kColor);
				vt.Depth->Transition(cmd, kNear);
				const VkRenderingAttachmentInfo colors[2] = { Attachment(vt.HDR.get(), kColor, false), Attachment(vt.Entity.get(), kColor, false) }, depth = Attachment(vt.Depth.get(), kNear, false);
				AfterDrawing(cmd);
				BeginPass(cmd, w, h, colors, 2, &depth);
				vkCmdSetScissor(cmd, 0, 1, &where);
				bind(m_Solid, set, 0);
				DrawFullscreen(cmd);
				vkCmdEndRendering(cmd);
				vt.HDR->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
			};
			obstacles(false);
			vt.CopyHDRToSceneColor(cmd);
			vt.CopyDepthToSceneDepth(cmd);
			VulkanTexture2D *distance = vt.LiquidDistance[0].get(), *other = vt.LiquidDistance[1].get(), *nearest = vt.LiquidNearest.get(), *thick = vt.LiquidThickness.get();
			const VkDescriptorSet drops = MakeSet(pc, a, { nullptr, nullptr, vt.SceneDepth.get() }), from = MakeSet(pc, a, { distance, nullptr, vt.SceneDepth.get() }),
				back = MakeSet(pc, a, { other, nullptr, vt.SceneDepth.get() }), surface = MakeSet(pc, a, { distance, thick, vt.SceneDepth.get() });
			if (!drops || !from || !back || !surface) return;

			distance->Transition(cmd, kColor);
			nearest->Transition(cmd, kNear);
			VkRenderingAttachmentInfo color = Attachment(distance, kColor, true), depth = Attachment(nearest, kNear, true);
			color.clearValue.color = {};
			depth.clearValue.depthStencil = { 1.0f, 0 };
			AfterDrawing(cmd);
			BeginPass(cmd, w, h, &color, 1, &depth);
			bind(m_Drops, drops, 0);
			vkCmdDrawIndirect(cmd, a.State->State.Handle, kDrawArgs, 1, 16);
			vkCmdEndRendering(cmd);

			distance->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
			thick->Transition(cmd, kColor);
			color = Attachment(thick, kColor, true);
			color.clearValue.color = {};
			BeginPass(cmd, thick->GetWidth(), thick->GetHeight(), &color, 1, nullptr);
			bind(m_Thickness, from, 1);
			vkCmdDrawIndirect(cmd, a.State->State.Handle, kDrawArgs, 1, 16);
			vkCmdEndRendering(cmd);
			thick->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);

			// A wide round and a narrow one, which takes away the marks of the first
			for (int i = 0; i < 4; i++) {
				VulkanTexture2D* const in = (i & 1) == 0 ? distance : other;
				VulkanTexture2D* const out = (i & 1) == 0 ? other : distance;
				in->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
				BeginColorPass(cmd, out, false);
				vkCmdSetScissor(cmd, 0, 1, &where);
				bind(m_Smooth, (i & 1) == 0 ? from : back, i & 1, i < 2 ? 100 : 45);
				DrawFullscreen(cmd);
				vkCmdEndRendering(cmd);
			}
			distance->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);

			vt.HDR->Transition(cmd, kColor);
			vt.Entity->Transition(cmd, kColor);
			vt.Depth->Transition(cmd, kNear);
			const VkRenderingAttachmentInfo colors[2] = { Attachment(vt.HDR.get(), kColor, false), Attachment(vt.Entity.get(), kColor, false) };
			depth = Attachment(vt.Depth.get(), kNear, false);
			AfterDrawing(cmd);
			BeginPass(cmd, w, h, colors, 2, &depth);
			vkCmdSetScissor(cmd, 0, 1, &where);
			bind(m_Surface, surface, 0);
			DrawFullscreen(cmd);
			vkCmdEndRendering(cmd);
			vt.HDR->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
			obstacles(true);
		}
	}

	void LiquidSimulation::DrawShadow(PassContext& pc, const std::vector<GasDomain>& domains) {
		if (domains.empty() || !EnsurePipelines(pc.Pipelines().Set0Layout)) return;
		BeginSets();
		// (Update writes the same domains in the same places later in this frame)
		pc.Frame.Liquid.Ensure(static_cast<VkDeviceSize>(kGasDomainStride) * domains.size(), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
		for (size_t i = 0; i < domains.size(); i++) {
			const GasDomain& domain = domains[i];
			const auto it = m_Pools.find(domain.Id);
			if (!domain.CastsShadow || domain.Data.Sun.w < 0.0f || it == m_Pools.end()) continue;
			Pool& p = it->second;
			if (!p.Drops.Handle || p.Fresh || p.Asleep || !(p.Grid == domain.Grid)) continue;
			const Active active{ &domain, &p, static_cast<uint32_t>(i) * kGasDomainStride, VK_NULL_HANDLE };
			GPUGasDomain data = domain.Data;
			data.Step = glm::vec4(0.0f, domain.Grid.CellSize, 0.0f, 0.0f);
			std::memcpy(static_cast<uint8_t*>(pc.Frame.Liquid.Buf.Memory.Mapped) + active.Offset, &data, sizeof(data));
			const VkDescriptorSet set = MakeSet(pc, active, {});
			if (!set) return;
			const VkDescriptorSet sets[2] = { pc.Frame.Set0, set };
			vkCmdBindDescriptorSets(pc.Cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_Layout, 0, 2, sets, 0, nullptr);
			vkCmdBindPipeline(pc.Cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_Shadow);
			vkCmdDrawIndirect(pc.Cmd, p.State.Handle, kShadowArgs, 1, 16);
			pc.Stats.DrawCalls++;
			if (!HasObstacles(domain)) continue;
			vkCmdBindPipeline(pc.Cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_SolidShadow);
			vkCmdDraw(pc.Cmd, 36, 1, 0, 0);
			pc.Stats.DrawCalls++;
		}
	}

	bool LiquidSimulation::IsAwake(uint64_t id) const {
		const auto it = m_Pools.find(id);
		return it != m_Pools.end() && !it->second.Asleep;
	}

	glm::ivec2 LiquidSimulation::GetDrops(uint64_t id) const {
		const auto it = m_Pools.find(id);
		return it == m_Pools.end() ? glm::ivec2(0) : glm::ivec2(it->second.Alive, it->second.Most);
	}

	std::vector<LiquidPush> LiquidSimulation::GetPushes(uint64_t id) const {
		const auto it = m_Pools.find(id);
		// (none of a while ago: it stands still, or nobody looks at it)
		return it == m_Pools.end() || it->second.Asleep || VulkanContext::Get().GetFrameNumber() - it->second.PushedFrame > 12 ? std::vector<LiquidPush>{} : it->second.Pushed;
	}

}
