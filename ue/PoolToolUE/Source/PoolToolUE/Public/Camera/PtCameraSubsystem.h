// Owner: C5 (cameras). B1 wrote this stub; the public API below is frozen for wave C (C8
// moves the camera with input, C9/C11/C12 switch modes, C13/C14 apply protocol cameras).
//
// Modes EPtCameraMode: aim (orbit around the cue ball along the aim), orbit (around a
// point), top, free, fixed. Saved slots as pooltool's cam_save/cam_load.

#pragma once

#include "CoreMinimal.h"
#include "Core/PtProtocol.h"
#include "Core/PtTypes.h"
#include "Subsystems/WorldSubsystem.h"

#include "PtCameraSubsystem.generated.h"

class ACameraActor;

UCLASS()
class POOLTOOLUE_API UPtCameraSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	void SetMode(EPtCameraMode Mode);
	EPtCameraMode GetMode() const;

	/** A protocol camera (pooltool frame, metres; fov horizontal). Mode becomes Fixed. AspectRatio 0: the viewport's. */
	void ApplyCamera(const FPtCamera& Camera, float AspectRatio = 0.0f);

	/** Unreal's default view of a table (CONTRACT.md: camera null). */
	void ApplyDefaultView(const FPtTableGeometry& Table);

	/** The point orbited in aim and orbit mode (world cm), e.g. the cue ball. */
	void SetFocus(const FVector& WorldTarget);

	/** Aim mode: look along this yaw (degrees, Unreal), as the cue. */
	void SetAimYaw(double YawDegrees);

	/** Input from C8 (degrees, normalised steps). */
	void Orbit(float DeltaYawDegrees, float DeltaPitchDegrees);
	void Zoom(float Delta);
	void Pan(const FVector2D& Delta);
	void MoveFree(const FVector& LocalDelta);

	/** pooltool's camera slots. */
	void SaveSlot(int32 Slot);
	bool LoadSlot(int32 Slot);

	/** The camera the player views through (spawned on first use; set as the view target by C5). */
	ACameraActor* GetCameraActor();

	/** Where the camera is now (world). */
	FTransform GetViewTransform() const;

	/** Horizontal field of view in degrees. */
	float GetFieldOfView() const;

private:
	UPROPERTY()
	TObjectPtr<ACameraActor> Camera;

	EPtCameraMode Mode = EPtCameraMode::Orbit;
};
