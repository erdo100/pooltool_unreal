// Owner: C5 (cameras). The demo behind -PtDemo=Camera: a placeholder table with a few
// balls and a cue, seen through the camera subsystem.
//
//   -PtDemo=Camera                      orbit view (the default view of the table)
//   -PtDemo=Camera -PtCameraDemo=Aim    over the cue ball along the aim
//   -PtDemo=Camera -PtCameraDemo=Top    straight down
//   -PtDemo=Camera -PtCameraDemo=Free   free flight pose
//   -PtDemo=Camera -PtCameraDemo=Fixed  a protocol camera
//   -PtDemo=Camera -PtCameraDemo=Cycle  every mode in turn, 3 s each (also slots)

#include "Camera/PtCameraSubsystem.h"

#include "Camera/CameraActor.h"
#include "Core/PtLog.h"
#include "Core/PtUnits.h"
#include "Engine/Engine.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace
{
	constexpr double TableW = 1.0;
	constexpr double TableL = 2.0;
	constexpr double BallRadius = 0.02858;

	AStaticMeshActor* SpawnPiece(UWorld& World, const TCHAR* MeshPath, const FVector& Location, const FRotator& Rotation, const FVector& Scale, const FLinearColor& Colour)
	{
		AStaticMeshActor* Actor = World.SpawnActor<AStaticMeshActor>(Location, Rotation);
		if (Actor == nullptr)
		{
			return nullptr;
		}
		UStaticMeshComponent* Component = Actor->GetStaticMeshComponent();
		Component->SetMobility(EComponentMobility::Movable);
		if (UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, MeshPath))
		{
			Component->SetStaticMesh(Mesh);
		}
		else
		{
			UE_LOG(LogPoolTool, Warning, TEXT("[Camera] demo: %s is missing"), MeshPath);
		}
		if (UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial")))
		{
			UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(Base, Actor);
			Material->SetVectorParameterValue(TEXT("Color"), Colour);
			Component->SetMaterial(0, Material);
		}
		Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Actor->SetActorScale3D(Scale);
		return Actor;
	}

	const TCHAR* CubePath = TEXT("/Engine/BasicShapes/Cube.Cube");
	const TCHAR* SpherePath = TEXT("/Engine/BasicShapes/Sphere.Sphere");
	const TCHAR* CylinderPath = TEXT("/Engine/BasicShapes/Cylinder.Cylinder");

	FVector BallLocation(double X, double Y)
	{
		return PtUnits::ToUnrealLocation(PoolToolCore::PtVector{X, Y, BallRadius});
	}

	const TCHAR* ModeText(EPtCameraMode Mode)
	{
		switch (Mode)
		{
		case EPtCameraMode::Aim: return TEXT("Aim");
		case EPtCameraMode::Orbit: return TEXT("Orbit");
		case EPtCameraMode::Top: return TEXT("Top");
		case EPtCameraMode::Free: return TEXT("Free");
		default: return TEXT("Fixed");
		}
	}
}

