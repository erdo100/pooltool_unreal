// Owner: C8 (input and stroke). B1 wrote this stub; the public API below the line "Frozen
// API" is frozen for wave C (C4, C6, C9, C11, C12, C13 use it). C8 also owns
// APtPlayerController, which binds the Enhanced Input actions (created in C++, no assets)
// and feeds this subsystem: controls pressed and released, mouse motion, the wheel, the
// pointer ray. Everything a key does is decided here, per EPtInputMode, so that it can be
// tested without a window (PoolToolUE.Input.*).
//
// Holds the stroke being set up (aim phi, elevation theta, contact point a/b, power V0)
// and reports what the player does in the current input mode. The keys are pooltool's
// (PtInputControls.h has the key map); the behaviour follows pooltool/ani/modes:
//
//   Aim        the mouse turns the cue, the camera follows (C5 aim mode); v views the table
//              (C5 orbit mode, a returns); b/e/x + mouse set elevation, english, power; hold s
//              and move the mouse down then up to stroke; space shoots with the set power.
//              Elevation never goes below C4's GetMinimumElevation and sticks to it within
//              0.2 degrees, as pooltool's cue avoidance does.
//   BallInHand / CallShot   the cursor is visible: OnPointerMoved with the point on the
//              cloth, OnConfirm on a click, OnCancel on Esc; releasing the g (c, q) whose
//              press in Aim asked for the mode gives OnRequestLeave (pooltool's hold).
//   Watch / Viewer   the mouse orbits the camera; space, arrows, r, n, p, z, Enter.
//   Menu       Esc only.    None   nothing.
//
// Camera input goes to C5 (UPtCameraSubsystem), in C5's units (its report and header):
//   Orbit(DeltaYaw, DeltaPitch)   degrees; yaw + turns the view right (mouse right), pitch +
//                                 raises the camera (pooltool's theta; mouse up lowers it).
//   Zoom(S)                       pooltool's zoom: camera distance times (1 - S); S > 0 closer.
//   Pan(Delta)                    centimetres on the cloth: X to the right of the view, Y away
//                                 from the camera.
// C5 maps zoom and pan to flying in its free mode; aim mode turns the camera with SetAimYaw.

#pragma once

#include "CoreMinimal.h"
#include "Core/PtTypes.h"
#include "Input/PtInputControls.h"
#include "Input/PtStrokeRecording.h"
#include "Subsystems/WorldSubsystem.h"

#include "PtInputSubsystem.generated.h"

DECLARE_MULTICAST_DELEGATE_OneParam(FPtOnStroke, const FPtStroke& /*Stroke*/);
DECLARE_MULTICAST_DELEGATE_OneParam(FPtOnPointer, const FVector& /*WorldPointOnCloth*/);
DECLARE_MULTICAST_DELEGATE(FPtOnInputEvent);

/** Seconds of playback to step (negative: back), already times the playback speed. */
DECLARE_MULTICAST_DELEGATE_OneParam(FPtOnScrub, double /*PlaybackSeconds*/);
/** How far the cue is drawn back from the ball during a stroke, centimetres (0: at the ball). */
DECLARE_MULTICAST_DELEGATE_OneParam(FPtOnStrokeDraw, double /*DrawBackCm*/);
DECLARE_MULTICAST_DELEGATE_TwoParams(FPtOnInputModeChanged, EPtInputMode /*Old*/, EPtInputMode /*New*/);
DECLARE_MULTICAST_DELEGATE_OneParam(FPtOnAimStageChanged, EPtAimStage /*Stage*/);
DECLARE_MULTICAST_DELEGATE_OneParam(FPtOnInputFlag, bool /*bOn*/);
/** The camera slot choice opened, moved or closed (Action None). Slot 1 to 9, 0 when none is pointed at. */
DECLARE_MULTICAST_DELEGATE_TwoParams(FPtOnCameraSlotChoice, EPtCameraSlotAction /*Action*/, int32 /*Slot*/);

/** Sums of everything sent to the camera since the last reset (tests and diagnostics). */
struct FPtCameraInputLog
{
	double OrbitYaw = 0.0;
	/** Degrees the camera was raised (C5's Orbit pitch). */
	double OrbitPitch = 0.0;
	double Zoom = 0.0;
	FVector2D Pan = FVector2D::ZeroVector;
	int32 NumOrbit = 0;
	int32 NumZoom = 0;
	int32 NumPan = 0;
	TArray<int32> SavedSlots;
	TArray<int32> LoadedSlots;
	/** The last aim yaw sent (SetAimYaw), degrees; unset if none. */
	TOptional<double> AimYaw;
	/** The last camera mode set by the input; unset if none. */
	TOptional<EPtCameraMode> Mode;
};

