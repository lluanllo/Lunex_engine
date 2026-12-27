#include "stpch.h"
#include "ProbeVolume.h"

#include "Renderer/Vulkan/SceneRenderer/Resources/ShaderModules.h"
#include "Renderer/Vulkan/SceneRenderer/Resources/PipelineBuilder.h"
#include "Renderer/Vulkan/VulkanPathTracer.h"
#include "Log/Log.h"

#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <climits>
#include <cstring>

namespace Lunex::VulkanScene {

	namespace {
		constexpr int kIrradianceTile = 8, kDistanceTile = 16;     // texels per probe (raster/lib/probes.glsl)
		constexpr uint32_t kMaxRays = 256;                         // gi/probe_update.comp
		constexpr uint32_t kMaxBudget = 4096;
		constexpr VkDeviceSize kPointsHeader = sizeof(glm::mat4) + sizeof(glm::ivec4);
		constexpr int kCascadeSlots = ProbeVolume::kGridX * ProbeVolume::kGridY * ProbeVolume::kGridZ;
		constexpr int kSlots = kCascadeSlots * ProbeVolume::kCascades;   // cascade c: slots [c, c + 1) * kCascadeSlots
		const glm::ivec3 kGrid{ ProbeVolume::kGridX, ProbeVolume::kGridY, ProbeVolume::kGridZ };
		const glm::ivec3 kNoCell{ INT_MIN };
		constexpr uint8_t kSettled = 32;       // updates that leave no noise to see
		const glm::ivec3 kNear{ 12, 6, 12 };   // probes in front of the camera updated more often
		constexpr float kAhead = 4.0f;         // how far its middle is from the camera, in cells

		struct UpdatePush { glm::vec4 A; glm::ivec4 Grid; };

		glm::ivec3 FloorDiv(const glm::vec3& p, float spacing) { return glm::ivec3(glm::floor(p / spacing)); }
		glm::ivec3 Mod(const glm::ivec3& a, const glm::ivec3& m) { return ((a % m) + m) % m; }

		// Uniform random rotation (Shoemake), new every update so the rays cover the sphere over time
		glm::mat4 RandomTurn(uint64_t frame) {
			auto hash = [](uint32_t x) { x ^= x >> 16; x *= 0x7feb352dU; x ^= x >> 15; x *= 0x846ca68bU; x ^= x >> 16; return x; };
			const uint32_t seed = hash(static_cast<uint32_t>(frame) * 0x9E3779B9U + 0x1234567U);
			const float u1 = (hash(seed) & 0xFFFFFF) / 16777216.0f, u2 = (hash(seed + 1) & 0xFFFFFF) / 16777216.0f, u3 = (hash(seed + 2) & 0xFFFFFF) / 16777216.0f;
			const float a = std::sqrt(1.0f - u1), b = std::sqrt(u1);
			const float t2 = 6.2831853f * u2, t3 = 6.2831853f * u3;
			return glm::mat4_cast(glm::quat(b * std::cos(t3), a * std::sin(t2), a * std::cos(t2), b * std::sin(t3)));
		}
	}

	glm::ivec3 ProbeVolume::CellOfSlot(int slot) const {
		const int cascade = slot / kCascadeSlots, local = slot % kCascadeSlots;
		const glm::ivec3 s(local % kGrid.x, (local / kGrid.x) % kGrid.y, local / (kGrid.x * kGrid.y));
		return m_First[cascade] + Mod(s - m_First[cascade], kGrid);
	}

	float ProbeVolume::SpacingOf(int slot) const {
		return m_Settings.Spacing * static_cast<float>(1 << (slot / kCascadeSlots));
	}

