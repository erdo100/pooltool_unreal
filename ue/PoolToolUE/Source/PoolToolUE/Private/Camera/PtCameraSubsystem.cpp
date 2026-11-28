// Owner: C5 (cameras). Stub by B1: places the camera for protocol cameras only.

#include "Camera/PtCameraSubsystem.h"

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Core/PtUnits.h"
#include "Engine/World.h"

void UPtCameraSubsystem::SetMode(EPtCameraMode InMode)
{
	Mode = InMode;
}

EPtCameraMode UPtCameraSubsystem::GetMode() const
{
	return Mode;
}

void UPtCameraSubsystem::ApplyCamera(const FPtCamera& InCamera, float /*AspectRatio*/)
{
	Mode = EPtCameraMode::Fixed;
	if (ACameraActor* Actor = GetCameraActor())
	{
		const FVector Position = PtUnits::ToUnrealLocation(InCamera.Position);
		const FVector LookAt = PtUnits::ToUnrealLocation(InCamera.LookAt);
		Actor->SetActorLocationAndRotation(Position, (LookAt - Position).Rotation());
		if (InCamera.Fov.IsSet())
		{
			Actor->GetCameraComponent()->SetFieldOfView(static_cast<float>(InCamera.Fov.GetValue()));
		}
	}
}

void UPtCameraSubsystem::ApplyDefaultView(const FPtTableGeometry& /*Table*/)
{
}

void UPtCameraSubsystem::SetFocus(const FVector& /*WorldTarget*/)
{
}

void UPtCameraSubsystem::SetAimYaw(double /*YawDegrees*/)
{
}

void UPtCameraSubsystem::Orbit(float /*DeltaYawDegrees*/, float /*DeltaPitchDegrees*/)
{
}

void UPtCameraSubsystem::Zoom(float /*Delta*/)
{
}

void UPtCameraSubsystem::Pan(const FVector2D& /*Delta*/)
{
}

void UPtCameraSubsystem::MoveFree(const FVector& /*LocalDelta*/)
{
}

void UPtCameraSubsystem::SaveSlot(int32 /*Slot*/)
{
}

bool UPtCameraSubsystem::LoadSlot(int32 /*Slot*/)
{
	return false;
}

ACameraActor* UPtCameraSubsystem::GetCameraActor()
{
	if (Camera == nullptr)
	{
		Camera = GetWorld()->SpawnActor<ACameraActor>();
	}
	return Camera;
}

FTransform UPtCameraSubsystem::GetViewTransform() const
{
	return Camera != nullptr ? Camera->GetActorTransform() : FTransform::Identity;
}

float UPtCameraSubsystem::GetFieldOfView() const
{
	return Camera != nullptr ? Camera->GetCameraComponent()->FieldOfView : 90.0f;
}
