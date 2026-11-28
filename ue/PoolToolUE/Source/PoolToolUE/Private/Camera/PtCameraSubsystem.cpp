// Owner: C5 (cameras). See PtCameraSubsystem.h.
//
// The orbit rig follows pooltool/ani/camera/_camera.py: a fixation point, the camera at
// Distance from it on the sphere given by azimuth and zenith angle theta, looking at it.
// pooltool's phi (the direction the camera looks along) is Unreal's yaw through
// PtUnits::YawFromPhi (yaw = 90 - phi), so Rot = (pitch = -theta, yaw) and
// Position = Focus - Rot.Vector() * Distance.

#include "Camera/PtCameraSubsystem.h"

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Core/PtLog.h"
#include "Core/PtUnits.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Table/PtTableActor.h"
#include "Table/PtTableSubsystem.h"

namespace
{
	constexpr double MinDistanceCm = 15.0;
	constexpr double MaxDistanceCm = 3000.0;

	double NormalizeYaw(double Yaw)
	{
		return FRotator::NormalizeAxis(Yaw);
	}
}

float UPtCameraSubsystem::DefaultHorizontalFov(float AspectRatio)
{
	// pooltool's lens: 30 degrees vertical (46.5 horizontal at 1.6).
	const float Aspect = AspectRatio > 0.01f ? AspectRatio : 16.0f / 9.0f;
	return static_cast<float>(FMath::RadiansToDegrees(2.0 * FMath::Atan(FMath::Tan(FMath::DegreesToRadians(15.0)) * Aspect)));
}

void UPtCameraSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	SetDefaultRigs();
}

void UPtCameraSubsystem::Deinitialize()
{
	FTSTicker::GetCoreTicker().RemoveTicker(TickHandle);
	FTSTicker::GetCoreTicker().RemoveTicker(DemoTickHandle);
	TickHandle.Reset();
	DemoTickHandle.Reset();
	Super::Deinitialize();
}

void UPtCameraSubsystem::SetDefaultRigs()
{
	// A 1 x 2 m surface until a table is known; pooltool's "offcenter" view for orbit
	// (phi 56, theta 33), its aim view (theta 10, 2 m), the overhead looking along x so
	// the long side runs across a landscape screen.
	const FVector Centre = PtUnits::ToUnrealLocation(PoolToolCore::PtVector{0.5, 1.0, 0.0});
	TableCenter = Centre;
	Rigs[RigAim] = FRig{Centre, PtUnits::YawFromPhi(90.0), 10.0, 200.0};
	Rigs[RigOrbit] = FRig{Centre, PtUnits::YawFromPhi(56.0), 33.0, 230.0};
	Rigs[RigTop] = FRig{Centre, PtUnits::YawFromPhi(0.0), 90.0, 300.0};
}

int32 UPtCameraSubsystem::RigIndexFor(EPtCameraMode InMode)
{
	switch (InMode)
	{
	case EPtCameraMode::Aim: return RigAim;
	case EPtCameraMode::Orbit: return RigOrbit;
	case EPtCameraMode::Top: return RigTop;
	default: return INDEX_NONE;
	}
}

UPtCameraSubsystem::FRig* UPtCameraSubsystem::CurrentRig()
{
	const int32 Index = RigIndexFor(Mode);
	return Index == INDEX_NONE ? nullptr : &Rigs[Index];
}

const UPtCameraSubsystem::FRig* UPtCameraSubsystem::CurrentRig() const
{
	const int32 Index = RigIndexFor(Mode);
	return Index == INDEX_NONE ? nullptr : &Rigs[Index];
}

double UPtCameraSubsystem::MinTheta() const
{
	return Mode == EPtCameraMode::Aim ? MinAimTheta : 0.0;
}

void UPtCameraSubsystem::ClampRig(FRig& Rig, int32 Index) const
{
	Rig.Yaw = NormalizeYaw(Rig.Yaw);
	Rig.Distance = FMath::Clamp(Rig.Distance, MinDistanceCm, MaxDistanceCm);
	if (Index == RigTop)
	{
		Rig.Theta = 90.0;
	}
	else
	{
		Rig.Theta = FMath::Clamp(Rig.Theta, Index == RigAim ? MinAimTheta : 0.0, 90.0);
	}
}

