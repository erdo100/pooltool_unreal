// Owner: C8 (input and stroke). pooltool's StrokeRecording (pooltool/objects/cue/render.py):
// the cue positions a player traced in stroke mode, with their times, and the speed at the
// strike.

#pragma once

#include "CoreMinimal.h"

struct POOLTOOLUE_API FPtStrokeRecording
{
	/** Cue offset from the ball along its axis in metres, positive drawn back; the last one is the strike. */
	TArray<double> Positions;
	/** Seconds since the stroke began. */
	TArray<double> Times;

	void Reset()
	{
		Positions.Reset();
		Times.Reset();
	}

	void Add(double Position, double Time)
	{
		Positions.Add(Position);
		Times.Add(Time);
	}

	int32 Num() const { return Positions.Num(); }

	/** Times of the start of the backswing, its apex and the strike; false for an empty recording. */
	bool KeyTimes(double& OutBackstroke, double& OutApex, double& OutStrike) const;

	/** A full stroke, not an incidental touch: 10 frames or more, a backswing, 0.3 s or more from its start to the strike. */
	bool IsShot() const;

	/**
	 * The cue's mean speed over the 0.1 s before the strike (m/s). False when the apex lies
	 * inside that window or the recording is shorter (pooltool's StrokeError).
	 */
	bool V0(double& OutV0) const;
};