UCLASS()
class POOLTOOLUE_API UPtInputSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	UPtInputSubsystem();

	// ---- Frozen API (B1) -------------------------------------------------------------

	/** What the input does now (C9 switches it with the game phase). */
	void SetInputMode(EPtInputMode Mode);
	EPtInputMode GetInputMode() const;

	/** The stroke being set up. */
	const FPtStroke& GetStroke() const;
	/** Replace it (new shot, theta clamped by cue collision); fires OnStrokeChanged. */
	void SetStroke(const FPtStroke& Stroke);

	/**
	 * Where the mouse points on the cloth plane (Z = 0; lifting a ball to its centre height
	 * is the caller's), false if there is no pointer or it does not meet the plane. The point
	 * may lie outside the playing surface; the caller clamps it.
	 */
	bool GetPointerOnCloth(FVector& OutWorldPoint) const;

	/** The stroke changed (aim, elevation, contact point, power). */
	FPtOnStroke OnStrokeChanged;
	/** The player struck (Aim mode): space with the set power, or a stroke with its own V0. */
	FPtOnStroke OnShootRequested;
	/** The pointer moved over the cloth (BallInHand, CallShot modes). */
	FPtOnPointer OnPointerMoved;
	/** Confirm (click, Enter): place the ball, choose the ball or pocket. */
	FPtOnInputEvent OnConfirm;
	/** Back (Esc): leave a mode, close the viewer, open the pause menu. */
	FPtOnInputEvent OnCancel;
	/** Watch and Viewer modes: next and previous shot, pause, rewind, faster, slower. */
	FPtOnInputEvent OnNextShot;
	/** Also in Aim mode (pooltool's p: look at the previous shot again). */
	FPtOnInputEvent OnPreviousShot;
	FPtOnInputEvent OnTogglePause;
	/** r: replay the shot from its start (pooltool's restart). */
	FPtOnInputEvent OnRewind;
	FPtOnInputEvent OnFaster;
	FPtOnInputEvent OnSlower;
	/** Toggle the help overlay. */
	FPtOnInputEvent OnToggleHelp;

	// ---- Added by C8 -----------------------------------------------------------------

	/** Watch: a, end the playback and take the next shot (pooltool's "take next shot"). */
	FPtOnInputEvent OnRequestAim;
	/** Watch: z, undo the shot (pooltool's undo). */
	FPtOnInputEvent OnUndoShot;
	/** Aim: g, the player wants to move a ball (pooltool enters ball in hand on g). */
	FPtOnInputEvent OnRequestBallInHand;
	/** Aim: c, the player wants to call the shot. */
	FPtOnInputEvent OnRequestCallShot;
	/** Aim: q, the player wants to choose the ball to strike. */
	FPtOnInputEvent OnRequestPickBall;
	/**
	 * pooltool's hold: g, c or q was pressed in Aim, the game switched to BallInHand or
	 * CallShot while it was held, and now it is released there: back to aiming. Fires only
	 * for that hold (not for a key tapped in a phase the game entered by itself).
	 */
	FPtOnInputEvent OnRequestLeave;
	/** Viewer: Enter, parallel mode on or off. */
	FPtOnInputEvent OnToggleParallel;
	/** Watch and Viewer: the arrow keys held, every frame. */
	FPtOnScrub OnScrub;
	/** Aim: the cue drawn back during a stroke (C4 can draw it there), and 0 when the stroke ends. */
	FPtOnStrokeDraw OnStrokeDraw;
	/** SetInputMode changed the mode (the player controller swaps mapping contexts on it). */
	FPtOnInputModeChanged OnInputModeChanged;
	/** Aim mode moved between aim, view and stroke. */
	FPtOnAimStageChanged OnAimStageChanged;
	/** Whether the cue should be shown: in aim and stroke, and in the view only while b, e or x is held (pooltool). */
	FPtOnInputFlag OnCueVisibilityChanged;
	/** The camera slot choice (hold 1 or 2): for an overlay of the nine slots. */
	FPtOnCameraSlotChoice OnCameraSlotChoice;

	/** Where the aim mode is. */
	EPtAimStage GetAimStage() const { return Stage; }

	/** Whether the cue should be shown now (OnCueVisibilityChanged). */
	bool WantsCueVisible() const { return bCueVisible; }

	/** Whether the cursor should be visible (pointer modes, menus, Alt held, a camera slot choice). */
	bool WantsVisibleCursor() const;

	/** Whether the mouse should be captured and hidden, moving the view (aim, watch, viewer). */
	bool WantsRelativeMouse() const;

	/** The cue drawn back now, centimetres. */
	double GetStrokeDrawBackCm() const { return StrokeDrawBack * 100.0; }

	/** The open camera slot choice and the slot pointed at (0: none). */
	EPtCameraSlotAction GetCameraSlotAction() const { return SlotAction; }
	int32 GetCameraSlot() const { return SlotChoice; }

	// ---- Input from the player controller (and tests) --------------------------------

	/** A control went down or up. Ignored in modes the key map does not list it for. */
	void SetControl(EPtInputControl Control, bool bDown);
	bool IsControlDown(EPtInputControl Control) const;

	/** Mouse motion since the last call, in pooltool's units (half the window; x right, y up). */
	void AddLookDelta(const FVector2D& Delta);

	/** Mouse wheel steps (+ away from the player). */
	void AddWheel(float Steps);

	/** The ray under the cursor (world). Finds the point on the cloth and fires OnPointerMoved in the pointer modes. */
	void SetPointerRay(const FVector& Origin, const FVector& Direction);

	/** No pointer (cursor off the window, hidden). */
	void ClearPointer();

	/** The cursor on the window, 0 to 1 from the left and top edge (camera slot choice). */
	void SetPointerScreen(const FVector2D& Normalised);

	/** Apply the frame's mouse motion and held keys (the player controller calls it every frame after input). */
	void Update(float DeltaSeconds);

	// ---- Collaborators ---------------------------------------------------------------

	/**
	 * Replace C4's GetMinimumElevation (tests); unset restores it. The function gets the
	 * stroke and the cue ball location (world cm) and returns degrees.
	 */
	void SetMinimumElevationSource(TFunction<double(const FPtStroke&, const FVector&)> Source);

	/** The lowest elevation for the current stroke (C4, or the source above), degrees. */
	double GetMinimumElevation() const;

	/** What was sent to the camera since the last reset. */
	const FPtCameraInputLog& GetCameraInputLog() const { return CameraLog; }
	void ResetCameraInputLog() { CameraLog = FPtCameraInputLog(); }

	// UWorldSubsystem: starts the input demo (-PtDemo=Input) in a game world.
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;