FTransform UPtCameraSubsystem::RigTransform(const FRig& Rig) const
{
	const FRotator Rotation(-Rig.Theta, Rig.Yaw, 0.0);
	return FTransform(Rotation, Rig.Focus - Rotation.Vector() * Rig.Distance);
}

float UPtCameraSubsystem::CurrentAspect() const
{
	if (FixedAspect > 0.0f)
	{
		return FixedAspect;
	}
	if (const UWorld* World = GetWorld())
	{
		if (const UGameViewportClient* Client = World->GetGameViewport())
		{
			if (Client->Viewport != nullptr)
			{
				const FIntPoint Size = Client->Viewport->GetSizeXY();
				if (Size.X > 0 && Size.Y > 0)
				{
					return static_cast<float>(Size.X) / static_cast<float>(Size.Y);
				}
			}
		}
	}
	return 16.0f / 9.0f;
}

void UPtCameraSubsystem::RefreshFov()
{
	if (Camera == nullptr)
	{
		return;
	}
	UCameraComponent* Component = Camera->GetCameraComponent();
	const float Fov = ExplicitFov.IsSet() ? ExplicitFov.GetValue() : DefaultHorizontalFov(CurrentAspect());
	if (!FMath::IsNearlyEqual(Component->FieldOfView, Fov, 1e-4f))
	{
		Component->SetFieldOfView(Fov);
	}
	const bool bConstrain = FixedAspect > 0.0f;
	Component->bConstrainAspectRatio = bConstrain;
	if (bConstrain)
	{
		Component->SetAspectRatio(FixedAspect);
	}
}

void UPtCameraSubsystem::EnsureViewTarget()
{
	UWorld* World = GetWorld();
	if (Camera == nullptr || World == nullptr)
	{
		return;
	}
	APlayerController* Controller = World->GetFirstPlayerController();
	if (Controller != nullptr && Controller->GetViewTarget() != Camera)
	{
		Controller->bAutoManageActiveCameraTarget = false;
		Controller->SetViewTarget(Camera);
	}
}

bool UPtCameraSubsystem::Tick(float /*DeltaSeconds*/)
{
	if (Camera != nullptr)
	{
		RefreshFov();
		EnsureViewTarget();
		UpdateLampVisibility();
	}
	return true;
}

void UPtCameraSubsystem::UpdateLampVisibility()
{
	const UWorld* World = GetWorld();
	const UPtTableSubsystem* Tables = World != nullptr ? World->GetSubsystem<UPtTableSubsystem>() : nullptr;
	APtTableActor* Table = Tables != nullptr ? Tables->GetTable() : nullptr;
	if (Camera == nullptr || Table == nullptr || Table->GetLampCenter().IsZero())
	{
		return;
	}
	// The lamp's glowing side is its lowest part; a camera above it looks onto the lamp.
	const bool bAboveLamp = Camera->GetActorLocation().Z > Table->GetLampCenter().Z - 1.0;
	Table->SetLampVisible(!bAboveLamp);
}

void UPtCameraSubsystem::ApplyRig()
{
	FRig* Rig = CurrentRig();
	ACameraActor* Actor = GetCameraActor();
	if (Rig == nullptr || Actor == nullptr)
	{
		return;
	}
	ClampRig(*Rig, RigIndexFor(Mode));
	Actor->SetActorTransform(RigTransform(*Rig));
	RefreshFov();
	EnsureViewTarget();
	UpdateLampVisibility();
}

