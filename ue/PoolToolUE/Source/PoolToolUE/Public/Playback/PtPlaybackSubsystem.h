// Owner: C2 (trajectory player). B1 wrote this stub; the public API below is frozen for
// wave C (C9, C13, C14 call it). C2 may add members and fills in PtPlaybackSubsystem.cpp.
//
// Plays shots back on ball actors: positions linear, rotations slerp, hiding pocketed
// and off-table balls after their last sample (CONTRACT.md 4.3 through FPtTrajectory),
// world rotation = PtUnits::WorldRotation(relative, rotation at shot start). Time runs
// from 0 to the trajectory's end time (which a pocket drop may put after duration).
//
// How C2 filled it in:
//   - Every pose comes from FPtTrajectory::Sample (PoolToolCore), so the player shows
//     exactly what CONTRACT.md 4.3 and the golden fixtures say for any time.
//   - The rotation at shot start is each actor's rotation when Play/PlayMany is called;
//     Seek and Rewind keep using it, so a shot can be scrubbed back and forth.
//   - GetTime() is clamped to [0, GetEndTime()], but the poses are sampled at the time
//     asked for: Seek(t) past the end, and ticking past the end, hold every ball's last
//     sample and hide the POCKETED / LEFT_TABLE balls, also those whose last sample is
//     the end time itself. Seek(GetEndTime()) exactly still shows them (CONTRACT 4.3:
//     "at exactly that time it is still shown"), which is what frame export needs.
//   - Hiding: APtBallActor::SetOnTable for C3's balls, SetActorHiddenInGame for any
//     other actor; only when the visibility changes (and on Play and Seek).
//   - OnFinished fires once per Play, from Tick or from Seek, never inside Play.
//     Rewind does not re-arm it; Play again to get it again.
//   - Actors that were destroyed meanwhile are skipped; balls without an actor are
//     logged once per Play.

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
/** Play was called with a valid shot (added by D3: the audio subsystem takes the shot's events from it). */
DECLARE_MULTICAST_DELEGATE_OneParam(FPtOnPlaybackStarted, const FPtShotData& /*Shot*/);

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

	/** Broadcast at the end of Play (not PlayMany), when the shot is loaded and time is 0 (D3). */
	FPtOnPlaybackStarted OnStarted;

	// Added by C2 (not frozen).

	/** A shot is loaded and time is at its end (whether OnFinished has fired or not). */
	bool IsFinished() const;

	/** Whether time moves by itself on Tick (SetAutoAdvance). */
	bool IsAutoAdvance() const;

	/** How many balls of the loaded trajectories have an actor to move. */
	int32 GetNumBoundBalls() const;

	/** The loaded trajectories with their actors, as given to PlayMany (or built by Play). */
	const TArray<FPtPlaybackItem>& GetItems() const { return Items; }

	// UTickableWorldSubsystem
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual void Deinitialize() override;

private:
	/** One ball of one loaded trajectory and the actor it moves. */
	struct FBallBinding
	{
		int32 ItemIndex = 0;
		int32 BallIndex = 0;
		TWeakObjectPtr<AActor> Actor;
		/** The actor's world rotation when the shot started (Play/PlayMany). */
		FQuat StartRotation = FQuat::Identity;
		/** Last visibility the player set: -1 not yet, 0 hidden, 1 shown. */
		int8 Visible = -1;
	};

	/** Move every bound actor to its pose at PoseTime. bJump: Play or Seek (teleport, visibility set unconditionally). */
	void ApplyPoses(bool bJump);

	/** Fire OnFinished unless it fired already for this Play. */
	void NotifyFinished();

	TArray<FPtPlaybackItem> Items;
	double Time = 0.0;
	double Speed = 1.0;
	bool bPaused = false;
	bool bAutoAdvance = true;

	TArray<FBallBinding> Bindings;
	/** Largest end time of the loaded trajectories (they are immutable, so it is cached). */
	double EndTime = 0.0;
	/** The time the poses are sampled at: Time, except past the end, where Time stays at EndTime. */
	double PoseTime = 0.0;
	bool bFinishedSent = false;
};
