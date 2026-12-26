#pragma once

/**
 * @file GeometryEvaluationJob.h
 * @brief One evaluation of a geometry node graph on a worker thread: the graph, then the vertices
 * and triangles of the result (BuildModelData). It only touches its own copy of the inputs, so the
 * scene keeps running meanwhile; the GPU buffers are made on the main thread once it is done.
 */

#include "GeometryEvaluationInputs.h"
#include "Geometry/Conversion/ModelConversion.h"

#include <atomic>
#include <memory>

namespace Lunex {

	class GeometryEvaluationJob {
	public:
		struct Message {
			uint64_t Node = 0;   // graph node (0 = the component itself)
			std::string Text;
		};
		struct Output {
			Geo::ModelConversion::ModelData Model;
			std::vector<Geo::ParticleEmitter> Emitters;
			std::vector<std::string> Dependencies;   // entities Object Info read
			std::vector<Message> Errors;
			bool UsesTime = false;
		};

		// Runs on the job system's workers; right away on this thread when `wait` or when there is
		// no job system (the result is then ready on return)
		static std::shared_ptr<GeometryEvaluationJob> Start(GeometryEvaluationInputs inputs, bool wait);

		bool IsDone() const { return m_Done.load(std::memory_order_acquire); }
		// Valid once IsDone
		const GeometryEvaluationInputs& Inputs() const { return m_Inputs; }
		Output& Result() { return m_Output; }

	private:
		explicit GeometryEvaluationJob(GeometryEvaluationInputs inputs) : m_Inputs(std::move(inputs)) {}
		void Run();

		GeometryEvaluationInputs m_Inputs;
		Output m_Output;
		std::atomic<bool> m_Done{ false };
	};

}
