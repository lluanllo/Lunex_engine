#include "stpch.h"
#include "MaterialPipelineCompiler.h"

#include "Renderer/Vulkan/PathTracer/Core/TraceShaders.h"
#include "Renderer/Vulkan/PathTracer/Core/TraceUtilities.h"
#include "Assets/Materials/MaterialGraphCompiler.h"
#include "Log/Log.h"

namespace Lunex::PathTrace {

	void MaterialPipelineCompiler::Start(VkPipelineLayout layout) {
		m_Layout = layout;
		m_Pending = 1;
		m_Worker = std::thread([this] { WorkerLoop(); });
	}

	void MaterialPipelineCompiler::Stop() {
		if (!m_Worker.joinable()) return;
		{
			std::lock_guard<std::mutex> lock(m_Mutex);
			m_Stop = true;
		}
		m_Signal.notify_all();
		m_Worker.join();
	}

	uint64_t MaterialPipelineCompiler::MaterialKey(const MaterialGraph::CompiledGraph& g) const {
		return g.CodeHash * 32 + (g.Forward ? 1 : 0) + (g.UsesAlpha ? 2 : 0) + (g.Transmissive ? 4 : 0) + 8;
	}

	void MaterialPipelineCompiler::Request(const MaterialGraph::CompiledGraph& g, uint64_t key) {
		if (!m_Requested.insert(key).second) return;
		MaterialJob job;
		job.Key = key;
		std::string code = ReplaceAll(ReplaceAll(g.Code, "gl_FrontFacing", "gFront"), "gl_FragCoord", "gFragCoord");
		job.Source = TracerSource("material/graph_begin.glsl") + code + TracerSource("material/hit_main.glsl");
		job.AnyHit = g.UsesAlpha;
		job.ShadowHit = g.UsesAlpha || g.Transmissive;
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

	VkPipeline MaterialPipelineCompiler::BaseLibrary(int kind, bool count) {
		VkPipeline& base = m_BaseLibraries[kind + (count ? 8 : 0)];
		if (!base) base = BuildBaseLibrary(kind, count, m_Layout);
		return base;
	}

	void MaterialPipelineCompiler::Link() {
		const int mode = m_WantReorder;
		const bool count = m_WantCount;
		// The base library with invocation reordering takes the driver many seconds (16 s on an RTX 4070, and its
		// own cache does not keep it): the path tracer draws without reordering until it is built
		const auto built = [&] { size_t n = 0; for (const auto& [kind, b] : m_BaseLibraries) n += b != VK_NULL_HANDLE; return n; };
		const size_t before = built();
		if (mode > 0 && !m_BaseLibraries[mode + (count ? 8 : 0)]) {
			LinkMode(0, count);
			if (m_BaseFailed) return;
		}
		LinkMode(mode, count);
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
			classic.AnyHit = classic.ShadowHit = true;   // used by those with transparent textures
			if (VkPipeline lib = BuildMaterialLibrary(classic, m_Layout)) m_Libraries.emplace_back(0, lib);
			Link();
			m_Pending--;
		}
		int linkedReorder = m_WantReorder;
		bool linkedCount = m_WantCount;
		while (true) {
			MaterialJob job;
			bool relink = false, more = false;
			{
				std::unique_lock<std::mutex> lock(m_Mutex);
				m_Signal.wait_for(lock, std::chrono::milliseconds(250), [&] { return m_Stop || !m_Jobs.empty(); });
				if (m_Stop) return;
				if (m_Jobs.empty()) relink = linkedReorder != m_WantReorder || linkedCount != m_WantCount;
				else { job = std::move(m_Jobs.front()); m_Jobs.pop_front(); }
				more = !m_Jobs.empty();
			}
			if (job.Key) {
				if (VkPipeline lib = BuildMaterialLibrary(job, m_Layout)) m_Libraries.emplace_back(job.Key, lib);
				// Several in a row are linked together
				relink = !more || m_Libraries.size() % 8 == 0;
			}
			if (relink) { linkedReorder = m_WantReorder; linkedCount = m_WantCount; Link(); }
			if (job.Key) m_Pending--;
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
			if (!a.MakeTable(pipeline, materials)) return false;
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
