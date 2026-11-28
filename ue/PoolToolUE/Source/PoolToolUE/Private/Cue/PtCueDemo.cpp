// Owner: C4 (cue and cue collision).

#include "Cue/PtCueDemo.h"

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/PtLog.h"
#include "Core/PtUnits.h"
#include "Cue/PtCueActor.h"
#include "Cue/PtCueSubsystem.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/CommandLine.h"
#include "Mock/PtMockLink.h"
#include "Table/PtBallActor.h"
#include "Table/PtTableActor.h"
#include "Table/PtTableSubsystem.h"

namespace PtCueDemo
{
	AStaticMeshActor* SpawnShape(UWorld& World, const TCHAR* Shape, const FVector& Location, const FVector& Scale, const FLinearColor& Colour,
		const FRotator& Rotation = FRotator::ZeroRotator)
	{
		UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, Shape);
		UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
		if (Mesh == nullptr)
		{
			return nullptr;
		}
		AStaticMeshActor* Actor = World.SpawnActor<AStaticMeshActor>(Location, Rotation);
		if (Actor == nullptr)
		{
			return nullptr;
		}
		UStaticMeshComponent* Component = Actor->GetStaticMeshComponent();
		Component->SetMobility(EComponentMobility::Movable);
		Component->SetStaticMesh(Mesh);
		Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Actor->SetActorScale3D(Scale);
		if (Base != nullptr)
		{
			UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(Base, Actor);
			Material->SetVectorParameterValue(TEXT("Color"), Colour);
			Component->SetMaterial(0, Material);
		}
		return Actor;
	}

	bool ShowsSomething(const AActor* Actor)
	{
		return Actor != nullptr && Actor->FindComponentByClass<UMeshComponent>() != nullptr;
	}
}

bool UPtCueDemoSubsystem::DoesSupportWorldType(EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UPtCueDemoSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	FString Demo;
	if (!InWorld.IsGameWorld() || !FParse::Value(FCommandLine::Get(), TEXT("-PtDemo="), Demo) || Demo != TEXT("Cue"))
	{
		return;
	}

	// The table of the mock welcome (the seven-foot pool table), never a server.
	FPtMockLink Link;
	Link.SetAutoFlush(false);
	Link.Connect(FPtLinkOptions());
	Link.Flush();
	if (!Link.GetWelcome().IsSet() || !Link.GetWelcome()->TableGeometries.IsSet() ||
		!Link.GetWelcome()->TableGeometries->Contains(TEXT("SEVEN_FOOT_SHOWOOD")))
	{
		UE_LOG(LogPoolTool, Error, TEXT("[Cue] demo: no table geometry in the mock welcome"));
		return;
	}
	const FPtTableGeometry& Geometry = Link.GetWelcome()->TableGeometries->FindChecked(TEXT("SEVEN_FOOT_SHOWOOD"));

	UPtTableSubsystem* Tables = InWorld.GetSubsystem<UPtTableSubsystem>();
	UPtCueSubsystem* Cues = InWorld.GetSubsystem<UPtCueSubsystem>();
	if (Tables == nullptr || Cues == nullptr)
	{
		return;
	}
	Tables->SpawnTable(TEXT("SEVEN_FOOT_SHOWOOD"), Geometry);

	const double R = 0.028575;
	const auto MakeBall = [R](const TCHAR* Id, double X, double Y)
	{
		FPtBall Ball;
		Ball.Id = Id;
		Ball.Pos = {X, Y, R};
		Ball.Radius = R;
		return Ball;
	};
	// The cue ball near the head rail with a ball close behind it, to the side of the line of
	// the cue (it may or may not block), and two balls ahead.
	TArray<FPtBall> Balls = {
		MakeBall(TEXT("cue"), 0.42, 0.34),
		MakeBall(TEXT("1"), 0.60, 0.95),
		MakeBall(TEXT("9"), 0.48, 1.12),
		MakeBall(TEXT("3"), 0.52, 0.22),
	};
	Tables->SyncBalls(Balls);
	AddStandIns(InWorld);

	// Aim toward the ball ahead with right-hand side spin, a little top, and an elevation
	// above what the head rail and the ball behind need.
	FPtStroke Stroke;
	Stroke.V0 = 3.0;
	Stroke.A = -0.35;
	Stroke.B = 0.20;
	Stroke.CueBall = TEXT("cue");
	const FVector CueBall = PtUnits::ToUnrealLocation(Balls[0].Pos);
	const double Dx = Balls[1].Pos.X - Balls[0].Pos.X;
	const double Dy = Balls[1].Pos.Y - Balls[0].Pos.Y;
	Stroke.PhiDegrees = FMath::RadiansToDegrees(FMath::Atan2(Dy, Dx));
	const double Minimum = Cues->GetMinimumElevation(Stroke, CueBall);
	Stroke.ThetaDegrees = FMath::Max(14.0, Minimum + 4.0);
	UE_LOG(LogPoolTool, Log, TEXT("[Cue] demo: phi %.1f, theta %.1f (minimum %.2f), a %.2f, b %.2f"), Stroke.PhiDegrees, Stroke.ThetaDegrees,
		Minimum, Stroke.A, Stroke.B);
	Cues->SetStroke(Stroke, CueBall, R * 100.0);

	AddCamera(InWorld, CueBall, PtUnits::YawFromPhi(Stroke.PhiDegrees));
	UE_LOG(LogPoolTool, Log, TEXT("[Cue] demo ready"));
}