void UPtCameraSubsystem::RunDemo(UWorld& InWorld, const FString& ModeName)
{
	using PoolToolCore::PtVector;

	// The table: cloth, four cushions and rails, 1 x 2 m, with its cloth at Z = 0.
	const FVector Centre = PtUnits::ToUnrealLocation(PtVector{TableW * 0.5, TableL * 0.5, 0.0});
	const FLinearColor Cloth(0.02f, 0.18f, 0.35f);
	const FLinearColor Wood(0.30f, 0.17f, 0.08f);
	SpawnPiece(InWorld, CubePath, Centre - FVector(0, 0, 1.0), FRotator::ZeroRotator, FVector(TableL + 0.0, TableW, 0.02), Cloth);
	const double Rail = 12.0;
	SpawnPiece(InWorld, CubePath, Centre + FVector(TableL * 50.0 + Rail * 0.5, 0, 2.0), FRotator::ZeroRotator, FVector(Rail / 100.0, TableW + 2 * Rail / 100.0, 0.05), Wood);
	SpawnPiece(InWorld, CubePath, Centre - FVector(TableL * 50.0 + Rail * 0.5, 0, -2.0), FRotator::ZeroRotator, FVector(Rail / 100.0, TableW + 2 * Rail / 100.0, 0.05), Wood);
	SpawnPiece(InWorld, CubePath, Centre + FVector(0, TableW * 50.0 + Rail * 0.5, 2.0), FRotator::ZeroRotator, FVector(TableL, Rail / 100.0, 0.05), Wood);
	SpawnPiece(InWorld, CubePath, Centre - FVector(0, TableW * 50.0 + Rail * 0.5, -2.0), FRotator::ZeroRotator, FVector(TableL, Rail / 100.0, 0.05), Wood);
	// Table body and legs, so the table does not float over the floor.
	SpawnPiece(InWorld, CubePath, Centre - FVector(0, 0, 14.0), FRotator::ZeroRotator, FVector(TableL + 0.3, TableW + 0.3, 0.2), Wood);

	// Balls: the cue ball, a ball to aim at and three more (blue, orange, violet, yellow).
	const double BallScale = BallRadius * 2.0;
	struct FBallSpec { double X; double Y; FLinearColor Colour; };
	const FBallSpec Balls[] = {
		{0.50, 0.55, FLinearColor(0.95f, 0.95f, 0.9f)},
		{0.62, 1.30, FLinearColor(0.95f, 0.8f, 0.1f)},
		{0.32, 1.45, FLinearColor(0.1f, 0.3f, 0.9f)},
		{0.74, 1.62, FLinearColor(0.95f, 0.45f, 0.05f)},
		{0.45, 1.75, FLinearColor(0.5f, 0.2f, 0.7f)},
	};
	for (const FBallSpec& Ball : Balls)
	{
		SpawnPiece(InWorld, SpherePath, BallLocation(Ball.X, Ball.Y), FRotator::ZeroRotator, FVector(BallScale), Ball.Colour);
	}

	// Aim: from the cue ball towards the yellow one.
	const double Phi = FMath::RadiansToDegrees(FMath::Atan2(Balls[1].Y - Balls[0].Y, Balls[1].X - Balls[0].X));
	const double AimYaw = PtUnits::YawFromPhi(Phi);
	const double ElevationDeg = 6.0;

	// A cue stick behind the cue ball, tip 4 mm off the ball, raised by the elevation.
	{
		const FVector Forward = FRotator(0.0, AimYaw, 0.0).Vector();
		const FVector BackUp = (-Forward * FMath::Cos(FMath::DegreesToRadians(ElevationDeg)) + FVector::UpVector * FMath::Sin(FMath::DegreesToRadians(ElevationDeg))).GetSafeNormal();
		const FVector Ball = BallLocation(Balls[0].X, Balls[0].Y);
		const FVector Tip = Ball + BackUp * (BallRadius * 100.0 + 0.4);
		const double Length = 140.0;
		SpawnPiece(InWorld, CylinderPath, Tip + BackUp * (Length * 0.5), FRotationMatrix::MakeFromZ(BackUp).Rotator(), FVector(0.026, 0.026, Length / 100.0), FLinearColor(0.85f, 0.7f, 0.45f));
	}

	FPtTableGeometry Table;
	Table.TableType = TEXT("BILLIARD");
	Table.W = TableW;
	Table.L = TableL;
	Table.Box.XMin = -Rail / 100.0;
	Table.Box.XMax = TableW + Rail / 100.0;
	Table.Box.YMin = -Rail / 100.0;
	Table.Box.YMax = TableL + Rail / 100.0;
	Table.Box.Top = 0.05;
	Table.Box.Floor = -0.7;
	ApplyDefaultView(Table);

	SetFocus(BallLocation(Balls[0].X, Balls[0].Y));
	SetCueElevation(static_cast<float>(ElevationDeg));
	SetAimYaw(AimYaw);
	Rigs[RigAim].Distance = 90.0;
	Rigs[RigAim].Theta = ElevationDeg + 8.0;

	// Orbit keeps the table's centre; the cycle starts there.
	Rigs[RigOrbit].Focus = TableCenter;
	SetMode(EPtCameraMode::Orbit);

	auto ShowMode = [this](const FString& Name)
	{
		if (Name.Equals(TEXT("Aim"), ESearchCase::IgnoreCase))
		{
			SetMode(EPtCameraMode::Aim);
		}
		else if (Name.Equals(TEXT("Top"), ESearchCase::IgnoreCase))
		{
			SetMode(EPtCameraMode::Top);
		}
		else if (Name.Equals(TEXT("Free"), ESearchCase::IgnoreCase))
		{
			SetMode(EPtCameraMode::Free);
			MoveFree(FVector(-40.0, -90.0, 70.0));
			Orbit(-25.0f, -18.0f);
		}
		else if (Name.Equals(TEXT("Fixed"), ESearchCase::IgnoreCase))
		{
			FPtCamera Protocol;
			Protocol.Position = PoolToolCore::PtVector{1.8, 0.2, 0.5};
			Protocol.LookAt = PoolToolCore::PtVector{0.5, 1.0, 0.0};
			Protocol.Fov = 60.0;
			ApplyCamera(Protocol);
		}
		else
		{
			SetMode(EPtCameraMode::Orbit);
		}
	};

	bDemoCycle = ModeName.Equals(TEXT("Cycle"), ESearchCase::IgnoreCase);
	if (bDemoCycle)
	{
		DemoTime = 0.0f;
		DemoStep = -1;
		DemoTickHandle = FTSTicker::GetCoreTicker().AddTicker(
			FTickerDelegate::CreateUObject(this, &UPtCameraSubsystem::TickDemo), 0.0f);
		TickDemo(0.0f);
	}
	else
	{
		ShowMode(ModeName);
		if (GEngine != nullptr)
		{
			GEngine->AddOnScreenDebugMessage(7001, 3600.0f, FColor(255, 214, 120), FString::Printf(TEXT("Camera mode: %s"), ModeText(GetMode())), true, FVector2D(1.6, 1.6));
		}
	}
	UE_LOG(LogPoolTool, Log, TEXT("[Camera] demo ready"));
}

