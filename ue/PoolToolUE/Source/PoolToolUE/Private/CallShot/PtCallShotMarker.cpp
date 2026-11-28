// Owner: C12 (call shot and pick ball).

#include "CallShot/PtCallShotMarker.h"

#include "Components/SceneComponent.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"
#include "UObject/ConstructorHelpers.h"

namespace PtCallShotMarkerDetail
{
	constexpr int32 Segments = 48;
}

APtCallShotMarker::APtCallShotMarker()
{
	PrimaryActorTick.bCanEverTick = false;
	Mesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Rings"));
	Mesh->bUseAsyncCooking = false;
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetCastShadow(false);
	RootComponent = Mesh;

	// Unlit vertex-colour material of the engine; without it the rings are plain white.
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> VertexColor(TEXT("/Engine/EngineDebugMaterials/VertexColorMaterial.VertexColorMaterial"));
	if (VertexColor.Succeeded())
	{
		Mesh->SetMaterial(0, VertexColor.Object);
	}
}

void APtCallShotMarker::SetRings(const TArray<FPtMarkerRing>& InRings)
{
	using namespace PtCallShotMarkerDetail;
	Rings = InRings;
	Mesh->ClearAllMeshSections();
	if (Rings.IsEmpty())
	{
		return;
	}

	TArray<FVector> Vertices;
	TArray<int32> Triangles;
	TArray<FVector> Normals;
	TArray<FVector2D> UVs;
	TArray<FColor> Colors;
	for (const FPtMarkerRing& Ring : Rings)
	{
		const int32 Base = Vertices.Num();
		for (int32 Index = 0; Index < Segments; ++Index)
		{
			double Sin = 0.0;
			double Cos = 0.0;
			FMath::SinCos(&Sin, &Cos, 2.0 * UE_DOUBLE_PI * Index / Segments);
			const FVector Direction(Cos, Sin, 0.0);
			Vertices.Add(Ring.Center + Direction * Ring.InnerRadius);
			Vertices.Add(Ring.Center + Direction * Ring.OuterRadius);
			Normals.Add(FVector::UpVector);
			Normals.Add(FVector::UpVector);
			UVs.Add(FVector2D(0.0, 0.0));
			UVs.Add(FVector2D(1.0, 0.0));
			Colors.Add(Ring.Color);
			Colors.Add(Ring.Color);
		}
		for (int32 Index = 0; Index < Segments; ++Index)
		{
			const int32 InnerA = Base + 2 * Index;
			const int32 OuterA = InnerA + 1;
			const int32 InnerB = Base + 2 * ((Index + 1) % Segments);
			const int32 OuterB = InnerB + 1;
			// Both windings, so the ring shows from above and below whatever the material's culling.
			Triangles.Append({InnerA, OuterA, OuterB, InnerA, OuterB, InnerB});
			Triangles.Append({InnerA, OuterB, OuterA, InnerA, InnerB, OuterB});
		}
	}
	Mesh->CreateMeshSection(0, Vertices, Triangles, Normals, UVs, Colors, TArray<FProcMeshTangent>(), false);
}
