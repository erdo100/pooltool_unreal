// Owner: C4 (cue and cue collision). B1 wrote this stub; the public API below is frozen for
// wave C (C8 and C9 call it). C4 may add members and fills in the bodies (and PtCueActor).
//
// The cue: posed from the stroke around the cue ball, a stroke animation, and pooltool's
// CueAvoid (ani/collision.py): the lowest elevation at which the cue clears cushions and
// balls, switchable (state.settings.cue_collision).
//
// The geometry (pose and CueAvoid) is PtCue:: in PtCueGeometry.h, free of Unreal objects.
// The subsystem feeds it from the world: the table's cushions (UPtTableSubsystem::GetGeometry)
// and the other balls (UPtTableSubsystem::GetBalls, those not hidden), and from the table
// type the cue's dimensions (snooker's cue on a snooker table).

#pragma once

#include "CoreMinimal.h"
#include "Core/PtTypes.h"
#include "Cue/PtCueGeometry.h"
#include "Subsystems/WorldSubsystem.h"

#include "PtCueSubsystem.generated.h"

class APtCueActor;

UCLASS()
class POOLTOOLUE_API UPtCueSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	/** The cue actor (spawned on first use). */
	APtCueActor* GetCue();

	/** Pose the cue for Stroke at the cue ball (world cm), and show it. */
	void SetStroke(const FPtStroke& Stroke, const FVector& CueBallLocation, double BallRadiusCm);

	void SetCueVisible(bool bVisible);

	/** Play the strike (Stroke.V0 sets the speed); OnContact runs when the tip meets the ball. */
	void PlayStrike(const FPtStroke& Stroke, TFunction<void()> OnContact);

	/** Cue collision on or off (state.settings.cue_collision). */
	void SetCueCollisionEnabled(bool bEnabled);
	bool IsCueCollisionEnabled() const;

	/**
	 * The lowest elevation (degrees) at which the cue, aimed as Stroke, clears cushions and
	 * other balls; 0 when it clears level or collision is off. C8 clamps theta to it.
	 */
	double GetMinimumElevation(const FPtStroke& Stroke, const FVector& CueBallLocation) const;

	/**
	 * What GetMinimumElevation asks PtCue::MinimumElevation: the cue ball's radius (the ball
	 * Stroke.CueBall, else the radius last given to SetStroke), the cushions of the current
	 * table, and every other visible ball. Public so tests can look at it.
	 */
	PtCue::FAvoidQuery BuildAvoidQuery(const FPtStroke& Stroke, const FVector& CueBallLocation) const;

	/** The cue's dimensions for the current table (snooker's cue on a snooker table). */
	PtCue::FCueSpecs GetCueSpecs() const;

	/**
	 * Added in wave D (C8's OnStrokeDraw): draw the posed cue back along its axis from the
	 * SetStroke pose, centimetres (0: at the ball). Ignored during a strike animation.
	 */
	void SetDrawBack(double Centimetres);

	// UTickableWorldSubsystem: drives the strike animation (ticks only while one runs).
	virtual void Tick(float DeltaTime) override;
	virtual bool IsTickable() const override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UPtCueSubsystem, STATGROUP_Tickables); }

private:
	UPROPERTY()
	TObjectPtr<APtCueActor> Cue;

	bool bCueCollision = true;

	/** The radius from the last SetStroke, centimetres. */
	double LastBallRadiusCm = 2.8575;
};
