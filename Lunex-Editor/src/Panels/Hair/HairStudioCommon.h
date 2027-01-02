#pragma once

/**
 * @file HairStudioCommon.h
 * @brief What the files of the Hair Studio share: one growth on a worker
 */

#include "HairStudioPanel.h"
#include "Core/JobSystem/JobSystem.h"

#include <atomic>

namespace Lunex {

	struct HairStudioPanel::Growth {
		State Of;
		std::shared_ptr<const Nature::HairSkin> Skin;
		Nature::Recipe Recipe;
		Nature::HairGrowth Result;
		bool Whole = true;
		float Time = 0.0f;
		std::atomic<bool> Done{ false }, Stop{ false };

		static std::shared_ptr<Growth> Start(std::shared_ptr<Growth> job) {
			Nature::OpenAll(job->Recipe);
			// (it holds itself alive until it ends)
			if (JobSystem::IsInitialized()) JobSystem::Get().Schedule([job] { job->Run(); }, nullptr, nullptr, JobPriority::Normal);
			else job->Run();
			return job;
		}
		void Run();
	};

	namespace HairStudio {
		std::shared_ptr<const Nature::HairSkin> MakeBall();   // a head of 10 cm of radius, its center at the origin
		std::vector<Ref<Mesh>> MeshesOf(const Nature::HairSkin& skin);
	}

}
