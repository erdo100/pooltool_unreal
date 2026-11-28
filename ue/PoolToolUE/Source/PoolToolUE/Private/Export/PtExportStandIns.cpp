// Owner: C14 (frame export). See PtExportStandIns.h.

#include "Export/PtExportStandIns.h"

#include "Components/PrimitiveComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/PtLog.h"
#include "Core/PtUnits.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Playback/PtPlaybackSubsystem.h"
#include "Table/PtBallActor.h"

namespace PtExportStandInDetail
{
	const TCHAR* const CubePath = TEXT("/Engine/BasicShapes/Cube.Cube");
	const TCHAR* const SpherePath = TEXT("/Engine/BasicShapes/Sphere.Sphere");
	const TCHAR* const CylinderPath = TEXT("/Engine/BasicShapes/Cylinder.Cylinder");
	const TCHAR* const MaterialPath = TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial");
	/** The basic shapes are 100 cm across. */
	constexpr double ShapeSizeCm = 100.0;

	bool HasPrimitive(const AActor& Actor)
	{
		return Actor.FindComponentByClass<UPrimitiveComponent>() != nullptr;
	}

	/** A basic shape on Actor, placed in world space: Centre and Size in cm. */
	void AddShape(AActor& Actor, const TCHAR* MeshPath, const FVector& Centre, const FVector& Size, const FLinearColor& Colour,
		float Roughness)
	{
		UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, MeshPath);
		if (Mesh == nullptr)
		{
			UE_LOG(LogPoolTool, Warning, TEXT("[Export] stand-in mesh %s is missing"), MeshPath);
			return;
		}
		UStaticMeshComponent* Component = NewObject<UStaticMeshComponent>(&Actor, NAME_None, RF_Transient);
		Component->SetMobility(EComponentMobility::Movable);
		Component->SetStaticMesh(Mesh);
		Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		if (USceneComponent* Root = Actor.GetRootComponent())
		{
			Component->SetupAttachment(Root);
		}
		else
		{
			Actor.SetRootComponent(Component);
		}
		if (UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, MaterialPath))
		{
			UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(Base, Component);
			Material->SetVectorParameterValue(TEXT("Color"), Colour);
			Material->SetScalarParameterValue(TEXT("Roughness"), Roughness);
			Component->SetMaterial(0, Material);
		}
		Component->RegisterComponent();
		Actor.AddInstanceComponent(Component);
		Component->SetWorldLocationAndRotation(Centre, FQuat::Identity);
		Component->SetWorldScale3D(Size / ShapeSizeCm);
	}

	/** A box between two corners (cm). */
	void AddBox(AActor& Actor, const FVector& Min, const FVector& Max, const FLinearColor& Colour, float Roughness)
	{
		AddShape(Actor, CubePath, (Min + Max) * 0.5, (Max - Min).GetAbs(), Colour, Roughness);
	}

	void DressTable(AActor& Table, const FPtTableGeometry& Geometry)
	{
		constexpr double Cm = PoolToolCore::CentimetresPerMetre;
		// pooltool x runs along Unreal Y, y along Unreal X (CONTRACT.md 4.4).
		const double SurfaceX = Geometry.L * Cm;
		const double SurfaceY = Geometry.W * Cm;
		const FPtTableBox& Box = Geometry.Box;
		const bool bBox = Box.XMax > Box.XMin && Box.YMax > Box.YMin;
		const double MinX = bBox ? Box.YMin * Cm : -15.0;
		const double MaxX = bBox ? Box.YMax * Cm : SurfaceX + 15.0;
		const double MinY = bBox ? Box.XMin * Cm : -15.0;
		const double MaxY = bBox ? Box.XMax * Cm : SurfaceY + 15.0;
		const double Top = bBox && Box.Top > 0.0 ? Box.Top * Cm : 4.0;

		// A5's carom colours are design values (sRGB, as in the mockups): convert them to linear light.
		auto FromSrgb = [](const FPtRgb& Rgb)
		{
			return FLinearColor(FColor(static_cast<uint8>(FMath::Clamp(Rgb.R, 0.0, 1.0) * 255.0 + 0.5),
				static_cast<uint8>(FMath::Clamp(Rgb.G, 0.0, 1.0) * 255.0 + 0.5), static_cast<uint8>(FMath::Clamp(Rgb.B, 0.0, 1.0) * 255.0 + 0.5)));
		};
		const FLinearColor Cloth = Geometry.Carom.IsSet() ? FromSrgb(Geometry.Carom->Cloth) : FLinearColor(0.02f, 0.16f, 0.24f);
		const FLinearColor Rail = Geometry.Carom.IsSet() ? FromSrgb(Geometry.Carom->Rail) : FLinearColor(0.16f, 0.07f, 0.03f);

		AddBox(Table, FVector(0.0, 0.0, -3.0), FVector(SurfaceX, SurfaceY, 0.0), Cloth, 0.9f);
		// Rails around the playing surface up to the rail top, and the body below.
		AddBox(Table, FVector(MinX, MinY, -8.0), FVector(0.0, MaxY, Top), Rail, 0.5f);
		AddBox(Table, FVector(SurfaceX, MinY, -8.0), FVector(MaxX, MaxY, Top), Rail, 0.5f);
		AddBox(Table, FVector(0.0, MinY, -8.0), FVector(SurfaceX, 0.0, Top), Rail, 0.5f);
		AddBox(Table, FVector(0.0, SurfaceY, -8.0), FVector(SurfaceX, MaxY, Top), Rail, 0.5f);
		AddBox(Table, FVector(MinX, MinY, -24.0), FVector(MaxX, MaxY, -8.0), Rail * 0.6f, 0.6f);
		for (const FPtPocket& Pocket : Geometry.Pockets)
		{
			// Pocket centres lie at or beyond the cushion line, under the stand-in rails: a black disc on top.
			FVector Centre = PtUnits::ToUnrealLocation(Pocket.Center);
			Centre.Z = Top + 0.05;
			const double Diameter = 2.0 * Pocket.Radius * Cm;
			AddShape(Table, CylinderPath, Centre, FVector(Diameter, Diameter, 0.1), FLinearColor(0.005f, 0.005f, 0.005f), 0.9f);
		}
	}
}

