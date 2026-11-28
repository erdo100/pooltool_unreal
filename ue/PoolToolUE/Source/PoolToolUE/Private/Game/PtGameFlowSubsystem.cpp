// Owner: C9 (game flow). Stub by B1.

#include "Game/PtGameFlowSubsystem.h"

EPtGamePhase UPtGameFlowSubsystem::GetPhase() const
{
	return Phase;
}

const TOptional<FPtState>& UPtGameFlowSubsystem::GetState() const
{
	return State;
}

void UPtGameFlowSubsystem::StartGame(const FPtNewGame& /*Request*/)
{
}

void UPtGameFlowSubsystem::Shoot(const FPtStroke& /*Stroke*/)
{
}

void UPtGameFlowSubsystem::FinishPhase(EPtGamePhase /*Finished*/)
{
}

void UPtGameFlowSubsystem::SetPaused(bool bInPaused)
{
	bPaused = bInPaused;
}

bool UPtGameFlowSubsystem::IsPaused() const
{
	return bPaused;
}

void UPtGameFlowSubsystem::QuitToMenu()
{
}
