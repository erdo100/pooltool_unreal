// Owner: C5 (cameras). B1 wrote the stub; the public API below is frozen for wave C (C8
// moves the camera with input, C9/C11/C12 switch modes, C13/C14 apply protocol cameras).
// C5 added members (constants, SetCueElevation, getters) and the private state.
//
// Modes EPtCameraMode: aim (orbit around the cue ball along the aim), orbit (around a
// point), top, free, fixed. Saved slots as pooltool's cam_save/cam_load.
//
// The orbit rig is pooltool's camera.py: a fixation point, a camera at Distance from it,
// looking at it, with an azimuth and a zenith angle theta (0 = horizon, 90 = straight
// down, clamped to that range). Unreal's yaw is 90 - pooltool's phi, so Yaw increases to
// the right (clockwise seen from above), as the mouse moves right in pooltool.
// Units: centimetres and degrees in Unreal's frame (PtUnits), protocol cameras in metres.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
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
	/** pooltool's sensitivities (ani/constants.py), degrees per mouse unit, for C8 to scale its input with. */
	static constexpr float RotateYawPerUnit = 19.0f;
	static constexpr float RotatePitchPerUnit = 5.0f;
	/** Fine control (key F): yaw only. */
	static constexpr float RotateYawFinePerUnit = 2.0f;
	/** Zoom(Delta): Delta = unit * this, as in pooltool. */
	static constexpr float ZoomPerUnit = 0.3f;
	/** Pan(Delta) in cm per mouse unit. */
	static constexpr float PanCmPerUnit = 60.0f;
	/** In aim mode the camera stays this many degrees above the cue (pooltool's min_camera). */
	static constexpr float MinimumAboveCueDegrees = 2.0f;
	static constexpr int32 NumSlots = 9;

	void SetMode(EPtCameraMode Mode);
	EPtCameraMode GetMode() const;

	/** A protocol camera (pooltool frame, metres; fov horizontal). Mode becomes Fixed. AspectRatio 0: the viewport's. */
	void ApplyCamera(const FPtCamera& Camera, float AspectRatio = 0.0f);

	/** Unreal's default view of a table (CONTRACT.md: camera null). Mode becomes Orbit. */
	void ApplyDefaultView(const FPtTableGeometry& Table);

	/** The point orbited in aim and orbit mode (world cm), e.g. the cue ball. */
	void SetFocus(const FVector& WorldTarget);

	/** Aim mode: look along this yaw (degrees, Unreal), as the cue. */
	void SetAimYaw(double YawDegrees);

	/**
	 * Input from C8. Orbit and Top: DeltaYaw turns the view to the right, DeltaPitch raises
	 * the camera (theta). Free: look around (positive pitch looks up). Fixed: ignored.
	 */
	void Orbit(float DeltaYawDegrees, float DeltaPitchDegrees);
	/** Positive zooms in (distance * (1 - Delta)), as pooltool. Free: moves forward Delta * 100 cm. */
	void Zoom(float Delta);
	/** Moves the focus on the cloth: X to the right, Y away from the camera, cm. Orbit and Top (Free: right, up). */
	void Pan(const FVector2D& Delta);
	/** Free mode: X forward, Y right, Z up, in the camera's frame, cm. */
	void MoveFree(const FVector& LocalDelta);

	/** pooltool's camera slots 1 to 9 (kept for the session, as cam.states). */
	void SaveSlot(int32 Slot);
	bool LoadSlot(int32 Slot);

	/** The camera the player views through (spawned on first use; set as the view target by C5). */
	ACameraActor* GetCameraActor();

	/** Where the camera is now (world). */
	FTransform GetViewTransform() const;

	/** Horizontal field of view in degrees. */
	float GetFieldOfView() const;

	// ---- added by C5 ----

	/** Aim mode: the cue's elevation (theta, degrees); the camera stays MinimumAboveCueDegrees above it. */
	void SetCueElevation(float ThetaDegrees);

	/** The focus of the current rig (world cm); the camera's look-at point in Free and Fixed. */
	FVector GetFocus() const;
	/** The current rig's yaw (degrees, Unreal): the direction the camera looks (aim: the aim). */
	double GetYaw() const;
	/** Zenith angle of the camera above the horizon, 0 to 90. */
	double GetTheta() const;
	double GetDistance() const;
	bool HasSlot(int32 Slot) const;

	/** Horizontal field of view pooltool's 30 degrees vertical gives at this aspect ratio. */
	static float DefaultHorizontalFov(float AspectRatio);

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

protected:
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;

private:
	struct FRig
	{
		FVector Focus = FVector::ZeroVector;
		double Yaw = 0.0;
		double Theta = 30.0;
		double Distance = 200.0;
	};

	struct FSlotData
	{
		EPtCameraMode Mode = EPtCameraMode::Orbit;
		FRig Rig;
		FTransform Transform;
		TOptional<float> Fov;
		float Aspect = 0.0f;
	};

	static constexpr int32 RigAim = 0;
	static constexpr int32 RigOrbit = 1;
	static constexpr int32 RigTop = 2;

	/** The rig of the current mode, or null in Free and Fixed. */
	FRig* CurrentRig();
	const FRig* CurrentRig() const;
	static int32 RigIndexFor(EPtCameraMode InMode);

	double MinTheta() const;
	void ClampRig(FRig& Rig, int32 Index) const;
	/** Place the actor from the current rig, update the field of view, make it the view target. */
	void ApplyRig();
	void SyncRigFromActor(FRig& Rig) const;
	FTransform RigTransform(const FRig& Rig) const;
	float CurrentAspect() const;
	void RefreshFov();
	/**
	 * Wave D (C3's request): hide the table's lamp mesh while the camera is above it
	 * (lights_height), where it would block the view of the table; show it otherwise.
	 */
	void UpdateLampVisibility();
	void EnsureViewTarget();
	bool Tick(float DeltaSeconds);
	void FitRigToTable(FRig& Rig, double Theta, double Yaw) const;
	void SetDefaultRigs();

	void RunDemo(UWorld& InWorld, const FString& ModeName);
	bool TickDemo(float DeltaSeconds);

	UPROPERTY()
	TObjectPtr<ACameraActor> Camera;

	EPtCameraMode Mode = EPtCameraMode::Orbit;

	FRig Rigs[3];
	double MinAimTheta = 0.0;
	/** The protocol's fov or a slot's, else the aspect ratio's default. */
	TOptional<float> ExplicitFov;
	float FixedAspect = 0.0f;

	bool bHasTable = false;
	FVector TableCenter = FVector::ZeroVector;
	/** Corners of the table's rail top and cloth, world cm, to fit the views. */
	TArray<FVector> TableCorners;
	FBox2D TableArea = FBox2D(ForceInit);

	TMap<int32, FSlotData> Slots;

	FTSTicker::FDelegateHandle TickHandle;
	FTSTicker::FDelegateHandle DemoTickHandle;
	float DemoTime = 0.0f;
	int32 DemoStep = -1;
	bool bDemoCycle = false;
};
