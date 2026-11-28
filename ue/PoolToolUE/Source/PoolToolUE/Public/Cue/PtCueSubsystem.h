// Owner: C4 (cue and cue collision). B1 wrote this stub; the public API below is frozen for
// wave C (C8 and C9 call it). C4 may add members and fills in the bodies (and PtCueActor).
//
// The cue: posed from the stroke around the cue ball, a stroke animation, and pooltool's
// CueAvoid (ani/collision.py): the lowest elevation at which the cue clears cushions and
// balls, switchable (state.settings.cue_collision).

#pragma once

#include "CoreMinimal.h"
#include "Core/PtTypes.h"
#include "Subsystems/WorldSubsystem.h"

#include "PtCueSubsystem.generated.h"

class APtCueActor;

UCLASS()
class POOLTOOLUE_API UPtCueSubsystem : public UWorldSubsystem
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

private:
	UPROPERTY()
	TObjectPtr<APtCueActor> Cue;

	bool bCueCollision = true;
};
