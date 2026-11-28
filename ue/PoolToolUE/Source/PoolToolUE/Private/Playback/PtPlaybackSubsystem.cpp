// Owner: C2 (trajectory player). Playback of trajectory frames on ball actors,
// exactly as CONTRACT.md 4.3 (through FPtTrajectory::Sample) with world rotations as 4.4.

#include "Playback/PtPlaybackSubsystem.h"

#include "Core/PtLog.h"
#include "Core/PtUnits.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Table/PtBallActor.h"
#include "Table/PtTableSubsystem.h"

void UPtPlaybackSubsystem::Play(const FPtShotData& Shot)
{
	if (!Shot.IsValid())
	{
		UE_LOG(LogPoolTool, Warning, TEXT("[Playback] Play: the shot has no trajectory; nothing to play"));
		Stop();
		return;
	}
	FPtPlaybackItem Item;
	Item.Trajectory = Shot.Trajectory;
	const UPtTableSubsystem* Tables = GetWorld() != nullptr ? GetWorld()->GetSubsystem<UPtTableSubsystem>() : nullptr;
	if (Tables != nullptr)
	{
		for (int32 BallIndex = 0; BallIndex < Shot.Trajectory->NumBalls(); ++BallIndex)
		{
			const FString& BallId = Shot.Trajectory->GetBallId(BallIndex);
			if (APtBallActor* Ball = Tables->FindBall(BallId, 0))
			{
				Item.BallActors.Add(BallId, Ball);
			}
		}
	}
	PlayMany({Item});
	OnStarted.Broadcast(Shot);
}

void UPtPlaybackSubsystem::PlayMany(const TArray<FPtPlaybackItem>& InItems)
{
	// Built aside first: InItems may be this player's own GetItems() (play the same again).
	TArray<FPtPlaybackItem> NewItems;
	NewItems.Reserve(InItems.Num());
	for (int32 InIndex = 0; InIndex < InItems.Num(); ++InIndex)
	{
		if (InItems[InIndex].Trajectory.IsValid())
		{
			NewItems.Add(InItems[InIndex]);
		}
		else
		{
			UE_LOG(LogPoolTool, Warning, TEXT("[Playback] PlayMany: item %d has no trajectory; skipped"), InIndex);
		}
	}
	Items = MoveTemp(NewItems);
	Bindings.Reset();
	EndTime = 0.0;
	TArray<FString> Missing;
	for (int32 ItemIndex = 0; ItemIndex < Items.Num(); ++ItemIndex)
	{
		const FPtPlaybackItem& Item = Items[ItemIndex];
		const FPtTrajectory& Trajectory = *Item.Trajectory;
		EndTime = FMath::Max(EndTime, Trajectory.GetEndTime());
		for (int32 BallIndex = 0; BallIndex < Trajectory.NumBalls(); ++BallIndex)
		{
			const FString& BallId = Trajectory.GetBallId(BallIndex);
			const TWeakObjectPtr<AActor>* Found = Item.BallActors.Find(BallId);
			AActor* Actor = Found != nullptr ? Found->Get() : nullptr;
			if (Actor == nullptr)
			{
				Missing.Add(FString::Printf(TEXT("%d:%s"), ItemIndex, *BallId));
				continue;
			}
			FBallBinding& Binding = Bindings.AddDefaulted_GetRef();
			Binding.ItemIndex = ItemIndex;
			Binding.BallIndex = BallIndex;
			Binding.Actor = Actor;
			Binding.StartRotation = Actor->GetActorQuat();
		}
	}
	if (Missing.Num() > 0)
	{
		// Display, not Warning: a caller may play a shot on some of its balls on purpose.
		UE_LOG(LogPoolTool, Display, TEXT("[Playback] no actor for %d ball(s), they stay where they are: %s"), Missing.Num(),
			*FString::Join(Missing, TEXT(", ")));
	}

	Time = 0.0;
	PoseTime = 0.0;
	bPaused = false;
	bFinishedSent = false;
	ApplyPoses(true);
	UE_LOG(LogPoolTool, Log, TEXT("[Playback] playing %d trajectory(ies), %d ball(s), end %.3f s, speed %.2f"), Items.Num(), Bindings.Num(),
		EndTime, Speed);
}

