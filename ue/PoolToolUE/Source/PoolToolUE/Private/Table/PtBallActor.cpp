// Owner: C3 (tables and balls). See PtBallActor.h.

#include "Table/PtBallActor.h"

#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/PtLog.h"
#include "Core/PtUnits.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Math/RandomStream.h"
#include "Table/PtBallSetData.h"
#include "Table/PtPocketShadow.h"
#include "Table/PtTableMaterials.h"
#include "Table/PtTableSubsystem.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	/** pooltool's fallback for a ball without a set (ball/render.py: FALLBACK_BALLSET, FALLBACK_ID). */
	const TCHAR* FallbackSet = TEXT("pooltool_pocket");
	const TCHAR* FallbackId = TEXT("cue");
	const TCHAR* EngineSphere = TEXT("/Engine/BasicShapes/Sphere.Sphere");
	const TCHAR* EnginePlane = TEXT("/Engine/BasicShapes/Plane.Plane");
	/** D4's translucent disc (Scripts/import_pocket_materials.py); parameter Strength. */
	const TCHAR* ShadowMaterialPath = TEXT("/Game/PoolTool/Materials/M_PtContactShadow.M_PtContactShadow");
	/** The engine sphere's radius in centimetres. */
	constexpr double EngineSphereRadius = 50.0;

	/** A fixed orientation per id: pooltool starts each ball's sphere at a random one. */
	FQuat OrientationFor(const FString& BallId)
	{
		FRandomStream Stream(static_cast<int32>(GetTypeHash(BallId)));
		const FVector Axis = Stream.GetUnitVector();
		const double Angle = Stream.FRandRange(0.0, UE_TWO_PI);
		return FQuat(Axis, Angle);
	}

	/** red_01 -> red (the generic_snooker convention). */
	FString WithoutNumberSuffix(const FString& Id)
	{
		int32 Underscore = INDEX_NONE;
		if (Id.FindLastChar(TEXT('_'), Underscore) && Underscore > 0 && Underscore + 1 < Id.Len())
		{
			const FString Suffix = Id.Mid(Underscore + 1);
			if (Suffix.IsNumeric())
			{
				return Id.Left(Underscore);
			}
		}
		return Id;
	}

	FLinearColor Srgb(uint8 R, uint8 G, uint8 B)
	{
		return FLinearColor::FromSRGBColor(FColor(R, G, B));
	}
}

FString UPtBallSetData::AssetPath(const FString& Set)
{
	return FString::Printf(TEXT("/Game/PoolTool/Balls/%s/DA_%s.DA_%s"), *Set, *Set, *Set);
}

FString UPtBallSetData::MeshPath(const FString& Set, const FString& ModelId)
{
	return FString::Printf(TEXT("/Game/PoolTool/Balls/%s/SM_%s.SM_%s"), *Set, *ModelId, *ModelId);
}

FString APtBallActor::GetContactShadowMaterialPath()
{
	return ShadowMaterialPath;
}

APtBallActor::APtBallActor()
{
	PrimaryActorTick.bCanEverTick = false;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent->SetMobility(EComponentMobility::Movable);
	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	Mesh->SetupAttachment(RootComponent);
	Mesh->SetMobility(EComponentMobility::Movable);
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetGenerateOverlapEvents(false);
	Mesh->SetCanEverAffectNavigation(false);

	// D4: the contact shadow, a flat disc in world space under the ball (PtPocketShadow.h).
	ContactShadow = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("ContactShadow"));
	ContactShadow->SetupAttachment(RootComponent);
	ContactShadow->SetMobility(EComponentMobility::Movable);
	ContactShadow->SetUsingAbsoluteLocation(true);
	ContactShadow->SetUsingAbsoluteRotation(true);
	ContactShadow->SetUsingAbsoluteScale(true);
	ContactShadow->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	ContactShadow->SetGenerateOverlapEvents(false);
	ContactShadow->SetCanEverAffectNavigation(false);
	ContactShadow->SetCastShadow(false);
	ContactShadow->SetVisibility(false);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Plane(EnginePlane);
	if (Plane.Succeeded())
	{
		ContactShadow->SetStaticMesh(Plane.Object);
	}
}

