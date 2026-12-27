/**
 * @file JobSystemPanel.cpp
 * @brief Job System Monitor Panel - Real-time performance monitoring
 * 
 * Features:
 * - Overview (total jobs, throughput, latency)
 * - Worker thread status visualization
 * - Queue status with progress bars
 * - Performance history graphs
 * - Test controls for stress testing
 */

#include "JobSystemPanel.h"
#include "Editor/Layout/EditorLayouts.h"
#include "UI/Components/PropertyCard.h"
#include "UI/Components/Readouts.h"
#include "Log/Log.h"

// Lunex UI Framework
#include "../UI/UICore.h"
#include "../UI/UIComponents.h"
#include "../UI/UILayout.h"

#include <imgui.h>
#include <chrono>
#include <thread>

namespace Lunex {

	// ============================================================================
	// CONSTRUCTOR
	// ============================================================================

	JobSystemPanel::JobSystemPanel() {
		m_ThroughputHistory.reserve(m_HistorySize);
		m_LatencyHistory.reserve(m_HistorySize);
	}

	// ============================================================================
	// MAIN RENDER
	// ============================================================================

	void JobSystemPanel::OnImGuiRender() {
		if (!m_IsOpen) return;

		using namespace UI;

		EditorLayouts::Place("Job System Monitor");
		if (BeginPanel("Job System Monitor", &m_IsOpen)) {
			// Get current metrics
			JobMetricsSnapshot metrics = JobSystem::Get().GetMetrics();

			// Draw sections
			DrawOverview(metrics);
			DrawTestControls();
		}
		EndPanel();
	}

	// ============================================================================
	// OVERVIEW SECTION
	// ============================================================================

	void JobSystemPanel::DrawOverview(const JobMetricsSnapshot& metrics) {
		using namespace UI;
		const auto keep = [this](std::vector<float>& values, float now) {
			if (values.size() >= m_HistorySize) values.erase(values.begin());
			values.push_back(now);
		};
		keep(m_ThroughputHistory, metrics.Throughput);
		keep(m_LatencyHistory, metrics.AvgJobLatencyMs);

		const uint32_t threads = metrics.ActiveWorkers + metrics.IdleWorkers;
		const uint64_t done = metrics.TotalJobsCompleted, waiting = metrics.TotalJobsScheduled - std::min<uint64_t>(done, metrics.TotalJobsScheduled);
		const auto text = [](const char* format, float value) { char t[32]; snprintf(t, sizeof(t), format, value); return std::string(t); };
		Tiles({
			{ "Working", std::to_string(metrics.ActiveWorkers) + " of " + std::to_string(threads), metrics.ActiveWorkers ? Colors::Success() : Colors::TextPrimary(), "Threads with a job now" },
			{ "Jobs", text("%.0f /s", metrics.Throughput) },
			{ "Each Takes", text("%.2f ms", metrics.AvgJobLatencyMs), Colors::TextPrimary(), "From the moment it is asked for until it is done" },
			{ "Not Done", std::to_string(waiting), Colors::TextPrimary(), "Asked for and still waiting or running" },
			{ "Done", std::to_string(done) },
			{ "Stolen", done ? text("%.0f %%", 100.0f * static_cast<float>(metrics.TotalJobsStolen) / static_cast<float>(done)) : "-", Colors::TextPrimary(),
				"Jobs a thread with nothing to do took from the queue of another" },
		});
		Plot("##Throughput", { { "Jobs", m_ThroughputHistory, Colors::Info() } }, m_HistorySize, "%.0f /s", 10.0f, 70.0f);
		Plot("##Latency", { { "Time of a job", m_LatencyHistory, Colors::Warning() } }, m_HistorySize, "%.2f ms", 1.0f, 70.0f);

		if (BeginPropertyCard("Queues", { .Symbol = Icon::List })) {
			ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(4.0f, 2.0f));
			const auto queue = [](const std::string& name, uint32_t size, float most) {
				BarRow(("##" + name).c_str(), name, "", std::to_string(size), static_cast<float>(size) / most, Colors::Info());
			};
			queue("For Any Thread", metrics.GlobalQueueSize, 100.0f);
			queue("For the Main Thread", metrics.CommandBufferSize, 50.0f);
			for (size_t i = 0; i < std::min<size_t>(threads, metrics.WorkerQueueSizes.size()); ++i) queue("Thread " + std::to_string(i + 1), metrics.WorkerQueueSizes[i], 32.0f);
			ImGui::PopStyleVar();
			EndPropertyCard();
		}
	}

	// ============================================================================
	// TEST CONTROLS SECTION
	// ============================================================================

	void JobSystemPanel::DrawTestControls() {
		using namespace UI;

		if (BeginPropertyCard("Stress Test", { .Symbol = Icon::Burst, .DefaultOpen = false })) {
			PropertyInt("Jobs", m_TestJobCount, 10, 10, 10000);
			PropertyInt("Each One Sleeps (ms)", m_TestJobDuration, 1, 0, 100);

			if (Button("Run Test Jobs", ButtonVariant::Primary, ButtonSize::Medium, Size(-1, 0))) {
				LNX_LOG_INFO("Running {0} test jobs...", m_TestJobCount);

				auto counter = JobSystem::Get().CreateCounter(m_TestJobCount);

				for (int i = 0; i < m_TestJobCount; ++i) {
					JobSystem::Get().Schedule(
						[duration = m_TestJobDuration, counter]() {
							// Simulate work
							if (duration > 0) {
								std::this_thread::sleep_for(std::chrono::milliseconds(duration));
							}

							// Dummy computation
							volatile int result = 0;
							for (int j = 0; j < 1000; ++j) {
								result += j * j;
							}

							counter->Decrement();
						},
						nullptr,
						nullptr,
						JobPriority::Normal
					);
				}

				LNX_LOG_INFO("Test jobs scheduled. Check metrics for results.");
			}

			if (Button("Reset Metrics", ButtonVariant::Warning, ButtonSize::Medium, Size(-1, 0))) {
				JobSystem::Get().ResetMetrics();
				m_ThroughputHistory.clear();
				m_LatencyHistory.clear();
				LNX_LOG_INFO("Metrics reset");
			}

			EndPropertyCard();
		}
	}

} // namespace Lunex