void UPtPlaybackSubsystem::Stop()
{
	Items.Reset();
	Bindings.Reset();
	Time = 0.0;
	PoseTime = 0.0;
	EndTime = 0.0;
	bFinishedSent = false;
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
	return HasShot() && !bPaused && Time < EndTime;
}

bool UPtPlaybackSubsystem::HasShot() const
{
	return Items.Num() > 0;
}

void UPtPlaybackSubsystem::SetSpeed(double Factor)
{
	if (Factor > 0.0 && FMath::IsFinite(Factor))
	{
		Speed = Factor;
	}
	else
	{
		UE_LOG(LogPoolTool, Warning, TEXT("[Playback] SetSpeed(%g) ignored: the speed must be finite and > 0"), Factor);
	}
}

double UPtPlaybackSubsystem::GetSpeed() const
{
	return Speed;
}

void UPtPlaybackSubsystem::Seek(double InTime)
{
	if (FMath::IsNaN(InTime))
	{
		UE_LOG(LogPoolTool, Warning, TEXT("[Playback] Seek(NaN) ignored"));
		return;
	}
	if (!HasShot())
	{
		Time = 0.0;
		PoseTime = 0.0;
		return;
	}
	// Past the end the poses are sampled at the time asked for (flagged balls hidden),
	// while the playback time stays at the end.
	PoseTime = FMath::Max(InTime, 0.0);
	Time = FMath::Min(PoseTime, EndTime);
	ApplyPoses(true);
	if (Time >= EndTime)
	{
		NotifyFinished();
	}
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
	return EndTime;
}

void UPtPlaybackSubsystem::SetAutoAdvance(bool bAdvance)
{
	bAutoAdvance = bAdvance;
}

bool UPtPlaybackSubsystem::IsFinished() const
{
	return HasShot() && Time >= EndTime;
}

bool UPtPlaybackSubsystem::IsAutoAdvance() const
{
	return bAutoAdvance;
}

int32 UPtPlaybackSubsystem::GetNumBoundBalls() const
{
	return Bindings.Num();
}

void UPtPlaybackSubsystem::Tick(float DeltaTime)
{
	if (!HasShot() || bPaused || !bAutoAdvance || PoseTime > EndTime || !(DeltaTime > 0.0f))
	{
		return;
	}
	// A shot of length 0 (standing still) goes past its end on the first tick, so it
	// finishes like any other.
	PoseTime += static_cast<double>(DeltaTime) * Speed;
	Time = FMath::Min(PoseTime, EndTime);
	ApplyPoses(false);
	if (Time >= EndTime)
	{
		NotifyFinished();
	}
}

TStatId UPtPlaybackSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UPtPlaybackSubsystem, STATGROUP_Tickables);
}

void UPtPlaybackSubsystem::Deinitialize()
{
	Stop();
	OnFinished.Clear();
	Super::Deinitialize();
}

void UPtPlaybackSubsystem::ApplyPoses(bool bJump)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(PtPlayback_ApplyPoses);
	const ETeleportType Teleport = bJump ? ETeleportType::TeleportPhysics : ETeleportType::None;
	for (FBallBinding& Binding : Bindings)
	{
		AActor* Actor = Binding.Actor.Get();
		if (Actor == nullptr)
		{
			continue;
		}
		const FPtBallPose Pose = Items[Binding.ItemIndex].Trajectory->Sample(Binding.BallIndex, PoseTime);
		Actor->SetActorLocationAndRotation(Pose.Location, PtUnits::WorldRotation(Pose.Rotation, Binding.StartRotation), false, nullptr, Teleport);
		const int8 Visible = Pose.bVisible ? 1 : 0;
		if (bJump || Binding.Visible != Visible)
		{
			Binding.Visible = Visible;
			if (APtBallActor* Ball = Cast<APtBallActor>(Actor))
			{
				Ball->SetOnTable(Pose.bVisible);
			}
			else
			{
				Actor->SetActorHiddenInGame(!Pose.bVisible);
			}
		}
	}
}

void UPtPlaybackSubsystem::NotifyFinished()
{
	if (bFinishedSent)
	{
		return;
	}
	bFinishedSent = true;
	UE_LOG(LogPoolTool, Verbose, TEXT("[Playback] finished at %.3f s"), Time);
	// Listeners may call Play or Stop from here; nothing below touches the state.
	OnFinished.Broadcast();
}