void FPtExportStandIns::DressScene(AActor* Table, const FPtTableGeometry& Geometry, const TMap<FString, TWeakObjectPtr<AActor>>& InBalls)
{
	using namespace PtExportStandInDetail;
	if (Table != nullptr && !HasPrimitive(*Table))
	{
		UE_LOG(LogPoolTool, Warning, TEXT("[Export] the table has no mesh (C3 not built yet): drawing a stand-in"));
		DressTable(*Table, Geometry);
	}
	bool bWarned = false;
	for (const TPair<FString, TWeakObjectPtr<AActor>>& Entry : InBalls)
	{
		AActor* Ball = Entry.Value.Get();
		if (Ball == nullptr || HasPrimitive(*Ball))
		{
			continue;
		}
		if (!bWarned)
		{
			UE_LOG(LogPoolTool, Warning, TEXT("[Export] the balls have no mesh (C3 not built yet): drawing stand-ins"));
			bWarned = true;
		}
		const APtBallActor* PtBall = Cast<APtBallActor>(Ball);
		const double Diameter = 2.0 * (PtBall != nullptr ? PtBall->GetRadiusCm() : 2.8575);
		AddShape(*Ball, SpherePath, Ball->GetActorLocation(), FVector(Diameter), BallColour(Entry.Key), 0.2f);
	}
}

