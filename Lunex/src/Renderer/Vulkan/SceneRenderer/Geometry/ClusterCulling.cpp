#include "stpch.h"
#include "ClusterCulling.h"

#include "Renderer/RenderOptions.h"
#include "Renderer/Shadows/ShadowLod.h"
#include "Renderer/Vulkan/SceneRenderer/Passes/PassContext.h"
#include "Renderer/Vulkan/SceneRenderer/Resources/PipelineBuilder.h"
#include "Renderer/Vulkan/SceneRenderer/Resources/ShaderModules.h"
#include "Scene/Camera/CameraData.h"
#include "Log/Log.h"

#include <algorithm>
#include <bit>
#include <cstdlib>
#include <cstring>

namespace Lunex::VulkanScene {

	namespace {
		// = DrawCommand (raster/geometry/clusters.glsl)
		constexpr VkDeviceSize kCommand = sizeof(VkDrawIndexedIndirectCommand) + sizeof(uint32_t);
		constexpr uint32_t kMostCommands = 4u << 20;      // 100 MB: past it, the meshes left are drawn at one of their levels
		constexpr VkDeviceSize kCounters = 12 * sizeof(uint32_t);
		struct CullPush { uint32_t FirstChunk, JobCount, HiddenRoom, Pad; };
		struct PyramidPush { glm::ivec2 Size, From; uint32_t At, FromAt; };
		constexpr uint32_t kBindings = 10;
		constexpr VkPipelineStageFlags2 kCompute = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, kTransfer = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
			kIndirect = VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT, kVertex = VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT;
		constexpr VkAccessFlags2 kShader = VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT;

