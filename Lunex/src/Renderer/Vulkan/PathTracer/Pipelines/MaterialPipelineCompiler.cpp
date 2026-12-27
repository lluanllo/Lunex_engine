#include "stpch.h"
#include "MaterialPipelineCompiler.h"

#include "Renderer/Vulkan/PathTracer/Core/TraceShaders.h"
#include "Renderer/Vulkan/PathTracer/Core/TraceUtilities.h"
#include "Assets/Materials/MaterialGraphCompiler.h"
#include "Log/Log.h"

#include <algorithm>

#ifdef LNX_PLATFORM_WINDOWS
	#include <Windows.h>
#endif

namespace Lunex::PathTrace {

	namespace {
		// Translating a graph to SPIR-V takes seconds the first time it is seen (it is the slow part, not the driver): a
		// third of the processor, below the game's own threads
		uint32_t BuilderCount() { return std::clamp(std::thread::hardware_concurrency() / 3, 1u, 6u); }

		void LowerThisThread() {
#ifdef LNX_PLATFORM_WINDOWS
			SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
#endif
		}
	}

	void MaterialPipelineCompiler::Start(VkPipelineLayout layout) {
		m_Layout = layout;
		m_Pending = 1;
		m_Worker = std::thread([this] { WorkerLoop(); });
	}

	void MaterialPipelineCompiler::Stop() {
		if (!m_Worker.joinable()) return;
		{
			std::lock_guard<std::mutex> lock(m_Mutex);   // (the worker is not between its check and its wait)
			m_Stop = true;
		}
		m_Signal.notify_all();
		m_Worker.join();
		if (m_LateBase.valid()) m_LateBase.wait();
	}

	uint64_t MaterialPipelineCompiler::MaterialKey(const MaterialGraph::CompiledGraph& g, bool decal) const {
		return g.CodeHash * 32 + (decal ? 16 : 0) + (g.Forward ? 1 : 0) + (g.UsesAlpha ? 2 : 0) + (g.Transmissive ? 4 : 0) + 8;
	}

	void MaterialPipelineCompiler::Request(const MaterialGraph::CompiledGraph& g, uint64_t key, bool decal) {
		if (!m_Requested.insert(key).second) return;
		MaterialJob job;
		job.Key = key;
		std::string code = ReplaceAll(ReplaceAll(g.Code, "gl_FrontFacing", "gFront"), "gl_FragCoord", "gFragCoord");
		job.Source = TracerSource("material/graph_begin.glsl") + code + TracerSource("material/hit_main.glsl");
		job.AnyHit = !decal && g.UsesAlpha;
		job.ShadowHit = !decal && (g.UsesAlpha || g.Transmissive);
		job.Decal = job.OnlyCallable = decal;
		job.Blended = g.Forward;
		job.Derivatives = g.UsesDerivatives;
		m_Pending++;
		{
			std::lock_guard<std::mutex> lock(m_Mutex);
			m_Jobs.push_back(std::move(job));
		}
		m_Signal.notify_one();
	}

	int MaterialPipelineCompiler::GroupOf(uint64_t key) const {
		auto it = m_Groups.find(key);
		return it == m_Groups.end() ? -1 : it->second;
	}

	bool MaterialPipelineCompiler::HasGivenUp(uint64_t key) const {
		std::lock_guard<std::mutex> lock(m_Mutex);
		return m_Broken.contains(key);
	}

	std::vector<VkPipeline> MaterialPipelineCompiler::BuildLibraries(const std::vector<MaterialJob>& jobs) {
		std::vector<VkPipeline> built(jobs.size(), VK_NULL_HANDLE);
		std::atomic<size_t> next{ 0 };
		auto lane = [&] {
			LowerThisThread();
			for (size_t i = next++; i < jobs.size() && !m_Stop; i = next++) {
				built[i] = BuildMaterialLibrary(jobs[i], m_Layout);
				m_Pending--;
			}
		};
		std::vector<std::thread> lanes;
		for (size_t i = 1; i < std::min<size_t>(BuilderCount(), jobs.size()); i++) lanes.emplace_back(lane);
		lane();
		for (std::thread& other : lanes) other.join();
		return built;
	}

	VkPipeline MaterialPipelineCompiler::BaseLibrary(int kind, bool count) {
		VkPipeline& base = m_BaseLibraries[kind + (count ? 8 : 0)];
		if (!base) base = BuildBaseLibrary(kind, count, m_Layout);
		return base;
	}

	void MaterialPipelineCompiler::Link() {
		const int mode = m_NoReorder ? 0 : m_WantReorder.load();
		const bool count = m_WantCount;
		// The base library with invocation reordering takes the driver many seconds (16 to 43 s on an RTX 4070, and its
		// own cache does not keep it): on a thread of its own. The path tracer draws without reordering until it is
		// built, and the materials of the scene do not wait for it
		const auto built = [&] { size_t n = 0; for (const auto& [kind, b] : m_BaseLibraries) n += b != VK_NULL_HANDLE; return n; };
		const size_t before = built();
		const int kind = mode + (count ? 8 : 0);
		if (mode > 0 && !m_BaseLibraries[kind]) {
			if (!m_LateBase.valid()) {
				m_LateKind = kind;
				m_LateBase = std::async(std::launch::async, [mode, count, layout = m_Layout] { LowerThisThread(); return BuildBaseLibrary(mode, count, layout); });
			}
			LinkMode(0, count);
		}
		else LinkMode(mode, count);
		if (built() != before) SavePipelineCache();   // a new base library: the slow part of the next start
	}

