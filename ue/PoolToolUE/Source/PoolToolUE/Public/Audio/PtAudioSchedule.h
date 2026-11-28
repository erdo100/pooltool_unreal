// Owner: D3 (sounds). The schedule of sounds of one shot, built from the shot's events and
// its trajectory, and the cursor that walks it in step with the player's time.
//
// Nothing here touches the audio engine: the schedule is plain data, so the tests (which
// run with -NoSound) check it exactly. UPtAudioSubsystem plays what it says.
//
// Events to sounds (CONTRACT.md 4, the event types):
//   stick_ball                          CueStrike at the ball
//   ball_ball                           BallBall between the two balls
//   ball_linear_cushion, ball_circular_cushion
//                                       Cushion at the ball
//   ball_pocket                         PocketDrop at the event and PocketBottom 0.15 s later
//                                       (the fall of CONTRACT.md 4.2 takes about 0.15 s)
//   ball_table                          ClothLand (a ball landing after a jump)
//   everything else (state changes, none, ball_off_table)
//                                       silent; ball_off_table is followed by bounces of the
//                                       off-table tail that carry no events
//
// The events carry no impact speed. The volume comes from the trajectory: the speed of the
// ball(s) just before the event (just after it for stick_ball), by finite differences of
// FPtTrajectory::Sample over a few milliseconds, in m/s.

#pragma once

#include "CoreMinimal.h"
#include "Core/PtLink.h"

enum class EPtSoundKind : uint8
{
	CueStrike,
	BallBall,
	Cushion,
	PocketDrop,
	PocketBottom,
	ClothLand,
	/** The looping sound of rolling; not part of a schedule, driven by RollLevel. */
	RollLoop,
};

namespace PtAudio
{
	POOLTOOLUE_API const TCHAR* ToString(EPtSoundKind Kind);

	/** "/Game/PoolTool/Audio/SW_<kind>" (made by Scripts/import_audio_sounds.py). */
	POOLTOOLUE_API FString GetAssetPath(EPtSoundKind Kind);

	/** Seconds between the pocket event and the ball hitting the pocket's bottom. */
	inline constexpr double PocketFallSeconds = 0.15;
}

/** One sound to play at a playback time. */
struct POOLTOOLUE_API FPtSoundCue
{
	/** Playback time (seconds from the strike) at which it sounds. */
	double Time = 0.0;
	EPtSoundKind Kind = EPtSoundKind::BallBall;
	/** World location in centimetres (where the ball or the two balls are). */
	FVector Location = FVector::ZeroVector;
	/** 0 to 1, from the impact speed; the master volume comes on top at playing time. */
	float Volume = 1.0f;
	/** Pitch multiplier around 1, varied a little from event to event. */
	float Pitch = 1.0f;
	/** The impact speed the volume was made from, m/s (for the log and the tests). */
	float Speed = 0.0f;
	/** Index into the shot's events. */
	int32 EventIndex = INDEX_NONE;
};

/** Where a walk through a schedule stands: the playback time up to which cues have sounded. */
struct FPtAudioCursor
{
	/** Just before 0, so that a cue at exactly 0 (the strike) sounds. */
	double Time = -1e-9;

	void Reset() { Time = -1e-9; }
};

/**
 * Wave E: what keeps a break from becoming a flood of clicks (a nine-ball break had 532 cues
 * within tenths of a second, most of them balls of the rack touching at a few mm/s). Applied
 * by Build in this order: impacts below a speed are dropped, cues of one kind a few ms apart
 * are merged into the loudest of them, and ball and cushion clicks are limited per window of
 * time (in time order; the strike, pocket and landing sounds are rare and always kept).
 */
struct POOLTOOLUE_API FPtAudioThinning
{
	/** Relative speed (m/s) below which two balls make no sound. */
	float MinBallBallSpeed = 0.1f;
	/** Ball speed (m/s) below which a cushion makes no sound. */
	float MinCushionSpeed = 0.1f;
	/** Cues of one kind closer than this (s) are one sound, as loud as the loudest. */
	double MergeSeconds = 0.010;
	/** At most MaxPerWindow ball and cushion clicks start within any WindowSeconds; 0: no limit. */
	double WindowSeconds = 0.05;
	int32 MaxPerWindow = 6;

	/** Every event its sound (for the tests that check one cue per event). */
	static FPtAudioThinning None()
	{
		FPtAudioThinning Thinning;
		Thinning.MinBallBallSpeed = 0.0f;
		Thinning.MinCushionSpeed = 0.0f;
		Thinning.MergeSeconds = 0.0;
		Thinning.MaxPerWindow = 0;
		return Thinning;
	}
};

class POOLTOOLUE_API FPtAudioSchedule
{
public:
	/** The sounds of the shot, sorted by time, thinned as given; empty without a trajectory. */
	static FPtAudioSchedule Build(const FPtShotData& Shot, const FPtAudioThinning& Thinning = FPtAudioThinning());

	/** How many cues the events gave before the thinning (for the log). */
	int32 GetUnthinnedCount() const { return Unthinned; }

	const TArray<FPtSoundCue>& GetCues() const { return Cues; }
	bool IsEmpty() const { return Cues.Num() == 0; }

	/** The trajectory the schedule was built for (to notice that another shot plays). */
	const FPtTrajectory* GetTrajectory() const { return Trajectory.Get(); }

	/** How a step of the cursor went. */
	enum class EAdvance : uint8
	{
		/** Time did not move. */
		Idle,
		/** Time moved on by a normal step; OutFired holds the cues it passed. */
		Played,
		/** Time went back or jumped further than MaxStep: the cursor is there, nothing sounds. */
		Jumped,
	};

	/**
	 * Move the cursor to the playback time Now. Cues with Cursor < Time <= Now sound once
	 * (indices into GetCues(), in order). A step backwards, or one longer than MaxStep, is a
	 * seek: no cue sounds, the cursor just moves (so pause, seek and rewind never replay or
	 * dump the sounds in between). Exception: a seek that lands within StartWindow of the
	 * strike (a rewind, with the player already one frame on) starts over, so the strike
	 * and anything inside the window sound again.
	 */
	EAdvance Advance(FPtAudioCursor& Cursor, double Now, double MaxStep, TArray<int32>& OutFired, double StartWindow = 0.0) const;

	/**
	 * How loud the rolling is at Time: 0 to 1 from the horizontal speeds of the visible
	 * balls. OutLocation is the fastest ball (cm), OutPitch a pitch multiplier from its
	 * speed.
	 */
	static float RollLevel(const FPtTrajectory& Trajectory, double Time, FVector& OutLocation, float& OutPitch);

	/** Impact speed to volume: Floor at rest, 1 at FullSpeed and above, a square root between. */
	static float VolumeFromSpeed(float Speed, float FullSpeed, float Floor);

	/** Horizontal-and-vertical speed of a ball (m/s) over the window [From, To], seconds. */
	static float BallSpeed(const FPtTrajectory& Trajectory, int32 BallIndex, double From, double To);

private:
	static void Thin(TArray<FPtSoundCue>& Cues, const FPtAudioThinning& Thinning);

	TArray<FPtSoundCue> Cues;
	TSharedPtr<const FPtTrajectory> Trajectory;
	int32 Unthinned = 0;
};