		void Room(Buffer& b, VkDeviceSize size, VkBufferUsageFlags usage) {
			if (b.Handle && b.Memory.IsValid() && b.Size >= size) return;
			DestroyBuffer(b);
			b = CreateBuffer(std::max<VkDeviceSize>(size + size / 2, 65536), usage | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
		}

		void Fill(DynamicBuffer& b, const void* data, size_t size) {
			b.Ensure(size, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
			std::memcpy(b.Buf.Memory.Mapped, data, size);
		}

		void SetPlanes(ClusterView& v, const glm::mat4& viewProj, int count) {
			const ViewFrustum f = ViewFrustum::FromViewProjection(viewProj);
			v.PlaneCount = count;   // (4: the sides. What is in front of a light's near plane still shadows)
			for (int i = 0; i < count; i++) v.Planes[i] = glm::vec4(f.Planes[i].Normal, f.Planes[i].Distance);
		}
	}

	bool ClusterCulling::IsAvailable() {
		static const bool off = std::getenv("LUNEX_NO_CLUSTERS") != nullptr;   // (to compare)
		return !off && VulkanContext::Get().HasIndirectClusters() && EnsurePipelines();
	}

	bool ClusterCulling::EnsurePipelines() {
		if (m_PyramidNext) return true;
		if (m_Failed) return false;
		m_Failed = true;   // until everything below exists
		constexpr VkShaderStageFlags stage = VK_SHADER_STAGE_COMPUTE_BIT;
		VkDescriptorSetLayoutBinding b[kBindings];
		for (uint32_t i = 0; i < kBindings; i++) b[i] = { i, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, stage, nullptr };
		m_SetLayout = CreateSetLayout(b, kBindings);
		m_Layout = CreatePipelineLayout({ m_SetLayout }, sizeof(CullPush), stage);
		b[0].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
		m_PyramidSetLayout = CreateSetLayout(b, 2);
		m_PyramidLayout = CreatePipelineLayout({ m_PyramidSetLayout }, sizeof(PyramidPush), stage);
		const auto make = [&](const char* file, const char* define, VkPipelineLayout layout) {
			std::vector<const char*> defines{ "COMPUTE" };
			if (define) defines.push_back(define);
			const VkShaderModule cs = CompileModule(RasterShaderSource(file), ShaderStage::Compute, file, defines);
			const VkPipeline p = cs ? CreateComputePipeline(cs, layout) : VK_NULL_HANDLE;
			if (cs) DestroyModule(cs);
			return p;
		};
		m_First = make("geometry/cluster_cull.comp", nullptr, m_Layout);
		m_Again = make("geometry/cluster_cull.comp", "AGAIN", m_Layout);
		m_PyramidFirst = make("geometry/depth_pyramid.comp", "FIRST", m_PyramidLayout);
		const VkPipeline next = make("geometry/depth_pyramid.comp", nullptr, m_PyramidLayout);
		if (!m_First || !m_Again || !m_PyramidFirst || !next) { LNX_LOG_ERROR("Clusters: no pipeline to choose them, meshes are drawn at one of their levels"); return false; }
		m_PyramidNext = next;
		m_Failed = false;
		return true;
	}

	uint32_t ClusterCulling::AddView(const ClusterView& v, bool camera) {
		View g{};
		for (int i = 0; i < v.PlaneCount; i++) g.Planes[i] = v.Planes[i];
		g.Eye = glm::vec4(v.Eye, v.PixelsPerUnit / std::max(v.MaxPixels, 1e-20f));
		g.Info = { v.PlaneCount, v.Orthographic ? 1 : 0, camera ? 1 : 0, 0 };
		m_Views.push_back(g);
		m_Seen.push_back(v);
		return static_cast<uint32_t>(m_Views.size()) - 1;
	}

	void ClusterCulling::AddJobs(std::vector<DrawBatch>& batches, const std::vector<DrawItem>& items, const DrawLists& lists, uint32_t shapes, uint32_t foliage) {
		for (DrawBatch& batch : batches) {
			if (batch.Lod != kLodClusters) continue;
			const GPUMesh& mesh = *items[batch.Item].Mesh;
			const uint32_t view = mesh.BrickAddress ? foliage : shapes;
			const ClusterView& v = m_Seen[view];
			// (a job for its triangles and, if it has them, another for its bricks)
			const uint32_t job = static_cast<uint32_t>(m_Jobs.size());
			const int parts = mesh.BrickAddress ? 2 : 1;
			const size_t before = m_Chunks.size();
			uint64_t rooms[2]{};
			for (uint32_t i = 0; i < batch.Count; i++) {
				const uint32_t slot = batch.FirstInstance + i;
				const glm::mat4& model = lists.Instances[lists.Indices[slot]].Model;
				const float scale = ModelScale(model);
				m_Picked.clear();
				const uint32_t most = RunsInView(*mesh.Runs, model, scale, v, m_Picked);
				uint32_t tested[2]{};
				for (uint32_t run : m_Picked) {
					const uint32_t part = run >= mesh.Runs->VoxelRuns ? 1 : 0;
					tested[part] += mesh.Runs->Runs[run].Count;
					m_Chunks.push_back({ slot, mesh.Runs->Runs[run].First, mesh.Runs->Runs[run].Count, job + part });
				}
				for (int part = 0; part < 2; part++) rooms[part] += std::min(tested[part], most);
			}
			const uint64_t all = (rooms[0] + rooms[1]) * (m_Views[view].Info.z ? 2 : 1);
			if (m_Room + all > kMostCommands) {
				m_Chunks.resize(before);
				batch.Lod = mesh.Lods.Count > 0 ? 0 : kLodFull;
				if (!m_Full) LNX_LOG_WARN("Clusters: more than {0} in a frame, some meshes are drawn at one of their levels", kMostCommands);
				m_Full = true;
				continue;
			}
			for (int part = 0; part < parts; part++) {
				Job j;
				j.Clusters = mesh.ClusterAddress;
				j.First = m_Room;
				j.Capacity = static_cast<uint32_t>(rooms[part]);
				j.FirstAgain = j.First + (m_Views[view].Info.z ? j.Capacity : 0);
				j.View = view;
				m_Room += j.Capacity * (m_Views[view].Info.z ? 2 : 1);
				(part ? batch.VoxelJob : batch.Job) = static_cast<int>(m_Jobs.size());
				m_Jobs.push_back(j);
			}
		}
	}

	void ClusterCulling::Plan(PassContext& pc, DrawLists& lists, const ClusterView& camera, const SunShadowFit* sun, const LocalShadowLayout& layout, const LocalShadowWork& work) {
		m_Jobs.clear(); m_Views.clear(); m_Seen.clear(); m_Chunks.clear();
		m_CameraJobs = m_CameraRoom = m_Room = 0;
		m_Set = VK_NULL_HANDLE;
		const SceneFrameData& data = pc.Resources.Gathered;
		// (ShadowError, 1.5 texels: twice as much as with whole levels (KeyOfCaster), the error counts what happens to the normals
		// too, that a shadow map does not see. 0.5 took 10 ms where this takes 3, and no difference was seen. Foliage more: what
		// goes through a crown is soft, and it is most of what a wood costs)
		const RenderOptions& options = RenderOptions::Get();
		if (!options.ClusterOcclusion) pc.Targets.Pyramid.Valid = false;   // (nothing is hidden by it, now or when it is turned on again)
		const auto any = [](const std::vector<DrawBatch>& batches) { return std::any_of(batches.begin(), batches.end(), [](const DrawBatch& b) { return b.Lod == kLodClusters; }); };
		if (any(lists.Opaque)) {
			// (a mesh of foliage takes one error for its triangles and its bricks: the cut through its hierarchy has to be one)
			ClusterView v = camera;
			v.MaxPixels = camera.MaxPixels * options.ClusterError;
			const uint32_t view = AddView(v, true);
			v.MaxPixels = camera.MaxPixels * options.VoxelError;
			AddJobs(lists.Opaque, data.Draws, lists, view, options.VoxelError != options.ClusterError ? AddView(v, true) : view);
			m_CameraJobs = static_cast<uint32_t>(m_Jobs.size());
			m_CameraRoom = m_Room / 2;
		}
		for (int c = 0; sun && c < sun->Count; c++) {
			if (!any(lists.Sun[c])) continue;
			ClusterView v;
			v.Orthographic = true;
			v.MaxPixels = options.ShadowError * sun->Texel[c];
			if ((v.PlaneCount = sun->ReachPlanes[c]) > 0) std::copy_n(sun->Reach[c], v.PlaneCount, v.Planes);
			else SetPlanes(v, sun->ViewProj[c], 4);
			const uint32_t view = AddView(v, false);
			v.MaxPixels = options.FoliageShadowError * sun->Texel[c];
			AddJobs(lists.Sun[c], data.Casters, lists, view, AddView(v, false));
		}
		const auto tiles = [&](const std::vector<LocalShadowWork::Tile>& planned, std::vector<std::vector<DrawBatch>>& batches) {
			for (size_t t = 0; t < planned.size(); t++) {
				if (!any(batches[t])) continue;
				const LocalShadowLayout::Owner& owner = layout.Owners[planned[t].Index];
				ClusterView v;
				v.Eye = owner.LightPos;
				v.PixelsPerUnit = 1.0f / std::max(owner.TexelSlope, 1e-6f);
				v.MaxPixels = options.ShadowError;
				SetPlanes(v, layout.Tiles[planned[t].Index].VP, 4);
				const uint32_t view = AddView(v, false);
				v.MaxPixels = options.FoliageShadowError;
				AddJobs(batches[t], data.Casters, lists, view, AddView(v, false));
			}
		};
		tiles(work.Static, lists.StaticTiles);
		tiles(work.Moving, lists.MovingTiles);
		if (m_Jobs.empty()) return;

		FrameResources& fr = pc.Frame;
		Room(m_Commands, std::max<VkDeviceSize>(m_Room, 1) * kCommand, VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT);
		Room(m_Counters, kCounters + 2 * m_Jobs.size() * sizeof(uint32_t), VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
		Room(m_Hidden, std::max<VkDeviceSize>(m_CameraRoom, 1) * sizeof(glm::uvec4), 0);
		if (m_Chunks.empty()) m_Chunks.push_back({ 0, 0, 0, 0 });

		ViewTargets& vt = pc.Targets;
		if (!PreparePyramid(vt.Pyramid, vt.Width, vt.Height) || !m_Commands.Memory.IsValid() || !m_Counters.Memory.IsValid() || !m_Hidden.Memory.IsValid()) {
			// (no memory: everything goes back to its levels)
			const auto back = [](std::vector<DrawBatch>& batches, const std::vector<DrawItem>& items) {
				for (DrawBatch& b : batches) {
					if (b.Lod == kLodClusters) b.Lod = items[b.Item].Mesh->Lods.Count > 0 ? 0 : kLodFull;
					b.Job = b.VoxelJob = -1;
				}
			};
			back(lists.Opaque, data.Draws);
			for (auto& cascade : lists.Sun) back(cascade, data.Casters);
			for (auto* tiled : { &lists.StaticTiles, &lists.MovingTiles }) for (auto& tile : *tiled) back(tile, data.Casters);
			m_Jobs.clear();
			m_CameraJobs = 0;
			return;
		}
		const DepthPyramid& p = vt.Pyramid;
		Look looks[2]{};
		for (int i = 0; i < 2; i++) {
			Look& l = looks[i];
			l.View = i ? pc.View.View : p.View;
			l.Proj = i ? pc.View.Projection : p.Proj;
			l.Size = glm::ivec4(p.Size, p.Levels, i || p.Valid ? 1 : 0);
			std::memcpy(l.Levels, p.Offsets, sizeof(l.Levels));
			l.Info = glm::vec4(VulkanContext::Get().HasDepthClipControl() ? 1.0f : 0.0f, 2.0f / static_cast<float>(p.Width), 2.0f / static_cast<float>(p.Height), 0.0f);
		}
		Fill(fr.ClusterJobs, m_Jobs.data(), m_Jobs.size() * sizeof(Job));
		Fill(fr.ClusterViews, m_Views.data(), m_Views.size() * sizeof(View));
		Fill(fr.ClusterChunks, m_Chunks.data(), m_Chunks.size() * sizeof(Chunk));
		Fill(fr.ClusterLooks, looks, sizeof(looks));
	}

	bool ClusterCulling::PreparePyramid(DepthPyramid& p, uint32_t width, uint32_t height) const {
		if (p.Data.Handle && p.Width == width && p.Height == height) return true;
		p.Valid = false;
		p.Width = width;
		p.Height = height;
		p.Size = { static_cast<int>(std::bit_floor(std::max(width, 1u))), static_cast<int>(std::bit_floor(std::max(height, 1u))) };
		uint32_t at = 0;
		p.Levels = 0;
		for (glm::ivec2 s = p.Size; p.Levels < DepthPyramid::kMaxLevels; s = glm::max(s / 2, glm::ivec2(1))) {
			p.Offsets[p.Levels++] = at;
			at += static_cast<uint32_t>(s.x * s.y);
			if (s.x == 1 && s.y == 1) break;
		}
		const VkDeviceSize size = at * sizeof(float);
		if (p.Data.Handle && p.Data.Size >= size) return true;
		DestroyBuffer(p.Data);
		p.Data = CreateBuffer(size, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
		return p.Data.Memory.IsValid();
	}

	void ClusterCulling::Cull(PassContext& pc) {
		if (m_Jobs.empty()) return;
		const VkDevice device = VulkanContext::Get().GetDevice();
		FrameResources& fr = pc.Frame;
		VkDescriptorSetAllocateInfo alloc{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
		alloc.descriptorPool = fr.Pool;
		alloc.descriptorSetCount = 1;
		alloc.pSetLayouts = &m_SetLayout;
		const bool set = vkAllocateDescriptorSets(device, &alloc, &m_Set) == VK_SUCCESS;
		const VkCommandBuffer cmd = pc.Cmd;
		// (the last view, or frame, may still be reading)
		GpuBarrier(cmd, kIndirect | kCompute | kTransfer | kVertex, VK_ACCESS_2_SHADER_WRITE_BIT, kTransfer | kCompute, VK_ACCESS_2_TRANSFER_WRITE_BIT | kShader);
		vkCmdFillBuffer(cmd, m_Counters.Handle, 0, kCounters + 2 * m_Jobs.size() * sizeof(uint32_t), 0);
		const uint32_t one[2] = { 1, 1 };
		GpuBarrier(cmd, kTransfer, VK_ACCESS_2_TRANSFER_WRITE_BIT, kTransfer, VK_ACCESS_2_TRANSFER_WRITE_BIT);
		vkCmdUpdateBuffer(cmd, m_Counters.Handle, sizeof(uint32_t), sizeof(one), one);
		GpuBarrier(cmd, kTransfer, VK_ACCESS_2_TRANSFER_WRITE_BIT, kCompute | kIndirect, kShader | VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT);
		if (!set) { m_Set = VK_NULL_HANDLE; return; }   // (no draws: the counts are 0)

		const VkBuffer buffers[kBindings] = { fr.ClusterJobs.Buf.Handle, fr.ClusterViews.Buf.Handle, fr.ClusterChunks.Buf.Handle, fr.Instances.Buf.Handle, fr.DrawList.Buf.Handle,
			m_Commands.Handle, m_Counters.Handle, m_Hidden.Handle, fr.ClusterLooks.Buf.Handle, pc.Targets.Pyramid.Data.Handle };
		VkDescriptorBufferInfo infos[kBindings];
		VkWriteDescriptorSet writes[kBindings];
		for (uint32_t i = 0; i < kBindings; i++) {
			infos[i] = { buffers[i], 0, VK_WHOLE_SIZE };
			writes[i] = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, m_Set, i, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr, &infos[i], nullptr };
		}
		vkUpdateDescriptorSets(device, kBindings, writes, 0, nullptr);

		vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, m_First);
		vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, m_Layout, 0, 1, &m_Set, 0, nullptr);
		const uint32_t most = VulkanContext::Get().GetProperties().limits.maxComputeWorkGroupCount[0], chunks = static_cast<uint32_t>(m_Chunks.size());
		for (uint32_t first = 0; first < chunks; first += most) {
			const CullPush push{ first, static_cast<uint32_t>(m_Jobs.size()), m_CameraRoom, 0 };
			vkCmdPushConstants(cmd, m_Layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(push), &push);
			vkCmdDispatch(cmd, std::min(most, chunks - first), 1, 1);
		}
		GpuBarrier(cmd, kCompute, VK_ACCESS_2_SHADER_WRITE_BIT, kCompute | kIndirect | kVertex, kShader | VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT);
	}

	void ClusterCulling::BuildPyramid(PassContext& pc, DepthPyramid& p) {
		auto& ctx = VulkanContext::Get();
		const VkCommandBuffer cmd = pc.Cmd;
		VkDescriptorSet set = VK_NULL_HANDLE;
		VkDescriptorSetAllocateInfo alloc{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
		alloc.descriptorPool = pc.Frame.Pool;
		alloc.descriptorSetCount = 1;
		alloc.pSetLayouts = &m_PyramidSetLayout;
		p.Valid = vkAllocateDescriptorSets(ctx.GetDevice(), &alloc, &set) == VK_SUCCESS;
		if (!p.Valid) { vkCmdFillBuffer(cmd, p.Data.Handle, 0, VK_WHOLE_SIZE, 0x3F800000u); return; }   // (1.0: nothing is hidden)
		const VkDescriptorImageInfo image{ ctx.GetSampler(VK_FILTER_NEAREST, VK_SAMPLER_MIPMAP_MODE_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE),
			pc.Targets.Depth->GetView(), VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL };
		const VkDescriptorBufferInfo buffer{ p.Data.Handle, 0, VK_WHOLE_SIZE };
		const VkWriteDescriptorSet writes[2] = {
			{ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 0, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &image, nullptr, nullptr },
			{ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 1, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr, &buffer, nullptr },
		};
		vkUpdateDescriptorSets(ctx.GetDevice(), 2, writes, 0, nullptr);
		vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, m_PyramidLayout, 0, 1, &set, 0, nullptr);
		glm::ivec2 from(static_cast<int>(p.Width), static_cast<int>(p.Height)), size = p.Size;
		for (int i = 0; i < p.Levels; i++) {
			if (i < 2) vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, i == 0 ? m_PyramidFirst : m_PyramidNext);
			const PyramidPush push{ size, from, p.Offsets[i], i ? p.Offsets[i - 1] : 0u };
			vkCmdPushConstants(cmd, m_PyramidLayout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(push), &push);
			vkCmdDispatch(cmd, (static_cast<uint32_t>(size.x) + 7) / 8, (static_cast<uint32_t>(size.y) + 7) / 8, 1);
			GpuBarrier(cmd, kCompute, VK_ACCESS_2_SHADER_WRITE_BIT, kCompute, kShader);
			from = size;
			size = glm::max(size / 2, glm::ivec2(1));
		}
		p.View = pc.View.View;
		p.Proj = pc.View.Projection;
	}

