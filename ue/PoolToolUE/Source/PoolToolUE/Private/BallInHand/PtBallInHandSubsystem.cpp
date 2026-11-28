// Owner: C11 (ball in hand). Stub by B1.

#include "BallInHand/PtBallInHandSubsystem.h"

void UPtBallInHandSubsystem::Begin(const FPtState& /*State*/)
{
	bActive = true;
}

void UPtBallInHandSubsystem::End()
{
	bActive = false;
}

bool UPtBallInHandSubsystem::IsActive() const
{
	return bActive;
}

void UPtBallInHandSubsystem::MoveTo(const FVector& /*WorldPoint*/)
{
}

void UPtBallInHandSubsystem::Confirm()
{
}
