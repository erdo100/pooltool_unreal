// Owner: C13 (viewer mode). Stub by B1: keeps the shot list, shows nothing.

#include "Viewer/PtViewerSubsystem.h"

#include "Link/PtLinkSubsystem.h"

void UPtViewerSubsystem::ShowShots(int64 InRequestId, const FPtShow& Show, const TArray<FPtShotData>& InShots)
{
	RequestId = InRequestId;
	Shots = InShots;
	Current = 0;
	bParallel = Show.bParallel;
	bOpen = true;
}

void UPtViewerSubsystem::Close()
{
	if (bOpen && RequestId != 0)
	{
		if (UPtLinkSubsystem* LinkSubsystem = UPtLinkSubsystem::Get(this))
		{
			LinkSubsystem->GetLink().AnswerShow(RequestId);
		}
	}
	bOpen = false;
	RequestId = 0;
}

bool UPtViewerSubsystem::IsOpen() const
{
	return bOpen;
}

int32 UPtViewerSubsystem::GetCurrentShot() const
{
	return Current;
}

int32 UPtViewerSubsystem::GetNumShots() const
{
	return Shots.Num();
}

void UPtViewerSubsystem::NextShot()
{
	if (Shots.Num() > 0)
	{
		Current = (Current + 1) % Shots.Num();
	}
}

void UPtViewerSubsystem::PreviousShot()
{
	if (Shots.Num() > 0)
	{
		Current = (Current + Shots.Num() - 1) % Shots.Num();
	}
}

void UPtViewerSubsystem::SetParallel(bool bInParallel)
{
	bParallel = bInParallel;
}

bool UPtViewerSubsystem::IsParallel() const
{
	return bParallel;
}