	void ClusterCulling::CullAgain(PassContext& pc) {
		if (!HasCameraWork() || !m_Set) return;
		const VkCommandBuffer cmd = pc.Cmd;
		pc.Targets.Depth->Transition(cmd, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);
		// (the first go read the pyramid of the last frame)
		GpuBarrier(cmd, kCompute | kIndirect, VK_ACCESS_2_SHADER_WRITE_BIT, kCompute | kTransfer, kShader | VK_ACCESS_2_TRANSFER_WRITE_BIT);
		BuildPyramid(pc, pc.Targets.Pyramid);
		GpuBarrier(cmd, kCompute | kTransfer, VK_ACCESS_2_SHADER_WRITE_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT, kCompute | kIndirect, kShader | VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT);
		vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, m_Again);
		vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, m_Layout, 0, 1, &m_Set, 0, nullptr);
		const CullPush push{ 0, static_cast<uint32_t>(m_Jobs.size()), m_CameraRoom, 0 };
		vkCmdPushConstants(cmd, m_Layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(push), &push);
		vkCmdDispatchIndirect(cmd, m_Counters.Handle, 0);
		GpuBarrier(cmd, kCompute, VK_ACCESS_2_SHADER_WRITE_BIT, kIndirect | kVertex | kTransfer, VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT | VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_TRANSFER_READ_BIT);
	}

	void ClusterCulling::Finish(PassContext& pc) {
		if (m_Jobs.empty()) return;
		FrameResources& fr = pc.Frame;
		if (!fr.ClusterReadback.Handle) fr.ClusterReadback = CreateHostBuffer(kCounters, VK_BUFFER_USAGE_TRANSFER_DST_BIT);
		if (!fr.ClusterReadback.Memory.IsValid()) return;
		GpuBarrier(pc.Cmd, kCompute, VK_ACCESS_2_SHADER_WRITE_BIT, kTransfer, VK_ACCESS_2_TRANSFER_READ_BIT);
		const VkBufferCopy copy{ 0, 0, kCounters };
		vkCmdCopyBuffer(pc.Cmd, m_Counters.Handle, fr.ClusterReadback.Handle, 1, &copy);
		GpuBarrier(pc.Cmd, kTransfer, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_HOST_BIT, VK_ACCESS_2_HOST_READ_BIT);
		fr.ClusterPending = true;
	}

	void ClusterCulling::ReadStatistics(PassContext& pc) {
		FrameResources& fr = pc.Frame;
		if (!fr.ClusterPending) return;
		fr.ClusterPending = false;
		uint32_t counters[kCounters / sizeof(uint32_t)];
		std::memcpy(counters, fr.ClusterReadback.Memory.Mapped, kCounters);
		pc.Stats.Triangles += counters[4];
		pc.Stats.Clusters = counters[6];
		pc.Stats.ShadowClusters = counters[7];
		pc.Stats.HiddenClusters = counters[10];
		if (counters[8]) LNX_LOG_WARN("Clusters: {0} did not fit and were not drawn", counters[8]);
	}

	void ClusterCulling::Draw(VkCommandBuffer cmd, const GPUMesh& mesh, int job, bool again) const {
		const Job& j = m_Jobs[static_cast<size_t>(job)];
		if (j.Capacity == 0) return;
		const VkDeviceSize zero = 0;
		vkCmdBindVertexBuffers(cmd, 0, 1, &mesh.Vertices.Handle, &zero);
		vkCmdBindIndexBuffer(cmd, mesh.ClusterIndices.Handle, 0, VK_INDEX_TYPE_UINT32);
		const VkDeviceSize count = kCounters + (static_cast<VkDeviceSize>(job) + (again ? m_Jobs.size() : 0)) * sizeof(uint32_t);
		vkCmdDrawIndexedIndirectCount(cmd, m_Commands.Handle, (again ? j.FirstAgain : j.First) * kCommand, m_Counters.Handle, count, j.Capacity, static_cast<uint32_t>(kCommand));
	}

	void ClusterCulling::PushVoxels(const PassContext& pc, const GPUMesh& mesh, PushData push) {
		const VkDeviceAddress at[2] = { mesh.BrickAddress, mesh.VoxelAddress };
		push.Model = glm::mat4(0.0f);
		std::memcpy(&push.Model, at, sizeof(at));
		push.Skinned = VulkanContext::Get().HasDepthClipControl() ? 1 : 0;
		PushDraw(pc, push);
	}

	VkDeviceAddress ClusterCulling::CommandsOf(int job, bool again) const {
		VkBufferDeviceAddressInfo info{ VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO };
		info.buffer = m_Commands.Handle;
		const Job& j = m_Jobs[static_cast<size_t>(job)];
		return vkGetBufferDeviceAddress(VulkanContext::Get().GetDevice(), &info) + (again ? j.FirstAgain : j.First) * kCommand;
	}

}
