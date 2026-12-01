#include "stpch.h"
#include "VulkanPathTracer.h"
#include "PathTracerShaders.h"

#include "RHI/Vulkan/VulkanContext.h"
#include "Assets/Materials/MaterialGraphCompiler.h"
#include "Renderer/PostProcess/PostProcessRenderer.h"
#include "Resources/Mesh/Mesh.h"
#include "Log/Log.h"

#include <shaderc/shaderc.hpp>

#include <algorithm>
#include <functional>
#include <atomic>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <fstream>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <unordered_set>

namespace Lunex {

	using namespace RHI::Vk;

	namespace {

		// ============================================================================
		// FUNCTIONS OF THE EXTENSIONS
		// ============================================================================

		struct RTFunctions {
			PFN_vkCreateAccelerationStructureKHR CreateAS = nullptr;
			PFN_vkDestroyAccelerationStructureKHR DestroyAS = nullptr;
			PFN_vkGetAccelerationStructureBuildSizesKHR BuildSizes = nullptr;
			PFN_vkGetAccelerationStructureDeviceAddressKHR ASAddress = nullptr;
			PFN_vkCmdBuildAccelerationStructuresKHR CmdBuild = nullptr;
			PFN_vkCmdCopyAccelerationStructureKHR CmdCopyAS = nullptr;
			PFN_vkCmdWriteAccelerationStructuresPropertiesKHR CmdWriteProperties = nullptr;
			PFN_vkCreateRayTracingPipelinesKHR CreatePipelines = nullptr;
			PFN_vkGetRayTracingShaderGroupHandlesKHR GroupHandles = nullptr;
			PFN_vkCmdTraceRaysKHR CmdTrace = nullptr;
			PFN_vkCmdTraceRaysIndirectKHR CmdTraceIndirect = nullptr;
			PFN_vkCreateMicromapEXT CreateMicromap = nullptr;
			PFN_vkDestroyMicromapEXT DestroyMicromap = nullptr;
			PFN_vkCmdBuildMicromapsEXT CmdBuildMicromaps = nullptr;
			PFN_vkGetMicromapBuildSizesEXT MicromapSizes = nullptr;
			PFN_vkGetRayTracingShaderGroupStackSizeKHR StackSize = nullptr;
			bool Load(VkDevice d) {
				#define LNX_LOAD(field, name) field = reinterpret_cast<PFN_##name>(vkGetDeviceProcAddr(d, #name))
				LNX_LOAD(CreateAS, vkCreateAccelerationStructureKHR);
				LNX_LOAD(DestroyAS, vkDestroyAccelerationStructureKHR);
				LNX_LOAD(BuildSizes, vkGetAccelerationStructureBuildSizesKHR);
				LNX_LOAD(ASAddress, vkGetAccelerationStructureDeviceAddressKHR);
				LNX_LOAD(CmdBuild, vkCmdBuildAccelerationStructuresKHR);
				LNX_LOAD(CmdCopyAS, vkCmdCopyAccelerationStructureKHR);
				LNX_LOAD(CmdWriteProperties, vkCmdWriteAccelerationStructuresPropertiesKHR);
				LNX_LOAD(CreatePipelines, vkCreateRayTracingPipelinesKHR);
				LNX_LOAD(GroupHandles, vkGetRayTracingShaderGroupHandlesKHR);
				LNX_LOAD(CmdTrace, vkCmdTraceRaysKHR);
				if (VulkanContext::Get().HasOpacityMicromaps()) {
					LNX_LOAD(CreateMicromap, vkCreateMicromapEXT);
					LNX_LOAD(DestroyMicromap, vkDestroyMicromapEXT);
					LNX_LOAD(CmdBuildMicromaps, vkCmdBuildMicromapsEXT);
					LNX_LOAD(MicromapSizes, vkGetMicromapBuildSizesEXT);
				}
				LNX_LOAD(CmdTraceIndirect, vkCmdTraceRaysIndirectKHR);
				LNX_LOAD(StackSize, vkGetRayTracingShaderGroupStackSizeKHR);
				#undef LNX_LOAD
				return CreateAS && DestroyAS && BuildSizes && ASAddress && CmdBuild && CmdCopyAS && CmdWriteProperties && CreatePipelines && GroupHandles && CmdTrace;
			}
		};
		RTFunctions vk;

		// ============================================================================
		// BUFFERS
		// ============================================================================

		struct Buf {
			VkBuffer Handle = VK_NULL_HANDLE;
			Allocation Memory;
			VkDeviceSize Size = 0;
			VkDeviceAddress Address = 0;
		};

		VkDeviceAddress AddressOf(VkBuffer b) {
			VkBufferDeviceAddressInfo info{ VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO };
			info.buffer = b;
			return vkGetBufferDeviceAddress(VulkanContext::Get().GetDevice(), &info);
		}

		constexpr VkMemoryPropertyFlags kHost = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;

