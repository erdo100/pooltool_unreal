// Owner: C12 (call shot and pick ball). B1 wrote this stub; the public API below is frozen
// for wave C (C9 starts it, C8 feeds the pointer). Call shot: choose a legal target ball,
// then a pocket, send call_shot. Pick ball: choose the ball to strike among state.cueable
// (pooltool's pick_ball mode, e.g. three-cushion's choice of white or yellow).

#pragma once

#include "CoreMinimal.h"
#include "Core/PtProtocol.h"
#include "Subsystems/WorldSubsystem.h"

#include "PtCallShotSubsystem.generated.h"

DECLARE_MULTICAST_DELEGATE_TwoParams(FPtOnShotCalled, const FString& /*Ball*/, const FString& /*Pocket*/);
DECLARE_MULTICAST_DELEGATE_OneParam(FPtOnCueBallPicked, const FString& /*Ball*/);

UCLASS()
class POOLTOOLUE_API UPtCallShotSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	/** Start choosing ball and pocket (state.call_shot). */
	void BeginCallShot(const FPtState& State);

	/** Start choosing the ball to strike (state.cueable). */
	void BeginPickBall(const FPtState& State);

	void End();
	bool IsActive() const;

	/** Highlight what is under the pointer (world point on the cloth). */
	void HoverAt(const FVector& WorldPoint);

	/** Take the highlighted ball or pocket. */
	void Confirm();

	/** The server accepted the call (call_shot ack ok). */
	FPtOnShotCalled OnCalled;
	/** The player picked the ball to strike. */
	FPtOnCueBallPicked OnPicked;

private:
	bool bActive = false;
};