	void ProbeVolume::Place(const glm::vec3& camera, const glm::vec3& forward, const ProbeSettings& settings, FrameUBO& ubo) {
		ProbeSettings s = settings;
		s.Spacing = std::max(s.Spacing, 0.1f);
		s.Rays = std::clamp(s.Rays, 32u, kMaxRays);
		s.Budget = std::clamp(s.Budget, 32u, kMaxBudget);
		s.Bounces = std::clamp(s.Bounces, 1u, 8u);
		s.Hysteresis = std::clamp(s.Hysteresis, 0.0f, 0.99f);
		if (s.Spacing != m_Settings.Spacing || m_SlotCell.empty()) {
			// Other cells: everything the probes hold is wrong
			m_SlotCell.assign(kSlots, kNoCell);
			m_Updates.assign(kSlots, 0);
			m_StatesCleared = false;
			m_Updated = false;
		}
		m_Settings = s;
		for (int c = 0; c < kCascades; c++) m_First[c] = FloorDiv(camera, s.Spacing * static_cast<float>(1 << c)) - kGrid / 2;
		PickBatch(camera, forward);
		if (!m_Updated) return;
		ubo.ProbeGrid = glm::vec4(glm::vec3(kGrid), 1.0f);
		for (int c = 0; c < kCascades; c++) ubo.ProbeOrigin[c] = glm::vec4(glm::vec3(m_First[c]), s.Spacing * static_cast<float>(1 << c));
		ubo.ProbeParams = glm::vec4(static_cast<float>(kAtlasColumns), 0.2f, 0.3f, 0.0f);
	}

	void ProbeVolume::PickBatch(const glm::vec3& camera, const glm::vec3& forward) {
		m_Batch.clear();
		const size_t budget = std::min<size_t>(m_Settings.Budget, kSlots);
		std::vector<bool> picked(kSlots, false);
		// Slots that hold another cell than the grid wants there: nearest the camera first (in cells of their
		// cascade: a coarse cascade's probes count as near as fine ones at the same place in their grid)
		std::vector<std::pair<float, int>> stale, young;
		for (int slot = 0; slot < kSlots; slot++) {
			const glm::ivec3 cell = CellOfSlot(slot);
			const bool holds = m_SlotCell[slot] == cell;
			if (holds && m_Updates[slot] >= kSettled) continue;
			const float spacing = SpacingOf(slot);
			const glm::vec3 d = ((glm::vec3(cell) + 0.5f) * spacing - camera) / spacing - forward * kAhead;
			(holds ? young : stale).push_back({ glm::dot(d, d), slot });
		}
		const auto nearest = [](std::vector<std::pair<float, int>>& list, size_t count) {
			if (list.size() <= count) return;
			std::nth_element(list.begin(), list.begin() + count, list.end());
			list.resize(count);
		};
		nearest(stale, budget);
		for (const auto& s : stale) { m_Batch.push_back(s.second); picked[s.second] = true; }
		// Then the light changes: half of the rest for the box in front of the camera (finest cascade), a quarter for the probes
		// that are still noisy, what is left for every slot in turn
		const int nearCount = kNear.x * kNear.y * kNear.z;
		const glm::ivec3 nearFirst = FloorDiv(camera + forward * (kAhead * m_Settings.Spacing), m_Settings.Spacing) - kNear / 2;
		const size_t nearBudget = m_Batch.size() + (budget - m_Batch.size()) / 2;
		for (int tries = 0; m_Batch.size() < nearBudget && tries < nearCount; tries++) {
			const int i = static_cast<int>(m_NearCursor);
			m_NearCursor = (m_NearCursor + 1) % nearCount;
			const glm::ivec3 cell = nearFirst + glm::ivec3(i % kNear.x, (i / kNear.x) % kNear.y, i / (kNear.x * kNear.y));
			const glm::ivec3 s = Mod(cell, kGrid);
			const int slot = s.x + kGrid.x * (s.y + kGrid.y * s.z);
			if (!picked[slot]) { m_Batch.push_back(slot); picked[slot] = true; }
		}
		nearest(young, (budget - m_Batch.size()) / 2);
		for (const auto& s : young) if (!picked[s.second]) { m_Batch.push_back(s.second); picked[s.second] = true; }
		for (int tries = 0; m_Batch.size() < budget && tries < kSlots; tries++) {
			const int slot = static_cast<int>(m_Cursor);
			m_Cursor = (m_Cursor + 1) % kSlots;
			if (!picked[slot]) { m_Batch.push_back(slot); picked[slot] = true; }
		}
	}

