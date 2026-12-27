#pragma once

/**
 * @file MaterialPipelineCompiler.h
 * @brief One hit group (and a callable for its emission) per node graph, compiled away from the
 * main thread and linked with the base library, so that editing a material never stalls the editor.
 *
 * The worker builds a library per material (several at once) and links all of them (two arms: without and with
 * invocation reordering); the main thread adopts the linked pipeline when it is ready (new shader
 * binding tables) and keeps the replaced ones alive for a while: the driver goes on optimizing a
 * pipeline for seconds after it was created, and crashes in its compiler thread when it is
 * destroyed meanwhile.
 */

#include "Renderer/Vulkan/PathTracer/Pipelines/RayTracingLibraries.h"
#include "Renderer/Vulkan/PathTracer/Pipelines/ShaderBindingTable.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>
#include <future>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace Lunex {
	namespace MaterialGraph { struct CompiledGraph; }
}

namespace Lunex::PathTrace {

	class MaterialPipelineCompiler {
	public:
		// Starts the worker: ray generation and classic materials first, then whatever the scene uses
		void Start(VkPipelineLayout layout);
		void Stop();
		bool IsRunning() const { return m_Worker.joinable(); }

		// ---- Main thread ----
		uint64_t MaterialKey(const MaterialGraph::CompiledGraph& g, bool decal = false) const;   // `decal`: only its callable, that answers for decals
		static bool IsDecal(uint64_t key) { return (key & 16) != 0; }
		// Queued once per key
		void Request(const MaterialGraph::CompiledGraph& g, uint64_t key, bool decal = false);
		// Hit group of a material key, -1 while it is not linked
		int GroupOf(uint64_t key) const;
		// Its shader does not compile: it will never have a group
		bool HasGivenUp(uint64_t key) const;
		uint32_t GetGroupCount() const { return static_cast<uint32_t>(m_Groups.size()); }
		// Takes the pipeline the worker linked: new shader binding tables. False when there was none (or it failed)
		bool Adopt();
		const PipelineVariant& GetVariant(int arm) const { return m_Variants[arm]; }
		bool CanDraw() const { return m_Variants[0].Pipeline != VK_NULL_HANDLE; }

		// What the next link is for (relinked by the worker when it changes)
		void Want(int reorder, bool countRays) { m_WantReorder = reorder; m_WantCount = countRays; }
		bool IsCounting() const { return m_ActiveCount; }
		// Materials waiting + a relink of other options
		uint32_t GetPending() const { return m_Pending + (m_ActiveCount != m_WantCount || m_ActiveReorder != m_WantReorder ? 1 : 0); }
		// The base library (or the first link) failed: nothing can be traced
		bool HasFailed() const { return m_BaseFailed; }

	private:
		// Arms: 0 without reordering, 1 with it
		struct Linked { VkPipeline Pipelines[2] = {}; std::vector<uint64_t> Keys; int Mode = 0; bool Count = false; };

		void WorkerLoop();
		// One library per job, null where it failed (worker thread, with others it starts)
		std::vector<VkPipeline> BuildLibraries(const std::vector<MaterialJob>& jobs);
		// Links every library built so far (worker thread)
		void Link();
		void LinkMode(int mode, bool count);   // one linked pipeline: the arms of that reordering mode
		VkPipeline BaseLibrary(int reorder, bool count);
		void Retire(VkPipeline pipeline);   // with the mutex held

		VkPipelineLayout m_Layout = VK_NULL_HANDLE;
		std::thread m_Worker;
		mutable std::mutex m_Mutex;
		std::condition_variable m_Signal;
		std::deque<MaterialJob> m_Jobs;
		std::unordered_set<uint64_t> m_Broken;                     // with the mutex
		std::atomic<bool> m_Stop{ false };
		std::atomic<uint32_t> m_Pending{ 0 };
		std::atomic<bool> m_BaseFailed{ false };
		std::unique_ptr<Linked> m_Ready;
		const std::chrono::steady_clock::time_point m_Created = std::chrono::steady_clock::now();
		bool m_FirstAdopted = false, m_FirstReorder = false;   // the first pipeline is logged with the time it took (shader cache check)
		std::deque<std::pair<VkPipeline, std::chrono::steady_clock::time_point>> m_Retired;   // linked by the worker, not in use any more
		std::unordered_set<uint64_t> m_Requested;                  // main thread
		// Worker only
		std::unordered_map<int, VkPipeline> m_BaseLibraries;      // kind of reordering + 8 counting rays
		std::future<VkPipeline> m_LateBase;                        // the one with reordering, while it is being built
		int m_LateKind = 0;
		bool m_NoReorder = false;                                  // it could not be built
		std::vector<std::pair<uint64_t, VkPipeline>> m_Libraries;  // [0] = classic materials

		PipelineVariant m_Variants[2];
		std::unordered_map<uint64_t, int> m_Groups;               // material key -> group
		std::atomic<int> m_WantReorder{ 1 };                      // kind of reordering of the second arm, 0 = only the first
		std::atomic<bool> m_WantCount{ false };
		bool m_ActiveCount = false;
		int m_ActiveReorder = 0;
	};

}
