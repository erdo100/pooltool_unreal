// Owner: C3 (tables and balls). B1 wrote this stub; the members marked frozen are read by
// other packages (C4 cue collision, C11 ball in hand, C12 pockets). C3 adds the rest.

#pragma once

#include "CoreMinimal.h"
#include "Core/PtProtocol.h"
#include "GameFramework/Actor.h"

#include "PtTableActor.generated.h"

UCLASS()
class POOLTOOLUE_API APtTableActor : public AActor
{
	GENERATED_BODY()

public:
	APtTableActor();

	/** Frozen: TableName member name (SEVEN_FOOT_SHOWOOD, ...). */
	FString TableName;

	/** Frozen: the geometry this table was built from (pooltool units). */
	FPtTableGeometry Geometry;

	/** Frozen: the playing surface in world centimetres (Z = 0 .. ball height is up to the caller). */
	FBox2D GetPlayingSurface() const;

	/** Frozen: pocket centres in world centimetres, by pocket id (empty for carom tables). */
	TMap<FString, FVector> GetPocketLocations() const;
};
