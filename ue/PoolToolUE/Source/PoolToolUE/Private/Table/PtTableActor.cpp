// Owner: C3 (tables and balls). Stub by B1.

#include "Table/PtTableActor.h"

#include "Components/SceneComponent.h"
#include "Core/PtUnits.h"

APtTableActor::APtTableActor()
{
	PrimaryActorTick.bCanEverTick = false;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

FBox2D APtTableActor::GetPlayingSurface() const
{
	// pooltool x (0..w) is Unreal Y, y (0..l) is Unreal X.
	return FBox2D(FVector2D(0.0, 0.0), FVector2D(Geometry.L * PoolToolCore::CentimetresPerMetre, Geometry.W * PoolToolCore::CentimetresPerMetre));
}

TMap<FString, FVector> APtTableActor::GetPocketLocations() const
{
	TMap<FString, FVector> Pockets;
	for (const FPtPocket& Pocket : Geometry.Pockets)
	{
		Pockets.Add(Pocket.Id, PtUnits::ToUnrealLocation(Pocket.Center));
	}
	return Pockets;
}
