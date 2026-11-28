// Owner: C12 (call shot and pick ball). The highlight of the call shot and pick ball
// phases: flat rings on the cloth around balls and pockets, drawn as one procedural mesh
// with vertex colours. No assets are needed beyond an engine material (loaded softly).
//
// Meaning is never carried by colour alone (the player has a red-green weakness): the
// candidates are thin blue rings, the thing under the pointer a thick orange ring, a
// chosen ball a violet double ring.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"

#include "PtCallShotMarker.generated.h"

class UProceduralMeshComponent;

/** One flat ring in world centimetres. */
struct FPtMarkerRing
{
	FVector Center = FVector::ZeroVector;
	float InnerRadius = 1.0f;
	float OuterRadius = 2.0f;
	FColor Color = FColor::White;
};

UCLASS()
class POOLTOOLUE_API APtCallShotMarker : public AActor
{
	GENERATED_BODY()

public:
	APtCallShotMarker();

	/** Replace every ring. */
	void SetRings(const TArray<FPtMarkerRing>& InRings);

	const TArray<FPtMarkerRing>& GetRings() const { return Rings; }

	int32 GetNumRings() const { return Rings.Num(); }

private:
	UPROPERTY()
	TObjectPtr<UProceduralMeshComponent> Mesh;

	TArray<FPtMarkerRing> Rings;
};
