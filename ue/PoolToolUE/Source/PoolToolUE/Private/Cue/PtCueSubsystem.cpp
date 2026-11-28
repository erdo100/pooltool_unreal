// Owner: C4 (cue and cue collision). Stub by B1.

#include "Cue/PtCueSubsystem.h"

#include "Components/SceneComponent.h"
#include "Cue/PtCueActor.h"
#include "Engine/World.h"

APtCueActor::APtCueActor()
{
	PrimaryActorTick.bCanEverTick = false;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

APtCueActor* UPtCueSubsystem::GetCue()
{
	if (Cue == nullptr)
	{
		Cue = GetWorld()->SpawnActor<APtCueActor>();
	}
	return Cue;
}

void UPtCueSubsystem::SetStroke(const FPtStroke& /*Stroke*/, const FVector& CueBallLocation, double /*BallRadiusCm*/)
{
	if (APtCueActor* Actor = GetCue())
	{
		Actor->SetActorLocation(CueBallLocation);
		Actor->SetActorHiddenInGame(false);
	}
}

void UPtCueSubsystem::SetCueVisible(bool bVisible)
{
	if (APtCueActor* Actor = GetCue())
	{
		Actor->SetActorHiddenInGame(!bVisible);
	}
}

void UPtCueSubsystem::PlayStrike(const FPtStroke& /*Stroke*/, TFunction<void()> OnContact)
{
	if (OnContact)
	{
		OnContact();
	}
}

void UPtCueSubsystem::SetCueCollisionEnabled(bool bEnabled)
{
	bCueCollision = bEnabled;
}

bool UPtCueSubsystem::IsCueCollisionEnabled() const
{
	return bCueCollision;
}

double UPtCueSubsystem::GetMinimumElevation(const FPtStroke& /*Stroke*/, const FVector& /*CueBallLocation*/) const
{
	return 0.0;
}