	void MaterialPipelineCompiler::LinkMode(int mode, bool count) {
		auto linked = std::make_unique<Linked>();
		linked->Mode = mode;
		linked->Count = count;
		for (const auto& [key, lib] : m_Libraries) linked->Keys.push_back(key);
		for (int arm = 0; arm < (mode > 0 ? 2 : 1); arm++) {
			VkPipeline base = BaseLibrary(arm == 0 ? 0 : mode, count);
			if (!base || m_Libraries.empty()) { m_BaseFailed = true; return; }
			std::vector<VkPipeline> libs = { base };
			for (const auto& [key, lib] : m_Libraries) libs.push_back(lib);
			linked->Pipelines[arm] = LinkLibraries(libs, m_Layout);
			if (!linked->Pipelines[arm]) {
				LNX_LOG_ERROR("Path tracer: pipeline link failed");
				if (m_Libraries.size() == 1) m_BaseFailed = true;
				return;
			}
		}
		std::lock_guard<std::mutex> lock(m_Mutex);
		if (m_Ready) for (VkPipeline old : m_Ready->Pipelines) Retire(old);   // never used
		m_Ready = std::move(linked);
	}

	void MaterialPipelineCompiler::WorkerLoop() {
		{
			MaterialJob classic;
			classic.Source = TracerSource("material/classic.glsl");
			classic.AnyHit = classic.ShadowHit = classic.Decal = true;   // used by those with transparent textures
			if (VkPipeline lib = BuildMaterialLibrary(classic, m_Layout)) m_Libraries.emplace_back(0, lib);
			Link();
			m_Pending--;
		}
		int linkedReorder = m_WantReorder;
		bool linkedCount = m_WantCount;
		while (true) {
			std::deque<MaterialJob> queue;
			bool relink = false;
			{
				std::unique_lock<std::mutex> lock(m_Mutex);
				m_Signal.wait_for(lock, std::chrono::milliseconds(250), [&] { return m_Stop || !m_Jobs.empty(); });
				if (m_Stop) return;
				relink = linkedReorder != m_WantReorder || linkedCount != m_WantCount;
				queue.swap(m_Jobs);
				if (!queue.empty()) m_Pending++;   // the link of what is built now
			}
			if (!queue.empty()) {
				const auto start = std::chrono::steady_clock::now();
				const std::vector<MaterialJob> jobs(std::make_move_iterator(queue.begin()), std::make_move_iterator(queue.end()));
				const std::vector<VkPipeline> built = BuildLibraries(jobs);
				if (m_Stop) return;
				for (size_t i = 0; i < jobs.size(); i++) {
					if (built[i]) { m_Libraries.emplace_back(jobs[i].Key, built[i]); relink = true; continue; }
					std::lock_guard<std::mutex> lock(m_Mutex);
					m_Broken.insert(jobs[i].Key);
				}
				const float seconds = std::chrono::duration<float>(std::chrono::steady_clock::now() - start).count();
				if (seconds > 1.0f) LNX_LOG_INFO("Path tracer: {0} new materials compiled in {1:.1f} s", jobs.size(), seconds);
			}
			if (m_LateBase.valid() && m_LateBase.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
				const VkPipeline base = m_LateBase.get();
				if (!base) { m_NoReorder = true; LNX_LOG_WARN("Path tracer: no invocation reordering, its pipeline could not be built"); }
				else { m_BaseLibraries[m_LateKind] = base; SavePipelineCache(); }
				relink = true;
			}
			if (relink) { linkedReorder = m_WantReorder; linkedCount = m_WantCount; Link(); }
			if (!queue.empty()) m_Pending--;
		}
	}

	void MaterialPipelineCompiler::Retire(VkPipeline pipeline) {
		if (pipeline) m_Retired.emplace_back(pipeline, std::chrono::steady_clock::now());
	}

	bool MaterialPipelineCompiler::Adopt() {
		std::unique_ptr<Linked> ready;
		{
			std::lock_guard<std::mutex> lock(m_Mutex);
			ready = std::move(m_Ready);
			if (!m_Retired.empty() && std::chrono::steady_clock::now() - m_Retired.front().second > std::chrono::seconds(60)) {
				vkDestroyPipeline(VulkanContext::Get().GetDevice(), m_Retired.front().first, nullptr);
				m_Retired.pop_front();
			}
		}
		if (!ready) return false;
		const uint32_t materials = static_cast<uint32_t>(ready->Keys.size());
		for (int arm = 0; arm < 2; arm++) {
			PipelineVariant& a = m_Variants[arm];
			const VkPipeline pipeline = ready->Pipelines[arm];
			{
				std::lock_guard<std::mutex> lock(m_Mutex);
				Retire(a.Pipeline);
			}
			a.Pipeline = VK_NULL_HANDLE;
			if (!pipeline) continue;
			if (!a.MakeTable(pipeline, ready->Keys)) return false;
			a.Pipeline = pipeline;
		}
		m_ActiveReorder = ready->Mode;
		m_ActiveCount = ready->Count;
		m_Groups.clear();
		for (uint32_t i = 0; i < materials; i++) m_Groups[ready->Keys[i]] = static_cast<int>(i);
		const float seconds = std::chrono::duration<float>(std::chrono::steady_clock::now() - m_Created).count();
		if (!m_FirstAdopted) {
			m_FirstAdopted = true;
			LNX_LOG_INFO("Path tracer ready in {0:.1f} s ({1} materials)", seconds, materials);
		}
		if (ready->Mode > 0 && !m_FirstReorder) {
			m_FirstReorder = true;
			LNX_LOG_INFO("Path tracer: invocation reordering ready in {0:.1f} s", seconds);
		}
		return true;
	}

}
