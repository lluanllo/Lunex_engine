// Work in the background: long jobs that the main thread never runs, objects let go on the main thread, and a
// navigation mesh whose tiles are made on a worker (the same ones as made at once)
#include "../Suite.h"
#include "stpch.h"
#include "Core/JobSystem/JobSystem.h"
#include "Navigation/NavMesh.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <thread>

namespace Suite_Background {

	using namespace Lunex;
	using namespace Lunex::Navigation;

	int g_Pass = 0, g_Fail = 0;

	void Check(bool ok, const char* what) {
		if (ok) { g_Pass++; return; }
		g_Fail++;
		printf("FAIL %s\n", what);
	}

	// Jobs nobody waits for: behind every IO job, and one at a time
	void IdleJobs() {
		auto& jobs = JobSystem::Get();
		std::atomic<int> idle{ 0 }, together{ 0 }, most{ 0 }, before{ 0 };
		auto files = jobs.CreateCounter(8);
		for (int i = 0; i < 6; i++)
			jobs.ScheduleIdle([&] {
				most = std::max(most.load(), ++together);
				std::this_thread::sleep_for(std::chrono::milliseconds(10));
				together--;
				idle++;
			});
		for (int i = 0; i < 8; i++) jobs.ScheduleIO([] { std::this_thread::sleep_for(std::chrono::milliseconds(2)); }, files);
		jobs.Wait(files);
		before = idle.load();
		for (int i = 0; i < 400 && idle < 6; i++) std::this_thread::sleep_for(std::chrono::milliseconds(5));
		Check(before < 3, "files do not wait for idle jobs");
		Check(idle == 6, "idle jobs end up done");
		Check(most == 1, "idle jobs run one at a time");
	}

	void LongJobs() {
		auto& jobs = JobSystem::Get();
		const auto main = std::this_thread::get_id();
		std::atomic<bool> onMain{ false };
		std::atomic<int> done{ 0 };
		auto slow = jobs.CreateCounter(6);
		for (int i = 0; i < 6; i++)
			jobs.ScheduleIO([&] {
				if (std::this_thread::get_id() == main) onMain = true;
				std::this_thread::sleep_for(std::chrono::milliseconds(5));
				done++;
			}, slow);
		// Waiting for something else meanwhile, the main thread helps with what it finds
		std::atomic<int> small{ 0 };
		jobs.Wait(jobs.ParallelFor(0, 64, [&](uint32_t) { small++; }, 1));
		Check(small == 64, "the small jobs are done");
		jobs.Wait(slow);
		Check(done == 6 && jobs.Poll(slow), "waiting for long jobs waits for all of them");
		Check(!onMain, "none of them ran on the main thread");
	}

	void LetGo() {
		struct Owner { std::atomic<int>& Where; std::thread::id Main; ~Owner() { Where = std::this_thread::get_id() == Main ? 1 : 2; } };
		auto& jobs = JobSystem::Get();
		std::atomic<int> where{ 0 };
		auto pending = jobs.CreateCounter(1);
		{
			auto object = ReleasedOnMainThread(std::shared_ptr<Owner>(new Owner{ where, std::this_thread::get_id() }));
			jobs.ScheduleIO([object] { std::this_thread::sleep_for(std::chrono::milliseconds(10)); }, pending);
		}
		jobs.Wait(pending);
		for (int i = 0; i < 200 && where == 0; i++) {   // (the job itself goes just after its counter)
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
			jobs.FlushMainThreadCommands(0);
		}
		Check(where == 1, "what a job used last is destroyed on the main thread");
	}

	// The program ends while a job runs and others wait: what they hold may use the job system as it goes
	void Closing() {
		struct Text { std::atomic<int>& Gone; ~Text() { Gone++; } };
		std::atomic<int> gone{ 0 }, asked{ 0 };
		{
			auto& jobs = JobSystem::Get();
			for (int i = 0; i < 6; i++) {
				std::shared_ptr<Text> text(new Text{ gone }, [&asked](Text* t) {
					if (JobSystem::IsInitialized()) { asked++; JobSystem::Get().PushMainThreadCommand({}); }
					delete t;
				});
				jobs.ScheduleIO([text] { std::this_thread::sleep_for(std::chrono::milliseconds(20)); });
			}
		}
		std::this_thread::sleep_for(std::chrono::milliseconds(5));
		JobSystem::Shutdown();
		Check(gone == 6, "closing lets go of what every job had");
		Check(asked == 6, "and the job system is still there for it");
		Check(!JobSystem::IsInitialized(), "it is closed");
	}

