// Owner: C3 (tables and balls). Stub by B1: spawns empty actors at the right places.

#include "Table/PtTableSubsystem.h"

#include "Core/PtUnits.h"
#include "Engine/World.h"
#include "Table/PtBallActor.h"
#include "Table/PtTableActor.h"

APtTableActor* UPtTableSubsystem::SpawnTable(const FString& TableName, const FPtTableGeometry& InGeometry)
{
	ClearTable();
	Table = GetWorld()->SpawnActor<APtTableActor>();
	if (Table != nullptr)
	{
		Table->TableName = TableName;
		Table->Geometry = InGeometry;
	}
	Geometry = InGeometry;
	return Table;
}

APtTableActor* UPtTableSubsystem::GetTable() const
{
	return Table;
}

const TOptional<FPtTableGeometry>& UPtTableSubsystem::GetGeometry() const
{
	return Geometry;
}

void UPtTableSubsystem::ClearTable()
{
	ClearBalls();
	if (Table != nullptr)
	{
		Table->Destroy();
		Table = nullptr;
	}
	Geometry.Reset();
}

void UPtTableSubsystem::SyncBalls(const TArray<FPtBall>& InBalls)
{
	for (const FPtBall& Ball : InBalls)
	{
		APtBallActor* Actor = FindBall(Ball.Id, 0);
		if (Actor == nullptr)
		{
			Actor = GetWorld()->SpawnActor<APtBallActor>();
			if (Actor == nullptr)
			{
				continue;
			}
			Actor->SetBall(Ball.Id, Ball.BallSet, Ball.Radius);
			Balls.Add(Actor);
		}
		Actor->SetActorLocation(PtUnits::ToUnrealLocation(Ball.Pos));
		Actor->SetOnTable(Ball.bOnTable);
	}
}

TMap<FString, TWeakObjectPtr<AActor>> UPtTableSubsystem::SpawnShotBalls(const TArray<FPtShotBall>& InBalls, const FPtTrajectory& Trajectory, int32 Group)
{
	TMap<FString, TWeakObjectPtr<AActor>> Actors;
	for (const FPtShotBall& Ball : InBalls)
	{
		APtBallActor* Actor = GetWorld()->SpawnActor<APtBallActor>();
		if (Actor == nullptr)
		{
			continue;
		}
		Actor->SetBall(Ball.Id, Ball.BallSet, Ball.Radius);
		Actor->Group = Group;
		const int32 Index = Trajectory.FindBall(Ball.Id);
		if (Index != INDEX_NONE)
		{
			Actor->SetActorLocation(Trajectory.Sample(Index, 0.0).Location);
		}
		Balls.Add(Actor);
		Actors.Add(Ball.Id, Actor);
	}
	return Actors;
}

APtBallActor* UPtTableSubsystem::FindBall(const FString& BallId, int32 Group) const
{
	for (APtBallActor* Ball : Balls)
	{
		if (Ball != nullptr && Ball->Group == Group && Ball->GetBallId() == BallId)
		{
			return Ball;
		}
	}
	return nullptr;
}

TArray<APtBallActor*> UPtTableSubsystem::GetBalls(int32 Group) const
{
	TArray<APtBallActor*> Result;
	for (APtBallActor* Ball : Balls)
	{
		if (Ball != nullptr && Ball->Group == Group)
		{
			Result.Add(Ball);
		}
	}
	return Result;
}

void UPtTableSubsystem::ClearBalls()
{
	for (APtBallActor* Ball : Balls)
	{
		if (Ball != nullptr)
		{
			Ball->Destroy();
		}
	}
	Balls.Reset();
}

TArray<FName> UPtTableSubsystem::GetCaromStyles() const
{
	return {FName(TEXT("Default"))};
}

void UPtTableSubsystem::SetCaromStyle(FName /*Style*/)
{
}
