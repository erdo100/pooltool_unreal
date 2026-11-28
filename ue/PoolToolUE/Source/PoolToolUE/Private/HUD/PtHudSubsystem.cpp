// Owner: C6 (HUD). Stub by B1: logs instead of drawing.

#include "HUD/PtHudSubsystem.h"

#include "Core/PtLog.h"

void UPtHudSubsystem::SetHudVisible(bool bInVisible)
{
	bVisible = bInVisible;
}

bool UPtHudSubsystem::IsHudVisible() const
{
	return bVisible;
}

void UPtHudSubsystem::SetElements(const FPtHudElements& /*Elements*/)
{
}

void UPtHudSubsystem::SetStroke(const FPtStroke& /*Stroke*/)
{
}

void UPtHudSubsystem::SetState(const FPtState& /*State*/)
{
}

void UPtHudSubsystem::AddLogLines(const TArray<FString>& Lines)
{
	for (const FString& Line : Lines)
	{
		UE_LOG(LogPoolTool, Log, TEXT("[HUD] %s"), *Line);
	}
}

void UPtHudSubsystem::SetHelpVisible(bool /*bInVisible*/)
{
}

void UPtHudSubsystem::SetBallInHandHint(bool /*bInVisible*/)
{
}

void UPtHudSubsystem::SetMessage(const FString& Message)
{
	if (!Message.IsEmpty())
	{
		UE_LOG(LogPoolTool, Log, TEXT("[HUD] message: %s"), *Message);
	}
}
