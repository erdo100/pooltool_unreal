// Owner: C2 (trajectory player). B1 wrote this stub; the public API below is frozen for
// wave C (C9, C13, C14 call it). C2 may add members and fills in PtPlaybackSubsystem.cpp.
//
// Plays shots back on ball actors: positions linear, rotations slerp, hiding pocketed
// and off-table balls after their last sample (CONTRACT.md 4.3 through FPtTrajectory),
// world rotation = PtUnits::WorldRotation(relative, rotation at shot start). Time runs
// from 0 to the trajectory's end time (which a pocket drop may put after duration).

#pragma once

#include "CoreMinimal.h"
#include "Core/PtLink.h"
#include "Subsystems/WorldSubsystem.h"

#include "PtPlaybackSubsystem.generated.h"

/** One trajectory and the actors its balls move, by ball id. */
struct FPtPlaybackItem
{
	TSharedPtr<const FPtTrajectory> Trajectory;
	TMap<FString, TWeakObjectPtr<AActor>> BallActors;
};

DECLARE_MULTICAST_DELEGATE(FPtOnPlaybackFinished);

UCLASS()
class POOLTOOLUE_API UPtPlaybackSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	/** Play one shot on the table subsystem's balls (group 0, matched by id), from t = 0. */
	void Play(const FPtShotData& Shot);

	/** Play several trajectories at once (viewer's parallel mode), each on its own actors, from t = 0. */
	void PlayMany(const TArray<FPtPlaybackItem>& Items);

	/** Forget the shot; the balls stay where they are. */
	void Stop();

	void SetPaused(bool bPaused);
	bool IsPaused() const;

	/** A shot is loaded, not paused, and time is before its end. */
	bool IsPlaying() const;

	/** Whether a shot is loaded (playing, paused or finished). */
	bool HasShot() const;

	/** Playback speed; 1 is real time. Must be > 0 (go back with Seek). */
	void SetSpeed(double Factor);
	double GetSpeed() const;

	/** Jump to Time (clamped to [0, end]) and apply the poses at once. */
	void Seek(double Time);

	/** Seek(0). */
	void Rewind();

	/** The current playback time, seconds from the strike. */
	double GetTime() const;

	/** The end of playback: the largest sample time of all loaded trajectories. */
	double GetEndTime() const;

	/** False: time moves only by Seek (frame export steps it itself). Default true. */
	void SetAutoAdvance(bool bAdvance);

	/** Time reached the end (once per Play, also when reached by Seek). */
	FPtOnPlaybackFinished OnFinished;

	// UTickableWorldSubsystem
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

private:
	TArray<FPtPlaybackItem> Items;
	double Time = 0.0;
	double Speed = 1.0;
	bool bPaused = false;
	bool bAutoAdvance = true;
};