private:
	// Modes
	void EnterAim();
	void SetStage(EPtAimStage NewStage);
	void UpdateAim(float DeltaSeconds, const FVector2D& Look, float Wheel);
	void UpdateStroke(float DeltaSeconds, double LookY);
	void UpdatePointing(const FVector2D& Look, float Wheel);
	void UpdatePlaying(float DeltaSeconds, const FVector2D& Look, float Wheel);
	void OnPressed(EPtInputControl Control);
	void OnReleased(EPtInputControl Control);
	void EndStroke();
	void UpdateCueVisibility();
	void UpdateSlotChoice();

	// Stroke
	void ElevateCue(double LookY);
	void ApplyEnglish(const FVector2D& Look);
	void ApplyPower(double LookY);
	void RotateAim(float DeltaSeconds, const FVector2D& Look);
	void AvoidCushions();
	void KeepCameraAboveCue();
	void CommitStroke(const FPtStroke& Before);
	bool FindCueBall(FVector& OutLocation, double& OutRadiusMetres) const;

	// Camera (C5)
	void CameraOrbit(double DeltaYaw, double DeltaPitch);
	void CameraZoom(double S);
	void CameraPan(const FVector2D& LookDelta);
	void CameraSetMode(EPtCameraMode CameraMode);
	void CameraAimYaw();
	void CameraFocusCueBall();

	EPtInputMode Mode = EPtInputMode::None;
	FPtStroke Stroke;

	// Aim
	EPtAimStage Stage = EPtAimStage::Aim;
	EPtAimStage StageBeforeStroke = EPtAimStage::Aim;
	/** pooltool's magnet_theta: the elevation follows the lowest one. */
	bool bMagnet = true;
	bool bCueVisible = false;
	/** s was released since the last stroke struck. */
	bool bStrokeArmed = true;
	/** g, c or q pressed in Aim and still held (Count: none). */
	EPtInputControl HeldRequest = EPtInputControl::Count;
	double StrokeDrawBack = 0.0;
	double StrokeClock = 0.0;
	FPtStrokeRecording Recording;

	// Controls and pointer
	TBitArray<> Down;
	FVector2D PendingLook = FVector2D::ZeroVector;
	float PendingWheel = 0.0f;
	double ModeSeconds = 0.0;
	bool bPointerValid = false;
	FVector Pointer = FVector::ZeroVector;
	bool bPointerSent = false;
	FVector PointerSent = FVector::ZeroVector;
	bool bScreenValid = false;
	FVector2D Screen = FVector2D(0.5, 0.5);
	EPtCameraSlotAction SlotAction = EPtCameraSlotAction::None;
	int32 SlotChoice = 0;

	TFunction<double(const FPtStroke&, const FVector&)> MinimumElevationSource;
	FPtCameraInputLog CameraLog;

	/** The input demo (-PtDemo=Input), if running. */
	UPROPERTY(Transient)
	TObjectPtr<UObject> Demo;
};