	bool ProbeVolume::EnsureResources() {
		if (m_Pipeline) return true;
		if (m_Failed) return false;
		m_Failed = true;   // until everything below exists
		const VkDevice dev = VulkanContext::Get().GetDevice();
		const VkDescriptorSetLayoutBinding b[6] = {
			{ 0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr },
			{ 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr },
			{ 2, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr },
			{ 3, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr },
			{ 4, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr },
			{ 5, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr },
		};
		m_SetLayout = CreateSetLayout(b, 6);
		m_Layout = CreatePipelineLayout({ m_SetLayout }, sizeof(UpdatePush), VK_SHADER_STAGE_COMPUTE_BIT);
		VkShaderModule cs = CompileModule(RasterShaderSource("gi/probe_update.comp"), ShaderStage::Compute, "probe_update.comp");
		VkPipeline pipeline = CreateComputePipeline(cs, m_Layout);
		DestroyModule(cs);
		if (!pipeline) { LNX_LOG_ERROR("Light probes: no update pipeline, raster views keep the environment light"); return false; }

		const VkDescriptorPoolSize sizes[2] = { { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 3 * kFramesInFlight }, { VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 3 * kFramesInFlight } };
		VkDescriptorPoolCreateInfo pool{ VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };
		pool.maxSets = kFramesInFlight;
		pool.poolSizeCount = 2;
		pool.pPoolSizes = sizes;
		vkCreateDescriptorPool(dev, &pool, nullptr, &m_Pool);
		VkDescriptorSetLayout layouts[kFramesInFlight];
		for (auto& l : layouts) l = m_SetLayout;
		VkDescriptorSetAllocateInfo alloc{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
		alloc.descriptorPool = m_Pool;
		alloc.descriptorSetCount = kFramesInFlight;
		alloc.pSetLayouts = layouts;
		if (vkAllocateDescriptorSets(dev, &alloc, m_Sets) != VK_SUCCESS) return false;

		const uint32_t rows = (kSlots + kAtlasColumns - 1) / kAtlasColumns;
		auto atlas = [&](int tile, RHI::TextureFormat format) {
			RHI::TextureDesc desc = RHI::TextureDesc::RenderTarget(kAtlasColumns * tile, rows * tile, format);
			desc.IsStorage = true;
			return CreateRef<VulkanTexture2D>(desc);
		};
		m_Irradiance = atlas(kIrradianceTile, RHI::TextureFormat::RGBA16F);
		m_Radiance = atlas(kIrradianceTile, RHI::TextureFormat::RGBA16F);
		m_Distance = atlas(kDistanceTile, RHI::TextureFormat::RG16F);
		m_States = CreateBuffer(kSlots * 2 * sizeof(glm::vec4), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
		for (Buffer& p : m_Points) p = CreateHostBuffer(kPointsHeader + kMaxBudget * sizeof(glm::vec4), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
		m_Pipeline = pipeline;
		m_Failed = false;
		return true;
	}

	VkDescriptorSet ProbeVolume::WriteSet(uint32_t frame) {
		const VkDescriptorBufferInfo bufs[3] = { { m_Points[frame].Handle, 0, VK_WHOLE_SIZE }, { m_Rays.Handle, 0, VK_WHOLE_SIZE }, { m_States.Handle, 0, VK_WHOLE_SIZE } };
		const VkDescriptorImageInfo images[3] = {
			{ VK_NULL_HANDLE, m_Irradiance->GetView(), VK_IMAGE_LAYOUT_GENERAL },
			{ VK_NULL_HANDLE, m_Distance->GetView(), VK_IMAGE_LAYOUT_GENERAL },
			{ VK_NULL_HANDLE, m_Radiance->GetView(), VK_IMAGE_LAYOUT_GENERAL },
		};
		const VkDescriptorSet set = m_Sets[frame];
		const VkWriteDescriptorSet writes[6] = {
			{ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 0, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr, &bufs[0], nullptr },
			{ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 1, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr, &bufs[1], nullptr },
			{ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 2, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &images[0], nullptr, nullptr },
			{ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 3, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &images[1], nullptr, nullptr },
			{ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 4, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &images[2], nullptr, nullptr },
			{ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 5, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr, &bufs[2], nullptr },
		};
		vkUpdateDescriptorSets(VulkanContext::Get().GetDevice(), 6, writes, 0, nullptr);
		return set;
	}

	ProbeTraceRequest ProbeVolume::BeginTrace(VkCommandBuffer cmd) {
		m_TraceSet = VK_NULL_HANDLE;
		if (m_Batch.empty() || !EnsureResources()) return {};
		const uint32_t frame = VulkanContext::Get().GetFrameIndex();
		const uint32_t count = static_cast<uint32_t>(m_Batch.size());
		const uint32_t rays = m_Settings.Rays;
		const VkDeviceSize raysSize = static_cast<VkDeviceSize>(count) * rays * sizeof(glm::vec4);
		if (m_Rays.Size < raysSize) {
			DestroyBuffer(m_Rays);
			m_Rays = CreateBuffer(raysSize, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
		}

		// The batch: rotation of the rays, counts, then a point per probe (w = its slot)
		uint8_t* mapped = static_cast<uint8_t*>(m_Points[frame].Memory.Mapped);
		const glm::mat4 turn = RandomTurn(m_Frame);
		const glm::ivec4 info(static_cast<int>(count), static_cast<int>(rays), static_cast<int>(m_Frame & 0x7FFFFFFF), static_cast<int>(m_Settings.Bounces));
		std::memcpy(mapped, &turn, sizeof(turn));
		std::memcpy(mapped + sizeof(turn), &info, sizeof(info));
		glm::vec4* points = reinterpret_cast<glm::vec4*>(mapped + kPointsHeader);
		for (uint32_t i = 0; i < count; i++)
			points[i] = glm::vec4((glm::vec3(CellOfSlot(m_Batch[i])) + 0.5f) * SpacingOf(m_Batch[i]), static_cast<float>(m_Batch[i]));

		// The last update read the rays and wrote the states
		GpuBarrier(cmd, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT,
			VK_PIPELINE_STAGE_2_RAY_TRACING_SHADER_BIT_KHR | VK_PIPELINE_STAGE_2_TRANSFER_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
			VK_ACCESS_2_SHADER_WRITE_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT | VK_ACCESS_2_SHADER_READ_BIT);
		if (!m_StatesCleared) {
			vkCmdFillBuffer(cmd, m_States.Handle, 0, VK_WHOLE_SIZE, 0);
			GpuBarrier(cmd, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
				VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT);
			m_StatesCleared = true;
		}
		// The points where the slots' probes moved to, then the rays
		for (VulkanTexture2D* t : { m_Irradiance.get(), m_Distance.get(), m_Radiance.get() }) t->Transition(cmd, VK_IMAGE_LAYOUT_GENERAL);
		const VkDescriptorSet set = WriteSet(frame);
		vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, m_Pipeline);
		vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, m_Layout, 0, 1, &set, 0, nullptr);
		UpdatePush push{ glm::vec4(m_Settings.Spacing, m_Settings.Hysteresis, m_Settings.Spacing * 2.0f, 1.0f), glm::ivec4(kGrid, kAtlasColumns) };
		vkCmdPushConstants(cmd, m_Layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(push), &push);
		vkCmdDispatch(cmd, (count + 255) / 256, 1, 1);
		GpuBarrier(cmd, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_WRITE_BIT, VK_PIPELINE_STAGE_2_RAY_TRACING_SHADER_BIT_KHR, VK_ACCESS_2_SHADER_READ_BIT);
		m_TraceSet = set;
		return { m_Points[frame].Handle, m_Rays.Handle, count, rays };
	}

	void ProbeVolume::EndTrace(VkCommandBuffer cmd, bool traced) {
		if (!m_TraceSet) return;
		if (traced) {
			for (int slot : m_Batch) {
				const glm::ivec3 cell = CellOfSlot(slot);
				m_Updates[slot] = m_SlotCell[slot] == cell ? static_cast<uint8_t>(std::min<int>(m_Updates[slot] + 1, kSettled)) : 1;
				m_SlotCell[slot] = cell;
			}
			// Rays into the tiles (the tracer left its own pipeline bound)
			vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, m_Pipeline);
			vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, m_Layout, 0, 1, &m_TraceSet, 0, nullptr);
			const UpdatePush push{ glm::vec4(m_Settings.Spacing, m_Settings.Hysteresis, m_Settings.Spacing * 2.0f, 0.0f), glm::ivec4(kGrid, kAtlasColumns) };
			vkCmdPushConstants(cmd, m_Layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(push), &push);
			vkCmdDispatch(cmd, static_cast<uint32_t>(m_Batch.size()), 1, 1);
			GpuBarrier(cmd, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT);
			m_Frame++;
			m_Updated = true;
		}
		for (VulkanTexture2D* t : { m_Irradiance.get(), m_Distance.get(), m_Radiance.get() }) t->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		m_TraceSet = VK_NULL_HANDLE;
	}

}
