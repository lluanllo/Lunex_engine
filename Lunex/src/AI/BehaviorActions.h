#pragma once

/**
 * @file BehaviorActions.h
 * @brief What the nodes of a behavior tree do (BehaviorNodes.cpp says which nodes there are)
 */

#include "AI/BehaviorRun.h"

namespace Lunex::AI::Actions {

	float Random(float a, float b);

	// ---- Composites ----
	Status InOrder(Step& s, bool untilSuccess);
	Status AtOnce(Step& s);
	Status AnyOf(Step& s);

	// ---- Blackboard ----
	bool Compare(Step& s);
	Status SetKey(Step& s);
	Status FindEntity(Step& s);

	// ---- Senses ----
	bool IsNear(Step& s);
	bool CanSee(Step& s);
	void LookForTarget(Step& s);
	void UsePerception(Step& s);
	bool CanReach(Step& s);

	// ---- Movement ----
	Status MoveTo(Step& s);
	void StopMove(Step& s);
	void AnimateMove(Step& s, bool moving);
	Status RandomPoint(Step& s);
	Status NextPatrolPoint(Step& s);
	Status FollowRoute(Step& s);

	// ---- Animation, events, scripts ----
	// Clip or montage of an entity (also for the stops of a Route). `duration` only without a graph
	bool PlayClip(Entity entity, const std::string& clip, const std::string& slot, float rate, float& duration);
	Status PlayAnimation(Step& s);
	Status SendEvent(Step& s);
	void AskScript(Step& s);
	Status WaitScript(Step& s);
	void EndScript(Step& s, bool aborted);

}
