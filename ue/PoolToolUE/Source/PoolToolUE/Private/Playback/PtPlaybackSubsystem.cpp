// Owner: C2 (trajectory player). Stub by B1: keeps time, moves nothing yet.

#include "Playback/PtPlaybackSubsystem.h"

#include "Core/PtLog.h"

void UPtPlaybackSubsystem::Play(const FPtShotData& Shot)
{
	FPtPlaybackItem Item;
	Item.Trajectory = Shot.Trajectory;
	PlayMany({Item});
}

void UPtPlaybackSubsystem::PlayMany(const TArray<FPtPlaybackItem>& InItems)
{
	Items = InItems;
	Time = 0.0;
	bPaused = false;
	UE_LOG(LogPoolTool, Verbose, TEXT("[Playback] stub: %d trajectories, nothing moves yet (C2)"), Items.Num());
}

void UPtPlaybackSubsystem::Stop()
{
	Items.Reset();
	Time = 0.0;
}

void UPtPlaybackSubsystem::SetPaused(bool bInPaused)
{
	bPaused = bInPaused;
}

bool UPtPlaybackSubsystem::IsPaused() const
{
	return bPaused;
}

bool UPtPlaybackSubsystem::IsPlaying() const
{
	return HasShot() && !bPaused && Time < GetEndTime();
}

bool UPtPlaybackSubsystem::HasShot() const
{
	return Items.Num() > 0;
}

void UPtPlaybackSubsystem::SetSpeed(double Factor)
{
	if (Factor > 0.0)
	{
		Speed = Factor;
	}
}

double UPtPlaybackSubsystem::GetSpeed() const
{
	return Speed;
}

void UPtPlaybackSubsystem::Seek(double InTime)
{
	Time = FMath::Clamp(InTime, 0.0, GetEndTime());
}

void UPtPlaybackSubsystem::Rewind()
{
	Seek(0.0);
}

double UPtPlaybackSubsystem::GetTime() const
{
	return Time;
}

double UPtPlaybackSubsystem::GetEndTime() const
{
	double End = 0.0;
	for (const FPtPlaybackItem& Item : Items)
	{
		if (Item.Trajectory.IsValid())
		{
			End = FMath::Max(End, Item.Trajectory->GetEndTime());
		}
	}
	return End;
}

void UPtPlaybackSubsystem::SetAutoAdvance(bool bAdvance)
{
	bAutoAdvance = bAdvance;
}

void UPtPlaybackSubsystem::Tick(float DeltaTime)
{
	if (bAutoAdvance && IsPlaying())
	{
		Time = FMath::Min(Time + DeltaTime * Speed, GetEndTime());
		if (Time >= GetEndTime())
		{
			OnFinished.Broadcast();
		}
	}
}

TStatId UPtPlaybackSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UPtPlaybackSubsystem, STATGROUP_Tickables);
}
