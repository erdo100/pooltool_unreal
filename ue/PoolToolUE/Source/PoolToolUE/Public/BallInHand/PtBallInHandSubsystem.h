// Owner: C11 (ball in hand). B1 wrote this stub; the public API below is frozen for wave C
// (C9 starts it, C8 feeds the pointer). C11 moves the ball with the pointer inside the
// allowed area (state.ball_in_hand: ANYWHERE, BEHIND_LINE, SEMICIRCLE; state.movable),
// shows whether the spot is free, and places it through the link (place_cue_ball); the
// server decides legality.

#pragma once

#include "CoreMinimal.h"
#include "Core/PtProtocol.h"
#include "Subsystems/WorldSubsystem.h"

#include "PtBallInHandSubsystem.generated.h"

DECLARE_MULTICAST_DELEGATE_OneParam(FPtOnBallPlaced, const FPtPlaceCueBallAck& /*Ack*/);
DECLARE_MULTICAST_DELEGATE(FPtOnBallInHandEvent);

UCLASS()
class POOLTOOLUE_API UPtBallInHandSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	/** Start placing State's cue ball (or another movable ball). */
	void Begin(const FPtState& State);

	/** Stop without placing. */
	void End();

	bool IsActive() const;

	/** Move the ball under the pointer (world point on the cloth). */
	void MoveTo(const FVector& WorldPoint);

	/** Place it here: sends place_cue_ball; OnPlaced reports the answer, OnFinished follows if ok. */
	void Confirm();

	FPtOnBallPlaced OnPlaced;
	/** The ball is placed (ok) and the phase may end. */
	FPtOnBallInHandEvent OnFinished;

private:
	bool bActive = false;
};
