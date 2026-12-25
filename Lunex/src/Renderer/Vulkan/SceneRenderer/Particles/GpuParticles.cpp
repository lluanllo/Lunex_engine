#include "stpch.h"
#include "GpuParticles.h"

#include "Renderer/Vulkan/SceneRenderer/Passes/PassContext.h"
#include "Renderer/Vulkan/SceneRenderer/Resources/PipelineBuilder.h"
#include "Renderer/Vulkan/SceneRenderer/Resources/ShaderModules.h"
#include "Log/Log.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace Lunex::VulkanScene {

	namespace {
		// raster/particles/common.glsl
		constexpr uint32_t kBins = 16384, kBlocks = kBins / 256, kGroup = 64, kBindings = 9;
		constexpr uint32_t kBlockGroup = 32;   // blocks a group of prefix.comp adds up
		constexpr VkDeviceSize kAliveOffset = 16, kWorkSize = (8 + kBlocks + kBins) * sizeof(uint32_t);
		constexpr VkDeviceSize kParticleSize = 3 * sizeof(glm::vec4);
		constexpr uint64_t kForgetAfter = 300;   // frames without being drawn
		constexpr float kJump = 150.0f;          // units per second: an emitter that goes faster was put somewhere else

		constexpr VkPipelineStageFlags2 kCompute = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, kTransfer = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
		constexpr VkPipelineStageFlags2 kDraw = VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT | VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT;
		constexpr VkAccessFlags2 kShader = VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT;

		// Noise that repeats every 256 pixels: five octaves of value noise
		Ref<VulkanTexture2D> MakeNoise() {
			constexpr int N = 256;
			std::vector<uint32_t> pixels(N * N);
			const auto lattice = [](int x, int y, int period, uint32_t octave) {
				uint32_t h = static_cast<uint32_t>(x % period) * 374761393u + static_cast<uint32_t>(y % period) * 668265263u + octave * 2246822519u;
				h = (h ^ (h >> 13)) * 1274126177u;
				return static_cast<float>((h ^ (h >> 16)) & 0xFFFF) / 65535.0f;
			};
			for (int y = 0; y < N; y++)
				for (int x = 0; x < N; x++) {
					float sum = 0.0f, weight = 0.5f;
					for (uint32_t o = 0; o < 5; o++, weight *= 0.5f) {
						const int period = 8 << o, cell = N / period;
						const int cx = x / cell, cy = y / cell;
						float fx = static_cast<float>(x % cell) / cell, fy = static_cast<float>(y % cell) / cell;
						fx = fx * fx * (3.0f - 2.0f * fx); fy = fy * fy * (3.0f - 2.0f * fy);
						sum += weight * glm::mix(glm::mix(lattice(cx, cy, period, o), lattice(cx + 1, cy, period, o), fx),
							glm::mix(lattice(cx, cy + 1, period, o), lattice(cx + 1, cy + 1, period, o), fx), fy);
					}
					// (the sum stays near its middle: stretched over the whole range)
					const uint32_t v = static_cast<uint32_t>(std::clamp((sum / 0.96875f - 0.5f) * 1.8f + 0.5f, 0.0f, 1.0f) * 255.0f);
					pixels[y * N + x] = v | v << 8 | v << 16 | 0xFF000000u;
				}
			RHI::TextureDesc desc(N, N, RHI::TextureFormat::RGBA8);
			desc.GenerateMipmaps = true;
			return CreateRef<VulkanTexture2D>(desc, pixels.data(), pixels.size() * sizeof(uint32_t));
		}
	}

	bool GpuParticles::EnsurePipelines(VkDescriptorSetLayout frameLayout) {
		if (m_Looks[Additive]) return true;
		if (m_Failed) return false;
		m_Failed = true;   // until everything below exists
		constexpr VkShaderStageFlags all = VK_SHADER_STAGE_COMPUTE_BIT | VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
		VkDescriptorSetLayoutBinding b[kBindings];
		for (uint32_t i = 0; i < kBindings; i++)
			b[i] = { i, i < 6 ? VK_DESCRIPTOR_TYPE_STORAGE_BUFFER : VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, all, nullptr };
		m_SetLayout = CreateSetLayout(b, kBindings);
		m_Layout = CreatePipelineLayout({ frameLayout, m_SetLayout }, sizeof(glm::ivec4), all);

		VkPipeline steps[kSteps] = {}, looks[kLooks] = {};
		const char* files[kSteps] = { "particles/simulate.comp", "particles/arrange.comp", "particles/prefix.comp", "particles/scatter.comp" };
		for (int i = 0; i < kSteps; i++) {
			VkShaderModule cs = CompileModule(RasterShaderSource(files[i]), ShaderStage::Compute, files[i], { "COMPUTE" });
			if (cs) { steps[i] = CreateComputePipeline(cs, m_Layout); DestroyModule(cs); }
			if (!steps[i]) { LNX_LOG_ERROR("GPU particles: no pipeline for {0}, they are not drawn", files[i]); return false; }
		}
		PipelineDesc d;
		d.VS = CompileModule(RasterShaderSource("particles/sprite.vert"), ShaderStage::Vertex, "particles/sprite.vert");
		d.FS = CompileModule(RasterShaderSource("particles/sprite.frag"), ShaderStage::Fragment, "particles/sprite.frag");
		d.Topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
		d.Colors = { kHDRFormat, kEntityFormat };
		d.WriteEntity = true;
		d.Depth = kDepthFormat;
		d.DepthTest = true;
		d.DepthCompare = VK_COMPARE_OP_LESS_OR_EQUAL;
		d.ClipControl = true;
		d.Layout = m_Layout;
		constexpr Blend blends[kLooks] = { Blend::Alpha, Blend::Premultiplied, Blend::AdditiveAlpha };
		for (int i = 0; i < kLooks && d.VS && d.FS; i++) { d.BlendMode = blends[i]; looks[i] = CreatePipeline(d); }
		if (d.VS) DestroyModule(d.VS);
		if (d.FS) DestroyModule(d.FS);
		for (VkPipeline p : looks) if (!p) { LNX_LOG_ERROR("GPU particles: no pipeline for the sprites, they are not drawn"); return false; }
		m_Noise = MakeNoise();
		std::copy(std::begin(steps), std::end(steps), m_Steps);
		std::copy(std::begin(looks), std::end(looks), m_Looks);
		m_Failed = false;
		return true;
	}

	void GpuParticles::Release(Emitter& e) {
		for (Buffer* b : { &e.Particles, &e.Order, &e.Work, &e.Keys, &e.Light }) DestroyBuffer(*b);
		for (Buffer& b : e.AliveReadback) DestroyBuffer(b);
	}

	void GpuParticles::EnsureBuffers(Emitter& e, uint32_t capacity) {
		if (!e.Work.Handle) {
			constexpr VkBufferUsageFlags usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
			e.Work = CreateBuffer(kWorkSize, usage, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
			for (Buffer& b : e.AliveReadback) b = CreateHostBuffer(sizeof(uint32_t), VK_BUFFER_USAGE_TRANSFER_DST_BIT);
		}
		if (e.Ring.GetCapacity() == capacity) return;
		e.Ring.Reset(capacity);
		// (in steps of a quarter more: dragging the limit in the inspector does not ask for memory every frame)
		if (capacity <= e.Allocated && (capacity > e.Allocated / 4 || e.Allocated < 16384)) return;
		uint32_t size = 1024;
		while (size < capacity) size += size / 4;
		for (Buffer* b : { &e.Particles, &e.Order, &e.Keys, &e.Light }) DestroyBuffer(*b);
		const auto make = [&](VkDeviceSize each) { return CreateBuffer(size * each, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT); };
		e.Particles = make(kParticleSize);
		e.Order = make(sizeof(uint32_t));
		e.Keys = make(sizeof(uint32_t));
		e.Light = make(sizeof(glm::vec4));
		e.Allocated = size;
	}

	VkDescriptorSet GpuParticles::MakeSet(PassContext& pc, const Emitter& e, VulkanTexture2D* sprite) const {
		auto& ctx = VulkanContext::Get();
		VkDescriptorSet set = VK_NULL_HANDLE;
		VkDescriptorSetAllocateInfo alloc{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
		alloc.descriptorPool = pc.Frame.Pool;
		alloc.descriptorSetCount = 1;
		alloc.pSetLayouts = &m_SetLayout;
		if (vkAllocateDescriptorSets(ctx.GetDevice(), &alloc, &set) != VK_SUCCESS) return VK_NULL_HANDLE;
		const VkDescriptorBufferInfo buffers[6] = {
			{ pc.Frame.Emitters.Buf.Handle, 0, VK_WHOLE_SIZE }, { e.Particles.Handle, 0, VK_WHOLE_SIZE }, { e.Order.Handle, 0, VK_WHOLE_SIZE },
			{ e.Work.Handle, 0, VK_WHOLE_SIZE }, { e.Keys.Handle, 0, VK_WHOLE_SIZE }, { e.Light.Handle, 0, VK_WHOLE_SIZE } };
		const VkDescriptorImageInfo images[3] = {
			{ ctx.GetSampler(VK_FILTER_NEAREST, VK_SAMPLER_MIPMAP_MODE_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE), pc.Targets.Depth->GetView(), VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL },
			{ ctx.GetSampler(VK_FILTER_LINEAR, VK_SAMPLER_MIPMAP_MODE_LINEAR, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE), (sprite ? sprite : pc.Resources.White.get())->GetView(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL },
			{ ctx.GetSampler(VK_FILTER_LINEAR, VK_SAMPLER_MIPMAP_MODE_LINEAR, VK_SAMPLER_ADDRESS_MODE_REPEAT), m_Noise->GetView(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL } };
		VkWriteDescriptorSet writes[kBindings];
		for (uint32_t i = 0; i < kBindings; i++) {
			const bool buffer = i < 6;
			writes[i] = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, i, 0, 1, buffer ? VK_DESCRIPTOR_TYPE_STORAGE_BUFFER : VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
				buffer ? nullptr : &images[i - 6], buffer ? &buffers[i] : nullptr, nullptr };
		}
		vkUpdateDescriptorSets(ctx.GetDevice(), kBindings, writes, 0, nullptr);
		return set;
	}

	bool GpuParticles::Update(PassContext& pc, const std::vector<ParticleEmitter>& emitters) {
		auto& ctx = VulkanContext::Get();
		const uint64_t frame = ctx.GetFrameNumber();
		const uint32_t slot = ctx.GetFrameIndex();
		m_Active.clear();
		for (auto it = m_Emitters.begin(); it != m_Emitters.end();) {
			if (frame - it->second.LastSeen > kForgetAfter) { Release(it->second); it = m_Emitters.erase(it); }
			else ++it;
		}
		if (emitters.empty() || pc.Width() < 16 || pc.Height() < 16 || !EnsurePipelines(pc.Pipelines().Set0Layout)) return false;

		// ---- What each emitter does this frame ----
		m_Upload.clear();
		for (const ParticleEmitter& source : emitters) {
			Emitter& e = m_Emitters[source.Id];
			if (e.Epoch != source.Epoch) { e.Ring.Reset(0); e.Epoch = source.Epoch; }
			EnsureBuffers(e, source.Capacity);
			if (e.AlivePending[slot] && e.LastSeen != frame) {
				std::memcpy(&e.Alive, e.AliveReadback[slot].Memory.Mapped, sizeof(uint32_t));
				e.AlivePending[slot] = false;
			}
			const bool followed = e.Ring.IsBusy() && frame - e.LastSeen <= 1;
			e.LastSeen = frame;
			GPUEmitter data = source.Data;
			const bool steps = e.LastStep != frame && (source.Seconds > 0.0f || source.Born > 0);
			ParticleRing::Range born;
			const uint32_t bornBefore = e.Ring.GetBorn();
			if (steps) {
				// (the births of a step are spread along the way of the emitter, unless it was moved while nobody saw it)
				const bool jumped = glm::distance(glm::vec3(data.World[3]), glm::vec3(e.World[3])) > kJump * std::max(source.Seconds, 1e-3f);
				data.PrevWorld = followed && !jumped ? e.World : data.World;
				e.LastStep = frame;
				e.World = data.World;
				e.Time += source.Seconds;
				born = e.Ring.Step(source.Seconds, source.Born, std::max(0.05f, std::max(data.Life.x, data.Life.y)));   // (as simulate.comp)
			}
			if (!e.Ring.IsBusy()) { e.Alive = 0; continue; }
			data.Time = glm::vec4(source.Seconds, e.Time, data.Time.z, data.Time.w);
			data.Ring = glm::ivec4(born.First, born.Count, e.Ring.GetCapacity(), e.Ring.GetLive());
			data.Flags.w = static_cast<int>(bornBefore);
			m_Upload.push_back(data);
			m_Active.push_back({ &source, &e, VK_NULL_HANDLE, steps });
		}
		if (m_Active.empty()) return false;
		pc.Frame.Emitters.Ensure(m_Upload.size() * sizeof(GPUEmitter), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
		std::memcpy(pc.Frame.Emitters.Buf.Memory.Mapped, m_Upload.data(), m_Upload.size() * sizeof(GPUEmitter));
		for (Active& a : m_Active) a.Set = MakeSet(pc, *a.State, a.Source->Sprite);

		// ---- Compute ----
		const VkCommandBuffer cmd = pc.Cmd;
		const auto each = [&](Step step, int mode, auto&& wants, auto&& groups) {
			vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, m_Steps[step]);
			for (size_t i = 0; i < m_Active.size(); i++) {
				const Active& a = m_Active[i];
				if (!a.Set || !wants(a)) continue;
				const VkDescriptorSet sets[2] = { pc.Frame.Set0, a.Set };
				vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, m_Layout, 0, 2, sets, 0, nullptr);
				const glm::ivec4 push(static_cast<int>(i), mode, ctx.HasDepthClipControl() ? 1 : 0, 0);
				vkCmdPushConstants(cmd, m_Layout, VK_SHADER_STAGE_COMPUTE_BIT | VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(push), &push);
				vkCmdDispatch(cmd, groups(a), 1, 1);
			}
		};
		const auto all = [](const Active&) { return true; };
		const auto sorted = [](const Active& a) { return !(a.Source->Data.Flags.x & GPUEmitter::kAdditive); };
		const auto particles = [](const Active& a) { return (a.State->Ring.GetLive() + kGroup - 1) / kGroup; };
		const auto between = [&] { GpuBarrier(cmd, kCompute, kShader, kCompute, kShader); };

		// (the last view, or frame, may still be drawing from the same buffers)
		GpuBarrier(cmd, kDraw | kCompute | kTransfer, VK_ACCESS_2_SHADER_WRITE_BIT, kCompute | kTransfer, kShader | VK_ACCESS_2_TRANSFER_WRITE_BIT);
		for (const Active& a : m_Active) {
			const uint32_t draw[4] = { 4, 0, 0, 0 };   // a strip of two triangles
			vkCmdFillBuffer(cmd, a.State->Work.Handle, sizeof(draw), kWorkSize - sizeof(draw), 0);
			vkCmdUpdateBuffer(cmd, a.State->Work.Handle, 0, sizeof(draw), draw);
		}
		each(Simulate, 0, [](const Active& a) { return a.Steps; }, particles);
		GpuBarrier(cmd, kCompute | kTransfer, VK_ACCESS_2_SHADER_WRITE_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT, kCompute, kShader);
		each(Arrange, 0, all, particles);
		between();
		if (std::any_of(m_Active.begin(), m_Active.end(), sorted)) {
			each(Prefix, 0, sorted, [](const Active&) { return kBlocks / kBlockGroup; });
			between();
			each(Prefix, 1, sorted, [](const Active&) { return 1u; });
			between();
			each(Scatter, 0, sorted, particles);
		}
		GpuBarrier(cmd, kCompute, VK_ACCESS_2_SHADER_WRITE_BIT, kDraw | kTransfer,
			VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT | VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_TRANSFER_READ_BIT);
		if (pc.View.ViewID == 0) {
			for (const Active& a : m_Active) {
				const VkBufferCopy copy{ kAliveOffset, 0, sizeof(uint32_t) };
				vkCmdCopyBuffer(cmd, a.State->Work.Handle, a.State->AliveReadback[slot].Handle, 1, &copy);
				a.State->AlivePending[slot] = true;
			}
			GpuBarrier(cmd, kTransfer, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_HOST_BIT, VK_ACCESS_2_HOST_READ_BIT);
		}
		return true;
	}

	void GpuParticles::Draw(PassContext& pc) {
		const VkCommandBuffer cmd = pc.Cmd;
		for (size_t i = 0; i < m_Active.size(); i++) {
			const Active& a = m_Active[i];
			if (!a.Set) continue;
			const int flags = a.Source->Data.Flags.x;
			vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_Looks[flags & GPUEmitter::kAdditive ? Additive : flags & GPUEmitter::kLit ? Lit : Unlit]);
			const VkDescriptorSet sets[2] = { pc.Frame.Set0, a.Set };
			vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_Layout, 0, 2, sets, 0, nullptr);
			const glm::ivec4 push(static_cast<int>(i), 0, VulkanContext::Get().HasDepthClipControl() ? 1 : 0, 0);
			vkCmdPushConstants(cmd, m_Layout, VK_SHADER_STAGE_COMPUTE_BIT | VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(push), &push);
			vkCmdDrawIndirect(cmd, a.State->Work.Handle, 0, 1, sizeof(VkDrawIndirectCommand));
			pc.Stats.DrawCalls++;
		}
	}

	uint32_t GpuParticles::GetAlive(uint64_t id) const {
		const auto it = m_Emitters.find(id);
		return it == m_Emitters.end() ? 0 : it->second.Alive;
	}

}
