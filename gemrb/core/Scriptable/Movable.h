// SPDX-FileCopyrightText: 2024 Contributors to the GemRB project <https://gemrb.org>
//
// SPDX-License-Identifier: GPL-2.0-or-later

#ifndef MOVABLE_H
#define MOVABLE_H

#include "CharAnimations.h"
#include "PathFinder.h"
#include "PathFinderRequest.h"
#include "Region.h"
#include "Selectable.h"

namespace GemRB {

struct FindPathRequest;

/**
 * Movement stage of a Movable, and the gate DoStep() uses to decide what to do with `path`.
 *
 * Transitions:
 *   NoMovement --ScheduleFindPath()--> FindPathScheduled --OnPathCalculated()--> Moving
 *                                                        \--(empty result)-----> PathSearchFailed
 *   PathSearchFailed --WalkTo() for the same destination-----------------------> NoMovement
 *   NoMovement --MoveLine()/RandomWalk()---------------------------------------> Moving
 *   any        --ClearPath()---------------------------------------------------> NoMovement
 *
 * Invariant: Moving implies a non-empty `path`, and emptying `path` goes through ClearPath(),
 * which sets NoMovement. Code may therefore rely on the state alone - AddWayPoint() indexes the
 * last path node after checking only for Moving.
 *
 * The converse does not hold: FindPathScheduled says nothing about `path`. ScheduleFindPath()
 * does not clear it, so a re-path keeps the previous path available, and DoStep() deliberately
 * keeps walking it until the new one arrives - the request takes a tick or two to come back,
 * and pausing for that window would show up as a visible actor stall. So the state means "a
 * request is in flight", not "not moving". Callers that need "is this actor going anywhere"
 * should ask HasMovementInProgress(), as InMove() does; the two idle states differ only in what
 * WalkTo() does next, and no caller outside Movable cares about that distinction.
 *
 * PathSearchFailed is what makes an unreachable destination terminate. The synchronous pathfinder
 * answered inside WalkTo(), so the `if (!InMove()) give up` check the move actions run right after
 * it saw the failure; now the answer arrives a few frames later, when that check is long past. The
 * failure therefore has to survive in the state until the action next calls WalkTo(), which is
 * where it is reported - see WalkTo(). Collapsing straight to NoMovement instead makes the actions
 * refile the same hopeless request forever.
 *
 * DoStep() returns immediately while the state is idle, without inspecting `path`. Anything
 * that populates `path` directly instead of going through the pathfinder must therefore set
 * Moving itself, or the actor will hold a path it never walks.
 */
enum class MovementState {
	NoMovement, ///< idle; `path` is empty
	FindPathScheduled, ///< a request is in flight; DoStep() keeps walking any previous `path` meanwhile
	PathSearchFailed, ///< idle; the last WalkTo search found nothing and that is not reported yet
	Moving, ///< walking `path`
};

class GEM_EXPORT Movable : public Selectable {
private: // these seem to be sensitive, so get protection
	unsigned char StanceID = IE_ANI_AWAKE;
	orient_t Orientation = S;
	orient_t NewOrientation = S;
	std::array<ieWord, 3> AttackMovements = { 100, 0, 0 };

	FindPathRequestId pathRequestId = FindPathRequestId::NullId();
	MovementState movementState = MovementState::NoMovement;
	Path path; // whole path
	// Destination of the search that put us in PathSearchFailed state;
	// only a WalkTo() for the same spot reports the failure, any other one
	// gets a fresh search.
	Point lastFailedDestination;
	unsigned int prevTicks = 0;
	int bumpBackTries = 0;
	// how often the current order was re-pathed because a step would have ended in a wall
	int wallTries = 0;
	// for how many ticks another actor has kept us from taking the next step
	unsigned int blockedTicks = 0;
	bool pathAbandoned = false;

protected:
	ieDword timeStartStep = 0;
	// The direction of the last step in hundredths of its length, north-south ones are
	// foreshortened. The copies of blurred actors trail behind it.
	Point lastStep;
	// the # of previous tries to pick up a new walkpath
	int pathTries = 0;
	int randomBackoff = 0;
	Point oldPos = Pos;
	// Pos is whole pixels, but one frame of movement is not: on a shallow leg the step is a
	// fraction of a pixel on the minor axis. Rounding that away every frame is what used to bend
	// the walk off its leg, so what a frame cannot spend is kept here and spent by a later one.
	// Reset whenever the actor stops following the current leg.
	float_t stepFractionX = 0;
	float_t stepFractionY = 0;
	bool bumped = false;
	// the range Actor::NewPath re-paths with, never below the circle size
	int pathfindingDistance = circleSize;
	// The range the caller asked for when it ordered the walk being followed now (the request's
	// minDistance).
	unsigned int requestedGoalDistance = 0;
	int randomWalkCounter = 0;

public:
	inline MovementState GetMovementState() const
	{
		return movementState;
	}

