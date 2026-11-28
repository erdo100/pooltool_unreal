// Owner: C12 (call shot and pick ball). Stub by B1.

#include "CallShot/PtCallShotSubsystem.h"

void UPtCallShotSubsystem::BeginCallShot(const FPtState& /*State*/)
{
	bActive = true;
}

void UPtCallShotSubsystem::BeginPickBall(const FPtState& /*State*/)
{
	bActive = true;
}

void UPtCallShotSubsystem::End()
{
	bActive = false;
}

bool UPtCallShotSubsystem::IsActive() const
{
	return bActive;
}

void UPtCallShotSubsystem::HoverAt(const FVector& /*WorldPoint*/)
{
}

void UPtCallShotSubsystem::Confirm()
{
}
