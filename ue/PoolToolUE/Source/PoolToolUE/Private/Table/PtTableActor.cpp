// Owner: C3 (tables and balls). See PtTableActor.h.

#include "Table/PtTableActor.h"

#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/PtLog.h"
#include "Core/PtUnits.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"
#include "Table/PtCaromTableBuilder.h"
#include "Table/PtPocketBasket.h"
#include "Table/PtTableMaterials.h"

namespace
{
	bool IsLampPart(int32 Part)
	{
		return Part == static_cast<int32>(EPtTablePart::Lamp) || Part == static_cast<int32>(EPtTablePart::LampLight);
	}

	void SetUpMeshComponent(UPrimitiveComponent* Component)
	{
		Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Component->SetCanEverAffectNavigation(false);
		Component->SetGenerateOverlapEvents(false);
	}
}

APtTableActor::APtTableActor()
{
	PrimaryActorTick.bCanEverTick = false;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));

	CaromMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("CaromMesh"));
	CaromMesh->SetupAttachment(RootComponent);
	CaromMesh->bUseAsyncCooking = false;
	SetUpMeshComponent(CaromMesh);

	LampMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("LampMesh"));
	LampMesh->SetupAttachment(RootComponent);
	LampMesh->SetCastShadow(false);
	SetUpMeshComponent(LampMesh);

	ModelMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("ModelMesh"));
	ModelMesh->SetupAttachment(RootComponent);
	ModelMesh->SetMobility(EComponentMobility::Movable);
	SetUpMeshComponent(ModelMesh);

	PocketMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("PocketMesh"));
	PocketMesh->SetupAttachment(RootComponent);
	PocketMesh->bUseAsyncCooking = false;
	PocketMesh->SetCastShadow(false);
	SetUpMeshComponent(PocketMesh);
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

void APtTableActor::SetLampVisible(bool bVisible)
{
	LampMesh->SetVisibility(bVisible);
}

FString APtTableActor::ModelPath(const FString& Model)
{
	return FString::Printf(TEXT("/Game/PoolTool/Tables/%s/SM_%s.SM_%s"), *Model, *Model, *Model);
}

void APtTableActor::ShowMesh(UProceduralMeshComponent* Component, const FPtCaromBuild& Build, const FPtCaromStyle& Style, const FLinearColor& ClothColor, bool bLamp)
{
	Component->ClearAllMeshSections();
	for (int32 Part = 0; Part < PtTablePartCount; ++Part)
	{
		const FPtMeshSection& Section = Build.Mesh.Parts[Part];
		if (Section.IsEmpty() || IsLampPart(Part) != bLamp)
		{
			continue;
		}
		Component->CreateMeshSection_LinearColor(Part, Section.Vertices, Section.Triangles, Section.Normals, Section.UVs,
			TArray<FLinearColor>(), TArray<FProcMeshTangent>(), false);
		FPtSurfaceLook Look = Style.Looks[Part];
		if (Part == static_cast<int32>(EPtTablePart::Cloth))
		{
			Look = FPtSurfaceLook::Cloth(ClothColor);
		}
		Component->SetMaterial(Part, PtTableMaterials::Make(this, Look));
	}
}

void APtTableActor::Build(const FPtCaromStyle& Style, const FLinearColor& ClothColor)
{
	StyleId = Style.Id;
	bStandIn = false;
	UStaticMesh* Model = nullptr;
	if (Geometry.Model.IsSet())
	{
		Model = Cast<UStaticMesh>(PtTableMaterials::LoadIfExists(ModelPath(*Geometry.Model)));
		if (Model == nullptr)
		{
			bStandIn = true;
			PtTableMaterials::LogMissing(FString::Printf(TEXT("[Table] model %s is missing (run ue\\tools\\rebuild_assets.ps1): a plain stand-in is built"), *ModelPath(*Geometry.Model)));
		}
	}
	bProcedural = Model == nullptr;
	PocketMesh->ClearAllMeshSections();

	if (bProcedural)
	{
		CaromBuild = MakeShared<FPtCaromBuild>(PtCaromTable::Build(Geometry, Style));
		if (bStandIn)
		{
			// Show where the pockets are on the stand-in of a model table.
			for (const FPtPocket& Pocket : Geometry.Pockets)
			{
				PtTableMesh::AddDisc(CaromBuild->Mesh[EPtTablePart::Underside], PtUnits::ToUnrealLocation(Pocket.Center), Pocket.Radius * PoolToolCore::CentimetresPerMetre, 0.05, 24);
			}
		}
		ModelMesh->SetStaticMesh(nullptr);
		ModelMesh->SetVisibility(false);
		ShowMesh(CaromMesh, *CaromBuild, Style, ClothColor, false);
		ShowMesh(LampMesh, *CaromBuild, Style, ClothColor, true);
		LampCenter = CaromBuild->LampCenter;
		UE_LOG(LogPoolTool, Log, TEXT("[Table] %s built procedurally in style %s: %d triangles, outer %.1f x %.1f cm"), *TableName, *Style.Id.ToString(),
			CaromBuild->Mesh.NumTriangles(), CaromBuild->Outer.GetSize().X, CaromBuild->Outer.GetSize().Y);
		return;
	}

	CaromBuild.Reset();
	CaromMesh->ClearAllMeshSections();
	ModelMesh->SetStaticMesh(Model);
	ModelMesh->SetVisibility(true);
	// A model whose pockets are bare holes gets a basket under each one (PtPocketBasket.h).
	const FPtMeshSection Baskets = PtPocket::MakeBaskets(Geometry);
	if (!Baskets.IsEmpty())
	{
		PocketMesh->CreateMeshSection_LinearColor(0, Baskets.Vertices, Baskets.Triangles, Baskets.Normals, Baskets.UVs, TArray<FLinearColor>(), TArray<FProcMeshTangent>(), false);
		PocketMesh->SetMaterial(0, PtTableMaterials::Make(this, FPtSurfaceLook::Paint(FLinearColor::FromSRGBColor(FColor(34, 26, 22)), 0.95f)));
	}
	// Pool and snooker tables get the plain canopy lamp whatever the carom style.
	const FPtCaromStyle& Plain = PtCaromStyles::All()[0];
	const FPtCaromBuild Lamp = PtCaromTable::BuildLampOnly(Geometry, Plain);
	ShowMesh(LampMesh, Lamp, Plain, ClothColor, true);
	LampCenter = Lamp.LampCenter;
	UE_LOG(LogPoolTool, Log, TEXT("[Table] %s shows %s"), *TableName, *ModelPath(*Geometry.Model));
}