void UPtCueDemoSubsystem::AddStandIns(UWorld& World)
{
	UPtTableSubsystem* Tables = World.GetSubsystem<UPtTableSubsystem>();
	const TOptional<FPtTableGeometry>& Geometry = Tables->GetGeometry();
	if (!Geometry.IsSet())
	{
		return;
	}
	const double W = Geometry->W * 100.0; // pooltool x, Unreal Y
	const double L = Geometry->L * 100.0; // pooltool y, Unreal X

	if (!PtCueDemo::ShowsSomething(Tables->GetTable()))
	{
		const FLinearColor Cloth(0.005f, 0.03f, 0.12f);
		const FLinearColor Wood(0.05f, 0.02f, 0.008f);
		// BasicShapes/Plane is 100 x 100 cm, BasicShapes/Cube 100 cm on a side.
		if (AActor* Actor = PtCueDemo::SpawnShape(World, TEXT("/Engine/BasicShapes/Plane.Plane"), FVector(0.5 * L, 0.5 * W, 0.0), FVector(L / 100.0, W / 100.0, 1.0), Cloth))
		{
			Props.Add(Actor);
		}
		const double Rail = 9.0;
		const double Top = 3.7;
		const struct
		{
			FVector Centre;
			FVector Size;
		} Rails[] = {
			{FVector(-0.5 * Rail, 0.5 * W, 0.5 * Top), FVector(Rail, W + 2.0 * Rail, Top)},
			{FVector(L + 0.5 * Rail, 0.5 * W, 0.5 * Top), FVector(Rail, W + 2.0 * Rail, Top)},
			{FVector(0.5 * L, -0.5 * Rail, 0.5 * Top), FVector(L, Rail, Top)},
			{FVector(0.5 * L, W + 0.5 * Rail, 0.5 * Top), FVector(L, Rail, Top)},
		};
		for (const auto& Entry : Rails)
		{
			if (AActor* Actor = PtCueDemo::SpawnShape(World, TEXT("/Engine/BasicShapes/Cube.Cube"), Entry.Centre, Entry.Size / 100.0, Wood))
			{
				Props.Add(Actor);
			}
		}
	}

	const auto ColourOf = [](const FString& Id) -> FLinearColor
	{
		if (Id == TEXT("cue"))
		{
			return FLinearColor(0.9f, 0.9f, 0.85f);
		}
		if (Id == TEXT("1"))
		{
			return FLinearColor(0.95f, 0.55f, 0.05f);
		}
		if (Id == TEXT("9"))
		{
			return FLinearColor(0.45f, 0.20f, 0.65f);
		}
		return FLinearColor(0.85f, 0.75f, 0.15f);
	};
	for (const APtBallActor* Ball : Tables->GetBalls())
	{
		if (Ball == nullptr || PtCueDemo::ShowsSomething(Ball))
		{
			continue;
		}
		const double Scale = 2.0 * Ball->GetRadiusCm() / 100.0;
		if (AActor* Actor = PtCueDemo::SpawnShape(World, TEXT("/Engine/BasicShapes/Sphere.Sphere"), Ball->GetActorLocation(), FVector(Scale), ColourOf(Ball->GetBallId())))
		{
			Props.Add(Actor);
		}
	}
}

void UPtCueDemoSubsystem::AddCamera(UWorld& World, const FVector& CueBall, double AimYawDegrees)
{
	const FVector Aim = FRotator(0.0, AimYawDegrees, 0.0).Vector();
	const FVector Left = FRotator(0.0, AimYawDegrees - 90.0, 0.0).Vector();
	// Default: from the side, the whole cue in view. -PtCueView=front looks across the ball at the
	// aim line instead, so the contact point and the balls ahead show.
	FVector Position = CueBall + Aim * 20.0 + Left * 120.0 + FVector(0.0, 0.0, 55.0);
	FVector Target = CueBall - Aim * 45.0 + FVector(0.0, 0.0, 6.0);
	FString View;
	if (FParse::Value(FCommandLine::Get(), TEXT("-PtCueView="), View) && View == TEXT("front"))
	{
		Position = CueBall + Aim * 75.0 + Left * 45.0 + FVector(0.0, 0.0, 28.0);
		Target = CueBall - Aim * 12.0 + FVector(0.0, 0.0, 5.0);
	}
	ACameraActor* Camera = World.SpawnActor<ACameraActor>(Position, (Target - Position).Rotation());
	if (Camera == nullptr)
	{
		return;
	}
	Camera->GetCameraComponent()->SetFieldOfView(52.0f);
	Props.Add(Camera);
	if (APlayerController* Controller = World.GetFirstPlayerController())
	{
		Controller->SetViewTarget(Camera);
	}
	else
	{
		UE_LOG(LogPoolTool, Warning, TEXT("[Cue] demo: no player controller, the default camera stays"));
	}
}