void UPtCameraSubsystem::SyncRigFromActor(FRig& Rig) const
{
	if (Camera == nullptr)
	{
		return;
	}
	const FVector Position = Camera->GetActorLocation();
	const FRotator Rotation = Camera->GetActorRotation();
	const FVector Forward = Rotation.Vector();
	double Distance = FMath::Clamp(Rig.Distance, 60.0, 600.0);
	if (Forward.Z < -0.05 && Position.Z > 0.0)
	{
		// Orbit the point of the cloth the camera looks at.
		Distance = FMath::Clamp(-Position.Z / Forward.Z, MinDistanceCm, MaxDistanceCm);
	}
	Rig.Focus = Position + Forward * Distance;
	Rig.Distance = Distance;
	Rig.Yaw = NormalizeYaw(Rotation.Yaw);
	Rig.Theta = FMath::Clamp(-static_cast<double>(NormalizeYaw(Rotation.Pitch)), 0.0, 90.0);
}

void UPtCameraSubsystem::SetMode(EPtCameraMode InMode)
{
	const EPtCameraMode Old = Mode;
	ACameraActor* Actor = GetCameraActor();
	if (Actor == nullptr)
	{
		Mode = InMode;
		return;
	}
	if (RigIndexFor(Old) != INDEX_NONE)
	{
		ApplyRig(); // the actor holds the current pose before it is left
	}
	Mode = InMode;
	if (InMode != EPtCameraMode::Fixed)
	{
		ExplicitFov.Reset();
		FixedAspect = 0.0f;
	}
	const int32 Index = RigIndexFor(InMode);
	if (Index != INDEX_NONE)
	{
		if (InMode == EPtCameraMode::Orbit && (Old == EPtCameraMode::Free || Old == EPtCameraMode::Fixed))
		{
			SyncRigFromActor(Rigs[RigOrbit]);
		}
		ApplyRig();
	}
	else
	{
		RefreshFov();
		EnsureViewTarget();
	}
}

EPtCameraMode UPtCameraSubsystem::GetMode() const
{
	return Mode;
}

void UPtCameraSubsystem::ApplyCamera(const FPtCamera& InCamera, float AspectRatio)
{
	ACameraActor* Actor = GetCameraActor();
	Mode = EPtCameraMode::Fixed;
	if (Actor == nullptr)
	{
		return;
	}
	const FVector Position = PtUnits::ToUnrealLocation(InCamera.Position);
	const FVector LookAt = PtUnits::ToUnrealLocation(InCamera.LookAt);
	FRotator Rotation = Actor->GetActorRotation();
	const FVector Forward = (LookAt - Position).GetSafeNormal();
	if (!Forward.IsNearlyZero())
	{
		if (InCamera.Up.IsSet())
		{
			const FVector Up = PtUnits::ToUnrealDirection(InCamera.Up.GetValue()).GetSafeNormal();
			// A view along its own up has no defined roll: fall back to the default.
			Rotation = FMath::Abs(FVector::DotProduct(Forward, Up)) > 0.999999
				? FRotator(Forward.Rotation())
				: FRotationMatrix::MakeFromXZ(Forward, Up).Rotator();
		}
		else
		{
			Rotation = Forward.Rotation();
		}
	}
	Actor->SetActorLocationAndRotation(Position, Rotation);
	if (InCamera.Fov.IsSet())
	{
		ExplicitFov = static_cast<float>(InCamera.Fov.GetValue());
	}
	else
	{
		ExplicitFov.Reset();
	}
	FixedAspect = AspectRatio > 0.0f ? AspectRatio : 0.0f;
	RefreshFov();
	EnsureViewTarget();
	UpdateLampVisibility();
}