	/** Has the actor began to go somewhere - is it awaiting on a path to walk or already walking? */
	inline bool HasMovementInProgress() const
	{
		return movementState == MovementState::Moving || movementState == MovementState::FindPathScheduled;
	}

	void SetMovementState(const MovementState InNewMovementState);

	virtual FindPathRequestPriority GetFindPathRequestPriority() const;

	inline int GetRandomBackoff() const
	{
		return randomBackoff;
	}
	void Backoff();
	inline void DecreaseBackoff()
	{
		randomBackoff--;
	}
	using Selectable::Selectable;
	Movable(const Movable&) = delete;
	Movable& operator=(const Movable&) = delete;
	~Movable() override;

	Point Destination = Pos;
	ResRef AreaName;
	Point HomeLocation; // spawnpoint, return here after rest
	ieWord maxWalkDistance = 0; // maximum random walk distance from home

public:
	inline void ImpedeBumping()
	{
		oldPos = Pos;
		bumped = false;
	}
	// step aside for bumper, which is heading along (dirX, dirY)
	void BumpAway(const Movable& bumper, float_t dirX, float_t dirY);
	void BumpBack();
	inline bool IsBumped() const { return bumped; }
	PathNode GetNextStep(int x) const;
	inline const Path& GetPath() const { return path; };
	inline int GetPathTries() const { return pathTries; }
	inline void IncrementPathTries() { pathTries++; }
	inline void ResetPathTries() { pathTries = 0; }
	// inliners to protect data consistency
	inline bool IsInMovingStance() const
	{
		return (StanceID == IE_ANI_WALK || StanceID == IE_ANI_RUN);
	}

	orient_t GetNextFace() const;

	inline orient_t GetOrientation() const
	{
		return Orientation;
	}

	inline unsigned char GetStance() const
	{
		return StanceID;
	}

	void SetStance(unsigned int arg);
	void SetStanceDirect(unsigned int arg);
	void SetOrientation(orient_t value, bool slow);
	void SetOrientation(const Point& from, const Point& to, bool slow);
	void SetAttackMoveChances(const std::array<ieWord, 3>& amc);
	virtual void DoStep(unsigned int walkScale, ieDword time = 0);
	void AddWayPoint(const Point& Des);

	void ScheduleFindPath(const FindPathRequestType InRequestType, const Point& InSource, const Point& InDestination, const int InMinDistance,
			      Map* InOptionalMap = nullptr, const int InOptionalAdditionalFlags = 0);
	void OnPathCalculated(Path&& newPath, const FindPathRequest& PathRequest);

	void RunAwayFrom(const Point& Des, int PathLength, bool noBackAway);
	void RandomWalk(bool can_stop, bool run);
	int GetRandomWalkCounter() const { return randomWalkCounter; };
	void MoveLine(int steps, orient_t Orient);
	// InRequestType selects how OnPathCalculated() treats the result; the only alternative to
	// WalkTo is WalkToFromNewPath, which additionally counts a failed search against the
	// actor's path-retry budget.
	void WalkTo(const Point& Des, int MinDistance = 0, FindPathRequestType InRequestType = FindPathRequestType::WalkTo);
	void MoveTo(const Point& Des);
	void Stop(int flags = 0) override;
	void ClearPath(bool resetDestination = true);
	bool HandleAnkhegStance(bool emerge);

	/* returns the most likely position of this actor */
	Point GetMostLikelyPosition() const;
	virtual bool BlocksSearchMap() const = 0;

private:
	bool AdvancePastReachedStep();
	bool IsOutOfTheWayOf(const Movable& bumper, const Point& cell) const;
	bool FindBumpSpot(const Movable& bumper, float_t dirX, float_t dirY, NavmapPoint& spot) const;
	void TrimStaleLeadingSteps(Path& newPath, const Point& requestSource) const;
};

}

#endif
