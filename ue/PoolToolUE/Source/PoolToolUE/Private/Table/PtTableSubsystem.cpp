// Owner: C3 (tables and balls). See PtTableSubsystem.h.

#include "Table/PtTableSubsystem.h"

#include "Components/SceneComponent.h"
#include "Core/PtLog.h"
#include "Core/PtUnits.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Misc/CommandLine.h"
#include "Table/PtBallActor.h"
#include "Table/PtCaromStyle.h"
#include "Table/PtTableActor.h"
#include "Table/PtPocketDemo.h"
#include "Table/PtPocketShadow.h"
#include "Table/PtTableDemo.h"

namespace
{
	AActor* FindTagged(UWorld* World, FName Tag)
	{
		if (World == nullptr)
		{
			return nullptr;
		}
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			if (It->ActorHasTag(Tag))
			{
				return *It;
			}
		}
		return nullptr;
	}

	void MoveTo(AActor* Actor, const FVector& Location)
	{
		if (Actor == nullptr)
		{
			return;
		}
		if (USceneComponent* Root = Actor->GetRootComponent(); Root != nullptr && Root->Mobility != EComponentMobility::Movable)
		{
			Root->SetMobility(EComponentMobility::Movable);
		}
		Actor->SetActorLocation(Location);
	}
}

APtTableActor* UPtTableSubsystem::SpawnTable(const FString& TableName, const FPtTableGeometry& InGeometry)
{
	ClearTable();
	UWorld* World = GetWorld();
	if (World == nullptr)
	{
		return nullptr;
	}
	FActorSpawnParameters Parameters;
	Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Table = World->SpawnActor<APtTableActor>(FVector::ZeroVector, FRotator::ZeroRotator, Parameters);
	Geometry = InGeometry;
	if (Table != nullptr)
	{
		Table->TableName = TableName;
		Table->Geometry = InGeometry;
		RebuildTable();
		PlaceRoom();
		ShadowScene = MakeShared<PtPocket::FShadowScene>(PtPocket::MakeShadowScene(InGeometry));
		for (APtBallActor* Ball : Balls)
		{
			if (Ball != nullptr)
			{
				Ball->UpdateContactShadow();
			}
		}
	}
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
	ShadowScene.Reset();
}

APtBallActor* UPtTableSubsystem::SpawnBall(const FString& BallId, const TOptional<FString>& BallSet, double Radius, int32 Group)
{
	UWorld* World = GetWorld();
	if (World == nullptr)
	{
		return nullptr;
	}
	FActorSpawnParameters Parameters;
	Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	APtBallActor* Actor = World->SpawnActor<APtBallActor>(FVector::ZeroVector, FRotator::ZeroRotator, Parameters);
	if (Actor != nullptr)
	{
		Actor->Group = Group;
		Actor->SetBall(BallId, BallSet, Radius);
		Balls.Add(Actor);
	}
	return Actor;
}

void UPtTableSubsystem::SyncBalls(const TArray<FPtBall>& InBalls)
{
	TSet<FString> Present;
	for (const FPtBall& Ball : InBalls)
	{
		Present.Add(Ball.Id);
		APtBallActor* Actor = FindBall(Ball.Id, 0);
		if (Actor == nullptr)
		{
			Actor = SpawnBall(Ball.Id, Ball.BallSet, Ball.Radius, 0);
			if (Actor == nullptr)
			{
				continue;
			}
		}
		else if (Actor->GetBallSet() != Ball.BallSet || !FMath::IsNearlyEqual(Actor->GetRadiusCm(), Ball.Radius * PoolToolCore::CentimetresPerMetre, 1e-9))
		{
			Actor->SetBall(Ball.Id, Ball.BallSet, Ball.Radius);
		}
		Actor->SetActorLocation(PtUnits::ToUnrealLocation(Ball.Pos));
		Actor->SetOnTable(Ball.bOnTable);
	}
	// A ball the state no longer has (another game) goes.
	for (int32 Index = Balls.Num() - 1; Index >= 0; --Index)
	{
		APtBallActor* Actor = Balls[Index];
		if (Actor != nullptr && Actor->Group == 0 && !Present.Contains(Actor->GetBallId()))
		{
			Actor->Destroy();
			Balls.RemoveAt(Index);
		}
	}
}