void FPtExportStandIns::CheckPlayer(UPtPlaybackSubsystem& Playback, const TSharedPtr<const FPtTrajectory>& InTrajectory,
	const TMap<FString, TWeakObjectPtr<AActor>>& InBalls)
{
	Trajectory = InTrajectory;
	Balls.Reset();
	bPlaceBalls = false;
	if (!Trajectory.IsValid())
	{
		return;
	}
	// The middle of the shot, not its end: a Seek to the end fires the player's OnFinished,
	// which belongs to the last frame.
	const double Middle = Trajectory->GetEndTime() * 0.5;
	int32 Probe = INDEX_NONE;
	double Farthest = 0.5; // cm: a ball that moves less than this does not tell
	for (const TPair<FString, TWeakObjectPtr<AActor>>& Entry : InBalls)
	{
		FBall Ball;
		Ball.Actor = Entry.Value;
		Ball.Index = Trajectory->FindBall(Entry.Key);
		if (Ball.Index == INDEX_NONE || !Ball.Actor.IsValid())
		{
			continue;
		}
		Ball.Start = Ball.Actor->GetActorQuat();
		const double Moved = FVector::Dist(Trajectory->Sample(Ball.Index, 0.0).Location, Trajectory->Sample(Ball.Index, Middle).Location);
		if (Moved > Farthest)
		{
			Farthest = Moved;
			Probe = Balls.Num();
		}
		Balls.Add(Ball);
	}
	if (Probe == INDEX_NONE)
	{
		return; // nothing moves: every frame is the start position, which C3 already set
	}
	const FBall& Ball = Balls[Probe];
	Playback.Seek(Middle);
	const double Miss = FVector::Dist(Ball.Actor->GetActorLocation(), Trajectory->Sample(Ball.Index, Middle).Location);
	Playback.Seek(0.0);
	if (Miss > 0.5)
	{
		bPlaceBalls = true;
		UE_LOG(LogPoolTool, Warning, TEXT("[Export] the player does not move the balls (C2 not built yet): placing them from the trajectory"));
	}
}

void FPtExportStandIns::Apply(double Time) const
{
	if (!bPlaceBalls || !Trajectory.IsValid())
	{
		return;
	}
	for (const FBall& Ball : Balls)
	{
		AActor* Actor = Ball.Actor.Get();
		if (Actor == nullptr)
		{
			continue;
		}
		const FPtBallPose Pose = Trajectory->Sample(Ball.Index, Time);
		Actor->SetActorLocationAndRotation(Pose.Location, PtUnits::WorldRotation(Pose.Rotation, Ball.Start));
		if (APtBallActor* PtBall = Cast<APtBallActor>(Actor))
		{
			PtBall->SetOnTable(Pose.bVisible);
		}
		else
		{
			Actor->SetActorHiddenInGame(!Pose.bVisible);
		}
	}
}