		Buf MakeBuffer(VkDeviceSize size, VkBufferUsageFlags usage, VkMemoryPropertyFlags props) {
			auto& ctx = VulkanContext::Get();
			Buf b;
			VkBufferCreateInfo info{ VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
			info.size = std::max<VkDeviceSize>(size, 16);
			info.usage = usage | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
			vkCreateBuffer(ctx.GetDevice(), &info, nullptr, &b.Handle);
			VkMemoryRequirements req;
			vkGetBufferMemoryRequirements(ctx.GetDevice(), b.Handle, &req);
			req.alignment = std::max<VkDeviceSize>(req.alignment, 256);
			b.Memory = ctx.Allocate(req, props);
			vkBindBufferMemory(ctx.GetDevice(), b.Handle, b.Memory.Memory, b.Memory.Offset);
			b.Size = info.size;
			b.Address = AddressOf(b.Handle);
			return b;
		}

		void Drop(Buf& b) {
			if (!b.Handle) return;
			const VkBuffer h = b.Handle;
			const Allocation m = b.Memory;
			const VkDevice dev = VulkanContext::Get().GetDevice();
			VulkanContext::Get().DeferDelete([dev, h, m] { vkDestroyBuffer(dev, h, nullptr); VulkanContext::Get().Free(m); });
			b = {};
		}

		Buf Upload(const void* data, VkDeviceSize size, VkBufferUsageFlags usage) {
			auto& ctx = VulkanContext::Get();
			Buf staging = MakeBuffer(size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, kHost);
			std::memcpy(staging.Memory.Mapped, data, size);
			Buf gpu = MakeBuffer(size, usage | VK_BUFFER_USAGE_TRANSFER_DST_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
			ctx.QueueUpload([&](VkCommandBuffer cmd) {
				VkBufferCopy copy{ 0, 0, size };
				vkCmdCopyBuffer(cmd, staging.Handle, gpu.Handle, 1, &copy);
			}, [dev = ctx.GetDevice(), h = staging.Handle, m = staging.Memory] { vkDestroyBuffer(dev, h, nullptr); VulkanContext::Get().Free(m); }, size);
			return gpu;
		}

		void EnsureGpu(Buf& b, VkDeviceSize size) {
			if (b.Handle && b.Size >= size) return;
			Drop(b);
			b = MakeBuffer(std::max<VkDeviceSize>(size, 4096) * 3 / 2, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
		}

		void EnsureHost(Buf& b, VkDeviceSize size, VkBufferUsageFlags usage) {
			if (b.Handle && b.Size >= size) return;
			Drop(b);
			b = MakeBuffer(std::max<VkDeviceSize>(size, 4096) * 3 / 2, usage, kHost);
		}

		// ============================================================================
		// GPU LAYOUTS (scalar, see PathTracerShaders.h)
		// ============================================================================

		struct GPUInstance {
			glm::mat4 Model, ModelInv, PrevModel;
			VkDeviceAddress Vertices, Indices, PrevVertices, Params, Cdf;
			int Material, Entity, Light, Group;
			uint32_t Tex[12];
			float Identity, Pad;
		};
		static_assert(sizeof(GPUInstance) == 304 && sizeof(GPUInstance) % 16 == 0);

		struct GPUEmissive { int Instance; uint32_t Triangles; float Cdf, Prob, Radiance; glm::vec3 Color; float Uniform; uint32_t Trail; };
		struct GPULightNode { glm::vec4 Sphere; float Power; int Child; };

		struct GPUFrame {
			glm::mat4 View, Proj, ViewProj, InvViewProj, PrevViewProj;
			glm::vec4 CamPos, CamRight, CamUp, CamForward, PrevCamPos;
			glm::vec4 Env, EnvDist;
			glm::ivec4 Counts, Quality;
			glm::vec4 Params, Size, Jitter, Background;
			glm::ivec4 Accum;
			glm::vec4 PixelCone;
			glm::vec4 Ray0, RayDX, RayDY, PrevRay0, PrevRayDX, PrevRayDY;
			glm::vec4 Filter, Cache, Out, Caustic, Caustic2, Adapt, Adapt2, Adapt3;
		};
		struct GPUCausticPair { glm::vec4 Sphere; glm::ivec4 Ids; glm::vec4 Pick; };
		struct LightRecord { glm::vec4 PosRange, DirType, Color, Cone, Axis; };   // of the lights buffer
		constexpr int kFlagTintedShadows = 1, kFlagNoEmissiveLight = 2;

		enum Image { Diff, Spec, Emit, DAlb, SAlb, Guide0, Guide1, Motion, DHist0, DHist1, SHist0, SHist1, Mom0, Mom1, DFil0, DFil1, SFil0, SFil1, Accum, Taa0, Taa1, Out, Aux, Stat0, Stat1, FastD0, FastD1, FastS0, FastS1, ChangeD, ChangeS, Comp, Sun, SunH0, SunH1, SunF, FilterGuide0, FilterGuide1, Change, Book0, Book1, ImageCount };
		constexpr uint32_t kImageSlots = 44;
		constexpr uint32_t kMaxTextures = 4096;
		constexpr uint32_t kMaxViews = 2;
		constexpr uint32_t kPayloadSize = 128;
		constexpr uint32_t kStageTimes = 13;                    // split paths: their start, then four per batch
		constexpr uint32_t kStages = 9, kFilterTimes = kStageTimes + 1 + 16 * kStages, kTimes = kFilterTimes + 10;   // start, then the end of every pass (9...: traversal probes)
		constexpr uint32_t kCounters = 192;                 // (128...: how many things the split passes made)
		constexpr uint32_t kCacheEntries = 1u << 20;
		// Measured (36 dancing characters, RTX 4070 Laptop): a build costs so much, and a frame on an updated structure
		// this much at most when the bones are as far apart as the mesh is big
		constexpr float kBuildMsPerTriangle = 1.0e-5f, kDebtPerFrame = 8.0e-4f;
		constexpr uint32_t kPhotonCells = 1u << 18;
		constexpr uint32_t kBaseGroups = 17;
		constexpr double kPathBudget = 224.0 * 1048576.0;   // bytes, of what the paths that go on take
		constexpr uint32_t kOneThreads = 65536;             // of the general path, when each is a sample   // raygen, miss, shadow miss, raygen of the radiance cache, of the caustics, of the direct light, of the reservoirs, of the split paths (first surface, what is left), of the opacity micromaps

		uint64_t Hash(uint64_t h, const void* data, size_t size) {
			const uint8_t* p = static_cast<const uint8_t*>(data);
			size_t i = 0;
			for (; i + 8 <= size; i += 8) { uint64_t v; std::memcpy(&v, p + i, 8); h = (h ^ v) * 0x9E3779B97F4A7C15ull; h ^= h >> 29; }
			for (; i < size; i++) h = (h ^ p[i]) * 1099511628211ull;
			return h;
		}
		template<typename T> uint64_t Hash(uint64_t h, const T& v) { return Hash(h, &v, sizeof(T)); }

		VkPipelineCreateFlags MicromapFlag() { return VulkanContext::Get().HasOpacityMicromaps() ? VK_PIPELINE_CREATE_RAY_TRACING_OPACITY_MICROMAP_BIT_EXT : 0; }

		float Halton(uint32_t i, uint32_t base) {
			float f = 1.0f, r = 0.0f;
			while (i > 0) { f /= static_cast<float>(base); r += f * static_cast<float>(i % base); i /= base; }
			return r;
		}

		std::vector<uint32_t> CompileStage(const std::string& source, shaderc_shader_kind kind, const std::string& name, const std::vector<const char*>& defines) {
			shaderc::Compiler compiler;
			shaderc::CompileOptions options;
			options.SetTargetEnvironment(shaderc_target_env_vulkan, shaderc_env_version_vulkan_1_3);
			options.SetOptimizationLevel(shaderc_optimization_level_performance);
			for (const char* d : defines) options.AddMacroDefinition(d);
			if (VulkanContext::Get().HasShaderClock()) options.AddMacroDefinition("PT_CLOCK");
			auto result = compiler.CompileGlslToSpv(source, kind, name.c_str(), options);
			if (result.GetCompilationStatus() != shaderc_compilation_status_success) {
				LNX_LOG_ERROR("Path tracer shader {0}: {1}", name, result.GetErrorMessage());
				return {};
			}
			return { result.cbegin(), result.cend() };
		}

		VkShaderModule MakeModule(const std::vector<uint32_t>& spirv) {
			if (spirv.empty()) return VK_NULL_HANDLE;
			VkShaderModuleCreateInfo info{ VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO };
			info.codeSize = spirv.size() * 4;
			info.pCode = spirv.data();
			VkShaderModule m = VK_NULL_HANDLE;
			vkCreateShaderModule(VulkanContext::Get().GetDevice(), &info, nullptr, &m);
			return m;
		}

		std::string ReplaceAll(std::string s, const std::string& from, const std::string& to) {
			for (size_t p = s.find(from); p != std::string::npos; p = s.find(from, p + to.size())) s.replace(p, from.size(), to);
			return s;
		}

		void MemoryBarrier(VkCommandBuffer cmd, VkPipelineStageFlags2 src, VkAccessFlags2 srcAccess, VkPipelineStageFlags2 dst, VkAccessFlags2 dstAccess) {
			VkMemoryBarrier2 b{ VK_STRUCTURE_TYPE_MEMORY_BARRIER_2 };
			b.srcStageMask = src; b.srcAccessMask = srcAccess;
			b.dstStageMask = dst; b.dstAccessMask = dstAccess;
			VkDependencyInfo dep{ VK_STRUCTURE_TYPE_DEPENDENCY_INFO };
			dep.memoryBarrierCount = 1;
			dep.pMemoryBarriers = &b;
			vkCmdPipelineBarrier2(cmd, &dep);
		}

		// ============================================================================
		// SEAM-EXACT SLIVER REFINEMENT
		// ============================================================================

		// Long thin triangles across the axes have huge boxes full of nothing: every ray that crosses them tests the
		// triangle. Their long edges are cut in as many pieces as their own box asks for (the same on every triangle
		// that shares them: no T junctions) and a strip is sewn between them. Normals and tangents of the new vertices
		// are not normalized, so that everything interpolates as before: the surface is the same.
		// Returns whether something changed
		bool RefineSlivers(const Mesh& mesh, std::vector<Vertex>& V, std::vector<uint32_t>& I) {
			const auto& sv = mesh.GetVertices();
			const auto& si = mesh.GetIndices();
			const size_t triangles = si.size() / 3;
			if (triangles < 2 || triangles > 4000000) return false;
			const glm::vec3 size = mesh.GetAABBMax() - mesh.GetAABBMin();
			const float root = 2.0f * (size.x * size.y + size.y * size.z + size.z * size.x);
			if (!(root > 1e-12f)) return false;
			auto boxOf = [](const glm::vec3& d) { return 2.0f * (d.x * d.y + d.y * d.z + d.z * d.x); };
			auto thin = [&](const glm::vec3& a, const glm::vec3& b, const glm::vec3& c, float& box) {
				box = boxOf(glm::max(a, glm::max(b, c)) - glm::min(a, glm::min(b, c)));
				return box > 12.0f * glm::length(glm::cross(b - a, c - a));
			};
			// Worth a look? (what is saved has to matter next to the whole object)
			float least = root * 2e-4f;
			double waste = 0.0;
			for (size_t t = 0; t < triangles; t++) {
				float box;
				if (thin(sv[si[t * 3]].Position, sv[si[t * 3 + 1]].Position, sv[si[t * 3 + 2]].Position, box) && box > 2.0f * least) waste += box;
			}
			if (waste < root * 0.5) return false;

			// Vertices at the same place (seams): one name
			struct Place { uint32_t x, y, z; bool operator==(const Place& o) const { return x == o.x && y == o.y && z == o.z; } };
			struct PlaceHash { size_t operator()(const Place& p) const { return (p.x * 73856093u) ^ (p.y * 19349663u) ^ (p.z * 83492791u); } };
			std::unordered_map<Place, uint32_t, PlaceHash> places;
			places.reserve(sv.size());
			std::vector<uint32_t> name(sv.size());
			for (size_t i = 0; i < sv.size(); i++) {
				const glm::vec3 q = sv[i].Position + 0.0f;   // (-0 = 0)
				Place key;
				std::memcpy(&key, &q, sizeof(key));
				name[i] = places.emplace(key, static_cast<uint32_t>(places.size())).first->second;
			}
			auto edgeKey = [](uint32_t a, uint32_t b) { return a < b ? (static_cast<uint64_t>(a) << 32) | b : (static_cast<uint64_t>(b) << 32) | a; };
			std::unordered_set<uint64_t> marked;                // long edges of thin triangles
			for (size_t t = 0; t < triangles; t++) {
				const uint32_t* i = &si[t * 3];
				float box;
				if (!thin(sv[i[0]].Position, sv[i[1]].Position, sv[i[2]].Position, box)) continue;
				for (int k = 0; k < 3; k++)
					if (boxOf(glm::abs(sv[i[k]].Position - sv[i[(k + 1) % 3]].Position)) > least) marked.insert(edgeKey(name[i[k]], name[i[(k + 1) % 3]]));
			}
			auto pieces = [&](uint32_t a, uint32_t b) {
				if (!marked.count(edgeKey(name[a], name[b]))) return 1;
				return std::clamp(static_cast<int>(std::ceil(std::sqrt(boxOf(glm::abs(sv[a].Position - sv[b].Position)) / least))), 1, 64);
			};
			// Within the budget: bigger pieces until it fits
			const size_t most = triangles + std::min<size_t>(triangles * 32, 800000);
			for (int tries = 0; tries < 12; tries++, least *= 2.0f) {
				size_t total = 0;
				for (size_t t = 0; t < triangles; t++) total += pieces(si[t * 3], si[t * 3 + 1]) + pieces(si[t * 3 + 1], si[t * 3 + 2]) + pieces(si[t * 3 + 2], si[t * 3]) - 2;
				if (total <= most) break;
			}

			V = sv;
			I.clear();
			I.reserve(si.size() * 2);
			std::unordered_map<uint64_t, uint32_t> chains;       // pair of vertices -> first new one (the others follow)
			auto chain = [&](uint32_t from, uint32_t to, std::vector<uint32_t>& out) {
				const int n = pieces(from, to);
				out.clear();
				out.push_back(from);
				if (n > 1) {
					// Always computed in the same direction: both sides of a seam get the same places
					const bool flip = name[from] > name[to];
					const uint32_t a = flip ? to : from, b = flip ? from : to;
					auto it = chains.find((static_cast<uint64_t>(a) << 32) | b);
					if (it == chains.end()) {
						it = chains.emplace((static_cast<uint64_t>(a) << 32) | b, static_cast<uint32_t>(V.size())).first;
						for (int k = 1; k < n; k++) {
							const float f = static_cast<float>(k) / static_cast<float>(n);
							const Vertex va = V[a], vb = V[b];
							Vertex m = va;
							m.Position = va.Position + (vb.Position - va.Position) * f;
							m.Normal = va.Normal + (vb.Normal - va.Normal) * f;
							m.TexCoords = va.TexCoords + (vb.TexCoords - va.TexCoords) * f;
							m.Tangent = va.Tangent + (vb.Tangent - va.Tangent) * f;
							m.Bitangent = va.Bitangent + (vb.Bitangent - va.Bitangent) * f;
							V.push_back(m);
						}
					}
					for (int k = 1; k < n; k++) out.push_back(it->second + static_cast<uint32_t>(flip ? n - 1 - k : k - 1));
				}
				out.push_back(to);
			};
			std::vector<uint32_t> A, C, base;
			auto add = [&](uint32_t x, uint32_t y, uint32_t z) { I.push_back(x); I.push_back(y); I.push_back(z); };
			for (size_t t = 0; t < triangles; t++) {
				// The least cut edge is the base (a, c), the strip goes from the corner in front of it
				int cut[3], k = 0;
				for (int e = 0; e < 3; e++) cut[e] = pieces(si[t * 3 + e], si[t * 3 + (e + 1) % 3]);
				for (int e = 1; e < 3; e++) if (cut[e] < cut[k]) k = e;
				const uint32_t c = si[t * 3 + k], a_ = si[t * 3 + (k + 1) % 3], b_ = si[t * 3 + (k + 2) % 3];   // base c -> a, corner b
				if (cut[0] + cut[1] + cut[2] == 3) { add(a_, b_, c); continue; }
				chain(b_, a_, A);
				chain(b_, c, C);
				chain(a_, c, base);
				const size_t N = A.size() - 1, M = C.size() - 1;
				size_t i = 1, j = 1;
				auto last = [&](uint32_t x) { for (size_t q = 0; q + 1 < base.size(); q++) add(base[q], x, base[q + 1]); };   // the triangle with the base
				if (N == 1 && M == 1) { last(b_); continue; }
				add(A[1], b_, C[1]);
				while (i < N || j < M) {
					const bool left = j >= M || (i < N && static_cast<double>(i + 1) / N <= static_cast<double>(j + 1) / M);
					const uint32_t near_ = left ? A[i] : C[j];
					if (left) i++; else j++;
					if (i == N && j == M) last(near_);
					else add(A[i], near_, C[j]);
				}
			}
			return I.size() > si.size();
		}
	}

	// ============================================================================
	// STATE
	// ============================================================================

	struct VulkanPathTracer::Impl {
		bool Failed = false;
		VkDescriptorSetLayout Set0Layout = VK_NULL_HANDLE, Set1Layout = VK_NULL_HANDLE;
		VkPipelineLayout Layout = VK_NULL_HANDLE, SkinLayout = VK_NULL_HANDLE;
		VkDescriptorPool BindlessPool = VK_NULL_HANDLE;
		VkDescriptorSet Set1 = VK_NULL_HANDLE;
		VkPipeline ProbePipe = VK_NULL_HANDLE, SkinPipe = VK_NULL_HANDLE, TemporalPipe = VK_NULL_HANDLE, AtrousPipe = VK_NULL_HANDLE, DetectPipe = VK_NULL_HANDLE, DetectTilesPipe = VK_NULL_HANDLE, CompositePipe = VK_NULL_HANDLE, ResolvePipe = VK_NULL_HANDLE, DirectPipe = VK_NULL_HANDLE, CachePipe = VK_NULL_HANDLE;
		VkPipeline Detect2Pipe = VK_NULL_HANDLE, DetectSumPipe = VK_NULL_HANDLE, Temporal2Pipe = VK_NULL_HANDLE, Atrous2Pipe[4] = {}, Direct2Pipe = VK_NULL_HANDLE;   // second version of the filter (wavelet: steps 1, 2, 4, any)
		Buf CacheKeys, CacheAcc, CacheData;
		bool CacheClear = true;
		// Is the cache worth its time? (what it saves less what it takes, smoothed; frames it has been looked at; until when it rests, for how long)
		float CacheGain = 0.0f;
		uint32_t CacheLooked = 0, CacheRestFor = 900;
		uint64_t CacheRest = 0;
		Buf PhotonHeads, Photons;
		Buf PathRecs, PathQueue, PathVisible;
		std::vector<float> Sobol;            // points of every byte of the index (see rnd4), at the start of EnvCdf
		uint64_t PathSmall = 0;              // last frame when they were not much bigger than needed
		VkPipeline BouncePipe = VK_NULL_HANDLE, BounceMorePipe = VK_NULL_HANDLE, SplitArgsPipe = VK_NULL_HANDLE, BounceWavePipe = VK_NULL_HANDLE, ShadeHitPipe = VK_NULL_HANDLE, FinishPipe = VK_NULL_HANDLE, ShadePipe = VK_NULL_HANDLE, ShadeVariants[4] = {};
		// Objects able to focus light, learnt from what the paths find on them
		struct CasterInfo { bool Caster = false; uint32_t Misses = 0; float Seen = 1.0f; };   // Seen: how much paths have met it lately
		std::unordered_map<uint64_t, CasterInfo> CasterKnown;
		// Sky brighter than a level: luminance in order, what is above each one
		std::vector<float> EnvSorted, EnvSumL, EnvSumW;
		float EnvExcess(float level) const {
			const size_t i = std::upper_bound(EnvSorted.begin(), EnvSorted.end(), level) - EnvSorted.begin();
			return i < EnvSorted.size() ? std::max(EnvSumL[i] - level * EnvSumW[i], 0.0f) : 0.0f;
		}
		Ref<VulkanTexture2D> White, Black;

		// ---- Materials ----
		struct Job { uint64_t Key = 0; std::string Source; bool AnyHit = false, ShadowHit = false, Blended = false, Derivatives = false; };
		// Arms of the governor: 0 without reordering, 1 with it
		struct Linked { VkPipeline Pipelines[2] = {}; std::vector<uint64_t> Keys; int Mode = 0; bool Count = false; };
		struct Variant {
			VkPipeline Pipeline = VK_NULL_HANDLE;
			Buf SBT;
			VkStridedDeviceAddressRegionKHR Raygen{}, RaygenCache{}, RaygenCaustics{}, RaygenDirect{}, RaygenReuse{}, RaygenFirst{}, RaygenNext{}, RaygenOpacity{}, RaygenVisible{}, RaygenRest{}, RaygenChain{}, RaygenJobs{}, RaygenOne{}, RaygenHit{}, RaygenWaveJobs{}, Miss{}, Hit{}, Callable{};
		};
		std::thread Worker;
		std::mutex Mutex;
		std::condition_variable Signal;
		std::deque<Job> Jobs;
		bool Stop = false;
		std::atomic<uint32_t> Pending{ 0 };
		std::atomic<bool> BaseFailed{ false };
		std::unique_ptr<Linked> Ready;
		std::deque<std::pair<VkPipeline, std::chrono::steady_clock::time_point>> Retired;                           // linked by the worker, not in use yet
		std::unordered_set<uint64_t> Requested;                  // main thread
		// Worker only
		std::unordered_map<int, VkPipeline> BaseLib;             // raygen + misses (kind of reordering + 8 counting rays)
		std::vector<std::pair<uint64_t, VkPipeline>> Libraries;  // [0] = classic materials

		Variant Variants[2];
		std::unordered_map<uint64_t, int> Groups;                // material key -> group
		std::atomic<int> WantReorder{ 1 };                       // kind of reordering of the second arm, 0 = only the first
		std::atomic<bool> WantCount{ false };
		bool ActiveCount = false;
		int ActiveReorder = 0;

		// Online Reordering Governor: which arm is faster here, measured. The other one is tried now and then
		struct Governor {
			float Cost[2] = { -1.0f, -1.0f };      // ms per million traced pixels, filtered
			int Arm = 1, Trial = -1, Left = 0, Wait = 24;
			uint32_t Skip = 0, Switches = 0;
			uint64_t Scene = 0;
			void Restart(uint64_t scene) { Scene = scene; Cost[0] = Cost[1] = -1.0f; Trial = -1; Wait = 8; Skip = 6; }
			void Sample(int arm, float cost) { float& c = Cost[arm]; c = c < 0.0f ? cost : c + (cost - c) * 0.25f; }
			int Choose(int period, int length) {
				if (Skip > 0) Skip--;
				if (Trial >= 0) {
					if (--Left > 0) return Trial;
					Trial = -1;
					Wait = period;
					// Better by a margin: it stays
					if (Cost[0] > 0.0f && Cost[1] > 0.0f && Cost[1 - Arm] < Cost[Arm] * 0.97f) { Arm = 1 - Arm; Switches++; }
				}
				else if (--Wait <= 0) { Trial = 1 - Arm; Left = length; Cost[Trial] = -1.0f; return Trial; }
				return Arm;
			}
		};
		Governor Gov[kMaxViews];
		int LastArm = -1, ArmAge = 0;

		// ---- BVH ----
		struct Blas {
			VkAccelerationStructureKHR AS = VK_NULL_HANDLE;
			Buf Storage;
			VkDeviceAddress Address = 0;
			uint64_t LastUsed = 0, Built = 0, Version = 0;
			uint32_t Updates = 0, Triangles = 0;
			Buf Vertices, Indices;                // of its own (refined), else those of the mesh
			bool Refined = false;                 // looked at
			// Opacity micromap (alpha that depends on the UV): 0 = not looked at, 1 = waiting, 2 = there, -1 = no
			int OmmState = 0;
			uint64_t FirstUsed = 0;
			VkMicromapEXT Omm = VK_NULL_HANDLE;
			Buf OmmStorage, OmmIndices;
			VkDeviceSize UpdateScratch = 0;
			int Query = -1;                       // waiting for its compacted size
			uint64_t QueryFrame = 0;
		};
		struct Skin { Buf Vertices[2]; int Current = 0; Blas Bvh; uint64_t MeshKey = 0, LastFrame = 0; uint32_t VertexCount = 0; uint64_t PoseHash = 0; bool HasPrevious = false;
			// Traversal Quality Debt: what the updates since the last build are thought to have cost the rays (ms)
			float Debt = 0.0f;
			std::vector<glm::vec3> Built;         // the middle of the mesh in every bone, in the pose of the last build
		};
		struct Emitter { Buf Cdf; float Area = 0.0f; uint64_t LastUsed = 0; };
		std::unordered_map<uint64_t, Blas> Meshes;
		std::unordered_map<uint64_t, Skin> Skins;
		std::unordered_map<uint64_t, Emitter> Emitters;
		VkQueryPool CompactQueries = VK_NULL_HANDLE;
		std::vector<int> FreeQueries;
		Buf Scratch;
		VkDeviceSize ScratchUsed = 0;
		uint64_t BlasBytes = 0;
		uint64_t Tick = 0, Generation = 0;        // Generation: of the contents of the bottom level structures

		// ---- Textures ----
		struct TextureSlot { uint32_t Slot = 0; uint64_t LastUsed = 0; };
		std::unordered_map<uint64_t, TextureSlot> Textures;
		std::vector<uint32_t> FreeSlots;

		Buf EnvCdf;
		uint32_t EnvW = 0, EnvH = 0;
		float EnvIntegral = 0.0f;

		// ---- Views ----
		struct FrameSlot {
			VkDescriptorPool Pool = VK_NULL_HANDLE;
			VkDescriptorSet Set = VK_NULL_HANDLE;
			Buf Frame, Instances, Emissive, LightTree, TlasInstances;
			// What the rays read lives in video memory: reading it over PCIe for every hit is very slow
			Buf GpuFrame, GpuInstances, GpuEmissive, GpuLightTree, GpuLights, GpuMaterials, GpuParams;
			VkAccelerationStructureKHR Tlas = VK_NULL_HANDLE;
			Buf TlasStorage, TlasScratch;
			VkQueryPool Times = VK_NULL_HANDLE;
			bool Seconds = false;
			bool Packed = false;
			float RoundSamples = 0.0f;   // of the last round of samples
			bool CacheUsed = false;
			float Adapted = 0.0f, AdaptedPixels = 0.0f;   // paths more per pixel that were asked for
			bool TimesPending = false, CountersPending = false, Probed = false;
			uint32_t Batches = 0;
			bool Filtered = false, Composed = false;
			int Arm = 0, ArmAge = 0;
			float MegaPixels = 1.0f;
			uint64_t TlasHash = 0, TlasGeneration = 0;
			Buf Counters, CountersRead;
			Buf Pairs, GpuPairs, Seen, SeenRead;
			std::vector<uint64_t> SeenIds;        // instances of the readback
			uint32_t TlasCapacity = 0;
		};
		struct View {
			uint32_t Width = 0, Height = 0;       // of the images
			uint32_t TracedW = 0, TracedH = 0;    // part of them in use
			Ref<VulkanTexture2D> Images[ImageCount];
			FrameSlot Slots[kFramesInFlight];
			std::unordered_map<uint64_t, glm::mat4> Previous, Current;   // instance transforms
			glm::mat4 PrevViewProj{ 1.0f };
			glm::vec4 PrevRay[3] = {};
			glm::vec3 PrevCamPos{ 0.0f };
			uint64_t StateHash = 0;
			uint64_t LastTick = 0;
			uint32_t Accumulated = 0, StillFrames = 0;
			uint64_t FrameIndex = 0;
			bool ManyGoOn = false;
			float AdaptScale = 500.0f, SecondPaths = 0.0f, GoOn = 0.2f, Ways = 0.0f, LightJobs = 0.0f, WaveHits = 0.0f;
			Buf Reservoirs;
			bool ReservoirsValid = false;
			uint64_t ReservoirIds = 0;
			bool HistoryValid = false, TaaValid = false, LensResolved = false, SecondFilter = false;
		};
		View Views[kMaxViews];
		struct CaptureJob { Buf Buffer; std::thread Writer; std::atomic<bool> Done = false; };
		std::vector<std::unique_ptr<CaptureJob>> Captures;

		bool Init();
		void WorkerLoop();
		VkPipeline BuildLibrary(const Job& job);
		void Link();
		bool AdoptPipeline();
		void Retire(VkPipeline pipeline);
		void EnsureImages(View& v, uint32_t w, uint32_t h);
		uint32_t TextureIndex(VulkanTexture2D* t);
		uint64_t MaterialKey(const MaterialGraph::CompiledGraph& g) const;
		void Request(const MaterialGraph::CompiledGraph& g, uint64_t key);
		VkDeviceAddress ScratchFor(VkCommandBuffer cmd, VkDeviceSize size);
		void BuildMesh(VkCommandBuffer cmd, Blas& blas, VkBuffer vertices, VkBuffer indices, uint32_t vertexCount, uint32_t indexCount, bool dynamic, bool update);
		void DropBlas(Blas& b);
		void Compact(VkCommandBuffer cmd);
		void Purge();
	};

	VulkanPathTracer& VulkanPathTracer::Get() { static VulkanPathTracer& p = *new VulkanPathTracer(); return p; }

	bool VulkanPathTracer::IsSupported() { return VulkanContext::IsActive() && VulkanContext::Get().HasRayTracing(); }

	// ============================================================================
	// SETUP
	// ============================================================================

	bool VulkanPathTracer::Impl::Init() {
		auto& ctx = VulkanContext::Get();
		const VkDevice dev = ctx.GetDevice();
		if (!vk.Load(dev)) { LNX_LOG_ERROR("Path tracer: ray tracing functions not available"); return false; }

		const VkShaderStageFlags stages = VK_SHADER_STAGE_RAYGEN_BIT_KHR | VK_SHADER_STAGE_MISS_BIT_KHR | VK_SHADER_STAGE_CLOSEST_HIT_BIT_KHR |
			VK_SHADER_STAGE_ANY_HIT_BIT_KHR | VK_SHADER_STAGE_CALLABLE_BIT_KHR | VK_SHADER_STAGE_COMPUTE_BIT;
		{
			VkDescriptorSetLayoutBinding b[25] = {};
			auto set = [&](uint32_t i, VkDescriptorType type, uint32_t count = 1) { b[i].binding = i; b[i].descriptorType = type; b[i].descriptorCount = count; b[i].stageFlags = stages; };
			set(0, VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR);
			for (uint32_t i : { 1u, 2u, 3u, 4u, 5u, 7u, 10u, 11u, 12u, 13u, 14u, 15u, 16u, 17u, 18u, 19u, 20u, 21u, 22u, 23u, 24u }) set(i, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER);
			set(6, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER);
			set(8, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, kImageSlots);
			set(9, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, kImageSlots);
			VkDescriptorSetLayoutCreateInfo info{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
			info.bindingCount = 25;
			info.pBindings = b;
			vkCreateDescriptorSetLayout(dev, &info, nullptr, &Set0Layout);
		}
		{
			VkDescriptorSetLayoutBinding b{};
			b.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
			b.descriptorCount = kMaxTextures;
			b.stageFlags = stages;
			const VkDescriptorBindingFlags flags = VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT | VK_DESCRIPTOR_BINDING_UPDATE_AFTER_BIND_BIT;
			VkDescriptorSetLayoutBindingFlagsCreateInfo bf{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO };
			bf.bindingCount = 1;
			bf.pBindingFlags = &flags;
			VkDescriptorSetLayoutCreateInfo info{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
			info.pNext = &bf;
			info.flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_UPDATE_AFTER_BIND_POOL_BIT;
			info.bindingCount = 1;
			info.pBindings = &b;
			vkCreateDescriptorSetLayout(dev, &info, nullptr, &Set1Layout);
			const VkDescriptorPoolSize size{ VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, kMaxTextures };
			VkDescriptorPoolCreateInfo pool{ VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };
			pool.flags = VK_DESCRIPTOR_POOL_CREATE_UPDATE_AFTER_BIND_BIT;
			pool.maxSets = 1;
			pool.poolSizeCount = 1;
			pool.pPoolSizes = &size;
			vkCreateDescriptorPool(dev, &pool, nullptr, &BindlessPool);
			VkDescriptorSetAllocateInfo alloc{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
			alloc.descriptorPool = BindlessPool;
			alloc.descriptorSetCount = 1;
			alloc.pSetLayouts = &Set1Layout;
			if (vkAllocateDescriptorSets(dev, &alloc, &Set1) != VK_SUCCESS) return false;
		}
		{
			const VkDescriptorSetLayout layouts[2] = { Set0Layout, Set1Layout };
			const VkPushConstantRange push[2] = { { VK_SHADER_STAGE_COMPUTE_BIT, 0, 32 }, { VK_SHADER_STAGE_RAYGEN_BIT_KHR, 32, 16 } };
			VkPipelineLayoutCreateInfo info{ VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
			info.setLayoutCount = 2;
			info.pSetLayouts = layouts;
			info.pushConstantRangeCount = 2;
			info.pPushConstantRanges = push;
			vkCreatePipelineLayout(dev, &info, nullptr, &Layout);
			VkPushConstantRange skin{ VK_SHADER_STAGE_COMPUTE_BIT, 0, 40 };
			VkPipelineLayoutCreateInfo si{ VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
			si.pushConstantRangeCount = 1;
			si.pPushConstantRanges = &skin;
			vkCreatePipelineLayout(dev, &si, nullptr, &SkinLayout);
		}
		auto compute = [&](const std::string& source, const char* name, VkPipelineLayout layout) {
			VkShaderModule mod = MakeModule(CompileStage(source, shaderc_compute_shader, name, {}));
			VkPipeline p = VK_NULL_HANDLE;
			if (!mod) return p;
			VkComputePipelineCreateInfo info{ VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO };
			info.stage = { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_COMPUTE_BIT, mod, "main" };
			info.layout = layout;
			vkCreateComputePipelines(dev, VK_NULL_HANDLE, 1, &info, nullptr, &p);
			vkDestroyShaderModule(dev, mod, nullptr);
			return p;
		};
		namespace S = PathTracerShaders;
		const std::string head = std::string(S::kCommon) + S::kComputeHeader;
		SkinPipe = compute(S::kSkin, "pt_skin.comp", SkinLayout);
		TemporalPipe = compute(head + S::kTemporal, "pt_temporal.comp", Layout);
		CompositePipe = compute(head + S::kComposite, "pt_composite.comp", Layout);
		DetectPipe = compute(head + S::kDetect, "pt_detect.comp", Layout);
		{
			const std::string head2 = head + S::kFilterCommon;
			Detect2Pipe = compute(head2 + S::kDetect2, "pt_detect2.comp", Layout);
			DetectSumPipe = compute(head2 + S::kDetectSum, "pt_detect_sum.comp", Layout);
			Temporal2Pipe = compute(head2 + S::kTemporal2, "pt_temporal2.comp", Layout);
			Direct2Pipe = compute(head2 + S::kDirect2, "pt_direct2.comp", Layout);
			const int borders[4] = { 1, 2, 4, 0 };
			for (int i = 0; i < 4; i++) Atrous2Pipe[i] = compute(head2 + "#define BORDER " + std::to_string(borders[i]) + "\n" + S::kAtrous2, "pt_atrous2.comp", Layout);
		}
		DetectTilesPipe = compute(head + S::kDetectTiles, "pt_detect_tiles.comp", Layout);
		AtrousPipe = compute(head + S::kAtrous, "pt_atrous.comp", Layout);
		{
			// Compute passes that trace (inline)
			auto inline_ = [&](const std::string& source, const char* name) {
				VkPipeline p = VK_NULL_HANDLE;
				VkShaderModule mod = MakeModule(CompileStage(source, shaderc_compute_shader, name, { "PT_TRACE", "NO_TRACE" }));
				if (!mod) return p;
				VkComputePipelineCreateInfo info{ VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO };
				info.stage = { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_COMPUTE_BIT, mod, "main" };
				info.layout = Layout;
				vkCreateComputePipelines(dev, VK_NULL_HANDLE, 1, &info, nullptr, &p);
				vkDestroyShaderModule(dev, mod, nullptr);
				return p;
			};
			const std::string transport = std::string(S::kCommon) + S::kCache + S::kBsdf + S::kCaustics + S::kLights + S::kRaygen + S::kPathCommon;
			ProbePipe = inline_(std::string(S::kCommon) + S::kProbe, "pt_probe.comp");
			BouncePipe = inline_(transport + S::kSplit + S::kBounce, "pt_bounce.comp");
			BounceMorePipe = inline_(transport + S::kSplit + "#define MORE\n" + S::kBounce, "pt_bounce_more.comp");
			BounceWavePipe = inline_(transport + S::kSplit + "#define WAVE\n" + S::kBounce, "pt_bounce_wave.comp");
			ShadeHitPipe = inline_(transport + S::kSplit + S::kShadeHit, "pt_shade_hit.comp");
			SplitArgsPipe = inline_(transport + S::kSplit + S::kSplitArgs, "pt_args.comp");
			for (int i = 0; i < 4; i++)   // packed records | nothing behind glass or in mirrors
				ShadeVariants[i] = inline_(transport + S::kSplit + ((i & 1) ? "#define PACKED\n" : "") + ((i & 2) ? "#define NOCHAIN\n" : "") + S::kShade, "pt_shade.comp");
			ShadePipe = ShadeVariants[0] && ShadeVariants[1] && ShadeVariants[2] && ShadeVariants[3] ? ShadeVariants[0] : VK_NULL_HANDLE;
			FinishPipe = inline_(transport + S::kSplit + S::kFinish, "pt_finish.comp");
			PathQueue = MakeBuffer(256, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
			EnsureGpu(PathRecs, 4096);
			EnsureGpu(PathVisible, 4096);
		}
		DirectPipe = compute(head + S::kDirect, "pt_direct.comp", Layout);
		ResolvePipe = compute(head + S::kResolve, "pt_resolve.comp", Layout);
		CachePipe = compute(std::string(S::kCommon) + S::kCache + S::kCacheResolve, "pt_cache.comp", Layout);
		for (auto [b, size] : { std::pair<Buf*, VkDeviceSize>{ &CacheKeys, 4 }, { &CacheAcc, 16 }, { &CacheData, 16 } })
			*b = MakeBuffer(size * kCacheEntries, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
		PhotonHeads = MakeBuffer(kPhotonCells * 8 + 16 + kPhotonCells / 8, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
		EnsureGpu(Photons, 4096);
		if (!CachePipe) return false;
		if (!SkinPipe || !CompositePipe || !DetectPipe || !DetectTilesPipe || !TemporalPipe || !AtrousPipe || !DirectPipe || !ResolvePipe) return false;

		VkQueryPoolCreateInfo query{ VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO };
		query.queryType = VK_QUERY_TYPE_ACCELERATION_STRUCTURE_COMPACTED_SIZE_KHR;
		query.queryCount = 512;
		vkCreateQueryPool(dev, &query, nullptr, &CompactQueries);
		for (int i = 511; i >= 0; i--) FreeQueries.push_back(i);

		const uint32_t white = 0xFFFFFFFF, black = 0xFF000000;
		White = CreateRef<VulkanTexture2D>(RHI::TextureDesc(1, 1, RHI::TextureFormat::RGBA8), &white, 4);
		Black = CreateRef<VulkanTexture2D>(RHI::TextureDesc(1, 1, RHI::TextureFormat::RGBA8), &black, 4);
		for (uint32_t i = kMaxTextures - 1; i > 0; i--) FreeSlots.push_back(i);
		{
			VkDescriptorImageInfo image{ White->GetDefaultSampler(), White->GetView(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
			VkWriteDescriptorSet w{ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, Set1, 0, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &image, nullptr, nullptr };
			vkUpdateDescriptorSets(dev, 1, &w, 0, nullptr);
		}
		for (View& v : Views)
			for (FrameSlot& s : v.Slots) {
				const VkDescriptorPoolSize sizes[] = { { VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, 1 }, { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 28 },
					{ VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, kImageSlots + 1 }, { VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, kImageSlots } };
				VkDescriptorPoolCreateInfo pool{ VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };
				pool.maxSets = 1;
				pool.poolSizeCount = 4;
				pool.pPoolSizes = sizes;
				vkCreateDescriptorPool(dev, &pool, nullptr, &s.Pool);
				VkDescriptorSetAllocateInfo alloc{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
				alloc.descriptorPool = s.Pool;
				alloc.descriptorSetCount = 1;
				alloc.pSetLayouts = &Set0Layout;
				if (vkAllocateDescriptorSets(dev, &alloc, &s.Set) != VK_SUCCESS) return false;
				VkQueryPoolCreateInfo times{ VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO };
				times.queryType = VK_QUERY_TYPE_TIMESTAMP;
				times.queryCount = kTimes;
				vkCreateQueryPool(dev, &times, nullptr, &s.Times);
			}
		{
			// Sobol points of every byte of the index (dimensions 2, 3, 4), low byte and high byte
			static const uint32_t kSobol[3][16] = {
				{ 0x80000000u, 0xc0000000u, 0xa0000000u, 0xf0000000u, 0x88000000u, 0xcc000000u, 0xaa000000u, 0xff000000u, 0x80800000u, 0xc0c00000u, 0xa0a00000u, 0xf0f00000u, 0x88880000u, 0xcccc0000u, 0xaaaa0000u, 0xffff0000u },
				{ 0x80000000u, 0xc0000000u, 0x60000000u, 0x90000000u, 0xe8000000u, 0x5c000000u, 0x8e000000u, 0xc5000000u, 0x68800000u, 0x9cc00000u, 0xee600000u, 0x55900000u, 0x80680000u, 0xc09c0000u, 0x60ee0000u, 0x90550000u },
				{ 0x80000000u, 0xc0000000u, 0x20000000u, 0x50000000u, 0xf8000000u, 0x74000000u, 0xa2000000u, 0x93000000u, 0xd8800000u, 0x25400000u, 0x59e00000u, 0xe6d00000u, 0x78080000u, 0xb40c0000u, 0x82020000u, 0xc3050000u } };
			std::vector<uint32_t> table(512 * 3, 0);
			for (uint32_t k = 0; k < 2; k++)
				for (uint32_t i = 0; i < 256; i++)
					for (uint32_t d = 0; d < 3; d++)
						for (uint32_t b = 0; b < 8; b++) if (i & (1u << b)) table[(k * 256 + i) * 3 + d] ^= kSobol[d][k * 8 + b];
			Sobol.resize(table.size());
			std::memcpy(Sobol.data(), table.data(), table.size() * 4);
			EnvCdf = Upload(Sobol.data(), Sobol.size() * sizeof(float), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
		}

		// Ray generation and classic materials first, then whatever the scene uses
		Pending = 1;
		Worker = std::thread([this] { WorkerLoop(); });
		return true;
	}

	bool VulkanPathTracer::Prepare() {
		if (!IsSupported()) return false;
		if (!m) {
			m = new Impl();
			if (!m->Init()) { m->Failed = true; LNX_LOG_ERROR("The path tracer could not start"); }
			else VulkanContext::Get().AddShutdownCallback([this] { Shutdown(); });
		}
		if (m->Failed || m->BaseFailed) return false;
		{
			const PathTracerConfig& c = PostProcessRenderer::GetConfig().PathTracer;
			m->WantReorder = !c.InvocationReorder || !VulkanContext::Get().HasInvocationReorder() ? 0 : 1;
		}
		m->WantCount = PostProcessRenderer::GetConfig().PathTracer.CountRays;
		m->AdoptPipeline();
		return m->Variants[0].Pipeline != VK_NULL_HANDLE;
	}

	void VulkanPathTracer::FinishCaptures(bool wait) {
		if (!m) return;
		std::erase_if(m->Captures, [wait](auto& job) {
			if (!wait && !job->Done) return false;
			job->Writer.join();
			vkDestroyBuffer(VulkanContext::Get().GetDevice(), job->Buffer.Handle, nullptr);
			VulkanContext::Get().Free(job->Buffer.Memory);
			return true;
		});
	}

	void VulkanPathTracer::Shutdown() {
		FinishCaptures(true);
		if (!m || !m->Worker.joinable()) return;
		{
			std::lock_guard<std::mutex> lock(m->Mutex);
			m->Stop = true;
		}
		m->Signal.notify_all();
		m->Worker.join();
	}

	// ============================================================================
	// MATERIALS: one hit group (and a callable for its emission) per node graph
	// ============================================================================

	uint64_t VulkanPathTracer::Impl::MaterialKey(const MaterialGraph::CompiledGraph& g) const {
		return g.CodeHash * 32 + (g.Forward ? 1 : 0) + (g.UsesAlpha ? 2 : 0) + (g.Transmissive ? 4 : 0) + 8;
	}

	void VulkanPathTracer::Impl::Request(const MaterialGraph::CompiledGraph& g, uint64_t key) {
		if (!Requested.insert(key).second) return;
		namespace S = PathTracerShaders;
		Job job;
		job.Key = key;
		std::string code = ReplaceAll(ReplaceAll(g.Code, "gl_FrontFacing", "gFront"), "gl_FragCoord", "gFragCoord");
		job.Source = std::string(S::kCommon) + S::kMaterialHeader + S::kMaterialGraph + S::kMaterialLight + S::kMaterialDefines + code + S::kMaterialMain;
		job.AnyHit = g.UsesAlpha;
		job.ShadowHit = g.UsesAlpha || g.Transmissive;
		job.Blended = g.Forward;
		job.Derivatives = g.UsesDerivatives;
		Pending++;
		{
			std::lock_guard<std::mutex> lock(Mutex);
			Jobs.push_back(std::move(job));
		}
		Signal.notify_one();
	}

	VkPipeline VulkanPathTracer::Impl::BuildLibrary(const Job& job) {
		const VkDevice dev = VulkanContext::Get().GetDevice();
		char name[48];
		snprintf(name, sizeof(name), "pt_%016llx", static_cast<unsigned long long>(job.Key));
		std::vector<VkPipelineShaderStageCreateInfo> stages;
		auto add = [&](shaderc_shader_kind kind, VkShaderStageFlagBits stage, const char* define, const char* suffix) -> uint32_t {
			std::vector<const char*> defines = { "PT_TRACE", define };
			if (job.Blended) defines.push_back("BLENDED");
			if (job.Derivatives && stage == VK_SHADER_STAGE_CLOSEST_HIT_BIT_KHR) defines.push_back("DERIVATIVES");
			VkShaderModule mod = MakeModule(CompileStage(job.Source, kind, std::string(name) + suffix, defines));
			if (!mod) return VK_SHADER_UNUSED_KHR;
			stages.push_back({ VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, stage, mod, "main" });
			return static_cast<uint32_t>(stages.size() - 1);
		};
		VkRayTracingShaderGroupCreateInfoKHR groups[3];
		for (auto& g : groups) {
			g = { VK_STRUCTURE_TYPE_RAY_TRACING_SHADER_GROUP_CREATE_INFO_KHR };
			g.type = VK_RAY_TRACING_SHADER_GROUP_TYPE_TRIANGLES_HIT_GROUP_KHR;
			g.generalShader = g.closestHitShader = g.anyHitShader = g.intersectionShader = VK_SHADER_UNUSED_KHR;
		}
		groups[2].type = VK_RAY_TRACING_SHADER_GROUP_TYPE_GENERAL_KHR;
		groups[0].closestHitShader = add(shaderc_closesthit_shader, VK_SHADER_STAGE_CLOSEST_HIT_BIT_KHR, "STAGE_CHIT", ".rchit");
		if (job.AnyHit) groups[0].anyHitShader = add(shaderc_anyhit_shader, VK_SHADER_STAGE_ANY_HIT_BIT_KHR, "STAGE_AHIT", ".rahit");
		if (job.ShadowHit) groups[1].anyHitShader = add(shaderc_anyhit_shader, VK_SHADER_STAGE_ANY_HIT_BIT_KHR, "STAGE_SHADOW", ".shadow.rahit");
		groups[2].generalShader = add(shaderc_callable_shader, VK_SHADER_STAGE_CALLABLE_BIT_KHR, "STAGE_CALL", ".rcall");
		const bool ok = groups[0].closestHitShader != VK_SHADER_UNUSED_KHR && groups[2].generalShader != VK_SHADER_UNUSED_KHR;

		VkPipeline pipeline = VK_NULL_HANDLE;
		if (ok) {
			VkRayTracingPipelineInterfaceCreateInfoKHR interface_{ VK_STRUCTURE_TYPE_RAY_TRACING_PIPELINE_INTERFACE_CREATE_INFO_KHR };
			interface_.maxPipelineRayPayloadSize = kPayloadSize;
			interface_.maxPipelineRayHitAttributeSize = 8;
			VkRayTracingPipelineCreateInfoKHR info{ VK_STRUCTURE_TYPE_RAY_TRACING_PIPELINE_CREATE_INFO_KHR };
			info.flags = VK_PIPELINE_CREATE_LIBRARY_BIT_KHR | MicromapFlag();
			info.stageCount = static_cast<uint32_t>(stages.size());
			info.pStages = stages.data();
			info.groupCount = 3;
			info.pGroups = groups;
			info.maxPipelineRayRecursionDepth = 1;
			info.pLibraryInterface = &interface_;
			info.layout = Layout;
			if (vk.CreatePipelines(dev, VK_NULL_HANDLE, VK_NULL_HANDLE, 1, &info, nullptr, &pipeline) != VK_SUCCESS) pipeline = VK_NULL_HANDLE;
		}
		for (auto& s : stages) vkDestroyShaderModule(dev, s.module, nullptr);
		return pipeline;
	}

	// Links every library built so far (worker thread)
	void VulkanPathTracer::Impl::Link() {
		const VkDevice dev = VulkanContext::Get().GetDevice();
		const int mode = WantReorder;
		namespace S = PathTracerShaders;
		VkRayTracingPipelineInterfaceCreateInfoKHR interface_{ VK_STRUCTURE_TYPE_RAY_TRACING_PIPELINE_INTERFACE_CREATE_INFO_KHR };
		interface_.maxPipelineRayPayloadSize = kPayloadSize;
		interface_.maxPipelineRayHitAttributeSize = 8;

		const bool count = WantCount;
		auto baseFor = [&](int kind) -> VkPipeline {
		VkPipeline& base = BaseLib[kind + (count ? 8 : 0)];
		if (!base) {
			std::vector<const char*> defines = { "PT_TRACE" };
			if (kind > 0) defines.push_back("REORDER");
			if (count) defines.push_back("PT_COUNT");
			auto with = [](std::vector<const char*> list, const char* more) { list.push_back(more); return list; };
			const std::string transport = std::string(S::kCommon) + S::kCache + S::kBsdf + S::kCaustics + S::kLights + S::kRaygen + S::kPathCommon;
			// Without reordering: in the rooms full of glass it is slower with it, and the compiler of the driver (NVIDIA
			// 610.78) falls in its own thread seconds later, in some builds always (null object, nvrtum64 + 0x26c0b1)
			std::vector<const char*> plain = { "PT_TRACE", "SPLIT" };
			if (count) plain.push_back("PT_COUNT");
			VkShaderModule mods[kBaseGroups] = {
				MakeModule(CompileStage(transport + S::kRaygenMain, shaderc_raygen_shader, "pt.rgen", defines)),
				MakeModule(CompileStage(std::string(S::kCommon) + S::kMiss, shaderc_miss_shader, "pt.rmiss", defines)),
				MakeModule(CompileStage(std::string(S::kCommon) + S::kShadowMiss, shaderc_miss_shader, "pt_shadow.rmiss", defines)),
				MakeModule(CompileStage(transport + S::kCacheWrite + S::kRaygenCache, shaderc_raygen_shader, "pt_cache.rgen", defines)),
				MakeModule(CompileStage(transport + S::kRaygenCaustics, shaderc_raygen_shader, "pt_caustics.rgen", defines)),
				MakeModule(CompileStage(transport + S::kRaygenDirect, shaderc_raygen_shader, "pt_direct.rgen", defines)),
				MakeModule(CompileStage(transport + S::kRaygenReuse, shaderc_raygen_shader, "pt_reuse.rgen", defines)),
				MakeModule(CompileStage(transport + S::kSplit + S::kRaygenMain, shaderc_raygen_shader, "pt_first.rgen", plain)),
				MakeModule(CompileStage(transport + S::kSplit + S::kRaygenMain, shaderc_raygen_shader, "pt_next.rgen", with(with(defines, "SPLIT"), "SPLIT_NEXT"))),
				MakeModule(CompileStage(transport + S::kRaygenOpacity, shaderc_raygen_shader, "pt_opacity.rgen", defines)),
				MakeModule(CompileStage(transport + S::kSplit + S::kRaygenVisible, shaderc_raygen_shader, "pt_visible.rgen", defines)),
				MakeModule(CompileStage(transport + S::kSplit + S::kRaygenRest, shaderc_raygen_shader, "pt_rest.rgen", defines)),
				MakeModule(CompileStage(transport + S::kSplit + S::kRaygenChain, shaderc_raygen_shader, "pt_chain.rgen", plain)),
				MakeModule(CompileStage(transport + S::kSplit + S::kRaygenJobs, shaderc_raygen_shader, "pt_jobs.rgen", plain)),
				MakeModule(CompileStage(transport + S::kSplit + S::kRaygenMain, shaderc_raygen_shader, "pt_one.rgen", with(plain, "SPLIT_ONE"))),
				MakeModule(CompileStage(transport + S::kSplit + S::kRaygenHit, shaderc_raygen_shader, "pt_hit.rgen", defines)),
				MakeModule(CompileStage(transport + S::kSplit + S::kRaygenWaveJobs, shaderc_raygen_shader, "pt_wave_jobs.rgen", plain)) };
			if (mods[0] && mods[1] && mods[2] && mods[3] && mods[4] && mods[5] && mods[6] && mods[7] && mods[8] && mods[9] && mods[10] && mods[11] && mods[12] && mods[13] && mods[14] && mods[15] && mods[16]) {
				VkPipelineShaderStageCreateInfo stages[kBaseGroups];
				VkRayTracingShaderGroupCreateInfoKHR groups[kBaseGroups];
				for (uint32_t i = 0; i < kBaseGroups; i++) {
					stages[i] = { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, i == 0 || i >= 3 ? VK_SHADER_STAGE_RAYGEN_BIT_KHR : VK_SHADER_STAGE_MISS_BIT_KHR, mods[i], "main" };
					groups[i] = { VK_STRUCTURE_TYPE_RAY_TRACING_SHADER_GROUP_CREATE_INFO_KHR };
					groups[i].type = VK_RAY_TRACING_SHADER_GROUP_TYPE_GENERAL_KHR;
					groups[i].generalShader = i;
					groups[i].closestHitShader = groups[i].anyHitShader = groups[i].intersectionShader = VK_SHADER_UNUSED_KHR;
				}
				VkRayTracingPipelineCreateInfoKHR info{ VK_STRUCTURE_TYPE_RAY_TRACING_PIPELINE_CREATE_INFO_KHR };
				info.flags = VK_PIPELINE_CREATE_LIBRARY_BIT_KHR | MicromapFlag();
				info.stageCount = kBaseGroups;
				info.pStages = stages;
				info.groupCount = kBaseGroups;
				info.pGroups = groups;
				info.maxPipelineRayRecursionDepth = 1;
				info.pLibraryInterface = &interface_;
				info.layout = Layout;
				if (vk.CreatePipelines(dev, VK_NULL_HANDLE, VK_NULL_HANDLE, 1, &info, nullptr, &base) != VK_SUCCESS) base = VK_NULL_HANDLE;
			}
			for (VkShaderModule mod : mods) if (mod) vkDestroyShaderModule(dev, mod, nullptr);
		}
		return base;
		};
		auto linked = std::make_unique<Linked>();
		linked->Mode = mode;
		linked->Count = count;
		for (const auto& [key, lib] : Libraries) linked->Keys.push_back(key);
		for (int arm = 0; arm < (mode > 0 ? 2 : 1); arm++) {
		VkPipeline base = baseFor(arm == 0 ? 0 : mode);
		if (!base || Libraries.empty()) { BaseFailed = true; return; }
		std::vector<VkPipeline> libs = { base };
		for (const auto& [key, lib] : Libraries) libs.push_back(lib);
		VkPipelineLibraryCreateInfoKHR library{ VK_STRUCTURE_TYPE_PIPELINE_LIBRARY_CREATE_INFO_KHR };
		library.libraryCount = static_cast<uint32_t>(libs.size());
		library.pLibraries = libs.data();
		VkRayTracingPipelineCreateInfoKHR info{ VK_STRUCTURE_TYPE_RAY_TRACING_PIPELINE_CREATE_INFO_KHR };
		info.flags = MicromapFlag();
		info.maxPipelineRayRecursionDepth = 1;
		info.pLibraryInfo = &library;
		info.pLibraryInterface = &interface_;
		info.layout = Layout;
		if (vk.CreatePipelines(dev, VK_NULL_HANDLE, VK_NULL_HANDLE, 1, &info, nullptr, &linked->Pipelines[arm]) != VK_SUCCESS) {
			LNX_LOG_ERROR("Path tracer: pipeline link failed");
			if (Libraries.size() == 1) BaseFailed = true;
			return;
		}
		}
		std::lock_guard<std::mutex> lock(Mutex);
		if (Ready) for (VkPipeline old : Ready->Pipelines) Retire(old);   // never used
		Ready = std::move(linked);
	}

	void VulkanPathTracer::Impl::WorkerLoop() {
		{
			namespace S = PathTracerShaders;
			Job classic;
			classic.Source = std::string(S::kCommon) + S::kMaterialHeader + S::kMaterialClassic + S::kMaterialMain;
			classic.AnyHit = classic.ShadowHit = true;   // used by those with transparent textures
			if (VkPipeline lib = BuildLibrary(classic)) Libraries.emplace_back(0, lib);
			Link();
			Pending--;
		}
		int linkedReorder = WantReorder;
		bool linkedCount = WantCount;
		while (true) {
			Job job;
			bool relink = false, more = false;
			{
				std::unique_lock<std::mutex> lock(Mutex);
				Signal.wait_for(lock, std::chrono::milliseconds(250), [&] { return Stop || !Jobs.empty(); });
				if (Stop) return;
				if (Jobs.empty()) relink = linkedReorder != WantReorder || linkedCount != WantCount;
				else { job = std::move(Jobs.front()); Jobs.pop_front(); }
				more = !Jobs.empty();
			}
			if (job.Key) {
				if (VkPipeline lib = BuildLibrary(job)) Libraries.emplace_back(job.Key, lib);
				// Several in a row are linked together
				relink = !more || Libraries.size() % 8 == 0;
			}
			if (relink) { linkedReorder = WantReorder; linkedCount = WantCount; Link(); }
			if (job.Key) Pending--;
		}
	}

	// The driver goes on optimizing a pipeline for seconds after it was created, and falls (a crash in its compiler thread)
	// when the pipeline is destroyed meanwhile: the ones out of use wait
	void VulkanPathTracer::Impl::Retire(VkPipeline pipeline) {
		if (pipeline) Retired.emplace_back(pipeline, std::chrono::steady_clock::now());
	}

	// Takes the pipeline the worker linked: new shader binding table
	bool VulkanPathTracer::Impl::AdoptPipeline() {
		std::unique_ptr<Linked> ready;
		{
			std::lock_guard<std::mutex> lock(Mutex);
			ready = std::move(Ready);
			if (!Retired.empty() && std::chrono::steady_clock::now() - Retired.front().second > std::chrono::seconds(60)) {
				vkDestroyPipeline(VulkanContext::Get().GetDevice(), Retired.front().first, nullptr);
				Retired.pop_front();
			}
		}
		if (!ready) return false;
		auto& ctx = VulkanContext::Get();
		const VkDevice dev = ctx.GetDevice();
		const auto& props = ctx.GetRayTracingProperties();
		const uint32_t materials = static_cast<uint32_t>(ready->Keys.size());
		const uint32_t handleSize = props.shaderGroupHandleSize;
		const uint32_t stride = (handleSize + props.shaderGroupHandleAlignment - 1) & ~(props.shaderGroupHandleAlignment - 1);
		auto alignBase = [&](VkDeviceSize v) { return (v + props.shaderGroupBaseAlignment - 1) & ~static_cast<VkDeviceSize>(props.shaderGroupBaseAlignment - 1); };
		const uint32_t groupCount = kBaseGroups + materials * 3;
		for (int arm = 0; arm < 2; arm++) {
		Variant& a = Variants[arm];
		const VkPipeline pipeline = ready->Pipelines[arm];
		{
			std::lock_guard<std::mutex> lock(Mutex);
			Retire(a.Pipeline);
		}
		a.Pipeline = VK_NULL_HANDLE;
		if (!pipeline) continue;
		std::vector<uint8_t> handles(static_cast<size_t>(groupCount) * handleSize);
		if (vk.GroupHandles(dev, pipeline, 0, groupCount, handles.size(), handles.data()) != VK_SUCCESS) return false;

		const VkDeviceSize oneRaygen = alignBase(stride), raygenSize = (kBaseGroups - 2) * oneRaygen, missSize = alignBase(2 * stride), hitSize = alignBase(static_cast<VkDeviceSize>(2) * materials * stride), callSize = alignBase(static_cast<VkDeviceSize>(materials) * stride);
		std::vector<uint8_t> table(raygenSize + missSize + hitSize + callSize, 0);
		auto put = [&](VkDeviceSize offset, uint32_t group) { std::memcpy(table.data() + offset, handles.data() + static_cast<size_t>(group) * handleSize, handleSize); };
		put(0, 0);
		put(oneRaygen, 3);
		put(2 * oneRaygen, 4);
		put(3 * oneRaygen, 5);
		put(4 * oneRaygen, 6);
		put(5 * oneRaygen, 7);
		put(6 * oneRaygen, 8);
		put(7 * oneRaygen, 9);
		put(8 * oneRaygen, 10);
		put(9 * oneRaygen, 11);
		put(10 * oneRaygen, 12);
		put(11 * oneRaygen, 13);
		put(12 * oneRaygen, 14);
		put(13 * oneRaygen, 15);
		put(14 * oneRaygen, 16);
		put(raygenSize, 1);
		put(raygenSize + stride, 2);
		for (uint32_t i = 0; i < materials; i++) {
			put(raygenSize + missSize + static_cast<VkDeviceSize>(2 * i) * stride, kBaseGroups + 3 * i);
			put(raygenSize + missSize + static_cast<VkDeviceSize>(2 * i + 1) * stride, kBaseGroups + 3 * i + 1);
			put(raygenSize + missSize + hitSize + static_cast<VkDeviceSize>(i) * stride, kBaseGroups + 3 * i + 2);
		}
		Drop(a.SBT);
		// In video memory: every hit reads its record
		a.SBT = Upload(table.data(), table.size(), VK_BUFFER_USAGE_SHADER_BINDING_TABLE_BIT_KHR);
		const VkDeviceAddress start = a.SBT.Address;   // buffers are aligned to 256
		a.Raygen = { start, oneRaygen, oneRaygen };
		a.RaygenCache = { start + oneRaygen, oneRaygen, oneRaygen };
		a.RaygenCaustics = { start + 2 * oneRaygen, oneRaygen, oneRaygen };
		a.RaygenDirect = { start + 3 * oneRaygen, oneRaygen, oneRaygen };
		a.RaygenReuse = { start + 4 * oneRaygen, oneRaygen, oneRaygen };
		a.RaygenFirst = { start + 5 * oneRaygen, oneRaygen, oneRaygen };
		a.RaygenNext = { start + 6 * oneRaygen, oneRaygen, oneRaygen };
		a.RaygenOpacity = { start + 7 * oneRaygen, oneRaygen, oneRaygen };
		a.RaygenVisible = { start + 8 * oneRaygen, oneRaygen, oneRaygen };
		a.RaygenRest = { start + 9 * oneRaygen, oneRaygen, oneRaygen };
		a.RaygenChain = { start + 10 * oneRaygen, oneRaygen, oneRaygen };
		a.RaygenJobs = { start + 11 * oneRaygen, oneRaygen, oneRaygen };
		a.RaygenOne = { start + 12 * oneRaygen, oneRaygen, oneRaygen };
		a.RaygenHit = { start + 13 * oneRaygen, oneRaygen, oneRaygen };
		a.RaygenWaveJobs = { start + 14 * oneRaygen, oneRaygen, oneRaygen };
		a.Miss = { start + raygenSize, stride, missSize };
		a.Hit = { start + raygenSize + missSize, stride, hitSize };
		a.Callable = { start + raygenSize + missSize + hitSize, stride, callSize };
		if (vk.StackSize && std::getenv("LUNEX_BENCHMARK")) {
			// State saved around every trace call: what really costs (see PHOTON notes)
			VkDeviceSize chit = 0, call = 0;
			for (uint32_t i = 0; i < materials; i++) {
				chit = std::max(chit, vk.StackSize(dev, pipeline, kBaseGroups + 3 * i, VK_SHADER_GROUP_SHADER_CLOSEST_HIT_KHR));
				call = std::max(call, vk.StackSize(dev, pipeline, kBaseGroups + 3 * i + 2, VK_SHADER_GROUP_SHADER_GENERAL_KHR));
			}
			LNX_LOG_INFO("Path tracer stack: ray generation {0}, cache {1}, closest hit {2}, callable {3} bytes ({4} materials)", vk.StackSize(dev, pipeline, 0, VK_SHADER_GROUP_SHADER_GENERAL_KHR),
				vk.StackSize(dev, pipeline, 3, VK_SHADER_GROUP_SHADER_GENERAL_KHR), chit, call, materials);
		}
		a.Pipeline = pipeline;
		}
		for (Governor& g : Gov) g.Restart(0);
		ActiveReorder = ready->Mode;
		ActiveCount = ready->Count;
		Groups.clear();
		for (uint32_t i = 0; i < materials; i++) Groups[ready->Keys[i]] = static_cast<int>(i);
		for (View& v : Views) v.StateHash = 0;
		return true;
	}

	// ============================================================================
	// TEXTURES, IMAGES
	// ============================================================================

	uint32_t VulkanPathTracer::Impl::TextureIndex(VulkanTexture2D* t) {
		if (!t) return 0;
		auto it = Textures.find(t->GetSerial());
		if (it != Textures.end()) { it->second.LastUsed = Tick; return it->second.Slot; }
		if (FreeSlots.empty()) return 0;
		const uint32_t slot = FreeSlots.back();
		FreeSlots.pop_back();
		VkDescriptorImageInfo image{ t->GetDefaultSampler(), t->GetView(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
		VkWriteDescriptorSet w{ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, Set1, 0, slot, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &image, nullptr, nullptr };
		vkUpdateDescriptorSets(VulkanContext::Get().GetDevice(), 1, &w, 0, nullptr);
		Textures[t->GetSerial()] = { slot, Tick };
		return slot;
	}

	void VulkanPathTracer::Impl::EnsureImages(View& v, uint32_t w, uint32_t h) {
		if (v.Width == w && v.Height == h && v.Images[Out]) return;
		v.Width = w;
		v.Height = h;
		for (int i = 0; i < ImageCount; i++) {
			RHI::TextureFormat format = RHI::TextureFormat::RGBA16F;
			if (i == Guide0 || i == Guide1 || i == Accum) format = RHI::TextureFormat::RGBA32F;
			if (i == Aux || i == FilterGuide0 || i == FilterGuide1) format = RHI::TextureFormat::RG32F;
			if (i == Change) format = RHI::TextureFormat::RGBA8;
			const bool half = i == ChangeD || i == ChangeS || i == Change;
			RHI::TextureDesc desc = RHI::TextureDesc::RenderTarget(half ? (w + 1) / 2 : w, half ? (h + 1) / 2 + (h + 15) / 16 + 1 : h, format);
			desc.IsStorage = true;
			v.Images[i] = CreateRef<VulkanTexture2D>(desc);
		}
		v.HistoryValid = v.TaaValid = false;
		v.Accumulated = v.StillFrames = 0;
		v.StateHash = 0;
	}

	void VulkanPathTracer::SetEnvironment(uint32_t w, uint32_t h, const std::vector<float>& lum) {
		if (!m || m->Failed) return;
		Impl& r = *m;
		r.EnvIntegral = 0.0f;
		r.EnvW = r.EnvH = 0;
		r.EnvSorted.clear();
		for (auto& v : r.Views) v.StateHash = 0;
		if (w == 0 || h == 0 || lum.size() < static_cast<size_t>(w) * h) return;
		std::vector<float> cdf(h + static_cast<size_t>(w) * h);
		std::vector<double> rows(h);
		double total = 0.0;
		for (uint32_t y = 0; y < h; y++) {
			const double st = std::sin(3.14159265358979 * (y + 0.5) / h);
			double sum = 0.0;
			for (uint32_t x = 0; x < w; x++) { sum += std::max(lum[static_cast<size_t>(y) * w + x], 0.0f) * st; cdf[h + static_cast<size_t>(y) * w + x] = static_cast<float>(sum); }
			float* row = &cdf[h + static_cast<size_t>(y) * w];
			for (uint32_t x = 0; x < w; x++) row[x] = sum > 0.0 ? static_cast<float>(row[x] / sum) : static_cast<float>(x + 1) / w;
			row[w - 1] = 1.0f;
			total += sum;
			rows[y] = total;
		}
		if (total <= 0.0) return;
		for (uint32_t y = 0; y < h; y++) cdf[y] = static_cast<float>(rows[y] / total);
		cdf[h - 1] = 1.0f;
		{
			// Density of every texel (what is left is 1 / sine of the polar angle), and where each search starts
			const size_t texels = static_cast<size_t>(w) * h, starts = h + 2 * texels;
			cdf.resize(starts + h + texels);
			for (uint32_t y = 0; y < h; y++) {
				const double pm = static_cast<double>(cdf[y]) - (y > 0 ? cdf[y - 1] : 0.0f);
				const float* row = &cdf[h + static_cast<size_t>(y) * w];
				for (uint32_t x = 0; x < w; x++)
					cdf[h + texels + static_cast<size_t>(y) * w + x] = static_cast<float>(pm * (static_cast<double>(row[x]) - (x > 0 ? row[x - 1] : 0.0f)) * static_cast<double>(texels) / (2.0 * 3.14159265358979 * 3.14159265358979));
			}
			auto index = [&](const float* values, uint32_t count, float* out) {
				int at = 0;
				for (uint32_t k = 0; k < count; k++) {
					while (at < static_cast<int>(count) - 1 && values[at] < static_cast<float>(k) / static_cast<float>(count)) at++;
					std::memcpy(&out[k], &at, 4);
				}
			};
			index(&cdf[0], h, &cdf[starts]);
			for (uint32_t y = 0; y < h; y++) index(&cdf[h + static_cast<size_t>(y) * w], w, &cdf[starts + h + static_cast<size_t>(y) * w]);
		}
		cdf.insert(cdf.begin(), r.Sobol.begin(), r.Sobol.end());
		Drop(r.EnvCdf);
		r.EnvCdf = Upload(cdf.data(), cdf.size() * sizeof(float), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
		r.EnvW = w;
		r.EnvH = h;
		r.EnvIntegral = static_cast<float>(total);
		{
			std::vector<std::pair<float, float>> texels;
			for (uint32_t y = 0; y < h; y++) {
				const float solid = static_cast<float>(2.0 * 3.14159265358979 * 3.14159265358979 / (static_cast<double>(w) * h) * std::sin(3.14159265358979 * (y + 0.5) / h));
				for (uint32_t x = 0; x < w; x++) { const float l = lum[static_cast<size_t>(y) * w + x]; if (l > 0.1f) texels.emplace_back(l, solid); }
			}
			std::sort(texels.begin(), texels.end());
			r.EnvSorted.resize(texels.size()); r.EnvSumL.resize(texels.size()); r.EnvSumW.resize(texels.size());
			double sl = 0.0, sw = 0.0;
			for (size_t i = texels.size(); i-- > 0;) {
				sl += static_cast<double>(texels[i].first) * texels[i].second;
				sw += texels[i].second;
				r.EnvSorted[i] = texels[i].first; r.EnvSumL[i] = static_cast<float>(sl); r.EnvSumW[i] = static_cast<float>(sw);
			}
		}
		for (auto& v : r.Views) v.StateHash = 0;
	}

	VulkanTexture2D* VulkanPathTracer::GetColor(uint32_t view) { return m && view < kMaxViews ? m->Views[view].Images[Out].get() : nullptr; }
	glm::vec2 VulkanPathTracer::GetTracedSize(uint32_t view) const { return m && view < kMaxViews ? glm::vec2(m->Views[view].TracedW, m->Views[view].TracedH) : glm::vec2(1.0f); }
	VulkanTexture2D* VulkanPathTracer::GetAux(uint32_t view) { return m && view < kMaxViews ? m->Views[view].Images[Aux].get() : nullptr; }
	void VulkanPathTracer::ResetAll() {
		if (!m) return;
		for (auto& v : m->Views) {
			v.HistoryValid = v.TaaValid = v.LensResolved = false;
			v.StateHash = 0;
			v.Accumulated = v.StillFrames = 0;
			v.FrameIndex = 0;
		}
		m->CacheClear = true;
		m->CacheRest = 0;
		m->CacheLooked = 0;
		m->CacheRestFor = 900;
	}
	bool VulkanPathTracer::LensResolved(uint32_t view) const { return m && view < kMaxViews && m->Views[view].LensResolved; }
	void VulkanPathTracer::ResetView(uint32_t view) {
		if (!m || view >= kMaxViews) return;
		Impl::View& v = m->Views[view];
		v.HistoryValid = v.TaaValid = v.LensResolved = false;
		v.StateHash = 0;
		v.Accumulated = 0;
	}

	// ============================================================================
	// BVH
	// ============================================================================

	VkDeviceAddress VulkanPathTracer::Impl::ScratchFor(VkCommandBuffer cmd, VkDeviceSize size) {
		const VkDeviceSize align = std::max<VkDeviceSize>(VulkanContext::Get().GetAccelerationProperties().minAccelerationStructureScratchOffsetAlignment, 1);
		const VkDeviceSize aligned = (size + align - 1) & ~(align - 1);
		if (ScratchUsed + aligned + align > Scratch.Size) {
			if (ScratchUsed > 0)
				MemoryBarrier(cmd, VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR | VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR,
					VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR | VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR);
			ScratchUsed = 0;
			if (aligned + align > Scratch.Size) {
				Drop(Scratch);
				Scratch = MakeBuffer(std::max<VkDeviceSize>(aligned + align, 32ull << 20), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
			}
		}
		const VkDeviceAddress start = (Scratch.Address + ScratchUsed + align - 1) & ~(align - 1);
		ScratchUsed = start - Scratch.Address + aligned;
		return start;
	}

	void VulkanPathTracer::Impl::DropBlas(Blas& b) {
		if (b.Query >= 0) { FreeQueries.push_back(b.Query); b.Query = -1; }
		if (!b.AS) return;
		const VkAccelerationStructureKHR as = b.AS;
		const VkDevice dev = VulkanContext::Get().GetDevice();
		VulkanContext::Get().DeferDelete([dev, as] { vk.DestroyAS(dev, as, nullptr); });
		BlasBytes -= b.Storage.Size;
		Drop(b.Storage);
		if (b.Omm) { const VkMicromapEXT old = b.Omm; VulkanContext::Get().DeferDelete([dev, old] { vk.DestroyMicromap(dev, old, nullptr); }); }
		Drop(b.OmmStorage);
		Drop(b.OmmIndices);
		const uint64_t used = b.LastUsed;
		const Buf vertices = b.Vertices, indices = b.Indices;
		const bool refined = b.Refined;
		b = {};
		b.LastUsed = used;
		b.Vertices = vertices;
		b.Indices = indices;
		b.Refined = refined;
	}

	void VulkanPathTracer::Impl::BuildMesh(VkCommandBuffer cmd, Blas& blas, VkBuffer vertices, VkBuffer indices, uint32_t vertexCount, uint32_t indexCount, bool dynamic, bool update) {
		const VkDevice dev = VulkanContext::Get().GetDevice();
		VkAccelerationStructureGeometryKHR geometry{ VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR };
		geometry.geometryType = VK_GEOMETRY_TYPE_TRIANGLES_KHR;
		geometry.flags = VK_GEOMETRY_NO_DUPLICATE_ANY_HIT_INVOCATION_BIT_KHR;   // opaque or not: per instance
		auto& tri = geometry.geometry.triangles;
		tri = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR };
		tri.vertexFormat = VK_FORMAT_R32G32B32_SFLOAT;
		tri.vertexData.deviceAddress = AddressOf(vertices);
		tri.vertexStride = sizeof(Vertex);
		tri.maxVertex = vertexCount - 1;
		tri.indexType = VK_INDEX_TYPE_UINT32;
		tri.indexData.deviceAddress = AddressOf(indices);
		const uint32_t triangles = indexCount / 3;

		VkAccelerationStructureBuildGeometryInfoKHR info{ VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR };
		info.type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
		info.flags = dynamic ? VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_BUILD_BIT_KHR | VK_BUILD_ACCELERATION_STRUCTURE_ALLOW_UPDATE_BIT_KHR
			: VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR | VK_BUILD_ACCELERATION_STRUCTURE_ALLOW_COMPACTION_BIT_KHR;
		info.geometryCount = 1;
		info.pGeometries = &geometry;

		// (who calls decides when updates have degraded it too much, see TraversalDebt)
		update = update && blas.AS && blas.Triangles == triangles;
		VkDeviceSize scratch = 0;
		if (update) {
			info.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_UPDATE_KHR;
			info.srcAccelerationStructure = blas.AS;
			scratch = blas.UpdateScratch;
			blas.Updates++;
		}
		else {
			VkAccelerationStructureBuildSizesInfoKHR sizes{ VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR };
			vk.BuildSizes(dev, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &info, &triangles, &sizes);
			if (!blas.AS || blas.Storage.Size < sizes.accelerationStructureSize || blas.Triangles != triangles) {
				DropBlas(blas);
				blas.Storage = MakeBuffer(sizes.accelerationStructureSize, VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
				BlasBytes += blas.Storage.Size;
				VkAccelerationStructureCreateInfoKHR create{ VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR };
				create.buffer = blas.Storage.Handle;
				create.size = sizes.accelerationStructureSize;
				create.type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
				vk.CreateAS(dev, &create, nullptr, &blas.AS);
				VkAccelerationStructureDeviceAddressInfoKHR ai{ VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR };
				ai.accelerationStructure = blas.AS;
				blas.Address = vk.ASAddress(dev, &ai);
			}
			info.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
			scratch = sizes.buildScratchSize;
			blas.UpdateScratch = sizes.updateScratchSize;
			blas.Updates = 0;
			blas.Triangles = triangles;
		}
		info.dstAccelerationStructure = blas.AS;
		info.scratchData.deviceAddress = ScratchFor(cmd, scratch);
		VkAccelerationStructureBuildRangeInfoKHR range{ triangles, 0, 0, 0 };
		const VkAccelerationStructureBuildRangeInfoKHR* ranges = &range;
		vk.CmdBuild(cmd, 1, &info, &ranges);
		blas.Built = Tick;
		Generation++;
	}

	// Structures built a few frames ago are copied to their compacted size
	void VulkanPathTracer::Impl::Compact(VkCommandBuffer cmd) {
		auto& ctx = VulkanContext::Get();
		const VkDevice dev = ctx.GetDevice();
		int copies = 0;
		for (auto& [key, b] : Meshes) {
			if (b.Query < 0 || ctx.GetFrameNumber() < b.QueryFrame + kFramesInFlight + 1 || copies >= 32) continue;
			VkDeviceSize size = 0;
			if (vkGetQueryPoolResults(dev, CompactQueries, static_cast<uint32_t>(b.Query), 1, sizeof(size), &size, sizeof(size), VK_QUERY_RESULT_64_BIT) != VK_SUCCESS) continue;
			FreeQueries.push_back(b.Query);
			b.Query = -1;
			if (size == 0 || size >= b.Storage.Size) continue;
			Buf storage = MakeBuffer(size, VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
			VkAccelerationStructureCreateInfoKHR create{ VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR };
			create.buffer = storage.Handle;
			create.size = size;
			create.type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
			VkAccelerationStructureKHR as = VK_NULL_HANDLE;
			vk.CreateAS(dev, &create, nullptr, &as);
			VkCopyAccelerationStructureInfoKHR copy{ VK_STRUCTURE_TYPE_COPY_ACCELERATION_STRUCTURE_INFO_KHR };
			copy.src = b.AS;
			copy.dst = as;
			copy.mode = VK_COPY_ACCELERATION_STRUCTURE_MODE_COMPACT_KHR;
			vk.CmdCopyAS(cmd, &copy);
			const VkAccelerationStructureKHR old = b.AS;
			ctx.DeferDelete([dev, old] { vk.DestroyAS(dev, old, nullptr); });
			BlasBytes += storage.Size;
			BlasBytes -= b.Storage.Size;
			Drop(b.Storage);
			b.Storage = storage;
			b.AS = as;
			VkAccelerationStructureDeviceAddressInfoKHR ai{ VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR };
			ai.accelerationStructure = as;
			b.Address = vk.ASAddress(dev, &ai);
			Generation++;
			copies++;
		}
	}

	void VulkanPathTracer::Impl::Purge() {
		if ((Tick & 127) != 0) return;
		for (auto it = Meshes.begin(); it != Meshes.end();) {
			if (Tick - it->second.LastUsed > 600) { DropBlas(it->second); Drop(it->second.Vertices); Drop(it->second.Indices); it = Meshes.erase(it); }
			else ++it;
		}
		for (auto it = Skins.begin(); it != Skins.end();) {
			if (Tick - it->second.Bvh.LastUsed > 300) {
				DropBlas(it->second.Bvh);
				Drop(it->second.Vertices[0]);
				Drop(it->second.Vertices[1]);
				it = Skins.erase(it);
			}
			else ++it;
		}
		for (auto it = Emitters.begin(); it != Emitters.end();) {
			if (Tick - it->second.LastUsed > 600) { Drop(it->second.Cdf); it = Emitters.erase(it); }
			else ++it;
		}
		for (auto it = Textures.begin(); it != Textures.end();) {
			if (Tick - it->second.LastUsed > 300) { FreeSlots.push_back(it->second.Slot); it = Textures.erase(it); }
			else ++it;
		}
	}

	// ============================================================================
	// FRAME
	// ============================================================================

	bool VulkanPathTracer::Render(VkCommandBuffer cmd, const PathTraceInput& in) {
		if (!m || m->Failed || !m->Variants[0].Pipeline || in.View >= kMaxViews || !in.Items) return false;
		Impl& r = *m;
		auto& ctx = VulkanContext::Get();
		const VkDevice dev = ctx.GetDevice();
		const PathTracerConfig& cfg = PostProcessRenderer::GetConfig().PathTracer;
		Impl::View& v = r.Views[in.View];
		Impl::FrameSlot& slot = v.Slots[ctx.GetFrameIndex()];
		r.Tick++;
		FinishCaptures(false);
		r.ScratchUsed = 0;
		if (slot.TimesPending) {
			uint64_t t[kTimes] = {};
			if (in.View == 0 && vkGetQueryPoolResults(dev, slot.Times, 0, kStageTimes, sizeof(t), t, sizeof(uint64_t), VK_QUERY_RESULT_64_BIT) == VK_SUCCESS) {
				const float k = ctx.GetProperties().limits.timestampPeriod * 1e-6f;
				float* ms[] = { &m_Stats.BlasMs, &m_Stats.TlasMs, &m_Stats.CausticsMs, &m_Stats.CacheMs, &m_Stats.TraceMs, &m_Stats.TemporalMs, &m_Stats.AtrousMs, &m_Stats.ResolveMs };
				for (uint32_t i = 0; i < 8; i++) *ms[i] = static_cast<float>(t[i + 1] - t[i]) * k;
				m_Stats.Arm = slot.Arm;
				for (float& s : m_Stats.StageMs) s = 0.0f;
				m_Stats.Batches = slot.Batches;
				uint64_t q[1 + 16 * kStages] = {};
				if (slot.Batches > 0 && vkGetQueryPoolResults(dev, slot.Times, kStageTimes, 1 + slot.Batches * kStages, sizeof(q), q, sizeof(uint64_t), VK_QUERY_RESULT_64_BIT) == VK_SUCCESS)
					for (uint32_t i = 0; i < slot.Batches * kStages; i++) m_Stats.StageMs[i % kStages] += static_cast<float>(q[i + 1] - q[i]) * k;
				for (float& s : m_Stats.FilterMs) s = 0.0f;
				uint64_t ft[10] = {};
				if (slot.Filtered && vkGetQueryPoolResults(dev, slot.Times, kFilterTimes, 9, sizeof(uint64_t) * 9, ft, sizeof(uint64_t), VK_QUERY_RESULT_64_BIT) == VK_SUCCESS) {
					// detect, tiles and sums, temporal, direct light, wavelet passes
					m_Stats.FilterMs[0] = static_cast<float>(ft[0] - t[5]) * k;
					m_Stats.FilterMs[1] = static_cast<float>(ft[1] - ft[0]) * k;
					m_Stats.FilterMs[2] = static_cast<float>(ft[2] - ft[1]) * k;
					m_Stats.FilterMs[3] = static_cast<float>(t[6] - ft[2]) * k;
					for (int i = 0; i < 6; i++) m_Stats.FilterMs[4 + i] = static_cast<float>(ft[3 + i] - (i == 0 ? t[6] : ft[2 + i])) * k;
				}
				if (slot.Composed && vkGetQueryPoolResults(dev, slot.Times, kFilterTimes + 9, 1, sizeof(uint64_t), ft, sizeof(uint64_t), VK_QUERY_RESULT_64_BIT) == VK_SUCCESS) {
					m_Stats.FilterMs[10] = static_cast<float>(ft[0] - t[7]) * k;
					m_Stats.FilterMs[11] = static_cast<float>(t[8] - ft[0]) * k;
				}
				if (slot.Probed) for (int i = 0; i < 3; i++) m_Stats.ProbeMs[i] = static_cast<float>(t[10 + i] - t[9 + i]) * k;
				Impl::Governor& g = r.Gov[0];
				if (slot.ArmAge > 1 && g.Skip == 0) g.Sample(slot.Arm, (m_Stats.TraceMs + m_Stats.CacheMs + m_Stats.CausticsMs) / std::max(slot.MegaPixels, 0.01f));
			}
		}
		if (slot.CountersPending && in.View == 0) {
			const uint32_t* c = static_cast<const uint32_t*>(slot.CountersRead.Memory.Mapped);
			m_Stats.RadianceRays = c[0]; m_Stats.ShadowRays = c[1]; m_Stats.SubsurfaceRays = c[2]; m_Stats.Callables = c[3];
			for (uint32_t i = 0; i < 96; i++) m_Stats.Ticks[i] = c[32 + i];
			m_Stats.Paths = c[4]; m_Stats.Bounces = c[5]; m_Stats.SavedRays = c[6];
			slot.CountersPending = false;
		}
		if (slot.Seconds && slot.CountersRead.Handle) {
			const uint32_t* c = static_cast<const uint32_t*>(slot.CountersRead.Memory.Mapped) + 128;
			v.SecondPaths = std::max(static_cast<float>(c[15] - std::min(c[11], c[15])), v.SecondPaths * 0.98f);
			if (slot.RoundSamples > 0.0f) v.GoOn = std::max((slot.Packed ? static_cast<float>(c[15]) : static_cast<float>(std::max(c[59], c[0]))) / slot.RoundSamples, v.GoOn * 0.98f);   // (per pixel and sample)
			v.Ways = std::max(static_cast<float>(c[3]), v.Ways * 0.98f);   // (wanted, also what did not fit)
			if (in.View == 0 && slot.CacheUsed && m_Stats.Batches > 0) {
				// Rays that ended in it, each as long as the ones that did not take
				const float rounds = static_cast<float>(m_Stats.Batches), perRay = (m_Stats.StageMs[6] + m_Stats.StageMs[7]) / std::max(static_cast<float>(std::max(c[0], c[59])) * rounds, 1000.0f);
				const float gain = static_cast<float>(c[27]) * rounds * perRay - m_Stats.CacheMs;
				if (++r.CacheLooked > 40) {
					r.CacheGain = r.CacheLooked == 41 ? gain : r.CacheGain + (gain - r.CacheGain) * 0.1f;
					if (r.CacheLooked > 80 && r.CacheGain < 0.0f && cfg.CacheAuto) {
						r.CacheRest = r.Tick + r.CacheRestFor;
						r.CacheRestFor = std::min(r.CacheRestFor * 2, 7200u);
						r.CacheLooked = 0;
						r.CacheClear = true;
					}
					else if (r.CacheGain > 0.5f) r.CacheRestFor = 900;
				}
			}
			v.WaveHits = std::max(static_cast<float>(c[59]), v.WaveHits * 0.98f);
			v.LightJobs = std::max(static_cast<float>(c[19]), v.LightJobs * 0.98f);
		}
		if (in.View == 0) m_Stats.MoreSamples = 0.0f;
		if (slot.Adapted > 0.0f && slot.CountersRead.Handle) {
			// The scale follows the number of paths that was asked for
			const float more = static_cast<float>(static_cast<const uint32_t*>(slot.CountersRead.Memory.Mapped)[128 + 11]) / std::max(slot.AdaptedPixels, 1.0f);
			if (in.View == 0) m_Stats.MoreSamples = more;
			v.AdaptScale = std::clamp(v.AdaptScale * std::clamp(std::sqrt(slot.Adapted / std::max(more, 1e-3f)), 0.8f, 1.25f), 1.0f, 1e6f);
		}
		const bool caustics = cfg.Caustics && in.Projection[3][3] < 0.5f;
		if (!slot.SeenIds.empty() && slot.SeenRead.Handle) {
			const uint32_t* seen = static_cast<const uint32_t*>(slot.SeenRead.Memory.Mapped);
			for (size_t i = 0; i < slot.SeenIds.size(); i++) {
				const uint32_t hits = seen[i * 2], able = seen[i * 2 + 1];
				if (auto it = r.CasterKnown.find(slot.SeenIds[i]); it != r.CasterKnown.end()) it->second.Seen += (std::min(static_cast<float>(hits) / 24.0f, 1.0f) - it->second.Seen) * 0.08f;
				if (hits == 0) continue;
				if (able * 10 < hits) {
					auto it = r.CasterKnown.find(slot.SeenIds[i]);
					if (it != r.CasterKnown.end() && hits >= 8 && ++it->second.Misses > 8) r.CasterKnown.erase(it);
				}
				else { Impl::CasterInfo& info = r.CasterKnown[slot.SeenIds[i]]; info.Caster = true; info.Misses = 0; }
			}
			slot.SeenIds.clear();
		}
		slot.TimesPending = true;
		vkCmdResetQueryPool(cmd, slot.Times, 0, kTimes);
		slot.Batches = 0;
		slot.Filtered = slot.Composed = false;
		auto stamp = [&](uint32_t i) { vkCmdWriteTimestamp2(cmd, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, slot.Times, i); };
		stamp(0);

		const float scale = std::clamp(cfg.RenderScale, 0.25f, 1.0f);
		r.EnsureImages(v, in.Width, in.Height);
		// Fewer rays while something moves; the temporal upsampling brings the resolution back
		const bool lowRes = cfg.Denoise && cfg.DebugView < 9 && cfg.MovingScale < scale && v.StillFrames < 3;
		const float tracedScale = lowRes ? std::clamp(cfg.MovingScale, 0.25f, 1.0f) : scale;
		const uint32_t W = std::max(1u, static_cast<uint32_t>(in.Width * tracedScale + 0.5f)), H = std::max(1u, static_cast<uint32_t>(in.Height * tracedScale + 0.5f));
		if (v.TracedW != W || v.TracedH != H) {
			v.HistoryValid = false;
			v.Accumulated = 0;
			v.TracedW = W;
			v.TracedH = H;
		}
		if (v.LastTick + 4 * kMaxViews < r.Tick) v.HistoryValid = v.TaaValid = false;
		v.LastTick = r.Tick;

		// ---- Instances: materials, BVH, lights ----
		const std::vector<PathTraceItem>& items = *in.Items;
		std::vector<GPUInstance> instances;
		std::vector<VkAccelerationStructureInstanceKHR> tlas;
		std::vector<GPUEmissive> emissive;
		std::vector<float> emissivePower;
		std::vector<std::pair<glm::vec3, glm::vec3>> emissiveBoxes;   // center, half size
		instances.reserve(items.size());
		tlas.reserve(items.size());
		v.Previous.swap(v.Current);
		v.Current.clear();
		uint64_t state = 1469598103934665603ull;
		EnsureGpu(slot.GpuParams, std::max<size_t>(in.GraphParamsSize, 16));
		const VkDeviceAddress paramsAddress = slot.GpuParams.Address;
		const VkDeviceAddress bonesAddress = in.Bones ? AddressOf(in.Bones) : 0;
		const VkDeviceAddress zeroCdf = r.EnvCdf.Address;
		uint32_t triangles = 0, builtTriangles = 0;
		std::vector<uint64_t> ids;
		struct Caster { int Instance; glm::vec3 Center; float Radius; float Seen; };
		std::vector<Caster> casters;
		const LightRecord* lightRecords = in.LightsData && in.LightsSize >= in.PunctualCount * sizeof(LightRecord) ? static_cast<const LightRecord*>(in.LightsData) : nullptr;
		bool skinned = false;

		// Skinning first: every pose is written before any structure is built
		struct PendingSkin { Impl::Skin* S; const PathTraceItem* Item; bool Update; };
		std::vector<PendingSkin> skins;
		std::vector<Impl::Skin*> itemSkin(items.size(), nullptr);
		for (size_t i = 0; i < items.size(); i++) {
			const PathTraceItem& item = items[i];
			if (!item.Skinned || !item.Bones || !bonesAddress) continue;
			const uint64_t key = (static_cast<uint64_t>(static_cast<uint32_t>(item.Entity)) << 32) ^ (static_cast<uint64_t>(item.SubKey) * 0x9E3779B1u) ^ (item.MeshKey << 8);
			Impl::Skin& s = r.Skins[key];
			itemSkin[i] = &s;
			s.Bvh.LastUsed = r.Tick;
			if (s.VertexCount != item.VertexCount || s.MeshKey != item.MeshKey) {
				r.DropBlas(s.Bvh);
				s.Bvh.LastUsed = r.Tick;
				for (Buf& b : s.Vertices) {
					Drop(b);
					b = MakeBuffer(static_cast<VkDeviceSize>(item.VertexCount) * sizeof(Vertex), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
						VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
				}
				s.VertexCount = item.VertexCount;
				s.MeshKey = item.MeshKey;
				s.PoseHash = 0;
				s.HasPrevious = false;
				s.LastFrame = 0;
			}
			if (s.LastFrame == ctx.GetFrameNumber()) continue;   // another view did it
			s.LastFrame = ctx.GetFrameNumber();
			uint64_t pose = 1;
			if (in.BonesData && (item.BoneOffset + item.BoneCount) * sizeof(glm::mat4) <= in.BonesSize)
				pose = Hash(pose, static_cast<const uint8_t*>(in.BonesData) + item.BoneOffset * sizeof(glm::mat4), item.BoneCount * sizeof(glm::mat4));
			const bool changed = pose != s.PoseHash;
			s.PoseHash = pose;
			if (!changed) { s.HasPrevious = false; continue; }   // nothing moved since the last frame
			s.HasPrevious = s.Bvh.AS != VK_NULL_HANDLE;
			s.Current = 1 - s.Current;
			struct SkinPush { VkDeviceAddress Src, Dst, BoneVertices, Bones; uint32_t Count, Pad; } push{
				AddressOf(item.Vertices), s.Vertices[s.Current].Address, AddressOf(item.Bones), bonesAddress + item.BoneOffset * sizeof(glm::mat4), item.VertexCount, 0 };
			if (!skinned) {
				// The buffers were read by the previous frame
				MemoryBarrier(cmd, VK_PIPELINE_STAGE_2_RAY_TRACING_SHADER_BIT_KHR | VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, VK_ACCESS_2_MEMORY_READ_BIT,
					VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_WRITE_BIT);
				vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, r.SkinPipe);
				skinned = true;
			}
			vkCmdPushConstants(cmd, r.SkinLayout, VK_SHADER_STAGE_COMPUTE_BIT, 0, 40, &push);
			vkCmdDispatch(cmd, (item.VertexCount + 63) / 64, 1, 1);
			// How far from the pose it was built in: spread of the bones, next to the size of the mesh
			if (cfg.RefitLimit < 0 && item.Source && in.BonesData && (item.BoneOffset + item.BoneCount) * sizeof(glm::mat4) <= in.BonesSize && item.BoneCount > 0) {
				const glm::mat4* bones = reinterpret_cast<const glm::mat4*>(static_cast<const uint8_t*>(in.BonesData) + item.BoneOffset * sizeof(glm::mat4));
				const glm::vec3 center = (item.Source->GetAABBMin() + item.Source->GetAABBMax()) * 0.5f;
				const float radius = std::max(glm::length(item.Source->GetAABBMax() - item.Source->GetAABBMin()) * 0.5f, 1e-6f);
				if (s.Built.size() != item.BoneCount || s.Bvh.Updates == 0) {
					s.Built.resize(item.BoneCount);
					for (uint32_t b = 0; b < item.BoneCount; b++) s.Built[b] = glm::vec3(glm::inverse(bones[b]) * glm::vec4(center, 1.0f));
					s.Debt = 0.0f;
				}
				const glm::vec3 root = glm::vec3(bones[0] * glm::vec4(s.Built[0], 1.0f));
				float spread = 0.0f;
				for (uint32_t b = 0; b < item.BoneCount; b++) spread += glm::length(glm::vec3(bones[b] * glm::vec4(s.Built[b], 1.0f)) - root);
				s.Debt += kDebtPerFrame * std::min(spread / (static_cast<float>(item.BoneCount) * radius), 4.0f);
			}
			skins.push_back({ &s, &item, s.Bvh.AS != VK_NULL_HANDLE });
		}
		if (skinned)
			MemoryBarrier(cmd, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_WRITE_BIT,
				VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR | VK_PIPELINE_STAGE_2_RAY_TRACING_SHADER_BIT_KHR, VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR);
		// Refits write structures the previous frame traced
		MemoryBarrier(cmd, VK_PIPELINE_STAGE_2_RAY_TRACING_SHADER_BIT_KHR | VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR,
			VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR | VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR,
			VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR | VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR);
		// One build per frame at most, the structure that owes most: no peaks
		if (cfg.RefitLimit < 0) {
			PendingSkin* worst = nullptr;
			float ratio = 1.0f;
			for (PendingSkin& p : skins) {
				const float cost = std::max(static_cast<float>(p.Item->IndexCount / 3) * kBuildMsPerTriangle, 0.02f);
				if (p.Update && p.S->Debt / cost > ratio) { ratio = p.S->Debt / cost; worst = &p; }
			}
			if (worst) worst->Update = false;
		}
		else for (PendingSkin& p : skins) if (p.S->Bvh.Updates >= static_cast<uint32_t>(cfg.RefitLimit)) p.Update = false;
		for (const PendingSkin& p : skins) {
			if (!p.Update) m_Stats.Rebuilds++;
			p.S->Bvh.LastUsed = r.Tick;
			r.BuildMesh(cmd, p.S->Bvh, p.S->Vertices[p.S->Current].Handle, p.Item->Indices, p.Item->VertexCount, p.Item->IndexCount, true, p.Update);
		}

		std::vector<Impl::Blas*> fresh;
		Impl::Blas* bake = nullptr;             // opacity micromap made this frame
		const PathTraceItem* bakeItem = nullptr;
		uint32_t bakeInstance = 0;
		std::unordered_map<uint64_t, uint32_t> repeats;
		for (size_t i = 0; i < items.size(); i++) {
			const PathTraceItem& item = items[i];
			if (item.IndexCount < 3 || item.VertexCount < 3) continue;
			Impl::Skin* skin = itemSkin[i];
			Impl::Blas* blas = nullptr;
			bool micromap = false;
			if (skin) blas = &skin->Bvh;
			else {
				// Alpha that depends on the UV: structures of their own (mesh + material), with the opacity in them
				uint64_t key = item.MeshKey;
				micromap = cfg.OpacityMicromaps && vk.CmdBuildMicromaps && item.Graph && item.Graph->AlphaByUV && !item.Graph->Transmissive && !item.Graph->UsesTime && item.Source && !item.Dynamic;
				if (micromap) {
					key = Hash(Hash(1469598103934665603ull, item.MeshKey), item.Graph->CodeHash);
					if (in.GraphParamsData && item.ParamsSize > sizeof(glm::vec4)) key = Hash(key, in.GraphParamsData + item.ParamsOffset + sizeof(glm::vec4), item.ParamsSize - sizeof(glm::vec4));
					for (VulkanTexture2D* t : item.Textures) key = Hash(key, t ? t->GetSerial() : 0ull);
				}
				blas = &r.Meshes[key];
				blas->LastUsed = r.Tick;
				if (blas->FirstUsed == 0) blas->FirstUsed = r.Tick;
				if (item.Dynamic) {
					if (!blas->AS || blas->Version != item.Version) {
						// (cloth: no skeleton to measure, built again once in a while)
						r.BuildMesh(cmd, *blas, item.Vertices, item.Indices, item.VertexCount, item.IndexCount, true, blas->AS != VK_NULL_HANDLE && blas->Updates < 240);
						blas->Version = item.Version;
					}
				}
				else if (!blas->AS) {
					// Big scenes load over several frames
					if (builtTriangles > 4000000) continue;
					builtTriangles += item.IndexCount / 3;
					if (cfg.RefineSlivers && item.Source && !item.Glows && !blas->Refined) {
						std::vector<Vertex> rv;
						std::vector<uint32_t> ri;
						if (RefineSlivers(*item.Source, rv, ri)) {
							const VkBufferUsageFlags usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR;
							blas->Vertices = Upload(rv.data(), rv.size() * sizeof(Vertex), usage);
							blas->Indices = Upload(ri.data(), ri.size() * sizeof(uint32_t), usage);
							m_Stats.RefinedTriangles += static_cast<uint32_t>((ri.size() - item.IndexCount) / 3);
							LNX_LOG_INFO("Path tracer: {0} thin triangles of a mesh of {1} cut for the rays", (ri.size() - item.IndexCount) / 3, item.IndexCount / 3);
						}
						blas->Refined = true;
					}
					if (blas->Vertices.Handle) r.BuildMesh(cmd, *blas, blas->Vertices.Handle, blas->Indices.Handle, static_cast<uint32_t>(blas->Vertices.Size / sizeof(Vertex)), static_cast<uint32_t>(blas->Indices.Size / 4), false, false);
					else r.BuildMesh(cmd, *blas, item.Vertices, item.Indices, item.VertexCount, item.IndexCount, false, false);
					fresh.push_back(blas);
				}
			}
			if (!blas->AS) continue;
			triangles += item.IndexCount / 3;

			GPUInstance g{};
			g.Model = item.Model;
			g.ModelInv = glm::inverse(item.Model);
			const uint64_t idBase = (static_cast<uint64_t>(static_cast<uint32_t>(item.Entity)) << 32) ^ (static_cast<uint64_t>(item.SubKey) << 20) ^ item.MeshKey;
			const uint64_t id = idBase * 31 + repeats[idBase]++;
			g.Identity = static_cast<float>(1 + (Hash(1469598103934665603ull, id) % 8000000ull));   // exact in a float
			auto prev = v.Previous.find(id);
			g.PrevModel = prev != v.Previous.end() ? prev->second : item.Model;
			v.Current[id] = item.Model;
			g.Vertices = skin ? skin->Vertices[skin->Current].Address : AddressOf(item.Vertices);
			if (blas->Vertices.Handle) g.Vertices = blas->Vertices.Address;
			g.PrevVertices = blas->Vertices.Handle ? g.Vertices : skin ? (skin->HasPrevious ? skin->Vertices[1 - skin->Current].Address : g.Vertices) : (item.PrevVertices ? AddressOf(item.PrevVertices) : g.Vertices);
			g.Indices = blas->Indices.Handle ? blas->Indices.Address : AddressOf(item.Indices);
			g.Params = item.Graph ? paramsAddress + item.ParamsOffset : 0;
			g.Cdf = zeroCdf;
			g.Pad = item.Glows ? 1.0f : 0.0f;   // its light is not in the radiance cache
			g.Material = item.Material;
			g.Entity = item.Entity;
			g.Light = -1;
			g.Group = 0;
			if (caustics && item.Source && r.CasterKnown.count(id)) {
				// Not sheets (windows, floors: straight shadows do better) nor what has a lamp inside
				glm::vec3 mn = item.Source->GetAABBMin(), mx = item.Source->GetAABBMax();
				const glm::vec3 size = (mx - mn) * glm::vec3(glm::length(glm::vec3(item.Model[0])), glm::length(glm::vec3(item.Model[1])), glm::length(glm::vec3(item.Model[2])));
				const float longest = std::max({ size.x, size.y, size.z }), thinnest = std::min({ size.x, size.y, size.z });
				if (longest > 1e-4f && thinnest > 0.04f * (size.x + size.y + size.z - longest - thinnest)) {
					if (skin) { const glm::vec3 grow = (mx - mn) * 0.25f; mn -= grow; mx += grow; }
					bool lamp = false;
					for (uint32_t k = 0; lightRecords && k < in.PunctualCount && !lamp; k++) {
						if (static_cast<int>(lightRecords[k].DirType.w) == 0) continue;
						const glm::vec3 p = glm::vec3(g.ModelInv * glm::vec4(glm::vec3(lightRecords[k].PosRange), 1.0f)), slack = (mx - mn) * 0.02f;
						lamp = glm::all(glm::greaterThan(p, mn - slack)) && glm::all(glm::lessThan(p, mx + slack));
					}
					if (!lamp) {
						glm::vec3 wmn, wmx;
						Mesh::TransformAABB(item.Model, mn, mx, wmn, wmx);
						casters.push_back({ static_cast<int>(instances.size()), (wmn + wmx) * 0.5f, 0.5f * std::min(glm::length(wmx - wmn), glm::length(size)), r.CasterKnown[id].Seen });
						g.Pad += 2.0f;
					}
				}
			}
			bool opaque = !item.ClassicAlpha;
			if (item.Graph) {
				const uint64_t key = r.MaterialKey(*item.Graph);
				auto it = r.Groups.find(key);
				if (it != r.Groups.end()) {
					g.Group = it->second;
					opaque = !item.Graph->UsesAlpha && !item.Graph->Transmissive;
					// (a little later: materials are being edited, textures are still coming)
					if (micromap && blas->OmmState == 0 && !bake && r.Tick - blas->FirstUsed > 10 && !blas->Vertices.Handle) {
						bake = blas;
						bakeItem = &item;
						bakeInstance = static_cast<uint32_t>(instances.size());
					}
				}
				else r.Request(*item.Graph, key);
			}
			for (int t = 0; t < 12; t++) g.Tex[t] = r.TextureIndex(item.Textures[t]);

			state = Hash(state, item.Model);
			state = Hash(state, g.Pad);
			state = Hash(state, g.Group);
			state = Hash(state, g.Material);
			state = Hash(state, blas->Address);
			state = Hash(state, g.Tex);
			if (skin) state = Hash(state, skin->PoseHash);
			if (item.Dynamic) state = Hash(state, item.Version);
			if (item.Graph && in.GraphParamsData) {
				const bool time = item.Graph->UsesTime;
				const size_t skip = time ? 0 : sizeof(glm::vec4);
				if (item.ParamsSize > skip) state = Hash(state, in.GraphParamsData + item.ParamsOffset + skip, item.ParamsSize - skip);
			}

			// Emissive: triangles chosen by area
			if (item.Radiance > 0.0f && !item.Dynamic && item.Source) {
				Impl::Emitter& e = r.Emitters[item.MeshKey];
				e.LastUsed = r.Tick;
				if (!e.Cdf.Handle) {
					const auto& verts = item.Source->GetVertices();
					const auto& idx = item.Source->GetIndices();
					std::vector<float> cdf(idx.size() / 3);
					double sum = 0.0;
					for (size_t t = 0; t < cdf.size(); t++) {
						const glm::vec3& a = verts[idx[t * 3]].Position;
						sum += 0.5 * glm::length(glm::cross(verts[idx[t * 3 + 1]].Position - a, verts[idx[t * 3 + 2]].Position - a));
						cdf[t] = static_cast<float>(sum);
					}
					if (sum > 0.0) for (float& c : cdf) c = static_cast<float>(c / sum);
					if (!cdf.empty()) cdf.back() = 1.0f;
					// Where the search of every part starts
					const size_t triangleCount = cdf.size();
					cdf.resize(triangleCount * 2);
					for (size_t k = 0, at = 0; k < triangleCount; k++) {
						while (at + 1 < triangleCount && cdf[at] < static_cast<float>(k) / static_cast<float>(triangleCount)) at++;
						const int start = static_cast<int>(at);
						std::memcpy(&cdf[triangleCount + k], &start, 4);
					}
					e.Area = static_cast<float>(sum);
					e.Cdf = Upload(cdf.data(), cdf.size() * sizeof(float), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
				}
				const float s = std::pow(std::abs(glm::determinant(glm::mat3(item.Model))), 2.0f / 3.0f);
				const float power = e.Area * std::max(s, 1e-8f) * item.Radiance;
				if (power > 0.0f && emissive.size() < 65536) {
					g.Light = static_cast<int>(emissive.size());
					g.Cdf = e.Cdf.Address;
					emissive.push_back({ static_cast<int>(instances.size()), item.IndexCount / 3, 0.0f, 0.0f, item.Radiance, item.EmissionColor, item.UniformEmission ? 1.0f : 0.0f, 0u });
					const glm::vec3 lo = item.Source->GetAABBMin(), hi = item.Source->GetAABBMax();
					const glm::mat3 m3 = glm::mat3(item.Model);
					const glm::vec3 half = (hi - lo) * 0.5f;
					emissiveBoxes.push_back({ glm::vec3(item.Model * glm::vec4((lo + hi) * 0.5f, 1.0f)), glm::abs(m3[0]) * half.x + glm::abs(m3[1]) * half.y + glm::abs(m3[2]) * half.z });
					emissivePower.push_back(power);
				}
			}

			VkAccelerationStructureInstanceKHR t{};
			const glm::mat4 rows = glm::transpose(item.Model);
			std::memcpy(&t.transform, &rows, sizeof(t.transform));
			t.instanceCustomIndex = static_cast<uint32_t>(instances.size()) & 0xFFFFFF;
			t.mask = 0x3;
			t.instanceShaderBindingTableRecordOffset = static_cast<uint32_t>(g.Group * 2) & 0xFFFFFF;
			t.flags = VK_GEOMETRY_INSTANCE_TRIANGLE_FACING_CULL_DISABLE_BIT_KHR |
				(opaque ? VK_GEOMETRY_INSTANCE_FORCE_OPAQUE_BIT_KHR : blas->OmmState == 2 ? 0 : VK_GEOMETRY_INSTANCE_FORCE_NO_OPAQUE_BIT_KHR);
			t.accelerationStructureReference = blas->Address;
			instances.push_back(g);
			ids.push_back(id);
			// Glass: opaque for the rays that look for surfaces (they never have to ask its material whether they hit it), and
			// a second time for shadow rays, that go through
			// (refractive objects whose light arrives as photons throw whole shadows: opaque for everybody)
			if (!opaque && item.Graph && g.Group && !item.Graph->UsesAlpha && item.Graph->Transmissive && !item.Graph->Straight && (g.Pad > 1.5f || !cfg.TintedShadows))
				t.flags = VK_GEOMETRY_INSTANCE_TRIANGLE_FACING_CULL_DISABLE_BIT_KHR | VK_GEOMETRY_INSTANCE_FORCE_OPAQUE_BIT_KHR;
			else if (!opaque && item.Graph && g.Group && !item.Graph->UsesAlpha && item.Graph->Transmissive) {
				VkAccelerationStructureInstanceKHR seen = t;
				seen.mask = 0x1;
				seen.flags = VK_GEOMETRY_INSTANCE_TRIANGLE_FACING_CULL_DISABLE_BIT_KHR | VK_GEOMETRY_INSTANCE_FORCE_OPAQUE_BIT_KHR;
				tlas.push_back(seen);
				t.mask = 0x2;
			}
			tlas.push_back(t);
		}
		{
			double sum = 0.0;
			for (float p : emissivePower) sum += p;
			double acc = 0.0;
			for (size_t i = 0; i < emissive.size(); i++) {
				acc += emissivePower[i];
				emissive[i].Prob = static_cast<float>(emissivePower[i] / sum);
				emissive[i].Cdf = i + 1 == emissive.size() ? 1.0f : static_cast<float>(acc / sum);
			}
		}
		const uint32_t emissiveCount = static_cast<uint32_t>(emissive.size()), instanceCount = static_cast<uint32_t>(instances.size()), tlasCount = static_cast<uint32_t>(tlas.size());
		if (emissive.empty()) emissive.push_back({ 0, 1, 1.0f, 0.0f, 0.0f, glm::vec3(0.0f), 0.0f, 0u });
		// Light tree: halves along the longest side, over and over
		std::vector<GPULightNode> lightTree(1);
		uint32_t lightCut = 0;
		const bool useTree = cfg.LightTree && emissiveCount > 1 && emissiveCount <= 4096;
		if (useTree) {
			std::vector<uint32_t> order(emissiveCount);
			for (uint32_t i = 0; i < emissiveCount; i++) order[i] = i;
			lightTree.reserve(emissiveCount * 2);
			std::function<void(int, uint32_t, uint32_t, uint32_t, uint32_t)> grow = [&](int node, uint32_t first, uint32_t last, uint32_t trail, uint32_t depth) {
				glm::vec3 lo(1e30f), hi(-1e30f), clo(1e30f), chi(-1e30f);
				float power = 0.0f;
				for (uint32_t i = first; i < last; i++) {
					const auto& [c, h] = emissiveBoxes[order[i]];
					lo = glm::min(lo, c - h); hi = glm::max(hi, c + h); clo = glm::min(clo, c); chi = glm::max(chi, c);
					power += emissivePower[order[i]];
				}
				lightTree[node].Sphere = glm::vec4((lo + hi) * 0.5f, 0.25f * glm::dot(hi - lo, hi - lo));
				lightTree[node].Power = power;
				if (last - first == 1) { lightTree[node].Child = ~static_cast<int>(order[first]); emissive[order[first]].Trail = trail; return; }
				const glm::vec3 size = chi - clo;
				const int axis = size.x >= size.y && size.x >= size.z ? 0 : size.y >= size.z ? 1 : 2;
				const uint32_t mid = (first + last) / 2;
				std::nth_element(order.begin() + first, order.begin() + mid, order.begin() + last, [&](uint32_t a, uint32_t b) { return emissiveBoxes[a].first[axis] < emissiveBoxes[b].first[axis]; });
				const int child = static_cast<int>(lightTree.size());
				lightTree[node].Child = child;
				lightTree.resize(lightTree.size() + 2);
				grow(child, first, mid, trail, depth + 1);
				grow(child + 1, mid, last, trail | (1u << depth), depth + 1);
			};
			// The biggest boxes are opened first, until there are 16 of them: a list of small trees
			struct Range { uint32_t First, Last; };
			std::vector<Range> cut = { { 0, emissiveCount } };
			auto extent = [&](const Range& g, int& axis) {
				glm::vec3 clo(1e30f), chi(-1e30f);
				float power = 0.0f;
				for (uint32_t i = g.First; i < g.Last; i++) { clo = glm::min(clo, emissiveBoxes[order[i]].first); chi = glm::max(chi, emissiveBoxes[order[i]].first); power += emissivePower[order[i]]; }
				const glm::vec3 size = chi - clo;
				axis = size.x >= size.y && size.x >= size.z ? 0 : size.y >= size.z ? 1 : 2;
				return glm::dot(size, size) * power;
			};
			while (cut.size() < 16) {
				int best = -1, axis = 0;
				float most = -1.0f;
				for (size_t i = 0; i < cut.size(); i++) {
					int a = 0;
					if (cut[i].Last - cut[i].First < 2) continue;
					if (const float e = extent(cut[i], a); e > most) { most = e; best = static_cast<int>(i); axis = a; }
				}
				if (best < 0) break;
				const Range g = cut[best];
				const uint32_t mid = (g.First + g.Last) / 2;
				std::nth_element(order.begin() + g.First, order.begin() + mid, order.begin() + g.Last, [&](uint32_t a, uint32_t b) { return emissiveBoxes[a].first[axis] < emissiveBoxes[b].first[axis]; });
				cut[best] = { g.First, mid };
				cut.push_back({ mid, g.Last });
			}
			lightTree.resize(cut.size());
			lightCut = static_cast<uint32_t>(cut.size());
			for (uint32_t i = 0; i < lightCut; i++) grow(static_cast<int>(i), cut[i].First, cut[i].Last, i, 6);
		}
		if (instances.empty()) instances.emplace_back();

		// Meshes built this frame: their compacted size is known a few frames later
		if (!fresh.empty()) {
			MemoryBarrier(cmd, VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR,
				VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR);
			for (Impl::Blas* b : fresh) {
				if (r.FreeQueries.empty()) break;
				b->Query = r.FreeQueries.back();
				r.FreeQueries.pop_back();
				b->QueryFrame = ctx.GetFrameNumber();
				vkCmdResetQueryPool(cmd, r.CompactQueries, static_cast<uint32_t>(b->Query), 1);
				vk.CmdWriteProperties(cmd, 1, &b->AS, VK_QUERY_TYPE_ACCELERATION_STRUCTURE_COMPACTED_SIZE_KHR, r.CompactQueries, static_cast<uint32_t>(b->Query));
			}
		}

		stamp(1);
		// ---- Top level ----
		EnsureHost(slot.TlasInstances, std::max<size_t>(tlas.size(), 1) * sizeof(VkAccelerationStructureInstanceKHR), VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR);
		if (!tlas.empty()) std::memcpy(slot.TlasInstances.Memory.Mapped, tlas.data(), tlas.size() * sizeof(VkAccelerationStructureInstanceKHR));
		{
			VkAccelerationStructureGeometryKHR geometry{ VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR };
			geometry.geometryType = VK_GEOMETRY_TYPE_INSTANCES_KHR;
			geometry.geometry.instances = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR };
			geometry.geometry.instances.data.deviceAddress = slot.TlasInstances.Address;
			VkAccelerationStructureBuildGeometryInfoKHR info{ VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR };
			info.type = VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR;
			info.flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR;
			info.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
			info.geometryCount = 1;
			info.pGeometries = &geometry;
			if (!slot.Tlas || slot.TlasCapacity < tlasCount) {
				const uint32_t capacity = std::max(64u, tlasCount * 3 / 2);
				VkAccelerationStructureBuildSizesInfoKHR sizes{ VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR };
				vk.BuildSizes(dev, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &info, &capacity, &sizes);
				if (slot.Tlas) { const VkAccelerationStructureKHR old = slot.Tlas; ctx.DeferDelete([dev, old] { vk.DestroyAS(dev, old, nullptr); }); }
				Drop(slot.TlasStorage);
				Drop(slot.TlasScratch);
				slot.TlasStorage = MakeBuffer(sizes.accelerationStructureSize, VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
				slot.TlasScratch = MakeBuffer(sizes.buildScratchSize + 256, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
				VkAccelerationStructureCreateInfoKHR create{ VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR };
				create.buffer = slot.TlasStorage.Handle;
				create.size = sizes.accelerationStructureSize;
				create.type = VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR;
				vk.CreateAS(dev, &create, nullptr, &slot.Tlas);
				slot.TlasCapacity = capacity;
				slot.TlasHash = 0;
			}
			// Nothing in it changed: the one of this slot is still good
			uint64_t tlasHash = Hash(1469598103934665603ull, tlasCount);
			if (!tlas.empty()) tlasHash = Hash(tlasHash, tlas.data(), tlas.size() * sizeof(VkAccelerationStructureInstanceKHR));
			const bool sameTlas = cfg.SkipStillTlas && slot.TlasHash == tlasHash && slot.TlasGeneration == r.Generation;
			slot.TlasHash = tlasHash;
			slot.TlasGeneration = r.Generation;
			m_Stats.TlasSkipped = sameTlas ? 1 : 0;
			MemoryBarrier(cmd, VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR,
				VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR | VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR);
			info.dstAccelerationStructure = slot.Tlas;
			const VkDeviceSize align = std::max<VkDeviceSize>(ctx.GetAccelerationProperties().minAccelerationStructureScratchOffsetAlignment, 1);
			info.scratchData.deviceAddress = (slot.TlasScratch.Address + align - 1) & ~(align - 1);
			VkAccelerationStructureBuildRangeInfoKHR range{ tlasCount, 0, 0, 0 };
			const VkAccelerationStructureBuildRangeInfoKHR* ranges = &range;
			if (!sameTlas) vk.CmdBuild(cmd, 1, &info, &ranges);
			// Compacted copies are used from the next frame on
			r.Compact(cmd);
			MemoryBarrier(cmd, VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR,
				VK_PIPELINE_STAGE_2_RAY_TRACING_SHADER_BIT_KHR | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR);
		}

		// ---- Did anything change? ----
		const glm::mat4 viewProj = in.Projection * in.ViewMatrix;
		state = Hash(state, viewProj);
		state = Hash(state, in.LightsData, in.LightsSize);
		state = Hash(state, in.MaterialsData, in.MaterialsSize);
		state = Hash(state, in.Environment ? in.Environment->GetSerial() : 0ull);
		for (float f : { in.EnvIntensity, in.EnvRotation, in.LensRadius, in.FocusDistance, static_cast<float>(in.Blades), in.EmissiveIntensity, in.EmissiveLighting ? 1.0f : 0.0f, in.DrawSky ? 1.0f : 0.0f }) state = Hash(state, f);
		for (float p : emissivePower) state = Hash(state, p);
		const PathTracerConfig& c = cfg;
		for (float f : { static_cast<float>(c.MaxBounces), static_cast<float>(c.RealtimeBounces), static_cast<float>(c.SamplesPerPixel), c.ClampIndirect, c.TintedShadows ? 1.0f : 0.0f, c.SunAngle, c.LightRadius, static_cast<float>(c.DebugView), c.Denoise ? 1.0f : 0.0f, caustics ? 1.0f : 0.0f, static_cast<float>(c.CausticPhotons), c.CausticRadius, c.CausticLimit }) state = Hash(state, f);
		const bool still = state == v.StateHash;
		v.StateHash = state;
		v.StillFrames = still ? v.StillFrames + 1 : 0;
		const bool lens = in.LensRadius > 0.0f;
		const bool debug = cfg.DebugView > 0 && cfg.DebugView < 9;      // of the traced surfaces: no filter
		const bool buffers = cfg.DebugView >= 9;                          // of the filter itself
		// With a lens: a few frames for the filter first (it needs pinhole images), then the real blur
		const bool accumulate = !lowRes && cfg.Progressive && !debug && !buffers && v.StillFrames >= (lens && cfg.Denoise ? 12u : 1u);
		if (!accumulate) v.Accumulated = 0;
		const uint32_t spp = static_cast<uint32_t>(std::clamp(cfg.SamplesPerPixel, 1, 16));
		const bool done = accumulate && v.Accumulated >= static_cast<uint32_t>(std::max(cfg.MaxSamples, 16));
		const bool useCache = cfg.RadianceCache && (!cfg.CacheAuto || r.Tick >= r.CacheRest) && (!accumulate || cfg.CacheWhenStill) && in.Projection[3][3] < 0.5f;
		const bool through = cfg.FilterThrough && cfg.Denoise && !accumulate && cfg.DebugView == 0 && in.Projection[3][3] < 0.5f;
		const bool direct = cfg.FilterDirect && cfg.Denoise && !accumulate && !debug && in.PunctualCount > 0 && in.Projection[3][3] < 0.5f;
		const bool reuse = cfg.ReuseDirect && cfg.Denoise && !accumulate && !debug && in.Projection[3][3] < 0.5f &&
			((emissiveCount > 0 && in.EmissiveLighting) || (in.Environment && in.EnvIntensity > 0.0f && r.EnvIntegral > 0.0f));
		if (reuse) {
			const VkDeviceSize size = static_cast<VkDeviceSize>(in.Width) * in.Height * 32;
			if (v.Reservoirs.Size < size) {
				Drop(v.Reservoirs);
				v.Reservoirs = MakeBuffer(size, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
				v.ReservoirsValid = false;
			}
			// (they name instances by their place in the list)
			const uint64_t key = Hash(1469598103934665603ull, ids.data(), ids.size() * sizeof(uint64_t));
			if (key != v.ReservoirIds) v.ReservoirsValid = false;
			v.ReservoirIds = key;
		}
		else v.ReservoirsValid = false;
		// First surfaces, bounces and what is left to shade in passes of their own
		const bool split = cfg.SplitPaths && !debug && r.BouncePipe && r.FinishPipe && vk.CmdTraceIndirect && ctx.HasTraceIndirect();
		const bool shade = split && cfg.SplitShare && r.ShadePipe;       // visible surfaces apart, their samples shaded in compute
		const bool perSample = accumulate || (lens && !cfg.Denoise);
		// More paths where the history is short or noisy
		const uint32_t most = static_cast<uint32_t>(std::clamp(cfg.AdaptiveMax, 1, 16)), mostMore = most > spp ? std::min(most - spp, 3u) : 0u;   // (two bits)
		const bool adaptive = shade && cfg.AdaptiveSamples > 0.0f && mostMore > 0 && !perSample && cfg.Denoise && cfg.FilterTemporal && cfg.FilterVersion >= 2 && v.SecondFilter && r.BounceMorePipe && spp <= 2 && cfg.SplitBatch == 0;
		// The second paths of glass go on in the split passes too: as many records as they needed lately
		const bool seconds = shade && cfg.SplitSeconds && !perSample && cfg.Denoise && !accumulate;
		slot.Adapted = adaptive && !done ? std::min(cfg.AdaptiveSamples, static_cast<float>(mostMore)) : 0.0f;
		const bool chain = seconds && cfg.SplitChain && cfg.FilterThrough && cfg.DebugView == 0 && v.Ways >= 1.0f;
		const bool one = seconds && cfg.SplitOne && !adaptive && r.SplitArgsPipe;
		const uint32_t waves = seconds && r.BounceWavePipe && r.ShadeHitPipe ? static_cast<uint32_t>(std::clamp(cfg.SplitWaves, 0, 4)) : 0u;
		// (where most paths go on there is nothing to save: a record per sample, traced apart)
		if (v.GoOn > 0.45f) v.ManyGoOn = true;
		else if (v.GoOn < 0.35f) v.ManyGoOn = false;
		const bool packed = seconds && cfg.SplitInline && !v.ManyGoOn && !adaptive && r.BounceMorePipe && cfg.SplitBatch == 0;
		slot.Seconds = seconds && !done;
		slot.CacheUsed = useCache && !done;
		slot.AdaptedPixels = static_cast<float>(W) * static_cast<float>(H);
		uint32_t batch = 1;
		VkDeviceSize extra = 0, ways = 0, jobs = 0, waveHits = 0;   // records of the paths that only some pixels take, of the ways through glass
		if (split) {
			// Big: never more than needed, and given back when much less is (a smaller image, fewer samples)
			auto exact = [&](Buf& b, VkDeviceSize size, VkBufferUsageFlags usage) {
				const uint64_t frame = ctx.GetFrameNumber();
				if (b.Size >= size && b.Size <= size * 2) r.PathSmall = frame;
				if (b.Size >= size && frame - r.PathSmall < 300) return;
				Drop(b);
				b = MakeBuffer(size, usage, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
			};
			// So many samples at once: two share more than one, four hardly more than two
			// (and in fewer rounds the tails of the passes are waited for fewer times: all that 320 MB of records allow)
			if (cfg.SplitBatch > 0) batch = std::min(static_cast<uint32_t>(std::min(cfg.SplitBatch, 8)), spp);
			else {
				const uint32_t fit = std::clamp(static_cast<uint32_t>(320.0 * 1048576.0 / (static_cast<double>(W) * H * 40.0)), 2u, 8u), rounds = (spp + fit - 1) / fit;
				batch = std::min((spp + rounds - 1) / rounds, 8u);
			}
			if (packed) {
				// Only the paths that go on take room (216 bytes each): as many samples at once as that allows
				const double perSample_ = static_cast<double>(W) * H * std::max(v.GoOn, 0.02f) * 1.2 * 216.0;
				const uint32_t fit = std::clamp(static_cast<uint32_t>(std::min(kPathBudget / perSample_, 8.0)), 2u, 8u), rounds = (spp + fit - 1) / fit;
				batch = std::min((spp + rounds - 1) / rounds, 8u);
			}
			if (perSample) batch = 1;   // (every sample sees another point of the pixel)
			slot.Packed = packed;
			slot.RoundSamples = seconds ? static_cast<float>(W) * static_cast<float>(H) * static_cast<float>(spp - (spp - 1) / batch * batch) : 0.0f;
			const VkDeviceSize rays = packed ? 0 : static_cast<VkDeviceSize>(W) * H * batch;
			if (adaptive) extra = static_cast<VkDeviceSize>(static_cast<double>(W) * H * std::min(cfg.AdaptiveSamples * 1.25f + 0.05f, static_cast<float>(mostMore)));
			if (seconds) {
				const VkDeviceSize step = std::max<VkDeviceSize>(static_cast<VkDeviceSize>(W) * H / 16, 1);
				const double round = static_cast<double>(W) * H * batch;
				extra += (static_cast<VkDeviceSize>(packed ? round * v.GoOn * 1.15 : v.SecondPaths * 1.15) + step - 1) / step * step;
				if (packed) extra = std::max(extra, step * 2);
				if (waves > 0) waveHits = std::min((static_cast<VkDeviceSize>(packed ? round * v.GoOn * 1.1 : v.WaveHits * 1.15) + step - 1) / step * step + step / 4, static_cast<VkDeviceSize>(kPathBudget / 168.0));   // (the rest, in the loop)
				if (cfg.SplitJobs) jobs = (static_cast<VkDeviceSize>(v.LightJobs * 1.2f) + step - 1) / step * step + step / 4;
				if (chain) ways = (static_cast<VkDeviceSize>(v.Ways * 1.15f) + step - 1) / step * step + step / 4;
			}
			exact(r.PathRecs, (rays + extra + ways) * 40, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
			const VkDeviceSize pixels = static_cast<VkDeviceSize>(W) * H, queue = 240 + (rays + extra + pixels * 3 + (adaptive || seconds ? pixels * 2 + extra * 2 : 0) + (seconds ? pixels * 4 + jobs * 13 : 0) + (one ? kOneThreads * 16 : 0) + (waves > 0 ? pixels + waveHits * (3 + 16) : 0)) * 4;
			if (shade) exact(r.PathVisible, (pixels + waveHits) * 92, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
			exact(r.PathQueue, queue, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT);
		}
		const bool lensTrace = lens && (accumulate || !cfg.Denoise);

		// ---- Frame data ----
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
		f.Env = glm::vec4(in.EnvIntensity, in.EnvRotation, env ? 1.0f : 0.0f, in.EnvMips);
		f.EnvDist = glm::vec4(static_cast<float>(r.EnvW), static_cast<float>(r.EnvH), env && in.EnvIntensity > 0.0f ? r.EnvIntegral : 0.0f, env ? 1.0f : 0.6f);   // a black sky gets no rays
		if (!done) v.FrameIndex++;
		const int parity = static_cast<int>(v.FrameIndex & 1);
		f.Counts = glm::ivec4(static_cast<int>(in.PunctualCount), static_cast<int>(emissiveCount), static_cast<int>(in.LightCount), parity);
		f.Quality = glm::ivec4(std::clamp(accumulate || !cfg.Progressive ? cfg.MaxBounces : std::min(cfg.MaxBounces, cfg.RealtimeBounces), 1, 32), static_cast<int>(spp), (cfg.TintedShadows ? kFlagTintedShadows : 0) | (in.EmissiveLighting ? 0 : kFlagNoEmissiveLight) |
			(cfg.FilterTemporal ? 256 : 0) | (cfg.FilterReproject ? 512 : 0) | (cfg.FilterReject ? 1024 : 0) | (cfg.FilterSpatial ? 2048 : 0) | (cfg.FilterVariance ? 4096 : 0) | (cfg.FilterTaa ? 8192 : 0) | (cfg.AntiLag ? 16384 : 0) | (cfg.StrictHistory ? 32768 : 0) | (useCache ? 65536 : 0) | (cfg.CacheSkipShading ? 131072 : 0) | (caustics ? 262144 : 0) | (through ? 524288 : 0) | (direct ? 1048576 : 0) | (reuse ? 2097152 : 0) | (useTree ? 4194304 : 0), cfg.DebugView);
		// The limit is of the picture: the same scene ten times brighter with a tenth of the exposure is the same picture.
		// It grows with the samples of a still image: what it takes away tends to nothing
		const float unit = 1.0f / std::clamp(PostProcessRenderer::GetConfig().Exposure, 1e-6f, 1e6f);
		const float clampIndirect = cfg.ClampIndirect * unit * (accumulate ? std::max(std::sqrt(static_cast<float>(v.Accumulated) / 64.0f), 1.0f) : 1.0f);
		f.Params = glm::vec4(clampIndirect, std::cos(glm::radians(std::max(cfg.SunAngle, 0.0f) * 0.5f)), std::max(cfg.LightRadius, 0.0f), in.EmissiveIntensity);
		f.Size = glm::vec4(static_cast<float>(W), static_cast<float>(H), 1.0f / W, 1.0f / H);
		f.Out = glm::vec4(static_cast<float>(in.Width), static_cast<float>(in.Height), 1.0f / in.Width, 1.0f / in.Height);
		const uint32_t phase = static_cast<uint32_t>(v.FrameIndex % 16) + 1;
		const bool jitter = cfg.Denoise && !debug;
		f.Jitter = glm::vec4(jitter ? Halton(phase, 2) - 0.5f : 0.0f, jitter ? Halton(phase, 3) - 0.5f : 0.0f, in.Seconds, tracedScale);
		f.Background = glm::vec4(glm::vec3(in.Background), in.DrawSky ? 1.0f : 0.0f);
		const uint32_t sampleIndex = accumulate ? v.Accumulated : static_cast<uint32_t>(v.FrameIndex * spp);
		f.Accum = glm::ivec4(static_cast<int>(sampleIndex & 0xFFFF), static_cast<int>(v.Accumulated), accumulate ? 1 : 0, lensTrace ? 1 : 0);
		f.Adapt = glm::vec4(v.AdaptScale, adaptive ? static_cast<float>(mostMore) : 0.0f, static_cast<float>((v.FrameIndex * 3) % 65520), v.HistoryValid ? 1.0f : 0.0f);
		f.Adapt2 = glm::vec4(static_cast<float>(extra), 1.0f / std::clamp(PostProcessRenderer::GetConfig().Exposure, 1e-6f, 1e6f), seconds ? 1.0f : 0.0f, static_cast<float>(ways));
		f.Adapt3 = glm::vec4(static_cast<float>(jobs), one ? static_cast<float>(kOneThreads) : 0.0f, static_cast<float>(waveHits), waveHits > 0 ? static_cast<float>(waves) : 0.0f);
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
		f.Caustic2.z = static_cast<float>(lightCut);
		f.Caustic2.y = reuse && v.ReservoirsValid && v.HistoryValid ? 1.0f : 0.0f;
		if (!done) v.ReservoirsValid = reuse;
		// ---- Caustics: who throws light at whom ----
		std::vector<GPUCausticPair> pairs;
		uint32_t photons = 0;
		if (!casters.empty() && !debug) {
			const float limit = std::max(cfg.CausticLimit, 0.01f) / std::clamp(PostProcessRenderer::GetConfig().Exposure, 1e-6f, 1e6f);
			std::vector<float> weights;
			float finest = 1e9f, spread = 0.0f, best = 0.0f;
			const float skyExcess = env && in.EnvIntensity > 0.0f && f.EnvDist.z > 0.0f ? r.EnvExcess(limit / in.EnvIntensity) * in.EnvIntensity : 0.0f;
			float emitters = 0.0f;
			if (in.EmissiveLighting)
				for (size_t i = 0; i < emissivePower.size(); i++) {
					const float radiance = emissive[i].Radiance * in.EmissiveIntensity;
					if (radiance > limit) emitters += emissivePower[i] * in.EmissiveIntensity * (1.0f - limit / radiance);
				}
			const bool each = casters.size() * emissivePower.size() <= 8192;
			for (const Caster& k : casters) {
				const float R = std::max(k.Radius, 1e-3f), away = std::max(glm::length(k.Center - in.CameraPosition) - R, 0.5f * R);
				// (in another room: the light it throws is hardly ever seen)
				const float importance = std::min(R / away, 1.0f) * std::max(std::sqrt(k.Seen), 0.08f);
				auto add = [&](int light, float power, int emitter = -1) {
					if (power <= 1e-7f) return;
					GPUCausticPair p{};
					p.Sphere = glm::vec4(k.Center, R);
					p.Ids = glm::ivec4(light, k.Instance, emitter + 1, 0);
					pairs.push_back(p);
					// (the square root: dim ones too are seen)
					weights.push_back(std::sqrt(power / (R * R)) * importance);
					if (weights.back() > best) { best = weights.back(); finest = away; spread = R; }
				};
				for (uint32_t i = 0; lightRecords && i < in.PunctualCount; i++) {
					const LightRecord& l = lightRecords[i];
					if (l.Cone.w > 0.5f) continue;   // casts no shadows
					const float lum = glm::dot(glm::vec3(l.Color), glm::vec3(0.2126f, 0.7152f, 0.0722f)) * l.Color.w;
					if (static_cast<int>(l.DirType.w) == 0) { add(static_cast<int>(i), lum * 3.14159f * R * R); continue; }
					const glm::vec3 to = k.Center - glm::vec3(l.PosRange);
					const float dist = glm::length(to), range = std::max(l.PosRange.w, 1e-3f);
					if (dist - R > range) continue;
					if (static_cast<int>(l.DirType.w) == 2) {
						const float angle = std::acos(std::clamp(glm::dot(to / std::max(dist, 1e-4f), glm::normalize(glm::vec3(l.DirType))), -1.0f, 1.0f));
						if (dist > R && angle > std::acos(std::clamp(l.Cone.y, -1.0f, 1.0f)) + std::asin(R / dist)) continue;
					}
					const float solid = dist > R ? 2.0f * 3.14159f * (1.0f - std::sqrt(1.0f - R * R / (dist * dist))) : 4.0f * 3.14159f;
					add(static_cast<int>(i), lum * solid / std::max(range * range * 0.01f, 1.0f));
				}
				add(-1, skyExcess * 3.14159f * R * R);
				// Emissive meshes one by one, the near ones get most of the photons
				if (emitters > 0.0f && !each) add(-2, emitters * 0.25f);
				for (size_t i = 0; each && i < emissivePower.size(); i++) {
					const float radiance = emissive[i].Radiance * in.EmissiveIntensity;
					if (radiance <= limit) continue;
					const glm::vec3 to = emissiveBoxes[i].first - k.Center;
					const float d2 = std::max(glm::dot(to, to), R * R);
					add(-2, emissivePower[i] * in.EmissiveIntensity * (1.0f - limit / radiance) * std::min(R * R / (4.0f * d2), 0.25f) * 4.0f, static_cast<int>(i));
				}
			}
			float sum = 0.0f;
			for (float w : weights) sum += w;
			if (sum > 0.0f) {
				photons = static_cast<uint32_t>(std::clamp(cfg.CausticPhotons, 1000, 2000000));
				float acc = 0.0f;
				for (size_t i = 0; i < pairs.size(); i++) {
					acc += weights[i];
					pairs[i].Pick = glm::vec4(i + 1 == pairs.size() ? 1.0f : acc / sum, weights[i] / sum, 0.0f, 0.0f);
				}
				// Fine enough for the screen, wide enough to hold some photons; shrinks while the image accumulates
				float radius = std::max(finest * std::max(f.PixelCone.y, 1e-5f) * cfg.CausticRadius, spread * std::sqrt(12.0f * sum / (best * static_cast<float>(photons))));
				radius = std::clamp(radius, 0.0005f, std::max(0.15f * spread, 0.001f));
				if (accumulate) radius *= std::pow(static_cast<float>(v.Accumulated / spp) + 1.0f, -1.0f / 6.0f);
				f.Caustic = glm::vec4(radius, 0.5f / radius, static_cast<float>(photons), limit);
				f.Caustic2.x = static_cast<float>(pairs.size());
			}
		}
		if (f.Caustic.w <= 0.0f) f.Caustic.w = 1e30f;
		if (pairs.empty()) pairs.emplace_back();
		EnsureHost(slot.Pairs, pairs.size() * sizeof(GPUCausticPair), VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
		std::memcpy(slot.Pairs.Memory.Mapped, pairs.data(), pairs.size() * sizeof(GPUCausticPair));
		EnsureGpu(r.Photons, static_cast<VkDeviceSize>(photons) * 64);
		if (!slot.Seen.Handle || slot.Seen.Size < instances.size() * 8) {
			Drop(slot.Seen);
			Drop(slot.SeenRead);
			const VkDeviceSize size = std::max<VkDeviceSize>(instances.size() * 12, 4096);
			slot.Seen = MakeBuffer(size, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
			slot.SeenRead = MakeBuffer(size, VK_BUFFER_USAGE_TRANSFER_DST_BIT, kHost);
		}
		EnsureHost(slot.Frame, sizeof(GPUFrame), VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
		EnsureHost(slot.Instances, instances.size() * sizeof(GPUInstance), VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
		EnsureHost(slot.Emissive, emissive.size() * sizeof(GPUEmissive), VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
		EnsureHost(slot.LightTree, lightTree.size() * sizeof(GPULightNode), VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
		std::memcpy(slot.LightTree.Memory.Mapped, lightTree.data(), lightTree.size() * sizeof(GPULightNode));
		std::memcpy(slot.Frame.Memory.Mapped, &f, sizeof(f));
		std::memcpy(slot.Instances.Memory.Mapped, instances.data(), instances.size() * sizeof(GPUInstance));
		std::memcpy(slot.Emissive.Memory.Mapped, emissive.data(), emissive.size() * sizeof(GPUEmissive));
		{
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
			copy(in.Materials, slot.GpuMaterials, in.MaterialsSize);
			copy(in.GraphParams, slot.GpuParams, in.GraphParamsSize);
			MemoryBarrier(cmd, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
				VK_PIPELINE_STAGE_2_RAY_TRACING_SHADER_BIT_KHR | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT);
		}

		// ---- Opacity micromap of one mesh + material ----
		struct Bake { Buf Data, Params, Triangles; uint32_t Level = 0, Unique = 0, Count = 0; } baking;
		if (bake) {
			const auto& sv = bakeItem->Source->GetVertices();
			const auto& si = bakeItem->Source->GetIndices();
			const uint32_t count = static_cast<uint32_t>(si.size() / 3);
			// Triangles with the same UVs share theirs
			std::unordered_map<uint64_t, uint32_t> seen;
			std::vector<uint32_t> index(count), prims(4);
			for (uint32_t t = 0; t < count; t++) {
				uint64_t h = 1469598103934665603ull;
				for (int k = 0; k < 3; k++) h = Hash(h, sv[si[t * 3 + k]].TexCoords);
				const auto it = seen.emplace(h, static_cast<uint32_t>(prims.size() - 4));
				if (it.second) prims.push_back(t);
				index[t] = it.first->second;
			}
			baking.Unique = static_cast<uint32_t>(prims.size() - 4);
			baking.Count = count;
			baking.Level = baking.Unique <= 64 ? 6 : baking.Unique <= 512 ? 5 : baking.Unique <= 8192 ? 4 : baking.Unique <= 65536 ? 3 : 0;
			if (baking.Level == 0 || done) { if (baking.Level == 0) bake->OmmState = -1; bake = nullptr; }
			else {
				prims[0] = bakeInstance; prims[1] = baking.Level; prims[2] = bakeItem->Graph->Forward ? 1u : 0u; prims[3] = 0;
				const uint32_t bytes = std::max((1u << (2 * baking.Level)) / 4u, 4u);
				std::vector<VkMicromapTriangleEXT> tris(baking.Unique);
				for (uint32_t t = 0; t < baking.Unique; t++) tris[t] = { t * bytes, static_cast<uint16_t>(baking.Level), static_cast<uint16_t>(VK_OPACITY_MICROMAP_FORMAT_4_STATE_EXT) };
				baking.Params = Upload(prims.data(), prims.size() * 4, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
				baking.Triangles = Upload(tris.data(), tris.size() * sizeof(VkMicromapTriangleEXT), VK_BUFFER_USAGE_MICROMAP_BUILD_INPUT_READ_ONLY_BIT_EXT);
				baking.Data = MakeBuffer(static_cast<VkDeviceSize>(baking.Unique) * bytes, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_MICROMAP_BUILD_INPUT_READ_ONLY_BIT_EXT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
				Drop(bake->OmmIndices);
				bake->OmmIndices = Upload(index.data(), index.size() * 4, VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR);
			}
		}

		// ---- Descriptors ----
		{
			VkWriteDescriptorSetAccelerationStructureKHR as{ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET_ACCELERATION_STRUCTURE_KHR };
			as.accelerationStructureCount = 1;
			as.pAccelerationStructures = &slot.Tlas;
			if (!slot.Counters.Handle) {
				slot.Counters = MakeBuffer(kCounters * 4, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
				slot.CountersRead = MakeBuffer(kCounters * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT, kHost);
			}
			VkDescriptorBufferInfo bufs[21] = {
				{ slot.GpuFrame.Handle, 0, VK_WHOLE_SIZE }, { slot.GpuLights.Handle, 0, VK_WHOLE_SIZE }, { slot.GpuInstances.Handle, 0, VK_WHOLE_SIZE },
				{ slot.GpuMaterials.Handle, 0, VK_WHOLE_SIZE }, { slot.GpuEmissive.Handle, 0, VK_WHOLE_SIZE }, { r.EnvCdf.Handle, 0, VK_WHOLE_SIZE }, { slot.Counters.Handle, 0, VK_WHOLE_SIZE },
				{ r.CacheKeys.Handle, 0, VK_WHOLE_SIZE }, { r.CacheAcc.Handle, 0, VK_WHOLE_SIZE }, { r.CacheData.Handle, 0, VK_WHOLE_SIZE },
				{ r.PhotonHeads.Handle, 0, VK_WHOLE_SIZE }, { r.Photons.Handle, 0, VK_WHOLE_SIZE }, { slot.GpuPairs.Handle, 0, VK_WHOLE_SIZE }, { slot.Seen.Handle, 0, VK_WHOLE_SIZE },
				{ v.Reservoirs.Handle ? v.Reservoirs.Handle : r.Photons.Handle, 0, VK_WHOLE_SIZE },
				{ r.PathRecs.Handle, 0, VK_WHOLE_SIZE }, { r.PathQueue.Handle, 0, VK_WHOLE_SIZE }, { r.PathVisible.Handle, 0, VK_WHOLE_SIZE }, { slot.GpuLightTree.Handle, 0, VK_WHOLE_SIZE },
				{ baking.Data.Handle ? baking.Data.Handle : r.Photons.Handle, 0, VK_WHOLE_SIZE }, { baking.Params.Handle ? baking.Params.Handle : r.Photons.Handle, 0, VK_WHOLE_SIZE } };
			const uint32_t bindings[21] = { 1, 2, 3, 4, 5, 7, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 23, 24, 21, 22 };
			VulkanTexture2D* envTex = env ? in.Environment : r.Black.get();
			VkDescriptorImageInfo envInfo{ ctx.GetSampler(VK_FILTER_LINEAR, VK_SAMPLER_MIPMAP_MODE_LINEAR, VK_SAMPLER_ADDRESS_MODE_REPEAT), envTex->GetView(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
			VkDescriptorImageInfo storage[kImageSlots], sampled[kImageSlots];
			const VkSampler linear = ctx.GetSampler(VK_FILTER_LINEAR, VK_SAMPLER_MIPMAP_MODE_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
			for (uint32_t i = 0; i < kImageSlots; i++) {
				VulkanTexture2D* t = v.Images[std::min<uint32_t>(i, ImageCount - 1)].get();
				storage[i] = { VK_NULL_HANDLE, t->GetView(), VK_IMAGE_LAYOUT_GENERAL };
				sampled[i] = { linear, t->GetView(), VK_IMAGE_LAYOUT_GENERAL };
			}
			VkWriteDescriptorSet writes[28];
			uint32_t n = 0;
			writes[n++] = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, &as, slot.Set, 0, 0, 1, VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, nullptr, nullptr, nullptr };
			for (int i = 0; i < 21; i++) writes[n++] = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, slot.Set, bindings[i], 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr, &bufs[i], nullptr };
			writes[n++] = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, slot.Set, 6, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &envInfo, nullptr, nullptr };
			writes[n++] = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, slot.Set, 8, 0, kImageSlots, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, storage, nullptr, nullptr };
			writes[n++] = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, slot.Set, 9, 0, kImageSlots, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, sampled, nullptr, nullptr };
			vkUpdateDescriptorSets(dev, n, writes, 0, nullptr);
		}
		for (auto& image : v.Images) image->Transition(cmd, VK_IMAGE_LAYOUT_GENERAL);

		// ---- Trace ----
		stamp(2);
		const VkDescriptorSet sets[2] = { slot.Set, r.Set1 };
		if (r.ActiveCount || ctx.HasShaderClock()) {
			vkCmdFillBuffer(cmd, slot.Counters.Handle, 0, VK_WHOLE_SIZE, 0);
			MemoryBarrier(cmd, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_RAY_TRACING_SHADER_BIT_KHR | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT);
		}
		if (!done) {
			// ---- With or without reordering ----
			int arm = 0;
			if (r.Variants[1].Pipeline) {
				Impl::Governor& g = r.Gov[0];
				arm = 1;
				if (cfg.ReorderPolicy == 0 && in.View == 0) {
					const uint64_t scene = Hash(Hash(1469598103934665603ull, W * 65536ull + H), static_cast<uint64_t>(std::log2(static_cast<double>(triangles) + 1.0)) * 64 + static_cast<uint64_t>(std::log2(instanceCount + 1.0)));
					if (g.Scene != scene) g.Restart(scene);
					arm = g.Choose(240, 8);
				}
				else if (cfg.ReorderPolicy == 0) arm = g.Arm;
			}
			if (in.View == 0) {
				r.ArmAge = r.LastArm == arm ? r.ArmAge + 1 : 0;
				r.LastArm = arm;
				slot.Arm = arm;
				slot.ArmAge = r.ArmAge;
				slot.MegaPixels = static_cast<float>(W) * H * 1e-6f;
			}
			Impl::Variant& a = r.Variants[arm];
			vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_RAY_TRACING_KHR, a.Pipeline);
			vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_RAY_TRACING_KHR, r.Layout, 0, 2, sets, 0, nullptr);
			auto between = [&](VkPipelineStageFlags2 from, VkPipelineStageFlags2 to) {
				MemoryBarrier(cmd, from, from == VK_PIPELINE_STAGE_2_TRANSFER_BIT ? VK_ACCESS_2_TRANSFER_WRITE_BIT : VK_ACCESS_2_SHADER_WRITE_BIT, to,
					to == VK_PIPELINE_STAGE_2_TRANSFER_BIT ? VK_ACCESS_2_TRANSFER_WRITE_BIT : VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT);
			};
			if (caustics) vkCmdFillBuffer(cmd, slot.Seen.Handle, 0, VK_WHOLE_SIZE, 0);
			if (photons > 0) {
				between(VK_PIPELINE_STAGE_2_RAY_TRACING_SHADER_BIT_KHR, VK_PIPELINE_STAGE_2_TRANSFER_BIT);
				vkCmdFillBuffer(cmd, r.PhotonHeads.Handle, 0, VK_WHOLE_SIZE, 0);
			}
			if (caustics) between(VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_PIPELINE_STAGE_2_RAY_TRACING_SHADER_BIT_KHR);
			if (photons > 0) {
				vk.CmdTrace(cmd, &a.RaygenCaustics, &a.Miss, &a.Hit, &a.Callable, photons, 1, 1);
				between(VK_PIPELINE_STAGE_2_RAY_TRACING_SHADER_BIT_KHR, VK_PIPELINE_STAGE_2_RAY_TRACING_SHADER_BIT_KHR);
			}
			stamp(3);
			if (useCache) {
				if (r.CacheClear) {
					for (Buf* b : { &r.CacheKeys, &r.CacheAcc, &r.CacheData }) vkCmdFillBuffer(cmd, b->Handle, 0, VK_WHOLE_SIZE, 0);
					between(VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_PIPELINE_STAGE_2_RAY_TRACING_SHADER_BIT_KHR | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT);
					r.CacheClear = false;
				}
				between(VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_RAY_TRACING_SHADER_BIT_KHR, VK_PIPELINE_STAGE_2_RAY_TRACING_SHADER_BIT_KHR);
				vk.CmdTrace(cmd, &a.RaygenCache, &a.Miss, &a.Hit, &a.Callable, (W + 4) / 5, (H + 4) / 5, 1);
				between(VK_PIPELINE_STAGE_2_RAY_TRACING_SHADER_BIT_KHR, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT);
				vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, r.CachePipe);
				vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, r.Layout, 0, 2, sets, 0, nullptr);
				vkCmdDispatch(cmd, kCacheEntries / 256, 1, 1);
				between(VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_2_RAY_TRACING_SHADER_BIT_KHR);
			}
			else if (!cfg.RadianceCache) r.CacheClear = true;
			stamp(4);
			if (split) {
				auto run = [&](VkPipeline p, uint32_t gx, uint32_t gy, uint32_t gz) {
					vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, p);
					vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, r.Layout, 0, 2, sets, 0, nullptr);
					vkCmdDispatch(cmd, gx, gy, gz);
				};
				const VkPipelineStageFlags2 rt = VK_PIPELINE_STAGE_2_RAY_TRACING_SHADER_BIT_KHR, cs = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
				const uint32_t command[60] = { 0, 1, 1, 0, 0, 1, 1, 0, 0, 1, 1, 0, 0, 1, 1, 0, 0, 1, 1, 0, 0, 1, 1, 0, 0, 1, 1, 0, 0, 1, 1, 0, 0, 1, 1, 0,
					0, 1, 1, 0, 0, 1, 1, 0, 0, 1, 1, 0, 0, 1, 1, 0, 0, 1, 1, 0, 0, 1, 1, 0 };
				slot.Batches = 0;
				stamp(kStageTimes);
				for (uint32_t first = 0; first < spp; first += batch) {
					const uint32_t count = std::min(batch, spp - first), at = kStageTimes + 1 + slot.Batches * kStages;
					const glm::ivec4 push(static_cast<int>(first), static_cast<int>(count), first + count >= spp ? 1 : 0, (packed ? 0 : static_cast<int>(batch)) + (shade ? 65536 : 0));
					vkCmdPushConstants(cmd, r.Layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(push), &push);
					vkCmdPushConstants(cmd, r.Layout, VK_SHADER_STAGE_RAYGEN_BIT_KHR, 32, sizeof(push), &push);
					between(rt | cs, VK_PIPELINE_STAGE_2_TRANSFER_BIT);
					// (how many ways through glass there are, and the pixels of the general path, stay for the whole frame)
					if (first == 0 || perSample) vkCmdUpdateBuffer(cmd, r.PathQueue.Handle, 0, sizeof(command), command);
					else {
						vkCmdUpdateBuffer(cmd, r.PathQueue.Handle, 0, 12, command);
						vkCmdUpdateBuffer(cmd, r.PathQueue.Handle, 32, sizeof(command) - 32, command + 8);
					}
					between(VK_PIPELINE_STAGE_2_TRANSFER_BIT, rt | cs);
					const auto indirect = [&] { MemoryBarrier(cmd, cs, VK_ACCESS_2_SHADER_WRITE_BIT, rt | VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT, VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT | VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT); };
					if (shade) {
						if (first == 0 || perSample) {
							vk.CmdTrace(cmd, &a.RaygenVisible, &a.Miss, &a.Hit, &a.Callable, W, H, 1);
							const auto listed = [&] { MemoryBarrier(cmd, rt, VK_ACCESS_2_SHADER_WRITE_BIT, rt | cs | VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT, VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT | VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT); };
							listed();
							stamp(at);
							if (chain) {
								vk.CmdTraceIndirect(cmd, &a.RaygenChain, &a.Miss, &a.Hit, &a.Callable, r.PathQueue.Address + 80);
								listed();
							}
						}
						else stamp(at);
						stamp(at + 1);
						// The general path and the pass that shades the rest have nothing in common but counters: at the same time.
						// (A few of its paths are very long: waiting for them alone, nothing else runs)
						if (one) {
							run(r.SplitArgsPipe, 1, 1, 1);
							indirect();
							vk.CmdTraceIndirect(cmd, &a.RaygenOne, &a.Miss, &a.Hit, &a.Callable, r.PathQueue.Address + 128);
						}
						vk.CmdTraceIndirect(cmd, &a.RaygenFirst, &a.Miss, &a.Hit, &a.Callable, r.PathQueue.Address + (one ? 112 : 16));
						stamp(at + 2);
						run(r.ShadeVariants[(packed ? 1 : 0) + (chain ? 0 : 2)], (W + 7) / 8, (H + 7) / 8, 1);
						indirect();
						stamp(at + 3);
						if (chain || packed) {
							glm::ivec4 overflow = push;
							overflow.w += 131072;
							vkCmdPushConstants(cmd, r.Layout, VK_SHADER_STAGE_RAYGEN_BIT_KHR, 32, sizeof(overflow), &overflow);
							vk.CmdTraceIndirect(cmd, &a.RaygenFirst, &a.Miss, &a.Hit, &a.Callable, r.PathQueue.Address + 96);
							vkCmdPushConstants(cmd, r.Layout, VK_SHADER_STAGE_RAYGEN_BIT_KHR, 32, sizeof(push), &push);
						}
						vk.CmdTraceIndirect(cmd, &a.RaygenRest, &a.Miss, &a.Hit, &a.Callable, r.PathQueue.Address + 32);
						between(rt, rt);
						if (seconds) vk.CmdTraceIndirect(cmd, &a.RaygenJobs, &a.Miss, &a.Hit, &a.Callable, r.PathQueue.Address + 64);
					}
					else {
						for (uint32_t i = 0; i < 3; i++) stamp(at + i);
						vk.CmdTrace(cmd, &a.RaygenFirst, &a.Miss, &a.Hit, &a.Callable, W, H, 1);
						stamp(at + 3);
					}
					MemoryBarrier(cmd, rt, VK_ACCESS_2_SHADER_WRITE_BIT, cs | VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT, VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT | VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT);
					stamp(at + 4);
					if (!packed) run(r.BouncePipe, (W + 7) / 8, (H + 3) / 4, count);
					if (adaptive || seconds) {
						vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, r.BounceMorePipe);
						vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, r.Layout, 0, 2, sets, 0, nullptr);
						vkCmdDispatchIndirect(cmd, r.PathQueue.Handle, 48);
					}
					indirect();
					stamp(at + 5);
					if (f.Adapt3.w > 0.0f) {
						const auto all = [&] { MemoryBarrier(cmd, rt | cs, VK_ACCESS_2_SHADER_WRITE_BIT, rt | cs | VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT, VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT | VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT); };
						const auto say = [&](const glm::ivec4& p) {
							vkCmdPushConstants(cmd, r.Layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(p), &p);
							vkCmdPushConstants(cmd, r.Layout, VK_SHADER_STAGE_RAYGEN_BIT_KHR, 32, sizeof(p), &p);
						};
						const auto list = [&](VkPipeline p, VkDeviceSize args) {
							vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, p);
							vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, r.Layout, 0, 2, sets, 0, nullptr);
							vkCmdDispatchIndirect(cmd, r.PathQueue.Handle, args);
						};
						for (uint32_t w = 0; w < waves; w++) {
							const VkDeviceSize args = (w & 1) == 0 ? 144 : 176, other = (w & 1) == 0 ? 176 : 144;
							glm::ivec4 p = push;
							p.w += static_cast<int>(w) << 18;
							say(p);
							if (w > 0) {
								// The lists of the wave before are free again
								MemoryBarrier(cmd, rt | cs | VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT, VK_ACCESS_2_SHADER_WRITE_BIT, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
								vkCmdFillBuffer(cmd, r.PathQueue.Handle, other, 4, 0);
								vkCmdFillBuffer(cmd, r.PathQueue.Handle, other + 16, 4, 0);
								vkCmdFillBuffer(cmd, r.PathQueue.Handle, 208, 4, 0);
								MemoryBarrier(cmd, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, rt | cs | VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT, VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT | VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT);
							}
							vk.CmdTraceIndirect(cmd, &a.RaygenHit, &a.Miss, &a.Hit, &a.Callable, r.PathQueue.Address + args);
							all();
							list(r.ShadeHitPipe, args + 16);
							all();
							vk.CmdTraceIndirect(cmd, &a.RaygenWaveJobs, &a.Miss, &a.Hit, &a.Callable, r.PathQueue.Address + 208);
							list(r.BounceWavePipe, args + 16);
							all();
						}
						say(push);
					}
					stamp(at + 6);
					vk.CmdTraceIndirect(cmd, &a.RaygenNext, &a.Miss, &a.Hit, &a.Callable, r.PathQueue.Address);
					between(rt, cs);
					stamp(at + 7);
					run(r.FinishPipe, (W + 7) / 8, (H + 7) / 8, 1);
					between(cs, rt | cs);
					stamp(at + 8);
					slot.Batches++;
				}
			}
			else { slot.Batches = 0; vk.CmdTrace(cmd, &a.Raygen, &a.Miss, &a.Hit, &a.Callable, W, H, 1); }
			if (reuse) {
				between(VK_PIPELINE_STAGE_2_RAY_TRACING_SHADER_BIT_KHR, VK_PIPELINE_STAGE_2_RAY_TRACING_SHADER_BIT_KHR);
				vk.CmdTrace(cmd, &a.RaygenReuse, &a.Miss, &a.Hit, &a.Callable, W, H, 1);
			}
			if (direct) {
				between(VK_PIPELINE_STAGE_2_RAY_TRACING_SHADER_BIT_KHR, VK_PIPELINE_STAGE_2_RAY_TRACING_SHADER_BIT_KHR);
				vk.CmdTrace(cmd, &a.RaygenDirect, &a.Miss, &a.Hit, &a.Callable, W, H, 1);
			}
			if (accumulate) v.Accumulated += spp;
			if (bake) {
				const VkPipelineStageFlags2 rt = VK_PIPELINE_STAGE_2_RAY_TRACING_SHADER_BIT_KHR, mm = VK_PIPELINE_STAGE_2_MICROMAP_BUILD_BIT_EXT, as = VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR;
				vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_RAY_TRACING_KHR, a.Pipeline);
				vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_RAY_TRACING_KHR, r.Layout, 0, 2, sets, 0, nullptr);
				vkCmdFillBuffer(cmd, baking.Data.Handle, 0, VK_WHOLE_SIZE, 0);
				between(VK_PIPELINE_STAGE_2_TRANSFER_BIT, rt);
				vk.CmdTrace(cmd, &a.RaygenOpacity, &a.Miss, &a.Hit, &a.Callable, 1u << (2 * baking.Level), baking.Unique, 1);
				MemoryBarrier(cmd, rt, VK_ACCESS_2_SHADER_WRITE_BIT, mm, VK_ACCESS_2_SHADER_READ_BIT);

				VkMicromapUsageEXT made{ baking.Unique, baking.Level, VK_OPACITY_MICROMAP_FORMAT_4_STATE_EXT };
				VkMicromapBuildInfoEXT build{ VK_STRUCTURE_TYPE_MICROMAP_BUILD_INFO_EXT };
				build.type = VK_MICROMAP_TYPE_OPACITY_MICROMAP_EXT;
				build.flags = VK_BUILD_MICROMAP_PREFER_FAST_TRACE_BIT_EXT;
				build.mode = VK_BUILD_MICROMAP_MODE_BUILD_EXT;
				build.usageCountsCount = 1;
				build.pUsageCounts = &made;
				VkMicromapBuildSizesInfoEXT need{ VK_STRUCTURE_TYPE_MICROMAP_BUILD_SIZES_INFO_EXT };
				vk.MicromapSizes(dev, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &build, &need);
				Buf storage = MakeBuffer(need.micromapSize, VK_BUFFER_USAGE_MICROMAP_STORAGE_BIT_EXT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
				VkMicromapCreateInfoEXT create{ VK_STRUCTURE_TYPE_MICROMAP_CREATE_INFO_EXT };
				create.buffer = storage.Handle;
				create.size = need.micromapSize;
				create.type = VK_MICROMAP_TYPE_OPACITY_MICROMAP_EXT;
				VkMicromapEXT micromap = VK_NULL_HANDLE;
				vk.CreateMicromap(dev, &create, nullptr, &micromap);
				Buf scratch = MakeBuffer(need.buildScratchSize + 256, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
				build.dstMicromap = micromap;
				build.data.deviceAddress = baking.Data.Address;
				build.triangleArray.deviceAddress = baking.Triangles.Address;
				build.triangleArrayStride = sizeof(VkMicromapTriangleEXT);
				build.scratchData.deviceAddress = (scratch.Address + 255) & ~255ull;
				vk.CmdBuildMicromaps(cmd, 1, &build);
				MemoryBarrier(cmd, mm, VK_ACCESS_2_MICROMAP_WRITE_BIT_EXT, as, VK_ACCESS_2_MICROMAP_READ_BIT_EXT);

				// The same triangles with it
				VkMicromapUsageEXT used{ baking.Count, baking.Level, VK_OPACITY_MICROMAP_FORMAT_4_STATE_EXT };
				VkAccelerationStructureTrianglesOpacityMicromapEXT opacity{ VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_TRIANGLES_OPACITY_MICROMAP_EXT };
				opacity.indexType = VK_INDEX_TYPE_UINT32;
				opacity.indexBuffer.deviceAddress = bake->OmmIndices.Address;
				opacity.indexStride = 4;
				opacity.usageCountsCount = 1;
				opacity.pUsageCounts = &used;
				opacity.micromap = micromap;
				VkAccelerationStructureGeometryKHR geometry{ VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR };
				geometry.geometryType = VK_GEOMETRY_TYPE_TRIANGLES_KHR;
				geometry.flags = VK_GEOMETRY_NO_DUPLICATE_ANY_HIT_INVOCATION_BIT_KHR;
				auto& tri = geometry.geometry.triangles;
				tri = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR };
				tri.pNext = &opacity;
				tri.vertexFormat = VK_FORMAT_R32G32B32_SFLOAT;
				tri.vertexData.deviceAddress = AddressOf(bakeItem->Vertices);
				tri.vertexStride = sizeof(Vertex);
				tri.maxVertex = bakeItem->VertexCount - 1;
				tri.indexType = VK_INDEX_TYPE_UINT32;
				tri.indexData.deviceAddress = AddressOf(bakeItem->Indices);
				VkAccelerationStructureBuildGeometryInfoKHR info{ VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR };
				info.type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
				info.flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR;
				info.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
				info.geometryCount = 1;
				info.pGeometries = &geometry;
				VkAccelerationStructureBuildSizesInfoKHR sizes{ VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR };
				vk.BuildSizes(dev, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &info, &baking.Count, &sizes);
				Impl::Blas made2;
				made2.Storage = MakeBuffer(sizes.accelerationStructureSize, VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
				VkAccelerationStructureCreateInfoKHR ci{ VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR };
				ci.buffer = made2.Storage.Handle;
				ci.size = sizes.accelerationStructureSize;
				ci.type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
				vk.CreateAS(dev, &ci, nullptr, &made2.AS);
				VkAccelerationStructureDeviceAddressInfoKHR ai{ VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR };
				ai.accelerationStructure = made2.AS;
				made2.Address = vk.ASAddress(dev, &ai);
				Buf scratch2 = MakeBuffer(sizes.buildScratchSize + 256, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
				info.dstAccelerationStructure = made2.AS;
				info.scratchData.deviceAddress = (scratch2.Address + 255) & ~255ull;
				VkAccelerationStructureBuildRangeInfoKHR range{ baking.Count, 0, 0, 0 };
				const VkAccelerationStructureBuildRangeInfoKHR* ranges = &range;
				vk.CmdBuild(cmd, 1, &info, &ranges);
				MemoryBarrier(cmd, as, VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR, as | rt | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR);

				// It takes the place of the plain one from the next frame on
				made2.LastUsed = bake->LastUsed;
				made2.FirstUsed = bake->FirstUsed;
				made2.Triangles = baking.Count;
				made2.Refined = bake->Refined;
				made2.OmmIndices = bake->OmmIndices;
				bake->OmmIndices = {};
				r.DropBlas(*bake);
				*bake = made2;
				bake->Omm = micromap;
				bake->OmmStorage = storage;
				bake->OmmState = 2;
				r.BlasBytes += made2.Storage.Size;
				r.Generation++;
				Drop(scratch);
				Drop(scratch2);
				Drop(baking.Data);
				Drop(baking.Params);
				Drop(baking.Triangles);
				m_Stats.Micromaps++;
				LNX_LOG_INFO("Path tracer: opacity micromap of {0} triangles ({1} different, level {2}, {3} KB)", baking.Count, baking.Unique, baking.Level, storage.Size / 1024);
			}
			if (caustics) {
				MemoryBarrier(cmd, VK_PIPELINE_STAGE_2_RAY_TRACING_SHADER_BIT_KHR, VK_ACCESS_2_SHADER_WRITE_BIT, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
				VkBufferCopy c{ 0, 0, std::max<VkDeviceSize>(ids.size() * 8, 8) };
				vkCmdCopyBuffer(cmd, slot.Seen.Handle, slot.SeenRead.Handle, 1, &c);
				slot.SeenIds = ids;
			}
		}
		auto barrier = [&] {
			MemoryBarrier(cmd, VK_PIPELINE_STAGE_2_RAY_TRACING_SHADER_BIT_KHR | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_WRITE_BIT,
				VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_RAY_TRACING_SHADER_BIT_KHR | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT);
		};

		if ((r.ActiveCount || ctx.HasShaderClock()) && !done) {
			MemoryBarrier(cmd, VK_PIPELINE_STAGE_2_RAY_TRACING_SHADER_BIT_KHR | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_WRITE_BIT, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
			VkBufferCopy c{ 0, 0, kCounters * 4 };
			vkCmdCopyBuffer(cmd, slot.Counters.Handle, slot.CountersRead.Handle, 1, &c);
			slot.CountersPending = true;
		}
		if (slot.Seconds || slot.Adapted > 0.0f) {
			MemoryBarrier(cmd, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_SHADER_WRITE_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT);
			VkBufferCopy c{ 0, 512, 240 };
			vkCmdCopyBuffer(cmd, r.PathQueue.Handle, slot.CountersRead.Handle, 1, &c);
		}
		// ---- Filter ----
		if (done) { stamp(3); stamp(4); }
		stamp(5);
		float blend = 0.0f;   // of the accumulated image
		if (accumulate) {
			if (lensTrace) blend = v.Accumulated >= 24 ? 1.0f : 0.0f;
			else if (!cfg.Denoise) blend = 1.0f;
			else { const float t = std::clamp((static_cast<float>(v.Accumulated) - 48.0f) / 208.0f, 0.0f, 1.0f); blend = t * t * (3.0f - 2.0f * t); }
		}
		vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, r.Layout, 0, 2, sets, 0, nullptr);
		struct Push { glm::ivec4 A; glm::vec4 B; } push{};
		auto dispatch = [&](VkPipeline pipeline) {
			vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline);
			vkCmdPushConstants(cmd, r.Layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(push), &push);
			vkCmdDispatch(cmd, (W + 7) / 8, (H + 7) / 8, 1);
			barrier();
		};
		// While the lens is being accumulated the filtered pinhole image stays on screen
		const bool frozen = lensTrace && accumulate;
		if (!done) {
			barrier();
			int filtered = -1;
			// (also under the converged image: the filter has its history ready when something moves)
			const bool denoise = cfg.Denoise && !debug && !frozen;
			if (denoise) {
				const int passes = cfg.FilterSpatial ? std::clamp(cfg.FilterPasses, 1, 6) : 0;
				const bool second = cfg.FilterVersion >= 2 && passes > 0 && !cfg.FilterWide && r.Detect2Pipe && r.DetectSumPipe && r.Temporal2Pipe && r.Direct2Pipe && r.Atrous2Pipe[0] && r.Atrous2Pipe[1] && r.Atrous2Pipe[2] && r.Atrous2Pipe[3];
				// (each version of the filter keeps its own images)
				if (v.SecondFilter != second) v.HistoryValid = false;
				v.SecondFilter = second;
				// With more paths per frame a shorter history has the same noise and follows changes better
				const int history = std::clamp(static_cast<int>(static_cast<float>(cfg.HistoryFrames) / std::sqrt(static_cast<float>(spp)) + 0.5f), std::min(cfg.HistoryFrames, 4), 100);
				push.A = glm::ivec4(parity, v.HistoryValid ? 1 : 0, std::max(history, 1), std::max(history, 1));
				if (cfg.AntiLag && cfg.FilterTemporal && v.HistoryValid) {
					vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, second ? r.Detect2Pipe : r.DetectPipe);
					vkCmdPushConstants(cmd, r.Layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(push), &push);
					vkCmdDispatch(cmd, (W / 2 + 7) / 8, (H / 2 + 7) / 8, 1);
					barrier();
					stamp(kFilterTimes);
					if (!second) {
						vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, r.DetectTilesPipe);
						vkCmdDispatch(cmd, (W / 16 + 8) / 8, (H / 16 + 8) / 8, 1);
						barrier();
					}
					else {
						vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, r.DetectSumPipe);
						vkCmdDispatch(cmd, (W / 2 + 7) / 8, (H / 2 + 7) / 8, 1);
						barrier();
					}
				}
				else stamp(kFilterTimes);
				stamp(kFilterTimes + 1);
				dispatch(second ? r.Temporal2Pipe : r.TemporalPipe);
				stamp(kFilterTimes + 2);
				if (direct) dispatch(second ? r.Direct2Pipe : r.DirectPipe);
				stamp(6);
				int src = 0;
				push.B = glm::vec4(cfg.FilterWide ? 2.0f : 1.0f, 0.0f, 0.0f, 0.0f);
				for (int i = 0; i < passes; i++) {
					push.A = glm::ivec4(parity, 1 << i, src, i == 0 ? 1 : 0);
					dispatch(second ? r.Atrous2Pipe[std::min(i, 3)] : r.AtrousPipe);
					src = 1 - src;
					stamp(kFilterTimes + 3 + static_cast<uint32_t>(i));
				}
				for (int i = passes; i < 6; i++) stamp(kFilterTimes + 3 + static_cast<uint32_t>(i));
				slot.Filtered = true;
				filtered = src;
			}
			else stamp(6);
			stamp(7);
			if (!frozen || blend >= 1.0f) {
				push.A = glm::ivec4(parity, filtered, v.TaaValid && cfg.Denoise ? 1 : 0, 0);
				push.B = glm::vec4(blend, debug ? 1.0f : 0.0f, 0.0f, 0.0f);
				dispatch(r.CompositePipe);
				stamp(kFilterTimes + 9);
				slot.Composed = true;
				vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, r.ResolvePipe);
				vkCmdPushConstants(cmd, r.Layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(push), &push);
				vkCmdDispatch(cmd, (in.Width + 7) / 8, (in.Height + 7) / 8, 1);
				barrier();
				v.TaaValid = !debug;
			}
			v.HistoryValid = denoise;
		}
		else { stamp(6); stamp(7); }
		stamp(8);
		// ---- Traversal probes ----
		slot.Probed = cfg.TraversalProbe && r.ProbePipe && !done;
		if (slot.Probed) {
			MemoryBarrier(cmd, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_MEMORY_READ_BIT);
			vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, r.ProbePipe);
			vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, r.Layout, 0, 2, sets, 0, nullptr);
			for (int i = 0; i < 3; i++) {
				stamp(9 + i);
				push.A = glm::ivec4(i, 0xFF, 0, 0);
				vkCmdPushConstants(cmd, r.Layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(push), &push);
				vkCmdDispatch(cmd, (W + 7) / 8, (H + 3) / 4, 1);
				barrier();
			}
			stamp(12);
		}
		else for (uint32_t i = 9; i < 13; i++) stamp(i);
		if (!m_Capture.empty() && in.View == 0) {
			const uint32_t OW = in.Width, OH = in.Height;
			Buf read = MakeBuffer(static_cast<VkDeviceSize>(OW) * OH * 8, VK_BUFFER_USAGE_TRANSFER_DST_BIT, kHost);
			v.Images[Out]->Transition(cmd, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
			VkBufferImageCopy region{};
			region.imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
			region.imageExtent = { OW, OH, 1 };
			vkCmdCopyImageToBuffer(cmd, v.Images[Out]->GetImage(), VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, read.Handle, 1, &region);
			ctx.DeferDelete([read, OW, OH, path = m_Capture]() mutable {
				// Written by a thread of its own: it is megabytes, and the frame goes on
				auto& captures = VulkanPathTracer::Get().m->Captures;
				captures.push_back(std::make_unique<Impl::CaptureJob>());
				Impl::CaptureJob* job = captures.back().get();
				job->Buffer = read;
				job->Writer = std::thread([job, OW, OH, path] {
					std::ofstream out(path, std::ios::binary);
					out.write("PTIM", 4);
					out.write(reinterpret_cast<const char*>(&OW), 4);
					out.write(reinterpret_cast<const char*>(&OH), 4);
					out.write(static_cast<const char*>(job->Buffer.Memory.Mapped), static_cast<std::streamsize>(OW) * OH * 8);
					out.close();
					job->Done = true;
				});
			});
			m_Capture.clear();
		}
		v.LensResolved = lensTrace && (blend >= 1.0f || !cfg.Denoise);
		v.Images[Out]->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		v.Images[Aux]->Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		v.PrevViewProj = viewProj;
		v.PrevRay[0] = f.Ray0; v.PrevRay[1] = f.RayDX; v.PrevRay[2] = f.RayDY;
		v.PrevCamPos = in.CameraPosition;
		r.Purge();

		if (in.View == 0) {
			m_Stats.PathBytes = r.PathRecs.Size + r.PathQueue.Size + r.PathVisible.Size;
			m_Stats.Samples = v.Accumulated;
			m_Stats.Instances = instanceCount;
			m_Stats.Triangles = triangles;
			m_Stats.Emissive = emissiveCount;
			m_Stats.Materials = static_cast<uint32_t>(r.Groups.size());
			m_Stats.Compiling = r.Pending + (r.ActiveCount != r.WantCount || r.ActiveReorder != r.WantReorder ? 1 : 0);
			m_Stats.Blas = static_cast<uint32_t>(r.Meshes.size() + r.Skins.size());
			m_Stats.BlasBytes = r.BlasBytes;
			m_Stats.Reordering = r.LastArm > 0;
			m_Stats.Switches = r.Gov[0].Switches;
		}
		return true;
	}

}