TMap<FString, TWeakObjectPtr<AActor>> UPtTableSubsystem::SpawnShotBalls(const TArray<FPtShotBall>& InBalls, const FPtTrajectory& Trajectory, int32 Group)
{
	// The group starts afresh: a shot replaces the balls of the one shown before in it.
	for (int32 Index = Balls.Num() - 1; Index >= 0; --Index)
	{
		if (Balls[Index] == nullptr || Balls[Index]->Group == Group)
		{
			if (Balls[Index] != nullptr)
			{
				Balls[Index]->Destroy();
			}
			Balls.RemoveAt(Index);
		}
	}
	TMap<FString, TWeakObjectPtr<AActor>> Actors;
	for (const FPtShotBall& Ball : InBalls)
	{
		APtBallActor* Actor = SpawnBall(Ball.Id, Ball.BallSet, Ball.Radius, Group);
		if (Actor == nullptr)
		{
			continue;
		}
		const int32 Index = Trajectory.FindBall(Ball.Id);
		if (Index != INDEX_NONE)
		{
			const FPtBallPose Pose = Trajectory.Sample(Index, 0.0);
			Actor->SetActorLocation(Pose.Location);
			Actor->SetOnTable(Pose.bVisible);
		}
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
	TArray<FName> Ids;
	for (const FPtCaromStyle& Style : PtCaromStyles::All())
	{
		Ids.Add(Style.Id);
	}
	return Ids;
}

FName UPtTableSubsystem::GetCaromStyle() const
{
	return CaromStyle.IsNone() ? PtCaromStyles::All()[0].Id : CaromStyle;
}

void UPtTableSubsystem::SetCaromStyle(FName Style)
{
	if (PtCaromStyles::Find(Style) == nullptr)
	{
		UE_LOG(LogPoolTool, Warning, TEXT("[Table] unknown carom style %s; the styles are %s"), *Style.ToString(),
			*FString::JoinBy(GetCaromStyles(), TEXT(", "), [](const FName& Name) { return Name.ToString(); }));
		return;
	}
	CaromStyle = Style;
	RebuildTable();
}

FString UPtTableSubsystem::GetCaromStyleDisplayName(FName Style) const
{
	const FPtCaromStyle* Found = PtCaromStyles::Find(Style);
	return Found != nullptr ? Found->DisplayName : FString();
}

void UPtTableSubsystem::SetCaromCloth(FName Cloth)
{
	if (!Cloth.IsNone() && !PtCaromStyles::ClothColor(Cloth).IsSet())
	{
		UE_LOG(LogPoolTool, Warning, TEXT("[Table] unknown cloth %s; the cloths are blue, green, grey"), *Cloth.ToString());
		return;
	}
	CaromCloth = Cloth;
	RebuildTable();
}

FName UPtTableSubsystem::GetEffectiveCaromCloth() const
{
	if (!CaromCloth.IsNone())
	{
		return CaromCloth;
	}
	const FPtCaromStyle* Style = PtCaromStyles::Find(GetCaromStyle());
	return Style != nullptr ? Style->DefaultCloth : PtCaromStyles::Blue;
}

TArray<FName> UPtTableSubsystem::GetCaromCloths() const
{
	return PtCaromStyles::Cloths();
}

void UPtTableSubsystem::RebuildTable()
{
	if (Table == nullptr)
	{
		return;
	}
	const FPtCaromStyle* Style = PtCaromStyles::Find(GetCaromStyle());
	if (Style == nullptr)
	{
		Style = &PtCaromStyles::All()[0];
	}
	const FLinearColor Cloth = PtCaromStyles::ClothColor(GetEffectiveCaromCloth()).Get(FLinearColor(0.01f, 0.09f, 0.4f));
	Table->Build(*Style, Cloth);
}

void UPtTableSubsystem::PlaceRoom()
{
	if (Table == nullptr || !Geometry.IsSet())
	{
		return;
	}
	const FBox2D Surface = Table->GetPlayingSurface();
	const FVector2D Centre = Surface.GetCenter();
	MoveTo(FindTagged(GetWorld(), TEXT("PtFloor")), FVector(Centre, -Geometry->Height * PoolToolCore::CentimetresPerMetre));
	const FVector Lamp = Table->GetLampCenter();
	if (!Lamp.IsZero())
	{
		MoveTo(FindTagged(GetWorld(), TEXT("PtLamp")), Lamp - FVector(0.0, 0.0, 2.0));
	}
	else
	{
		// A model table has no lamp mesh, but the light hangs over it at the table's lights_height.
		MoveTo(FindTagged(GetWorld(), TEXT("PtLamp")), FVector(Centre, Geometry->LightsHeight * PoolToolCore::CentimetresPerMetre - 2.0));
	}
}

void UPtTableSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	FString Demo;
	if (!InWorld.IsGameWorld() || !FParse::Value(FCommandLine::Get(), TEXT("-PtDemo="), Demo))
	{
		return;
	}
	if (Demo == TEXT("Table"))
	{
		PtTableDemo::Run(InWorld, *this);
	}
	else if (Demo == TEXT("Pocket"))
	{
		PtPocketDemo::Run(InWorld, *this);
	}
}

void UPtTableSubsystem::Deinitialize()
{
	Table = nullptr;
	Balls.Reset();
	Geometry.Reset();
	ShadowScene.Reset();
	Super::Deinitialize();
}