void FPtExportStandIns::FramingView(const FPtTableGeometry& Geometry, int32 Width, int32 Height, FTransform& OutView, float& OutFovDegrees)
{
	constexpr double Cm = PoolToolCore::CentimetresPerMetre;
	const FPtTableBox& Box = Geometry.Box;
	const bool bBox = Box.XMax > Box.XMin && Box.YMax > Box.YMin;
	const double MinX = bBox ? Box.YMin * Cm : 0.0;
	const double MaxX = bBox ? Box.YMax * Cm : FMath::Max(Geometry.L * Cm, 100.0);
	const double MinY = bBox ? Box.XMin * Cm : 0.0;
	const double MaxY = bBox ? Box.XMax * Cm : FMath::Max(Geometry.W * Cm, 50.0);
	const double Top = bBox ? FMath::Max(Box.Top * Cm, 0.0) : 5.0;
	const FVector Centre((MinX + MaxX) * 0.5, (MinY + MaxY) * 0.5, 0.0);

	const double Aspect = static_cast<double>(FMath::Max(Width, 1)) / FMath::Max(Height, 1);
	const double TanHalfV = FMath::Tan(FMath::DegreesToRadians(15.0)); // pooltool's 30 degrees vertical
	const double TanHalfH = TanHalfV * Aspect;
	const FRotator Rotation(-50.0, 0.0, 0.0); // from behind the head rail (Unreal -X), looking down
	const FVector Forward = Rotation.Vector();

	TArray<FVector, TInlineAllocator<8>> Corners;
	for (const double X : {MinX, MaxX})
	{
		for (const double Y : {MinY, MaxY})
		{
			for (const double Z : {-8.0, Top})
			{
				Corners.Emplace(X, Y, Z);
			}
		}
	}
	// The smallest distance at which every corner is inside 92 % of the frame.
	auto Fits = [&](double Distance)
	{
		const FVector Eye = Centre - Forward * Distance;
		for (const FVector& Corner : Corners)
		{
			const FVector Local = Rotation.UnrotateVector(Corner - Eye); // X forward, Y right, Z up
			if (Local.X <= 1.0 || FMath::Abs(Local.Y) > 0.92 * Local.X * TanHalfH || FMath::Abs(Local.Z) > 0.92 * Local.X * TanHalfV)
			{
				return false;
			}
		}
		return true;
	};
	double Near = 10.0;
	double Far = 5000.0;
	for (int32 Step = 0; Step < 40; ++Step)
	{
		const double Mid = 0.5 * (Near + Far);
		(Fits(Mid) ? Far : Near) = Mid;
	}
	OutView = FTransform(Rotation.Quaternion(), Centre - Forward * Far);
	OutFovDegrees = static_cast<float>(FMath::RadiansToDegrees(2.0 * FMath::Atan(TanHalfH)));
}

FLinearColor FPtExportStandIns::BallColour(const FString& BallId)
{
	const FString Id = BallId.ToLower();
	if (Id == TEXT("cue") || Id.StartsWith(TEXT("white")))
	{
		return FLinearColor(0.85f, 0.85f, 0.80f);
	}
	struct FNamed
	{
		const TCHAR* Prefix;
		FLinearColor Colour;
	};
	static const FNamed Named[] = {
		{TEXT("yellow"), FLinearColor(0.80f, 0.60f, 0.05f)},
		{TEXT("red"), FLinearColor(0.60f, 0.03f, 0.03f)},
		{TEXT("green"), FLinearColor(0.02f, 0.30f, 0.10f)},
		{TEXT("brown"), FLinearColor(0.25f, 0.10f, 0.04f)},
		{TEXT("blue"), FLinearColor(0.03f, 0.08f, 0.50f)},
		{TEXT("pink"), FLinearColor(0.85f, 0.35f, 0.45f)},
		{TEXT("black"), FLinearColor(0.01f, 0.01f, 0.01f)},
	};
	for (const FNamed& Entry : Named)
	{
		if (Id.StartsWith(Entry.Prefix))
		{
			return Entry.Colour;
		}
	}
	if (Id.IsNumeric())
	{
		// Pool: 1 yellow, 2 blue, 3 red, 4 violet, 5 orange, 6 green, 7 maroon, 8 black; 9 to 15 as 1 to 7.
		static const FLinearColor Pool[] = {
			FLinearColor(0.80f, 0.60f, 0.05f), FLinearColor(0.03f, 0.08f, 0.50f), FLinearColor(0.60f, 0.03f, 0.03f),
			FLinearColor(0.25f, 0.05f, 0.40f), FLinearColor(0.85f, 0.25f, 0.02f), FLinearColor(0.02f, 0.30f, 0.10f),
			FLinearColor(0.30f, 0.03f, 0.03f), FLinearColor(0.01f, 0.01f, 0.01f)};
		const int32 Number = FCString::Atoi(*Id);
		if (Number >= 1)
		{
			return Number == 8 ? Pool[7] : Pool[(Number - 1) % 8 % 7];
		}
	}
	return FLinearColor(0.5f, 0.5f, 0.5f);
}