void UPtCameraSubsystem::FitRigToTable(FRig& Rig, double Theta, double Yaw) const
{
	Rig.Focus = TableCenter;
	Rig.Theta = Theta;
	Rig.Yaw = Yaw;
	const float Aspect = CurrentAspect();
	const double HalfX = FMath::Tan(FMath::DegreesToRadians(DefaultHorizontalFov(Aspect) * 0.5)) * 0.94;
	const double HalfY = HalfX / Aspect;
	auto Fits = [&](double Distance)
	{
		Rig.Distance = Distance;
		const FTransform View = RigTransform(Rig);
		const FRotationMatrix Axes(View.Rotator());
		const FVector Forward = Axes.GetUnitAxis(EAxis::X);
		const FVector Right = Axes.GetUnitAxis(EAxis::Y);
		const FVector Up = Axes.GetUnitAxis(EAxis::Z);
		for (const FVector& Corner : TableCorners)
		{
			const FVector Rel = Corner - View.GetLocation();
			const double Depth = FVector::DotProduct(Rel, Forward);
			if (Depth < 1.0 || FMath::Abs(FVector::DotProduct(Rel, Right)) > HalfX * Depth
				|| FMath::Abs(FVector::DotProduct(Rel, Up)) > HalfY * Depth)
			{
				return false;
			}
		}
		return true;
	};
	double Low = 30.0;
	double High = MaxDistanceCm;
	for (int32 Step = 0; Step < 40; ++Step)
	{
		const double Mid = 0.5 * (Low + High);
		(Fits(Mid) ? High : Low) = Mid;
	}
	Rig.Distance = High;
}

void UPtCameraSubsystem::ApplyDefaultView(const FPtTableGeometry& Table)
{
	using PoolToolCore::PtVector;
	bHasTable = true;
	TableCenter = PtUnits::ToUnrealLocation(PtVector{Table.W * 0.5, Table.L * 0.5, 0.0});
	TableCorners.Reset();
	for (const double X : {0.0, Table.W})
	{
		for (const double Y : {0.0, Table.L})
		{
			TableCorners.Add(PtUnits::ToUnrealLocation(PtVector{X, Y, 0.0}));
		}
	}
	FPtTableBox Box = Table.Box;
	if (Box.XMax <= Box.XMin || Box.YMax <= Box.YMin)
	{
		Box.XMin = -0.1;
		Box.XMax = Table.W + 0.1;
		Box.YMin = -0.1;
		Box.YMax = Table.L + 0.1;
		Box.Top = 0.05;
	}
	for (const double X : {Box.XMin, Box.XMax})
	{
		for (const double Y : {Box.YMin, Box.YMax})
		{
			TableCorners.Add(PtUnits::ToUnrealLocation(PtVector{X, Y, Box.Top}));
		}
	}
	const FVector Low = PtUnits::ToUnrealLocation(PtVector{Table.W, Table.L, 0.0});
	TableArea = FBox2D(FVector2D(0.0, 0.0), FVector2D(Low.X, Low.Y)).ExpandBy(20.0);

	// pooltool's offcenter view of a table, and the overhead with the long side across.
	FitRigToTable(Rigs[RigOrbit], 33.0, PtUnits::YawFromPhi(56.0));
	FitRigToTable(Rigs[RigTop], 90.0, PtUnits::YawFromPhi(0.0));
	Rigs[RigAim].Focus = TableCenter;

	Mode = EPtCameraMode::Orbit;
	ExplicitFov.Reset();
	FixedAspect = 0.0f;
	ApplyRig();
}

void UPtCameraSubsystem::SetFocus(const FVector& WorldTarget)
{
	Rigs[RigAim].Focus = WorldTarget;
	Rigs[RigOrbit].Focus = WorldTarget;
	if (Mode == EPtCameraMode::Aim || Mode == EPtCameraMode::Orbit)
	{
		ApplyRig();
	}
}

void UPtCameraSubsystem::SetAimYaw(double YawDegrees)
{
	Rigs[RigAim].Yaw = NormalizeYaw(YawDegrees);
	if (Mode == EPtCameraMode::Aim)
	{
		ApplyRig();
	}
}

void UPtCameraSubsystem::SetCueElevation(float ThetaDegrees)
{
	// pooltool: the camera may not drop below the cue plus min_camera.
	MinAimTheta = FMath::Clamp(static_cast<double>(ThetaDegrees) + MinimumAboveCueDegrees, 0.0, 90.0);
	Rigs[RigAim].Theta = FMath::Max(Rigs[RigAim].Theta, MinAimTheta);
	if (Mode == EPtCameraMode::Aim)
	{
		ApplyRig();
	}
}

