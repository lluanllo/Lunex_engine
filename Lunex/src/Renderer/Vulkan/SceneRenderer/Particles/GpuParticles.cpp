#include "stpch.h"
#include "GpuParticles.h"

#include "Renderer/Vulkan/SceneRenderer/Passes/PassContext.h"
#include "Renderer/Vulkan/SceneRenderer/Resources/PipelineBuilder.h"
#include "Renderer/Vulkan/SceneRenderer/Resources/ShaderModules.h"
#include "Renderer/Vulkan/SceneRenderer/Volumes/SmokeShadowMap.h"
#include "Renderer/Style/StyleSource.h"
#include "Renderer/Vulkan/VulkanPathTracer.h"
#include "Log/Log.h"

#include <glm/gtc/packing.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace Lunex::VulkanScene {

	namespace {
		// raster/particles/common.glsl
		constexpr uint32_t kBins = 16384, kBlocks = kBins / 256, kGroup = 64, kBindings = 13, kGasBinding = 11;
		constexpr uint32_t kBlockGroup = 32;   // blocks a group of prefix.comp adds up
		constexpr VkDeviceSize kTrailDraw = sizeof(VkDrawIndirectCommand), kAliveOffset = 2 * kTrailDraw, kWorkSize = (12 + kBlocks + kBins) * sizeof(uint32_t);
		constexpr VkDeviceSize kMaxTrailPoints = 4 << 20;   // of an emitter: 64 MB
		constexpr VkDeviceSize kParticleSize = 3 * sizeof(glm::vec4);
		constexpr uint32_t kMostShadows = 6000;  // sprites of an emitter in the shadow map: of more, one of each few
		constexpr uint32_t kMostSeen = 64;       // particles read back
		constexpr uint64_t kForgetAfter = 300;   // frames without being drawn
		constexpr float kJump = 150.0f;          // units per second: an emitter that goes faster was put somewhere else

		constexpr VkPipelineStageFlags2 kCompute = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, kTransfer = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
		constexpr VkPipelineStageFlags2 kDraw = VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT | VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT;
		constexpr VkAccessFlags2 kShader = VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT;

		bool IsBuffer(uint32_t binding) { return binding < 6 || (binding > 8 && binding != kGasBinding); }

		// The start of the block Program of raster/particles/common.glsl; the births follow
		struct GPUProgram {
			glm::vec4 WindJitter, Push;
			glm::ivec4 Counts;
			glm::vec4 TrailShape;
			glm::vec4 Color[ParticleProgram::kLifeSamples];
			float Size[ParticleProgram::kLifeSamples];
			ParticleProgram::Force Forces[ParticleProgram::kMaxForces];
		};
		static_assert(sizeof(GPUProgram) == 64 + 64 * 16 + 64 * 4 + 8 * 48, "std430 layout of raster/particles/common.glsl");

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

		// Sprites or trails, blended as one of the looks. style: with the code of the user in it
		VkPipeline Build(int look, const char* file, VkPipelineLayout layout, const ShaderCode* style = nullptr) {
			constexpr Blend blends[] = { Blend::Alpha, Blend::Premultiplied, Blend::AdditiveAlpha };
			const std::string vertex = std::string("particles/") + file + ".vert", fragment = std::string("particles/") + file + ".frag";
			std::string source = RasterShaderSource(fragment.c_str());
			if (style) StyleSource::Insert(source, *style, StyleSource::Api::Vulkan);
			PipelineDesc d;
			d.VS = CompileModule(RasterShaderSource(vertex.c_str()), ShaderStage::Vertex, vertex.c_str());
			d.FS = CompileModule(source, ShaderStage::Fragment, fragment.c_str(), style ? std::vector<const char*>{ "STYLED" } : std::vector<const char*>{}, style != nullptr);
			d.Topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
			d.Colors = { kHDRFormat, kEntityFormat };
			d.WriteEntity = true;
			d.Depth = kDepthFormat;
			d.DepthTest = true;
			d.DepthCompare = VK_COMPARE_OP_LESS_OR_EQUAL;
			d.ClipControl = true;
			d.Layout = layout;
			d.BlendMode = blends[look];
			const VkPipeline pipeline = d.VS && d.FS ? CreatePipeline(d) : VK_NULL_HANDLE;
			if (d.VS) DestroyModule(d.VS);
			if (d.FS) DestroyModule(d.FS);
			return pipeline;
		}
	}

	bool GpuParticles::EnsurePipelines(VkDescriptorSetLayout frameLayout) {
		if (m_Looks[Additive]) return true;
		if (m_Failed) return false;
		m_Failed = true;   // until everything below exists
		constexpr VkShaderStageFlags all = VK_SHADER_STAGE_COMPUTE_BIT | VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
		VkDescriptorSetLayoutBinding b[kBindings];
		for (uint32_t i = 0; i < kBindings; i++)
			b[i] = { i, IsBuffer(i) ? VK_DESCRIPTOR_TYPE_STORAGE_BUFFER : VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, all, nullptr };
		m_SetLayout = CreateSetLayout(b, kBindings);
		m_Layout = CreatePipelineLayout({ frameLayout, m_SetLayout }, sizeof(glm::ivec4), all);

		VkPipeline steps[kSteps] = {}, looks[kLooks] = {}, trails[kLooks] = {};
		const char* files[kSteps] = { "particles/simulate.comp", "particles/arrange.comp", "particles/prefix.comp", "particles/scatter.comp" };
		for (int i = 0; i < kSteps; i++) {
			VkShaderModule cs = CompileModule(RasterShaderSource(files[i]), ShaderStage::Compute, files[i], { "COMPUTE" });
			if (cs) { steps[i] = CreateComputePipeline(cs, m_Layout); DestroyModule(cs); }
			if (!steps[i]) { LNX_LOG_ERROR("GPU particles: no pipeline for {0}, they are not drawn", files[i]); return false; }
		}
		{
			VkDescriptorSetLayoutBinding out[2];
			for (uint32_t i = 0; i < 2; i++) out[i] = { i, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr };
			m_PlaceSetLayout = CreateSetLayout(out, 2);
			m_PlaceLayout = CreatePipelineLayout({ frameLayout, m_SetLayout, m_PlaceSetLayout }, sizeof(glm::ivec4), all);
			VkShaderModule cs = CompileModule(RasterShaderSource("particles/mesh.comp"), ShaderStage::Compute, "particles/mesh.comp", { "COMPUTE" });
			if (cs) { m_Place = CreateComputePipeline(cs, m_PlaceLayout); DestroyModule(cs); }
			if (!m_Place) LNX_LOG_ERROR("GPU particles: no pipeline for particles/mesh.comp, those that are models are not drawn");
		}
		if (VulkanContext::Get().HasRayTracing()) {
			const VkDescriptorSetLayoutBinding traced[2] = { { 0, VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr },
				{ 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr } };
			m_TracedSetLayout = CreateSetLayout(traced, 2);
			m_TracedLayout = CreatePipelineLayout({ frameLayout, m_SetLayout, m_TracedSetLayout }, sizeof(glm::ivec4), all);
			const VkDescriptorPoolSize sizes[2] = { { VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, kFramesInFlight }, { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, kFramesInFlight } };
			VkDescriptorPoolCreateInfo pool{ VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };
			pool.maxSets = kFramesInFlight;
			pool.poolSizeCount = 2;
			pool.pPoolSizes = sizes;
			VkDescriptorSetLayout layouts[kFramesInFlight];
			std::fill(std::begin(layouts), std::end(layouts), m_TracedSetLayout);
			VkDescriptorSetAllocateInfo alloc{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
			alloc.descriptorSetCount = kFramesInFlight;
			alloc.pSetLayouts = layouts;
			const VkDevice device = VulkanContext::Get().GetDevice();
			VkShaderModule cs = CompileModule(RasterShaderSource(files[Simulate]), ShaderStage::Compute, files[Simulate], { "COMPUTE", "TRACED" });
			if (cs && vkCreateDescriptorPool(device, &pool, nullptr, &m_TracedPool) == VK_SUCCESS) {
				alloc.descriptorPool = m_TracedPool;
				if (vkAllocateDescriptorSets(device, &alloc, m_TracedSets) == VK_SUCCESS) m_TracedStep = CreateComputePipeline(cs, m_TracedLayout);
			}
			if (cs) DestroyModule(cs);
			if (!m_TracedStep) LNX_LOG_WARN("GPU particles: they only collide with what the camera sees");
		}
		for (int i = 0; i < kLooks; i++) {
			looks[i] = Build(i, "sprite", m_Layout);
			trails[i] = Build(i, "trail", m_Layout);
		}
		for (VkPipeline p : trails) if (!p) { LNX_LOG_ERROR("GPU particles: no pipeline for the trails, they are not drawn"); return false; }
		for (VkPipeline p : looks) if (!p) { LNX_LOG_ERROR("GPU particles: no pipeline for the sprites, they are not drawn"); return false; }
		PipelineDesc s;
		s.VS = CompileModule(RasterShaderSource("particles/sprite.vert"), ShaderStage::Vertex, "particles/sprite.vert", { "SHADOW" });
		s.FS = CompileModule(RasterShaderSource("particles/sprite.frag"), ShaderStage::Fragment, "particles/sprite.frag", { "SHADOW" });
		s.Topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
		s.Colors = { SmokeShadowMap::kFormat };
		s.BlendMode = Blend::Additive;
		s.Layout = m_Layout;
		if (s.VS && s.FS) m_Shadow = CreatePipeline(s);
		if (s.VS) DestroyModule(s.VS);
		if (s.FS) DestroyModule(s.FS);
		if (!m_Shadow) LNX_LOG_ERROR("GPU particles: no pipeline for their shadow, they cast none");
		m_Noise = MakeNoise();
		m_NoGas = Image3D::Create(1, 1, 1);
		if (!m_NoGas) return false;
		std::copy(std::begin(steps), std::end(steps), m_Steps);
		std::copy(std::begin(looks), std::end(looks), m_Looks);
		std::copy(std::begin(trails), std::end(trails), m_Trails);
		m_Failed = false;
		return true;
	}

	void GpuParticles::Release(Emitter& e) {
		for (Buffer* b : { &e.Particles, &e.Order, &e.Work, &e.Keys, &e.Light, &e.Program, &e.Trails }) DestroyBuffer(*b);
		for (Buffer& b : e.AliveReadback) DestroyBuffer(b);
		for (auto& s : e.Samples) DestroyBuffer(s.Read);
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
		const auto make = [&](VkDeviceSize each) { return CreateBuffer(size * each, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT); };
		e.Particles = make(kParticleSize);
		e.Order = make(sizeof(uint32_t));
		e.Keys = make(sizeof(uint32_t));
		e.Light = make(sizeof(glm::vec4));
		e.Allocated = size;
	}

	void GpuParticles::UploadProgram(VkCommandBuffer cmd, Emitter& e, const std::shared_ptr<const ParticleProgram>& program) {
		if (!program || e.Made == program) return;
		e.Made = program;
		const ParticleProgram& p = *program;
		GPUProgram head{};
		head.WindJitter = glm::vec4(p.Wind, p.Jitter);
		head.Push = glm::vec4(p.Push, 0.0f);
		const size_t forces = std::min(p.Forces.size(), std::size(head.Forces));
		head.Counts = glm::ivec4(static_cast<int>(p.Births.size()), static_cast<int>(forces), 0, 0);
		head.TrailShape = glm::vec4(p.TrailLength, p.TrailWidth, p.TrailEnd, 0.0f);
		std::copy(p.Color.begin(), p.Color.end(), head.Color);
		std::copy(p.Size.begin(), p.Size.end(), head.Size);
		std::copy_n(p.Forces.begin(), forces, head.Forces);

		const VkDeviceSize births = p.Births.size() * sizeof(ParticleProgram::Birth), size = sizeof(head) + births;
		if (e.Program.Size < size) {
			DestroyBuffer(e.Program);
			e.Program = CreateBuffer(size, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
		}
		Buffer staging = CreateHostBuffer(size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
		std::memcpy(staging.Memory.Mapped, &head, sizeof(head));
		std::memcpy(static_cast<char*>(staging.Memory.Mapped) + sizeof(head), p.Births.data(), births);
		const VkBufferCopy copy{ 0, 0, size };
		vkCmdCopyBuffer(cmd, staging.Handle, e.Program.Handle, 1, &copy);
		GpuBarrier(cmd, kTransfer, VK_ACCESS_2_TRANSFER_WRITE_BIT, kCompute | VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT);
		DestroyBuffer(staging);
	}

	void GpuParticles::EnsureTrails(Emitter& e, uint32_t capacity, int points) {
		// Fewer points each when there are too many particles for the memory. Three at least: the particle, the end, and the one it walks to
		if (points > 0) points = static_cast<int>(std::min(static_cast<VkDeviceSize>(std::max(points, 3)), kMaxTrailPoints / e.Allocated));
		if (points < 3) points = 0;
		const VkDeviceSize bytes = static_cast<VkDeviceSize>(e.Allocated) * points * sizeof(glm::vec4);
		const bool fits = bytes <= e.TrailBytes && bytes >= e.TrailBytes / 4;
		if (points == e.TrailPoints && fits) return;
		if (!fits) {
			DestroyBuffer(e.Trails);
			if (points > 0) e.Trails = CreateBuffer(bytes, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
			e.TrailBytes = bytes;
		}
		e.TrailPoints = points;
		e.TrailHead = 0;
		e.TrailTime = 0.0f;
		if (points > 0) e.Ring.Reset(capacity);   // (those alive have no path)
	}

	VkDescriptorSet GpuParticles::MakeSet(PassContext& pc, const Emitter& e, const ParticleEmitter& source, VkBuffer emitters) const {
		VulkanTexture2D* const sprite = source.Sprite;
		const Image3D* const gas = source.Gas ? pc.Resources.Gas.GetVelocity(source.Gas) : nullptr;
		auto& ctx = VulkanContext::Get();
		VkDescriptorSet set = VK_NULL_HANDLE;
		VkDescriptorSetAllocateInfo alloc{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
		alloc.descriptorPool = pc.Frame.Pool;
		alloc.descriptorSetCount = 1;
		alloc.pSetLayouts = &m_SetLayout;
		if (vkAllocateDescriptorSets(ctx.GetDevice(), &alloc, &set) != VK_SUCCESS) return VK_NULL_HANDLE;
		// (what an emitter does not have is not read either: any buffer will do)
		const VkDescriptorBufferInfo buffers[9] = {
			{ emitters, 0, VK_WHOLE_SIZE }, { e.Particles.Handle, 0, VK_WHOLE_SIZE }, { e.Order.Handle, 0, VK_WHOLE_SIZE },
			{ e.Work.Handle, 0, VK_WHOLE_SIZE }, { e.Keys.Handle, 0, VK_WHOLE_SIZE }, { e.Light.Handle, 0, VK_WHOLE_SIZE },
			{ e.Program.Handle ? e.Program.Handle : e.Work.Handle, 0, VK_WHOLE_SIZE }, { e.Trails.Handle ? e.Trails.Handle : e.Work.Handle, 0, VK_WHOLE_SIZE },
			{ pc.Frame.ForceFields.Buf.Handle ? pc.Frame.ForceFields.Buf.Handle : e.Work.Handle, 0, VK_WHOLE_SIZE } };
		const VkDescriptorImageInfo images[4] = {
			{ ctx.GetSampler(VK_FILTER_NEAREST, VK_SAMPLER_MIPMAP_MODE_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE), pc.Targets.Depth->GetView(), VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL },
			{ ctx.GetSampler(VK_FILTER_LINEAR, VK_SAMPLER_MIPMAP_MODE_LINEAR, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE), (sprite ? sprite : pc.Resources.White.get())->GetView(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL },
			{ ctx.GetSampler(VK_FILTER_LINEAR, VK_SAMPLER_MIPMAP_MODE_LINEAR, VK_SAMPLER_ADDRESS_MODE_REPEAT), m_Noise->GetView(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL },
			{ ctx.GetSampler(VK_FILTER_LINEAR, VK_SAMPLER_MIPMAP_MODE_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE), (gas ? gas : m_NoGas.get())->GetView(), VK_IMAGE_LAYOUT_GENERAL } };
		VkWriteDescriptorSet writes[kBindings];
		for (uint32_t i = 0; i < kBindings; i++) {
			const bool buffer = IsBuffer(i);
			writes[i] = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, i, 0, 1, buffer ? VK_DESCRIPTOR_TYPE_STORAGE_BUFFER : VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
				buffer ? nullptr : &images[i == kGasBinding ? 3 : i - 6], buffer ? &buffers[i < 6 ? i : i < kGasBinding ? i - 3 : 8] : nullptr, nullptr };
		}
		vkUpdateDescriptorSets(ctx.GetDevice(), kBindings, writes, 0, nullptr);
		return set;
	}

	void GpuParticles::ReadSample(Emitter& e, uint32_t slot) {
		Emitter::Sample& s = e.Samples[slot];
		if (s.Count == 0) return;
		e.Seen.clear();
		e.SeenTime = s.Time;
		const float* v = static_cast<const float*>(s.Read.Memory.Mapped);
		for (uint32_t i = 0; i < s.Count; i++, v += kParticleSize / sizeof(float)) {   // (Particle of raster/particles/common.glsl)
			uint32_t tint;
			std::memcpy(&tint, v + 10, sizeof(tint));
			if (v[3] < v[7]) e.Seen.push_back({ { v[0], v[1], v[2] }, { v[4], v[5], v[6] }, v[3], v[7], v[8], glm::unpackUnorm4x8(tint) });
		}
		s.Count = 0;
	}

	void GpuParticles::TakeSample(VkCommandBuffer cmd, Emitter& e, uint32_t slot, uint32_t count) {
		const uint32_t live = e.Ring.GetLive(), capacity = e.Ring.GetCapacity();
		count = std::min(count, kMostSeen);
		if (count == 0) { e.Seen.clear(); return; }
		if (live == 0) return;
		// One of each `apart` born (a power of two: the same ones go on when there are a few more)
		uint32_t apart = 1;
		while (live / apart > count) apart *= 2;
		const uint32_t oldest = e.Ring.GetBorn() - live;
		VkBufferCopy regions[kMostSeen];
		uint32_t n = 0;
		for (uint32_t birth = (oldest + apart - 1) / apart * apart; birth - oldest < live && n < count; birth += apart, n++)
			regions[n] = { (e.FirstLiving + (birth - oldest)) % capacity * kParticleSize, n * kParticleSize, kParticleSize };
		if (n == 0) return;
		Emitter::Sample& s = e.Samples[slot];
		if (!s.Read.Handle) s.Read = CreateHostBuffer(kMostSeen * kParticleSize, VK_BUFFER_USAGE_TRANSFER_DST_BIT);
		vkCmdCopyBuffer(cmd, e.Particles.Handle, s.Read.Handle, n, regions);
		s.Count = n;
		s.Time = e.Time;
	}

	std::vector<GpuParticles::Seen> GpuParticles::GetSeen(uint64_t id) const {
		const auto it = m_Emitters.find(id);
		if (it == m_Emitters.end() || !it->second.Ring.IsBusy()) return {};
		std::vector<Seen> seen = it->second.Seen;
		const float later = it->second.Time - it->second.SeenTime;
		for (Seen& s : seen) { s.Position += s.Velocity * later; s.Age += later; }
		std::erase_if(seen, [](const Seen& s) { return s.Age >= s.Life; });
		return seen;
	}

	VkDescriptorSet GpuParticles::MakeTracedSet() {
		const VulkanPathTracer::TracedScene scene = VulkanPathTracer::Get().GetTracedScene();
		if (!m_TracedStep || !scene.Top || !scene.Instances) return VK_NULL_HANDLE;
		auto& ctx = VulkanContext::Get();
		const VkDescriptorSet set = m_TracedSets[ctx.GetFrameIndex()];
		if (m_TracedFrame == ctx.GetFrameNumber()) return set;   // (of another view: in use already)
		m_TracedFrame = ctx.GetFrameNumber();
		VkWriteDescriptorSetAccelerationStructureKHR top{ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET_ACCELERATION_STRUCTURE_KHR };
		top.accelerationStructureCount = 1;
		top.pAccelerationStructures = &scene.Top;
		const VkDescriptorBufferInfo instances{ scene.Instances, 0, VK_WHOLE_SIZE };
		const VkWriteDescriptorSet writes[2] = {
			{ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, &top, set, 0, 0, 1, VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, nullptr, nullptr, nullptr },
			{ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 1, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr, &instances, nullptr } };
		vkUpdateDescriptorSets(ctx.GetDevice(), 2, writes, 0, nullptr);
		return set;
	}

	bool GpuParticles::Update(PassContext& pc, const std::vector<ParticleEmitter>& emitters, const ForceFields& forces) {
		auto& ctx = VulkanContext::Get();
		const uint64_t frame = ctx.GetFrameNumber();
		const uint32_t slot = ctx.GetFrameIndex();
		m_Active.clear();
		for (auto it = m_Emitters.begin(); it != m_Emitters.end();) {
			if (frame - it->second.LastSeen > kForgetAfter) { Release(it->second); it = m_Emitters.erase(it); }
			else ++it;
		}
		if (emitters.empty() || pc.Width() < 16 || pc.Height() < 16 || !EnsurePipelines(pc.Pipelines().Set0Layout)) return false;

		const VkCommandBuffer cmd = pc.Cmd;
		// (the last view, or frame, may still be drawing from the same buffers)
		GpuBarrier(cmd, kDraw | kCompute | kTransfer, VK_ACCESS_2_SHADER_WRITE_BIT, kCompute | kTransfer, kShader | VK_ACCESS_2_TRANSFER_WRITE_BIT);

		// ---- What each emitter does this frame ----
		m_NoGas->Begin(cmd);
		m_Upload.clear();
		for (const ParticleEmitter& source : emitters) {
			Emitter& e = m_Emitters[source.Id];
			if (e.Epoch != source.Epoch) { e.Ring.Reset(0); e.Epoch = source.Epoch; }
			EnsureBuffers(e, source.Capacity);
			UploadProgram(cmd, e, source.Program);
			EnsureTrails(e, source.Capacity, source.Program ? source.Program->TrailPoints : 0);
			if (e.AlivePending[slot] && e.LastSeen != frame) {
				std::memcpy(&e.Alive, e.AliveReadback[slot].Memory.Mapped, sizeof(uint32_t));
				e.AlivePending[slot] = false;
			}
			if (e.LastSeen != frame) ReadSample(e, slot);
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
				e.StepSeconds = source.Seconds;
				born = e.Ring.Step(source.Seconds, source.Born, std::max(0.05f, std::max(data.Life.x, data.Life.y)));   // (as simulate.comp)
			}
			e.FirstLiving = (born.First + born.Count + e.Ring.GetCapacity() - e.Ring.GetLive()) % std::max(e.Ring.GetCapacity(), 1u);
			if (!e.Ring.IsBusy()) { e.Alive = 0; continue; }
			if (source.Gas && !pc.Resources.Gas.GetVelocity(source.Gas)) data.Gas = glm::vec4(0.0f);
			data.Time = glm::vec4(source.Seconds, e.Time, data.Time.z, data.Time.w);
			data.Ring = glm::ivec4(born.First, born.Count, e.Ring.GetCapacity(), e.Ring.GetLive());
			data.Flags.w = static_cast<int>(bornBefore);
			if (e.TrailPoints > 0) {
				// The rings go on one point each time its share of the seconds is over
				const float each = source.Program->TrailLength / static_cast<float>(e.TrailPoints - 2);   // (the end walks along the last one)
				uint32_t moved = 0;
				const uint32_t before = e.TrailHead;
				if (steps) {
					e.TrailTime += source.Seconds;
					moved = std::min(static_cast<uint32_t>(e.TrailTime / each), static_cast<uint32_t>(e.TrailPoints));
					e.TrailTime = std::fmod(e.TrailTime, each);
					e.TrailHead = (before + moved) % static_cast<uint32_t>(e.TrailPoints);
				}
				data.Flags.x |= GPUEmitter::kTrail;
				data.Trail = glm::ivec4(e.TrailPoints, before, moved, glm::floatBitsToInt(e.TrailTime / each));
			}
			m_Upload.push_back(data);
			m_Active.push_back({ &source, &e, VK_NULL_HANDLE, steps });
		}
		if (m_Active.empty()) return false;
		{
			struct { glm::ivec4 Count{ 0 }; ForceField::Shape Items[ForceField::kMaxOnGpu]; } fields;
			for (const ForceField& f : forces.Items)
				if ((f.Acts & ForceField::Particles) && fields.Count.x < ForceField::kMaxOnGpu) fields.Items[fields.Count.x++] = f.Data;
			pc.Frame.ForceFields.Ensure(sizeof(fields), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
			std::memcpy(pc.Frame.ForceFields.Buf.Memory.Mapped, &fields, sizeof(fields));
		}
		pc.Frame.Emitters.Ensure(m_Upload.size() * sizeof(GPUEmitter), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
		std::memcpy(pc.Frame.Emitters.Buf.Memory.Mapped, m_Upload.data(), m_Upload.size() * sizeof(GPUEmitter));
		for (Active& a : m_Active) a.Set = MakeSet(pc, *a.State, *a.Source, pc.Frame.Emitters.Buf.Handle);

		// ---- Compute ----
		const VkDescriptorSet traced = MakeTracedSet();
		const auto each = [&](Step step, int mode, auto&& wants, auto&& groups) {
			const bool rays = step == Simulate && traced;
			const VkPipelineLayout layout = rays ? m_TracedLayout : m_Layout;
			vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, rays ? m_TracedStep : m_Steps[step]);
			for (size_t i = 0; i < m_Active.size(); i++) {
				const Active& a = m_Active[i];
				if (!a.Set || !wants(a)) continue;
				const VkDescriptorSet sets[3] = { pc.Frame.Set0, a.Set, traced };
				vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, layout, 0, rays ? 3 : 2, sets, 0, nullptr);
				const glm::ivec4 push(static_cast<int>(i), mode, ctx.HasDepthClipControl() ? 1 : 0, 0);
				vkCmdPushConstants(cmd, layout, VK_SHADER_STAGE_COMPUTE_BIT | VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(push), &push);
				vkCmdDispatch(cmd, groups(a), 1, 1);
			}
		};
		const auto all = [](const Active&) { return true; };
		const auto sorted = [](const Active& a) { return !a.Source->Mesh && !(a.Source->Data.Flags.x & GPUEmitter::kAdditive); };
		const auto particles = [](const Active& a) { return (a.State->Ring.GetLive() + kGroup - 1) / kGroup; };
		const auto between = [&] { GpuBarrier(cmd, kCompute, kShader, kCompute, kShader); };

		for (const Active& a : m_Active) {
			const uint32_t draw[8] = { 4, 0, 0, 0, static_cast<uint32_t>(a.State->TrailPoints) * 2, 0, 0, 0 };   // strips of triangles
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
				TakeSample(cmd, *a.State, slot, a.Source->Lights);
			}
			GpuBarrier(cmd, kTransfer, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_HOST_BIT, VK_ACCESS_2_HOST_READ_BIT);
		}
		return true;
	}

	void GpuParticles::Draw(PassContext& pc) {
		const VkCommandBuffer cmd = pc.Cmd;
		const ShaderCode* const style = pc.Style() && pc.Style()->Has("smoke") ? pc.Style() : nullptr;
		for (size_t i = 0; i < m_Active.size(); i++) {
			const Active& a = m_Active[i];
			if (!a.Set || a.Source->Mesh) continue;
			const int flags = a.Source->Data.Flags.x;
			const Look look = flags & GPUEmitter::kAdditive ? Additive : flags & GPUEmitter::kLit ? Lit : Unlit;
			const VkDescriptorSet sets[2] = { pc.Frame.Set0, a.Set };
			vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_Layout, 0, 2, sets, 0, nullptr);
			const glm::ivec4 push(static_cast<int>(i), 0, VulkanContext::Get().HasDepthClipControl() ? 1 : 0, 0);
			vkCmdPushConstants(cmd, m_Layout, VK_SHADER_STAGE_COMPUTE_BIT | VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(push), &push);
			const auto draw = [&](VkPipeline pipeline, VkDeviceSize command) {
				vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
				vkCmdDrawIndirect(cmd, a.State->Work.Handle, command, 1, sizeof(VkDrawIndirectCommand));
				pc.Stats.DrawCalls++;
			};
			const auto styled = [&](uint32_t part, const char* file, VkPipeline engine) {
				return pc.Pipelines().GetStyled(part + look, style, engine, [&](const ShaderCode& code) { return Build(look, file, m_Layout, &code); });
			};
			if (a.State->TrailPoints > 0) draw(styled(ScenePipelines::kTrails, "trail", m_Trails[look]), kTrailDraw);
			if (!a.Source->Program || a.Source->Program->ShowSprite) draw(styled(ScenePipelines::kSprites, "sprite", m_Looks[look]), 0);
		}
	}

	void GpuParticles::DrawShadow(PassContext& pc, const std::vector<ParticleEmitter>& emitters) {
		if (emitters.empty() || !EnsurePipelines(pc.Pipelines().Set0Layout) || !m_Shadow) return;
		struct Caster { const ParticleEmitter* Source; const Emitter* State; };
		std::vector<Caster> casters;
		m_Upload.clear();
		for (const ParticleEmitter& source : emitters) {
			const auto it = m_Emitters.find(source.Id);
			if (!source.CastsShadow || it == m_Emitters.end() || !it->second.Ring.IsBusy() || it->second.Epoch != source.Epoch) continue;
			const Emitter& e = it->second;
			if (source.Program && e.Made != source.Program) continue;   // (its new table is copied later in this frame)
			GPUEmitter data = source.Data;
			data.Ring = glm::ivec4(e.FirstLiving, e.Ring.GetLive(), e.Ring.GetCapacity(), e.Ring.GetLive());
			m_Upload.push_back(data);
			casters.push_back({ &source, &e });
		}
		if (casters.empty()) return;
		pc.Frame.ShadowEmitters.Ensure(m_Upload.size() * sizeof(GPUEmitter), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
		std::memcpy(pc.Frame.ShadowEmitters.Buf.Memory.Mapped, m_Upload.data(), m_Upload.size() * sizeof(GPUEmitter));
		vkCmdBindPipeline(pc.Cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_Shadow);
		for (size_t i = 0; i < casters.size(); i++) {
			const VkDescriptorSet set = MakeSet(pc, *casters[i].State, *casters[i].Source, pc.Frame.ShadowEmitters.Buf.Handle);
			if (!set) continue;
			const uint32_t live = casters[i].State->Ring.GetLive(), apart = (live + kMostShadows - 1) / kMostShadows;
			const VkDescriptorSet sets[2] = { pc.Frame.Set0, set };
			vkCmdBindDescriptorSets(pc.Cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_Layout, 0, 2, sets, 0, nullptr);
			const glm::ivec4 push(static_cast<int>(i), static_cast<int>(apart), 0, 0);
			vkCmdPushConstants(pc.Cmd, m_Layout, VK_SHADER_STAGE_COMPUTE_BIT | VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(push), &push);
			vkCmdDraw(pc.Cmd, 4, live / apart, 0, 0);
			pc.Stats.DrawCalls++;
		}
	}

	void GpuParticles::PlaceMeshes(PassContext& pc, const SceneFrameData& data, uint32_t firstInstance) {
		if (data.Crowds.empty()) return;
		const bool ready = EnsurePipelines(pc.Pipelines().Set0Layout) && m_Place;
		m_Upload.clear();
		struct Placing { const MeshCrowd* Crowd; VkDescriptorSet Set; };
		std::vector<Placing> placing;
		std::vector<std::pair<const Emitter*, const ParticleEmitter*>> sources;
		for (const MeshCrowd& crowd : data.Crowds) {
			const auto source = std::find_if(data.Emitters.begin(), data.Emitters.end(), [&](const ParticleEmitter& e) { return e.Id == crowd.Emitter; });
			const auto it = m_Emitters.find(crowd.Emitter);
			if (!ready || source == data.Emitters.end() || it == m_Emitters.end()) {
				// Nobody will write them: nothing, instead of what the memory had
				std::memset(static_cast<GPUInstance*>(pc.Frame.Instances.Buf.Memory.Mapped) + firstInstance + crowd.First, 0, crowd.Count * sizeof(GPUInstance));
				continue;
			}
			const Emitter& e = it->second;
			GPUEmitter g = source->Data;
			// (paused, they do not move)
			g.Time.x = source->Seconds > 0.0f ? e.StepSeconds : 0.0f;
			g.PrevWorld = source->Seconds > 0.0f ? e.World : g.World;
			g.Ring = glm::ivec4(e.FirstLiving, crowd.Count, e.Ring.GetCapacity(), crowd.Count);
			if (!e.Program.Handle) g.Flags.x &= ~GPUEmitter::kProgram;
			m_Upload.push_back(g);
			placing.push_back({ &crowd, VK_NULL_HANDLE });
			sources.push_back({ &e, &*source });
		}
		if (placing.empty()) return;
		pc.Frame.MeshEmitters.Ensure(m_Upload.size() * sizeof(GPUEmitter), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
		std::memcpy(pc.Frame.MeshEmitters.Buf.Memory.Mapped, m_Upload.data(), m_Upload.size() * sizeof(GPUEmitter));

		const VkDevice device = VulkanContext::Get().GetDevice();
		VkDescriptorSet out = VK_NULL_HANDLE;
		VkDescriptorSetAllocateInfo alloc{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
		alloc.descriptorPool = pc.Frame.Pool;
		alloc.descriptorSetCount = 1;
		alloc.pSetLayouts = &m_PlaceSetLayout;
		if (vkAllocateDescriptorSets(device, &alloc, &out) == VK_SUCCESS) {
			const VkDescriptorBufferInfo buffers[2] = { { pc.Frame.Instances.Buf.Handle, 0, VK_WHOLE_SIZE }, { pc.Frame.Bones.Buf.Handle, 0, VK_WHOLE_SIZE } };
			const VkWriteDescriptorSet write{ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, out, 0, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr, &buffers[0], nullptr };
			VkWriteDescriptorSet writes[2] = { write, write };
			writes[1].dstBinding = 1;
			writes[1].pBufferInfo = &buffers[1];
			vkUpdateDescriptorSets(device, 2, writes, 0, nullptr);
			for (size_t i = 0; i < placing.size(); i++) placing[i].Set = MakeSet(pc, *sources[i].first, *sources[i].second, pc.Frame.MeshEmitters.Buf.Handle);
		}
		GpuBarrier(pc.Cmd, kCompute, VK_ACCESS_2_SHADER_WRITE_BIT, kCompute, VK_ACCESS_2_SHADER_READ_BIT);
		vkCmdBindPipeline(pc.Cmd, VK_PIPELINE_BIND_POINT_COMPUTE, m_Place);
		for (size_t i = 0; i < placing.size(); i++) {
			const MeshCrowd& crowd = *placing[i].Crowd;
			if (!placing[i].Set) {
				std::memset(static_cast<GPUInstance*>(pc.Frame.Instances.Buf.Memory.Mapped) + firstInstance + crowd.First, 0, crowd.Count * sizeof(GPUInstance));
				continue;
			}
			const VkDescriptorSet sets[3] = { pc.Frame.Set0, placing[i].Set, out };
			vkCmdBindDescriptorSets(pc.Cmd, VK_PIPELINE_BIND_POINT_COMPUTE, m_PlaceLayout, 0, 3, sets, 0, nullptr);
			const glm::ivec4 push(static_cast<int>(i), static_cast<int>(firstInstance + crowd.First), 0, static_cast<int>(data.FirstCrowdMatrix + crowd.First));
			vkCmdPushConstants(pc.Cmd, m_PlaceLayout, VK_SHADER_STAGE_COMPUTE_BIT | VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(push), &push);
			vkCmdDispatch(pc.Cmd, (crowd.Count + kGroup - 1) / kGroup, 1, 1);
		}
		GpuBarrier(pc.Cmd, kCompute, VK_ACCESS_2_SHADER_WRITE_BIT, VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT);
	}

	GpuParticles::Living GpuParticles::GetLiving(uint64_t id) const {
		const auto it = m_Emitters.find(id);
		if (it == m_Emitters.end() || !it->second.Ring.IsBusy()) return {};
		const Emitter& e = it->second;
		return { e.Particles.Handle, e.FirstLiving, e.Ring.GetLive(), e.Ring.GetCapacity(), e.StepSeconds };
	}

	uint32_t GpuParticles::GetAlive(uint64_t id) const {
		const auto it = m_Emitters.find(id);
		return it == m_Emitters.end() ? 0 : it->second.Alive;
	}

}