void APtBallActor::SetUpContactShadow()
{
	// Not in PostInitializeComponents: a world that was not initialised for play (the
	// automation tests') never calls it. SetBall, which every spawn is followed by, does this.
	if (bShadowSetUp)
	{
		return;
	}
	bShadowSetUp = true;
	if (RootComponent != nullptr)
	{
		RootComponent->TransformUpdated.AddUObject(this, &APtBallActor::OnBallMoved);
	}
	if (UMaterialInterface* Parent = Cast<UMaterialInterface>(PtTableMaterials::LoadIfExists(ShadowMaterialPath)))
	{
		ShadowMaterial = UMaterialInstanceDynamic::Create(Parent, this);
		ContactShadow->SetMaterial(0, ShadowMaterial);
	}
	else
	{
		static bool bWarned = false;
		if (!bWarned)
		{
			bWarned = true;
			PtTableMaterials::LogMissing(FString::Printf(TEXT("[Table] %s is missing (run ue\\tools\\rebuild_assets.ps1): balls have no contact shadow"), ShadowMaterialPath));
		}
	}
}

void APtBallActor::OnBallMoved(USceneComponent* /*Updated*/, EUpdateTransformFlags /*Flags*/, ETeleportType /*Teleport*/)
{
	UpdateContactShadow();
}

void APtBallActor::HideContactShadow()
{
	bShadowVisible = false;
	ShadowStrength = 0.0f;
	if (ContactShadow != nullptr && ContactShadow->IsVisible())
	{
		ContactShadow->SetVisibility(false);
	}
}

void APtBallActor::UpdateContactShadow()
{
	const UPtTableSubsystem* Tables = GetWorld() != nullptr ? GetWorld()->GetSubsystem<UPtTableSubsystem>() : nullptr;
	const PtPocket::FShadowScene* Scene = Tables != nullptr ? Tables->GetShadowScene() : nullptr;
	if (Scene == nullptr || ShadowMaterial == nullptr || ContactShadow->GetStaticMesh() == nullptr || RadiusCm <= 0.0)
	{
		HideContactShadow();
		return;
	}
	const PtPocket::FContactShadow Shadow = PtPocket::ComputeContactShadow(*Scene, GetActorLocation(), RadiusCm);
	if (!Shadow.bVisible)
	{
		HideContactShadow();
		return;
	}
	// A ball rolling on the cloth only slides its disc: scale and strength change with height.
	const bool bResize = !bShadowVisible || !FMath::IsNearlyEqual(Shadow.Radius, ShadowRadius, 1e-4);
	const bool bFade = !bShadowVisible || !FMath::IsNearlyEqual(Shadow.Strength, ShadowStrength, 1e-4f);
	bShadowVisible = true;
	ShadowStrength = Shadow.Strength;
	ShadowRadius = Shadow.Radius;
	// The engine's plane is 100 x 100 cm.
	ContactShadow->SetWorldLocation(Shadow.Location);
	if (bResize)
	{
		ContactShadow->SetWorldScale3D(FVector(Shadow.Radius * 2.0 / 100.0, Shadow.Radius * 2.0 / 100.0, 1.0));
	}
	if (bFade)
	{
		ShadowMaterial->SetScalarParameterValue(TEXT("Strength"), Shadow.Strength);
	}
	if (!ContactShadow->IsVisible())
	{
		ContactShadow->SetVisibility(true);
	}
}