void UPtCameraSubsystem::Orbit(float DeltaYawDegrees, float DeltaPitchDegrees)
{
	if (Mode == EPtCameraMode::Free)
	{
		if (Camera != nullptr)
		{
			FRotator Rotation = Camera->GetActorRotation();
			Rotation.Yaw = NormalizeYaw(Rotation.Yaw + DeltaYawDegrees);
			Rotation.Pitch = FMath::Clamp(Rotation.Pitch + DeltaPitchDegrees, -89.0, 89.0);
			Camera->SetActorRotation(Rotation);
		}
		return;
	}
	FRig* Rig = CurrentRig();
	if (Rig == nullptr)
	{
		return;
	}
	Rig->Yaw += DeltaYawDegrees;
	if (Mode != EPtCameraMode::Top)
	{
		Rig->Theta += DeltaPitchDegrees;
	}
	ApplyRig();
}

void UPtCameraSubsystem::Zoom(float Delta)
{
	if (Mode == EPtCameraMode::Free)
	{
		if (Camera != nullptr)
		{
			Camera->SetActorLocation(Camera->GetActorLocation() + Camera->GetActorForwardVector() * (Delta * 100.0f));
		}
		return;
	}
	FRig* Rig = CurrentRig();
	if (Rig == nullptr)
	{
		return;
	}
	Rig->Distance *= 1.0 - FMath::Clamp(static_cast<double>(Delta), -0.9, 0.9);
	ApplyRig();
}

void UPtCameraSubsystem::Pan(const FVector2D& Delta)
{
	if (Mode == EPtCameraMode::Free)
	{
		MoveFree(FVector(0.0, Delta.X, Delta.Y));
		return;
	}
	if (Mode != EPtCameraMode::Orbit && Mode != EPtCameraMode::Top)
	{
		return;
	}
	FRig& Rig = *CurrentRig();
	const double Yaw = FMath::DegreesToRadians(Rig.Yaw);
	const FVector Away(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.0);
	const FVector Right(-Away.Y, Away.X, 0.0);
	Rig.Focus += Right * Delta.X + Away * Delta.Y;
	if (bHasTable)
	{
		Rig.Focus.X = FMath::Clamp(Rig.Focus.X, TableArea.Min.X, TableArea.Max.X);
		Rig.Focus.Y = FMath::Clamp(Rig.Focus.Y, TableArea.Min.Y, TableArea.Max.Y);
	}
	ApplyRig();
}

void UPtCameraSubsystem::MoveFree(const FVector& LocalDelta)
{
	if (Mode != EPtCameraMode::Free || Camera == nullptr)
	{
		return;
	}
	const FRotationMatrix Axes(Camera->GetActorRotation());
	FVector Location = Camera->GetActorLocation()
		+ Axes.GetUnitAxis(EAxis::X) * LocalDelta.X + Axes.GetUnitAxis(EAxis::Y) * LocalDelta.Y
		+ Axes.GetUnitAxis(EAxis::Z) * LocalDelta.Z;
	Location.Z = FMath::Max(Location.Z, 1.0);
	Camera->SetActorLocation(Location);
}

void UPtCameraSubsystem::SaveSlot(int32 Slot)
{
	if (Slot < 1 || Slot > NumSlots || GetCameraActor() == nullptr)
	{
		return;
	}
	if (RigIndexFor(Mode) != INDEX_NONE)
	{
		ApplyRig();
	}
	FSlotData Data;
	Data.Mode = Mode;
	if (const FRig* Rig = CurrentRig())
	{
		Data.Rig = *Rig;
	}
	Data.Transform = Camera->GetActorTransform();
	Data.Fov = ExplicitFov;
	Data.Aspect = FixedAspect;
	Slots.Add(Slot, Data);
}