bool UPtCameraSubsystem::TickDemo(float DeltaSeconds)
{
	DemoTime += DeltaSeconds;
	const int32 Step = FMath::FloorToInt(DemoTime / 3.0f);
	if (Step == DemoStep)
	{
		if (Mode == EPtCameraMode::Orbit)
		{
			Orbit(18.0f * DeltaSeconds, 0.0f); // slow turn around the table
		}
		return true;
	}
	DemoStep = Step;
	static const EPtCameraMode Order[] = {EPtCameraMode::Orbit, EPtCameraMode::Aim, EPtCameraMode::Top, EPtCameraMode::Free, EPtCameraMode::Fixed};
	const EPtCameraMode Next = Order[Step % UE_ARRAY_COUNT(Order)];
	if (Step % UE_ARRAY_COUNT(Order) == 0 && Step > 0)
	{
		LoadSlot(1); // back to the orbit view saved in the first round
	}
	else if (Next == EPtCameraMode::Free)
	{
		SetMode(EPtCameraMode::Free);
		MoveFree(FVector(-40.0, -90.0, 70.0));
		Orbit(-25.0f, -18.0f);
	}
	else if (Next == EPtCameraMode::Fixed)
	{
		FPtCamera Protocol;
		Protocol.Position = PoolToolCore::PtVector{1.8, 0.2, 0.5};
		Protocol.LookAt = PoolToolCore::PtVector{0.5, 1.0, 0.0};
		Protocol.Fov = 60.0;
		ApplyCamera(Protocol);
	}
	else
	{
		SetMode(Next);
		if (Next == EPtCameraMode::Orbit && Step == 0)
		{
			SaveSlot(1);
		}
	}
	if (GEngine != nullptr)
	{
		GEngine->AddOnScreenDebugMessage(7001, 3600.0f, FColor(255, 214, 120), FString::Printf(TEXT("Camera mode: %s"), ModeText(GetMode())), true, FVector2D(1.6, 1.6));
	}
	UE_LOG(LogPoolTool, Log, TEXT("[Camera] demo mode %s"), ModeText(GetMode()));
	return true;
}
