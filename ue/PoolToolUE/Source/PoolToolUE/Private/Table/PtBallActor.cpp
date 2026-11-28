// Owner: C3 (tables and balls). Stub by B1: no mesh yet.

#include "Table/PtBallActor.h"

#include "Components/SceneComponent.h"
#include "Core/PtUnits.h"

APtBallActor::APtBallActor()
{
	PrimaryActorTick.bCanEverTick = false;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

void APtBallActor::SetBall(const FString& InBallId, const TOptional<FString>& InBallSet, double RadiusMetres)
{
	BallId = InBallId;
	BallSet = InBallSet;
	RadiusCm = RadiusMetres * PoolToolCore::CentimetresPerMetre;
}

void APtBallActor::SetOnTable(bool bOnTable)
{
	SetActorHiddenInGame(!bOnTable);
}