bool UPtCameraSubsystem::LoadSlot(int32 Slot)
{
	const FSlotData* Data = Slots.Find(Slot);
	if (Data == nullptr || GetCameraActor() == nullptr)
	{
		return false;
	}
	const FSlotData Saved = *Data;
	// pooltool loads a camera state into the view mode, also from aim.
	EPtCameraMode Target = Saved.Mode == EPtCameraMode::Aim ? EPtCameraMode::Orbit : Saved.Mode;
	const int32 Index = RigIndexFor(Target);
	Mode = Target;
	ExplicitFov = Saved.Fov;
	FixedAspect = Saved.Aspect;
	if (Index != INDEX_NONE)
	{
		Rigs[Index] = Saved.Rig;
		ApplyRig();
	}
	else
	{
		Camera->SetActorTransform(Saved.Transform);
		RefreshFov();
		EnsureViewTarget();
		UpdateLampVisibility();
	}
	return true;
}

bool UPtCameraSubsystem::HasSlot(int32 Slot) const
{
	return Slots.Contains(Slot);
}

ACameraActor* UPtCameraSubsystem::GetCameraActor()
{
	if (Camera == nullptr)
	{
		UWorld* World = GetWorld();
		if (World == nullptr)
		{
			return nullptr;
		}
		FActorSpawnParameters Parameters;
		Parameters.Name = TEXT("PtCamera");
		Parameters.NameMode = FActorSpawnParameters::ESpawnActorNameMode::Requested;
		Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		Camera = World->SpawnActor<ACameraActor>(Parameters);
		if (Camera == nullptr)
		{
			return nullptr;
		}
		UCameraComponent* Component = Camera->GetCameraComponent();
		Component->bConstrainAspectRatio = false;
		Component->bOverrideAspectRatioAxisConstraint = true;
		Component->AspectRatioAxisConstraint = AspectRatio_MaintainXFOV;
		Component->SetFieldOfView(DefaultHorizontalFov(CurrentAspect()));
		Camera->SetActorTransform(RigTransform(Rigs[RigOrbit]));
		if (World->IsGameWorld() && !TickHandle.IsValid())
		{
			TickHandle = FTSTicker::GetCoreTicker().AddTicker(
				FTickerDelegate::CreateUObject(this, &UPtCameraSubsystem::Tick), 0.2f);
		}
		EnsureViewTarget();
	}
	return Camera;
}

FTransform UPtCameraSubsystem::GetViewTransform() const
{
	return Camera != nullptr ? Camera->GetActorTransform() : FTransform::Identity;
}

float UPtCameraSubsystem::GetFieldOfView() const
{
	return Camera != nullptr ? Camera->GetCameraComponent()->FieldOfView : DefaultHorizontalFov(CurrentAspect());
}

FVector UPtCameraSubsystem::GetFocus() const
{
	if (const FRig* Rig = CurrentRig())
	{
		return Rig->Focus;
	}
	return Camera != nullptr ? Camera->GetActorLocation() + Camera->GetActorForwardVector() * 100.0 : FVector::ZeroVector;
}

double UPtCameraSubsystem::GetYaw() const
{
	if (const FRig* Rig = CurrentRig())
	{
		return Rig->Yaw;
	}
	return Camera != nullptr ? Camera->GetActorRotation().Yaw : 0.0;
}

double UPtCameraSubsystem::GetTheta() const
{
	if (const FRig* Rig = CurrentRig())
	{
		return Rig->Theta;
	}
	return Camera != nullptr ? -static_cast<double>(Camera->GetActorRotation().Pitch) : 0.0;
}

double UPtCameraSubsystem::GetDistance() const
{
	const FRig* Rig = CurrentRig();
	return Rig != nullptr ? Rig->Distance : 0.0;
}

void UPtCameraSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	FString Demo;
	if (!InWorld.IsGameWorld() || !FParse::Value(FCommandLine::Get(), TEXT("-PtDemo="), Demo) || Demo != TEXT("Camera"))
	{
		return;
	}
	FString ModeName = TEXT("Orbit");
	FParse::Value(FCommandLine::Get(), TEXT("-PtCameraDemo="), ModeName);
	RunDemo(InWorld, ModeName);
}