UStaticMesh* APtBallActor::FindModel(const FString& Set, const FString& Id)
{
	if (UPtBallSetData* Data = Cast<UPtBallSetData>(PtTableMaterials::LoadIfExists(UPtBallSetData::AssetPath(Set))))
	{
		if (const TSoftObjectPtr<UStaticMesh>* Found = Data->Models.Find(Id))
		{
			if (UStaticMesh* Model = Found->LoadSynchronous())
			{
				return Model;
			}
		}
	}
	if (UStaticMesh* Model = Cast<UStaticMesh>(PtTableMaterials::LoadIfExists(UPtBallSetData::MeshPath(Set, Id))))
	{
		return Model;
	}
	const FString Base = WithoutNumberSuffix(Id);
	if (Base != Id)
	{
		return Cast<UStaticMesh>(PtTableMaterials::LoadIfExists(UPtBallSetData::MeshPath(Set, Base)));
	}
	return nullptr;
}

FLinearColor APtBallActor::StandInColor(const FString& Id)
{
	const FString Base = WithoutNumberSuffix(Id);
	if (Base == TEXT("cue") || Base == TEXT("white"))
	{
		return Srgb(240, 238, 230);
	}
	if (Base == TEXT("yellow"))
	{
		return Srgb(235, 190, 30);
	}
	if (Base == TEXT("red"))
	{
		return Srgb(190, 25, 25);
	}
	if (Base == TEXT("green"))
	{
		return Srgb(20, 110, 50);
	}
	if (Base == TEXT("brown"))
	{
		return Srgb(110, 60, 25);
	}
	if (Base == TEXT("blue"))
	{
		return Srgb(25, 60, 170);
	}
	if (Base == TEXT("pink"))
	{
		return Srgb(235, 130, 160);
	}
	if (Base == TEXT("black"))
	{
		return Srgb(15, 15, 15);
	}
	if (Base.IsNumeric())
	{
		// Pool balls: 1..8 solids, 9..15 the colours of 1..7.
		static const FLinearColor Pool[8] = {Srgb(235, 190, 30), Srgb(25, 60, 170), Srgb(190, 25, 25), Srgb(90, 40, 140),
			Srgb(235, 110, 20), Srgb(20, 110, 50), Srgb(110, 25, 30), Srgb(15, 15, 15)};
		const int32 Number = FCString::Atoi(*Base);
		if (Number >= 1 && Number <= 15)
		{
			return Pool[Number <= 8 ? Number - 1 : Number - 9];
		}
	}
	return Srgb(200, 200, 200);
}

void APtBallActor::SetBall(const FString& InBallId, const TOptional<FString>& InBallSet, double RadiusMetres)
{
	SetUpContactShadow();
	BallId = InBallId;
	BallSet = InBallSet;
	RadiusCm = RadiusMetres * PoolToolCore::CentimetresPerMetre;

	const FString Set = BallSet.IsSet() ? *BallSet : FString(FallbackSet);
	const FString ModelId = BallSet.IsSet() ? BallId : FString(FallbackId);
	UStaticMesh* Model = FindModel(Set, ModelId);
	bHasModel = Model != nullptr;
	double ModelRadius = EngineSphereRadius;
	if (bHasModel)
	{
		Mesh->SetStaticMesh(Model);
		Mesh->EmptyOverrideMaterials();
		// pooltool scales the model so that its x extent is the ball's diameter.
		ModelRadius = FMath::Max(Model->GetBounds().BoxExtent.X, 1e-3);
	}
	else
	{
		static bool bWarned = false;
		if (!bWarned)
		{
			bWarned = true;
			PtTableMaterials::LogMissing(FString::Printf(TEXT("[Table] ball model %s/%s is missing (run ue\\tools\\rebuild_assets.ps1): balls are plain spheres"), *Set, *ModelId));
		}
		Mesh->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, EngineSphere));
		Mesh->SetMaterial(0, PtTableMaterials::Make(this, FPtSurfaceLook::Paint(StandInColor(BallId), 0.2f)));
	}
	Mesh->SetRelativeScale3D(FVector(RadiusCm / ModelRadius));
	Mesh->SetRelativeRotation(OrientationFor(BallId));
	UpdateContactShadow();
}

void APtBallActor::SetOnTable(bool bInOnTable)
{
	bOnTable = bInOnTable;
	SetActorHiddenInGame(!bInOnTable);
}
