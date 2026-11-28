// Core (shared, owner: the integrator). Written by A4 as a draft, moved here and compiled
// against Unreal 5.8 by B1; tested by the automation tests in Private/Core/Tests.
//
// A shot's trajectory frame (CONTRACT.md 4) for the trajectory player (C2): parse the
// binary WebSocket message that follows a shot header, then ask for every ball's
// location and rotation at any playback time, in Unreal's units and axes. Parsing,
// validation and interpolation are PoolToolCore's (tested there); this class only
// converts to FString, FVector and FQuat.

#pragma once

#include "CoreMinimal.h"
#include "PoolToolCore/Sampling.h"
#include "PoolToolCore/TrajectoryFrame.h"

/** One ball at one playback time, in Unreal's frame. */
struct FPtBallPose
{
	/** Ball centre in centimetres. */
	FVector Location = FVector::ZeroVector;

	/**
	 * Rotation relative to the ball's rotation when the shot started; the actor's
	 * rotation is PtUnits::WorldRotation(Rotation, RotationAtShotStart).
	 */
	FQuat Rotation = FQuat::Identity;

	/** False after the last sample of a pocketed ball or one that left the table. */
	bool bVisible = true;
};

class POOLTOOLUE_API FPtTrajectory
{
public:
	/**
	 * Parse and validate a trajectory frame. On failure OutError says why (in English,
	 * for the log) and Out is left empty.
	 */
	static bool Parse(TConstArrayView<uint8> Bytes, FPtTrajectory& Out, FString& OutError);

	int32 NumBalls() const;

	/** pooltool's ball id ("cue", "1", "white", ...) of the ball at BallIndex. */
	const FString& GetBallId(int32 BallIndex) const;

	/** Index of the ball with this id, or INDEX_NONE. */
	int32 FindBall(const FString& BallId) const;

	bool IsPocketed(int32 BallIndex) const;
	bool LeavesTable(int32 BallIndex) const;
	int32 NumSamples(int32 BallIndex) const;

	/** t_end: where playback ends, the largest sample time of any ball (seconds). */
	double GetEndTime() const;

	/** The frame's nominal sample spacing (seconds); playback does not depend on it. */
	double GetNominalDt() const;

	/** The ball at BallIndex at Time seconds after the strike (clamped at both ends). */
	FPtBallPose Sample(int32 BallIndex, double Time) const;

	/** Every ball at Time, in frame order; Out keeps its allocation between calls. */
	void SampleAll(double Time, TArray<FPtBallPose>& Out) const;

	/** The engine-independent data, for tests and tools. */
	const PoolToolCore::Trajectory& GetCore() const { return Core; }

private:
	PoolToolCore::Trajectory Core;
	TArray<FString> BallIds;
};