	// A floor of 20 x 20 with its middle at 0
	NavInput Floor() {
		NavInput in;
		in.Vertices = { -10, 0, -10,  -10, 0, 10,  10, 0, 10,  10, 0, -10 };
		in.Triangles = { 0, 1, 2,  0, 2, 3 };
		in.AreaCosts.assign(64, 1.0f);
		in.Min = { -10, -1, -10 };
		in.Max = { 10, 3, 10 };
		in.Volumes = { { in.Min, in.Max } };
		return in;
	}

	// How far it has to walk to cross the middle; -1: there is no way
	float Way(const NavMesh& mesh) {
		std::vector<glm::vec3> corners;
		bool complete = false;
		return mesh.FindPath({ 0, 0, -8 }, { 0, 0, 8 }, corners, &complete) && complete ? mesh.PathLength(corners) : -1.0f;
	}

	void Tiles() {
		NavMesh mesh;
		BuildStats stats;
		Check(mesh.Build(Floor(), {}, &stats) && stats.Tiles > 1, "a floor makes several tiles");
		const float open = Way(mesh);
		Check(std::abs(open - 16.0f) < 0.2f, "straight across it");

		NavBox wall;
		wall.Half = { 7.0f, 1.0f, 0.5f };
		const glm::vec3 min(-8, -1, -2), max(8, 1, 2);
		mesh.RebuildTiles(min, max, { wall });
		Check(mesh.IsRebuilding() && Way(mesh) == open, "a hole does not change the mesh at once");
		mesh.FinishRebuild();
		const float around = Way(mesh);
		Check(!mesh.IsRebuilding() && around > open + 2.0f, "then the way goes around it");

		// Asked for again before the first ends: the last holes are the ones that stay
		mesh.RebuildTiles(min, max, { wall });
		mesh.RebuildTiles(min, max, {});
		mesh.RebuildTiles(min, max, { wall });
		mesh.RebuildTiles(min, max, {});
		mesh.FinishRebuild();
		Check(std::abs(Way(mesh) - open) < 1e-3f, "the last call wins");

		// Two doors at the ends of a map: only their tiles, and not what is between them
		const glm::vec3 near(-7.5f, -1, -7.5f), far(7.5f, 1, 7.5f), one(0.2f, 1, 0.2f);
		const size_t ends = mesh.RebuildTiles({ { near, near + one }, { far - one, far } }, {});
		mesh.FinishRebuild();
		const size_t all = mesh.RebuildTiles(near, far, {});
		mesh.FinishRebuild();
		Check(ends == 2 && all > ends && std::abs(Way(mesh) - open) < 1e-3f, "two far places make only their own tiles");

		// From a file, which does not bring the triangles: they are asked for on a worker, once
		Check(mesh.Save("background_test.lunav"), "saved");
		NavMesh loaded;
		Check(loaded.Load("background_test.lunav") && !loaded.HasInput(), "loaded");
		std::atomic<int> asked{ 0 };
		loaded.SetInput([&asked] { asked++; return Floor(); });
		loaded.RebuildTiles(min, max, { wall });
		loaded.RebuildTiles(min, max, { wall });
		loaded.FinishRebuild();
		Check(std::abs(Way(loaded) - around) < 1e-3f, "a loaded mesh gets the same hole");
		Check(asked == 1, "its triangles are asked for once");
		std::remove("background_test.lunav");

		// One that goes while its tiles are being made
		for (int i = 0; i < 20; i++) {
			NavMesh gone;
			gone.Build(Floor(), {}, nullptr);
			gone.RebuildTiles(min, max, { wall });
		}
		Check(true, "a mesh may go with tiles on the way");
	}

	int RunSuite() {
		JobSystemConfig config;
		config.NumWorkers = 4;
		config.NumIOWorkers = 2;
		JobSystem::Init(config);
		LongJobs();
		IdleJobs();
		LetGo();
		Tiles();
		Closing();
		// Without workers everything is done at once
		NavMesh alone;
		Check(alone.Build(Floor(), {}, nullptr) && Way(alone) > 0.0f, "also without the job system");
		printf("%d passed, %d failed\n", g_Pass, g_Fail);
		return g_Fail ? 1 : 0;
	}

}

static LunexTests::Registrar s_Register("Background", &Suite_Background::RunSuite);
