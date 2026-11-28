// Owner: C8 (input and stroke). What every control does in every input mode, after
// pooltool/ani/modes (aim.py, view.py, stroke.py, shot.py, ball_in_hand.py, call_shot.py,
// pick_ball.py, cam_save.py, cam_load.py). See PtInputSubsystem.h.

#include "Input/PtInputSubsystem.h"

#include "Camera/PtCameraSubsystem.h"
#include "Core/PtLog.h"
#include "Core/PtUnits.h"
#include "Cue/PtCueSubsystem.h"
#include "Engine/World.h"
#include "Game/PtGameFlowSubsystem.h"
#include "Input/PtInputDemo.h"
#include "Playback/PtPlaybackSubsystem.h"
#include "Table/PtBallActor.h"
#include "Table/PtTableSubsystem.h"

// A named namespace with long names: unity builds put several files into one translation unit.
namespace PtInputDetail
{
	constexpr int32 NumControls = static_cast<int32>(EPtInputControl::Count);

	/** A pointer farther than this from the table (cm) counts as off the cloth (a ray grazing the plane). */
	constexpr double MaxPointerDistanceCm = 10000.0;

	double NormalisePhi(double Phi)
	{
		Phi = FMath::Fmod(Phi, 360.0);
		if (Phi < 0.0)
		{
			Phi += 360.0;
		}
		return Phi >= 360.0 ? 0.0 : Phi;
	}

	bool SameStroke(const FPtStroke& A, const FPtStroke& B)
	{
		return A.V0 == B.V0 && A.PhiDegrees == B.PhiDegrees && A.ThetaDegrees == B.ThetaDegrees && A.A == B.A && A.B == B.B
			&& A.CueBall == B.CueBall;
	}

	bool IsPointing(EPtInputMode Mode)
	{
		return Mode == EPtInputMode::BallInHand || Mode == EPtInputMode::CallShot;
	}

	bool IsSteering(EPtInputMode Mode)
	{
		return Mode == EPtInputMode::Aim || Mode == EPtInputMode::Watch || Mode == EPtInputMode::Viewer;
	}
}

UPtInputSubsystem::UPtInputSubsystem()
	: Down(false, PtInputDetail::NumControls)
{
}

void UPtInputSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (InWorld.IsGameWorld() && UPtInputDemo::IsRequested())
	{
		UPtInputDemo* InputDemo = NewObject<UPtInputDemo>(this);
		Demo = InputDemo;
		InputDemo->Start(InWorld, *this);
	}
}

// ---- Frozen API ------------------------------------------------------------------------

void UPtInputSubsystem::SetInputMode(EPtInputMode InMode)
{
	if (InMode == Mode)
	{
		return;
	}
	const EPtInputMode Old = Mode;
	if (Stage == EPtAimStage::Stroke)
	{
		// Leaving mid-stroke: put the cue back without touching the camera, which the game
		// flow may already have set up for the next phase.
		const bool bWasDrawn = StrokeDrawBack != 0.0;
		StrokeDrawBack = 0.0;
		Stage = StageBeforeStroke;
		OnAimStageChanged.Broadcast(Stage);
		if (bWasDrawn)
		{
			OnStrokeDraw.Broadcast(0.0);
		}
	}
	Mode = InMode;
	ModeSeconds = 0.0;
	PendingLook = FVector2D::ZeroVector;
	PendingWheel = 0.0f;
	bPointerSent = false;

	// A key the new mode does not map never reports its release: forget it now.
	for (int32 Index = 0; Index < PtInputDetail::NumControls; ++Index)
	{
		if (Down[Index] && !PtInput::IsControlInMode(static_cast<EPtInputControl>(Index), Mode))
		{
			Down[Index] = false;
		}
	}
	if (SlotAction != EPtCameraSlotAction::None)
	{
		SlotAction = EPtCameraSlotAction::None;
		SlotChoice = 0;
		OnCameraSlotChoice.Broadcast(SlotAction, SlotChoice);
	}

	UE_LOG(LogPoolTool, Log, TEXT("[Input] mode %s -> %s"), *PtInput::ModeName(Old), *PtInput::ModeName(Mode));
	if (Mode == EPtInputMode::Aim)
	{
		EnterAim();
	}
	OnInputModeChanged.Broadcast(Old, Mode);
	UpdateCueVisibility();
}

EPtInputMode UPtInputSubsystem::GetInputMode() const
{
	return Mode;
}

const FPtStroke& UPtInputSubsystem::GetStroke() const
{
	return Stroke;
}

void UPtInputSubsystem::SetStroke(const FPtStroke& InStroke)
{
	Stroke = InStroke;
	Stroke.PhiDegrees = PtInputDetail::NormalisePhi(Stroke.PhiDegrees);
	const double Minimum = GetMinimumElevation();
	Stroke.ThetaDegrees = FMath::Max(FMath::Clamp(Stroke.ThetaDegrees, 0.0, 90.0), Minimum);
	bMagnet = Stroke.ThetaDegrees <= Minimum + PtInputTuning::MagnetThresholdDegrees;
	if (Mode == EPtInputMode::Aim && Stage != EPtAimStage::View)
	{
		CameraAimYaw();
	}
	OnStrokeChanged.Broadcast(Stroke);
}

bool UPtInputSubsystem::GetPointerOnCloth(FVector& OutWorldPoint) const
{
	OutWorldPoint = bPointerValid ? Pointer : FVector::ZeroVector;
	return bPointerValid;
}

// ---- Cursor ----------------------------------------------------------------------------

bool UPtInputSubsystem::WantsVisibleCursor() const
{
	if (SlotAction != EPtCameraSlotAction::None)
	{
		return true;
	}
	if (PtInputDetail::IsSteering(Mode))
	{
		return IsControlDown(EPtInputControl::FreeCursor);
	}
	return true;
}

bool UPtInputSubsystem::WantsRelativeMouse() const
{
	return PtInputDetail::IsSteering(Mode) && !WantsVisibleCursor();
}

// ---- Input from the player controller ----------------------------------------------------

void UPtInputSubsystem::SetControl(EPtInputControl Control, bool bDown)
{
	const int32 Index = static_cast<int32>(Control);
	if (Index < 0 || Index >= PtInputDetail::NumControls)
	{
		return;
	}
	if (!PtInput::IsControlInMode(Control, Mode))
	{
		Down[Index] = false;
		return;
	}
	if (Down[Index] == bDown)
	{
		return;
	}
	Down[Index] = bDown;
	if (bDown)
	{
		OnPressed(Control);
	}
	else
	{
		OnReleased(Control);
	}
	UpdateCueVisibility();
}

bool UPtInputSubsystem::IsControlDown(EPtInputControl Control) const
{
	const int32 Index = static_cast<int32>(Control);
	return Index >= 0 && Index < PtInputDetail::NumControls && Down[Index];
}

void UPtInputSubsystem::AddLookDelta(const FVector2D& Delta)
{
	if (PtInput::IsAxisInMode(EPtInputAxis::Look, Mode))
	{
		PendingLook += Delta;
	}
}

void UPtInputSubsystem::AddWheel(float Steps)
{
	if (PtInput::IsAxisInMode(EPtInputAxis::Wheel, Mode))
	{
		PendingWheel += Steps;
	}
}

void UPtInputSubsystem::SetPointerRay(const FVector& Origin, const FVector& Direction)
{
	bPointerValid = false;
	if (FMath::Abs(Direction.Z) > UE_KINDA_SMALL_NUMBER)
	{
		const double Along = -Origin.Z / Direction.Z;
		if (Along > 0.0)
		{
			const FVector Hit = Origin + Along * Direction;
			if (Hit.Size2D() < PtInputDetail::MaxPointerDistanceCm)
			{
				Pointer = FVector(Hit.X, Hit.Y, 0.0);
				bPointerValid = true;
			}
		}
	}
	if (bPointerValid && PtInputDetail::IsPointing(Mode) && (!bPointerSent || !Pointer.Equals(PointerSent, 0.01)))
	{
		bPointerSent = true;
		PointerSent = Pointer;
		OnPointerMoved.Broadcast(Pointer);
	}
}

void UPtInputSubsystem::ClearPointer()
{
	bPointerValid = false;
	bScreenValid = false;
}

void UPtInputSubsystem::SetPointerScreen(const FVector2D& Normalised)
{
	bScreenValid = true;
	Screen = Normalised;
	if (SlotAction != EPtCameraSlotAction::None)
	{
		UpdateSlotChoice();
	}
}

void UPtInputSubsystem::Update(float DeltaSeconds)
{
	ModeSeconds += DeltaSeconds;
	const FVector2D Look = PendingLook;
	const float Wheel = PendingWheel;
	PendingLook = FVector2D::ZeroVector;
	PendingWheel = 0.0f;

	if (SlotAction != EPtCameraSlotAction::None)
	{
		// pooltool's cam_save and cam_load modes: the mouse points at a slot, nothing else moves.
		UpdateSlotChoice();
		return;
	}
	switch (Mode)
	{
	case EPtInputMode::Aim:
		UpdateAim(DeltaSeconds, Look, Wheel);
		break;
	case EPtInputMode::BallInHand:
	case EPtInputMode::CallShot:
		UpdatePointing(Look, Wheel);
		break;
	case EPtInputMode::Watch:
	case EPtInputMode::Viewer:
		UpdatePlaying(DeltaSeconds, Look, Wheel);
		break;
	default:
		break;
	}
}

// ---- Collaborators ---------------------------------------------------------------------

void UPtInputSubsystem::SetMinimumElevationSource(TFunction<double(const FPtStroke&, const FVector&)> Source)
{
	MinimumElevationSource = MoveTemp(Source);
}

double UPtInputSubsystem::GetMinimumElevation() const
{
	FVector Location;
	double Radius = PtInputTuning::DefaultBallRadiusMetres;
	const bool bBall = FindCueBall(Location, Radius);
	double Minimum = 0.0;
	if (MinimumElevationSource)
	{
		Minimum = MinimumElevationSource(Stroke, Location);
	}
	else if (bBall)
	{
		const UWorld* World = GetWorld();
		if (const UPtCueSubsystem* Cue = World != nullptr ? World->GetSubsystem<UPtCueSubsystem>() : nullptr)
		{
			Minimum = Cue->GetMinimumElevation(Stroke, Location);
		}
	}
	return FMath::Clamp(Minimum, 0.0, PtInputTuning::MaxElevationDegrees);
}

bool UPtInputSubsystem::FindCueBall(FVector& OutLocation, double& OutRadiusMetres) const
{
	OutLocation = FVector::ZeroVector;
	OutRadiusMetres = PtInputTuning::DefaultBallRadiusMetres;
	const UWorld* World = GetWorld();
	if (World == nullptr)
	{
		return false;
	}
	const UPtTableSubsystem* Tables = World->GetSubsystem<UPtTableSubsystem>();
	if (Tables == nullptr)
	{
		return false;
	}
	// The stroke's ball, else the state's cue_ball, else pooltool's usual cue ball ids.
	TArray<FString> Ids;
	if (!Stroke.CueBall.IsEmpty())
	{
		Ids.Add(Stroke.CueBall);
	}
	else
	{
		const UPtGameFlowSubsystem* Flow = World->GetSubsystem<UPtGameFlowSubsystem>();
		if (Flow != nullptr && Flow->GetState().IsSet() && !Flow->GetState()->CueBall.IsEmpty())
		{
			Ids.Add(Flow->GetState()->CueBall);
		}
		Ids.Add(TEXT("cue"));
		Ids.Add(TEXT("white"));
	}
	for (const FString& Id : Ids)
	{
		if (const APtBallActor* Ball = Tables->FindBall(Id))
		{
			OutLocation = Ball->GetActorLocation();
			OutRadiusMetres = Ball->GetRadiusCm() / 100.0;
			return true;
		}
	}
	return false;
}

// ---- Presses and releases ----------------------------------------------------------------

void UPtInputSubsystem::OnPressed(EPtInputControl Control)
{
	using C = EPtInputControl;
	switch (Control)
	{
	case C::Cancel:
		OnCancel.Broadcast();
		break;
	case C::Help:
		OnToggleHelp.Broadcast();
		break;
	case C::Move:
		// pooltool's v in aim mode enters the view with the pan active while v is held.
		if (Mode == EPtInputMode::Aim && Stage == EPtAimStage::Aim)
		{
			SetStage(EPtAimStage::View);
		}
		break;
	case C::AimKey:
		if (Mode == EPtInputMode::Aim)
		{
			if (Stage == EPtAimStage::View)
			{
				SetStage(EPtAimStage::Aim);
			}
		}
		else if (Mode == EPtInputMode::Watch)
		{
			OnRequestAim.Broadcast();
		}
		break;
	case C::Stroke:
		if (Mode == EPtInputMode::Aim && Stage != EPtAimStage::Stroke && bStrokeArmed)
		{
			StageBeforeStroke = Stage;
			Recording.Reset();
			StrokeClock = 0.0;
			StrokeDrawBack = 0.0;
			SetStage(EPtAimStage::Stroke);
		}
		break;
	case C::Shoot:
		if (Mode == EPtInputMode::Aim && Stage != EPtAimStage::Stroke)
		{
			UE_LOG(LogPoolTool, Log, TEXT("[Input] shoot V0 %.3f phi %.3f theta %.3f a %.3f b %.3f"), Stroke.V0, Stroke.PhiDegrees,
				Stroke.ThetaDegrees, Stroke.A, Stroke.B);
			OnShootRequested.Broadcast(Stroke);
		}
		break;
	case C::BallInHand:
		if (Mode == EPtInputMode::Aim)
		{
			OnRequestBallInHand.Broadcast();
		}
		break;
	case C::CallShot:
		if (Mode == EPtInputMode::Aim)
		{
			OnRequestCallShot.Broadcast();
		}
		break;
	case C::PickBall:
		if (Mode == EPtInputMode::Aim)
		{
			OnRequestPickBall.Broadcast();
		}
		break;
	case C::TogglePause:
		OnTogglePause.Broadcast();
		break;
	case C::Faster:
		OnFaster.Broadcast();
		break;
	case C::Slower:
		OnSlower.Broadcast();
		break;
	case C::Restart:
		OnRewind.Broadcast();
		break;
	case C::Undo:
		OnUndoShot.Broadcast();
		break;
	case C::CameraSave:
	case C::CameraLoad:
		if (SlotAction == EPtCameraSlotAction::None)
		{
			SlotAction = Control == C::CameraSave ? EPtCameraSlotAction::Save : EPtCameraSlotAction::Load;
			SlotChoice = -1; // forces the first broadcast
			UpdateSlotChoice();
		}
		break;
	default:
		break;
	}
}

void UPtInputSubsystem::OnReleased(EPtInputControl Control)
{
	using C = EPtInputControl;
	switch (Control)
	{
	case C::Stroke:
		bStrokeArmed = true;
		if (Stage == EPtAimStage::Stroke)
		{
			EndStroke();
		}
		break;
	case C::PreviousShot:
		OnPreviousShot.Broadcast();
		break;
	case C::NextShot:
		OnNextShot.Broadcast();
		break;
	case C::Confirm:
		OnConfirm.Broadcast();
		break;
	case C::Parallel:
		OnToggleParallel.Broadcast();
		break;
	case C::BallInHand:
		if (Mode == EPtInputMode::BallInHand)
		{
			OnCancel.Broadcast();
		}
		break;
	case C::CallShot:
	case C::PickBall:
		if (Mode == EPtInputMode::CallShot)
		{
			OnCancel.Broadcast();
		}
		break;
	case C::CameraSave:
	case C::CameraLoad:
	{
		const EPtCameraSlotAction Action = Control == C::CameraSave ? EPtCameraSlotAction::Save : EPtCameraSlotAction::Load;
		if (SlotAction != Action)
		{
			break;
		}
		UpdateSlotChoice();
		const int32 Slot = SlotChoice;
		SlotAction = EPtCameraSlotAction::None;
		SlotChoice = 0;
		OnCameraSlotChoice.Broadcast(SlotAction, SlotChoice);
		if (Slot >= 1)
		{
			UPtCameraSubsystem* Camera = GetWorld() != nullptr ? GetWorld()->GetSubsystem<UPtCameraSubsystem>() : nullptr;
			if (Action == EPtCameraSlotAction::Save)
			{
				CameraLog.SavedSlots.Add(Slot);
				if (Camera != nullptr)
				{
					Camera->SaveSlot(Slot);
				}
			}
			else
			{
				// pooltool restores the aim camera at once after loading in aim mode; looking at
				// the loaded camera needs the view.
				if (Mode == EPtInputMode::Aim && Stage == EPtAimStage::Aim)
				{
					SetStage(EPtAimStage::View);
				}
				CameraLog.LoadedSlots.Add(Slot);
				if (Camera != nullptr)
				{
					Camera->LoadSlot(Slot);
				}
			}
		}
		break;
	}
	default:
		break;
	}
}

void UPtInputSubsystem::UpdateSlotChoice()
{
	if (SlotAction == EPtCameraSlotAction::None)
	{
		return;
	}
	int32 Slot = 0;
	if (bScreenValid && Screen.X >= 0.0 && Screen.X <= 1.0 && Screen.Y >= 0.0 && Screen.Y <= 1.0)
	{
		// pooltool shows the nine slots in a row across the window.
		Slot = FMath::Clamp(FMath::FloorToInt32(Screen.X * PtInputTuning::CameraSlots) + 1, 1, PtInputTuning::CameraSlots);
	}
	if (Slot != SlotChoice)
	{
		SlotChoice = Slot;
		OnCameraSlotChoice.Broadcast(SlotAction, SlotChoice);
	}
}

// ---- Aim ---------------------------------------------------------------------------------

void UPtInputSubsystem::EnterAim()
{
	const FPtStroke Before = Stroke;
	bStrokeArmed = true;
	StrokeDrawBack = 0.0;
	if (Stage != EPtAimStage::Aim)
	{
		Stage = EPtAimStage::Aim;
		OnAimStageChanged.Broadcast(Stage);
	}
	// pooltool's aim mode fixes the camera on the cue ball, looking along the cue.
	CameraSetMode(EPtCameraMode::Aim);
	CameraFocusCueBall();
	CameraAimYaw();
	AvoidCushions();
	CommitStroke(Before);
}

void UPtInputSubsystem::SetStage(EPtAimStage NewStage)
{
	if (NewStage == Stage)
	{
		return;
	}
	Stage = NewStage;
	if (Stage == EPtAimStage::View)
	{
		CameraSetMode(EPtCameraMode::Orbit);
	}
	else if (Stage == EPtAimStage::Aim)
	{
		CameraSetMode(EPtCameraMode::Aim);
		CameraAimYaw();
	}
	OnAimStageChanged.Broadcast(Stage);
	UpdateCueVisibility();
}

void UPtInputSubsystem::UpdateAim(float DeltaSeconds, const FVector2D& Look, float Wheel)
{
	if (Stage == EPtAimStage::Stroke)
	{
		UpdateStroke(DeltaSeconds, Look.Y);
		return;
	}
	const FPtStroke Before = Stroke;
	const bool bFreeCursor = IsControlDown(EPtInputControl::FreeCursor);
	const FVector2D Mouse = bFreeCursor ? FVector2D::ZeroVector : Look;
	if (Wheel != 0.0f)
	{
		CameraZoom(Wheel * PtInputTuning::WheelZoomPerStep);
	}

	// pooltool's order (aim_task and view_task): zoom, pan or head, elevation, english,
	// power, else the mouse turns the cue (aim) or the camera (view).
	if (IsControlDown(EPtInputControl::Zoom) && !bFreeCursor)
	{
		CameraZoom(-Mouse.Y * PtInputTuning::ZoomSensitivity);
	}
	else if (Stage == EPtAimStage::View && IsControlDown(EPtInputControl::Move))
	{
		CameraPan(Mouse);
	}
	else if (Stage == EPtAimStage::Aim && IsControlDown(EPtInputControl::Head))
	{
		CameraOrbit(0.0, PtInputTuning::RotateSensitivityY * Mouse.Y);
		AvoidCushions();
		KeepCameraAboveCue();
	}
	else if (IsControlDown(EPtInputControl::Elevation))
	{
		ElevateCue(Mouse.Y);
	}
	else if (IsControlDown(EPtInputControl::English))
	{
		ApplyEnglish(Mouse);
	}
	else if (IsControlDown(EPtInputControl::Power))
	{
		ApplyPower(Mouse.Y);
	}
	else if (Stage == EPtAimStage::Aim)
	{
		RotateAim(DeltaSeconds, Mouse);
	}
	else
	{
		CameraOrbit(PtInputTuning::RotateSensitivityX * Mouse.X, PtInputTuning::RotateSensitivityY * Mouse.Y);
		AvoidCushions();
	}
	CommitStroke(Before);
}

void UPtInputSubsystem::ElevateCue(double LookY)
{
	// pooltool's aim_elevate_cue: within 0.2 degrees of the lowest elevation the cue sticks
	// to it again (and follows it when the aim changes), above it the player's value holds.
	double Elevation = FMath::Clamp(Stroke.ThetaDegrees + LookY * PtInputTuning::ElevateSensitivity, 0.0, PtInputTuning::MaxElevationDegrees);
	const double Minimum = GetMinimumElevation();
	if (Minimum >= Elevation - PtInputTuning::MagnetThresholdDegrees)
	{
		bMagnet = true;
		Elevation = Minimum;
	}
	else
	{
		bMagnet = false;
	}
	Stroke.ThetaDegrees = Elevation;
	if (Stage == EPtAimStage::Aim)
	{
		KeepCameraAboveCue();
	}
}

void UPtInputSubsystem::ApplyEnglish(const FVector2D& Look)
{
	// pooltool moves the cue tip's centre by 0.1 m per unit of mouse motion (right moves it
	// to the ball's right, a < 0); the contact point is that offset over (R + tip radius).
	FVector Location;
	double Radius = PtInputTuning::DefaultBallRadiusMetres;
	FindCueBall(Location, Radius);
	const double PerUnit = PtInputTuning::EnglishSensitivity / (Radius + PtInputTuning::TipRadiusMetres);
	double A = Stroke.A - Look.X * PerUnit;
	double B = Stroke.B + Look.Y * PerUnit;
	const double Norm = FMath::Sqrt(A * A + B * B);
	if (Norm > PtInputTuning::MaxEnglish)
	{
		A *= PtInputTuning::MaxEnglish / Norm;
		B *= PtInputTuning::MaxEnglish / Norm;
	}
	Stroke.A = A;
	Stroke.B = B;
	const double Minimum = GetMinimumElevation();
	if (bMagnet || Minimum >= Stroke.ThetaDegrees - PtInputTuning::MagnetThresholdDegrees)
	{
		Stroke.ThetaDegrees = Minimum;
	}
	if (Stage == EPtAimStage::Aim)
	{
		KeepCameraAboveCue();
	}
}

void UPtInputSubsystem::ApplyPower(double LookY)
{
	Stroke.V0 = FMath::Clamp(Stroke.V0 + LookY * PtInputTuning::PowerSensitivity, PtInputTuning::MinStrokeSpeed, PtInputTuning::MaxStrokeSpeed);
}

void UPtInputSubsystem::RotateAim(float DeltaSeconds, const FVector2D& Look)
{
	const bool bFine = IsControlDown(EPtInputControl::Fine);
	const double OldPhi = Stroke.PhiDegrees;
	const double KeyRate = bFine ? PtInputTuning::KeyboardRotationFineDegreesPerSecond : PtInputTuning::KeyboardRotationDegreesPerSecond;
	if (IsControlDown(EPtInputControl::RotateLeft))
	{
		Stroke.PhiDegrees = PtInputDetail::NormalisePhi(Stroke.PhiDegrees + KeyRate * DeltaSeconds);
	}
	else if (IsControlDown(EPtInputControl::RotateRight))
	{
		Stroke.PhiDegrees = PtInputDetail::NormalisePhi(Stroke.PhiDegrees - KeyRate * DeltaSeconds);
	}
	else
	{
		// The camera turns with the mouse and the cue follows the camera (pooltool's
		// rotate_via_mouse and fix_cue_stick_to_camera): mouse right turns right, phi falls.
		const double SensitivityX = bFine ? PtInputTuning::RotateFineSensitivityX : PtInputTuning::RotateSensitivityX;
		const double SensitivityY = bFine ? PtInputTuning::RotateFineSensitivityY : PtInputTuning::RotateSensitivityY;
		Stroke.PhiDegrees = PtInputDetail::NormalisePhi(Stroke.PhiDegrees - SensitivityX * Look.X);
		CameraOrbit(0.0, SensitivityY * Look.Y);
	}
	if (Stroke.PhiDegrees != OldPhi)
	{
		CameraAimYaw();
	}
	AvoidCushions();
	KeepCameraAboveCue();
}

void UPtInputSubsystem::AvoidCushions()
{
	// pooltool's cue_avoidance: never below the lowest elevation, and on it while the magnet holds.
	const double Minimum = GetMinimumElevation();
	if (Stroke.ThetaDegrees < Minimum || bMagnet)
	{
		Stroke.ThetaDegrees = Minimum;
	}
}

void UPtInputSubsystem::KeepCameraAboveCue()
{
	// pooltool keeps the camera at least 2 degrees above the cue in aim mode.
	const UWorld* World = GetWorld();
	UPtCameraSubsystem* Camera = World != nullptr ? World->GetSubsystem<UPtCameraSubsystem>() : nullptr;
	if (Camera == nullptr)
	{
		return;
	}
	const FTransform View = Camera->GetViewTransform();
	if (View.Equals(FTransform::Identity))
	{
		return; // no camera yet
	}
	const double CameraElevation = -View.Rotator().Pitch;
	const double Wanted = Stroke.ThetaDegrees + PtInputTuning::MinCameraAboveCueDegrees;
	if (CameraElevation < Wanted)
	{
		CameraOrbit(0.0, -(Wanted - CameraElevation));
	}
}

void UPtInputSubsystem::CommitStroke(const FPtStroke& Before)
{
	if (!PtInputDetail::SameStroke(Before, Stroke))
	{
		OnStrokeChanged.Broadcast(Stroke);
	}
}

// ---- Stroke ------------------------------------------------------------------------------

void UPtInputSubsystem::UpdateStroke(float DeltaSeconds, double LookY)
{
	if (!bStrokeArmed)
	{
		return;
	}
	// pooltool's stroke_cue_stick: the mouse moves the cue along its axis (down draws it
	// back), no faster forward than the top stroke speed allows; touching the ball after a
	// real stroke shoots with the speed of the last 0.1 s.
	StrokeClock += DeltaSeconds;
	double Dy = LookY;
	const double MaxMouseSpeed = PtInputTuning::MaxStrokeSpeed / PtInputTuning::StrokeSensitivity;
	if (DeltaSeconds > 0.0f)
	{
		const double MouseSpeed = Dy / DeltaSeconds;
		if (MouseSpeed > MaxMouseSpeed)
		{
			Dy *= MaxMouseSpeed / MouseSpeed;
		}
	}
	const double MaxBackstroke = PtInputTuning::CueLengthMetres * PtInputTuning::BackstrokeFraction;
	double Position = FMath::Min(MaxBackstroke, StrokeDrawBack - Dy * PtInputTuning::StrokeSensitivity);
	bool bStrike = false;
	if (Position < 0.0)
	{
		Position = 0.0;
		bStrike = Recording.IsShot();
	}
	const bool bMoved = Position != StrokeDrawBack;
	StrokeDrawBack = Position;
	Recording.Add(Position, StrokeClock);
	if (bMoved)
	{
		OnStrokeDraw.Broadcast(StrokeDrawBack * 100.0);
	}
	if (!bStrike)
	{
		return;
	}

	double V0 = PtInputTuning::StrokeFallbackV0;
	if (!Recording.V0(V0))
	{
		V0 = PtInputTuning::StrokeFallbackV0;
	}
	const FPtStroke Before = Stroke;
	Stroke.V0 = FMath::Clamp(V0, PtInputTuning::MinStrokeSpeed, PtInputTuning::MaxStrokeSpeed);
	CommitStroke(Before);
	bStrokeArmed = false;
	EndStroke();
	UE_LOG(LogPoolTool, Log, TEXT("[Input] stroke: V0 %.3f m/s from %d samples"), Stroke.V0, Recording.Num());
	OnShootRequested.Broadcast(Stroke);
}

void UPtInputSubsystem::EndStroke()
{
	const bool bWasDrawn = StrokeDrawBack != 0.0;
	StrokeDrawBack = 0.0;
	if (Stage == EPtAimStage::Stroke)
	{
		SetStage(StageBeforeStroke);
	}
	if (bWasDrawn)
	{
		OnStrokeDraw.Broadcast(0.0);
	}
}

void UPtInputSubsystem::UpdateCueVisibility()
{
	bool bWant = false;
	if (Mode == EPtInputMode::Aim)
	{
		bWant = Stage != EPtAimStage::View || IsControlDown(EPtInputControl::Elevation) || IsControlDown(EPtInputControl::English)
			|| IsControlDown(EPtInputControl::Power);
	}
	if (bWant != bCueVisible)
	{
		bCueVisible = bWant;
		OnCueVisibilityChanged.Broadcast(bCueVisible);
	}
}

// ---- Pointer and playback modes ------------------------------------------------------------

void UPtInputSubsystem::UpdatePointing(const FVector2D& Look, float Wheel)
{
	if (Wheel != 0.0f)
	{
		CameraZoom(Wheel * PtInputTuning::WheelZoomPerStep);
	}
	// Mouse motion arrives here only while a button is held (the cursor is free).
	if (IsControlDown(EPtInputControl::Orbit))
	{
		CameraOrbit(PtInputTuning::RotateSensitivityX * Look.X, PtInputTuning::RotateSensitivityY * Look.Y);
	}
	else if (IsControlDown(EPtInputControl::Pan))
	{
		CameraPan(Look);
	}
}

void UPtInputSubsystem::UpdatePlaying(float DeltaSeconds, const FVector2D& Look, float Wheel)
{
	if (Wheel != 0.0f)
	{
		CameraZoom(Wheel * PtInputTuning::WheelZoomPerStep);
	}
	const bool bFreeCursor = IsControlDown(EPtInputControl::FreeCursor);
	const FVector2D Mouse = bFreeCursor ? FVector2D::ZeroVector : Look;
	// pooltool's shot_view_task: zoom, pan, else rotate once the first 0.3 s are over.
	if (IsControlDown(EPtInputControl::Zoom) && !bFreeCursor)
	{
		CameraZoom(-Mouse.Y * PtInputTuning::ZoomSensitivity);
	}
	else if (IsControlDown(EPtInputControl::Move))
	{
		CameraPan(Mouse);
	}
	else if (ModeSeconds > PtInputTuning::RotateDowntimeSeconds)
	{
		CameraOrbit(PtInputTuning::RotateSensitivityX * Mouse.X, PtInputTuning::RotateSensitivityY * Mouse.Y);
	}

	// pooltool's shot_animation_task: rewind before fast forward, scaled by the playback speed.
	const bool bBack = IsControlDown(EPtInputControl::ScrubBack);
	if (bBack || IsControlDown(EPtInputControl::ScrubForward))
	{
		const double Rate = IsControlDown(EPtInputControl::Fine) ? PtInputTuning::ScrubFineSecondsPerSecond : PtInputTuning::ScrubSecondsPerSecond;
		double Speed = 1.0;
		if (const UPtPlaybackSubsystem* Playback = GetWorld() != nullptr ? GetWorld()->GetSubsystem<UPtPlaybackSubsystem>() : nullptr)
		{
			Speed = Playback->GetSpeed();
		}
		OnScrub.Broadcast((bBack ? -1.0 : 1.0) * Rate * DeltaSeconds * Speed);
	}
}

// ---- Camera (C5) ---------------------------------------------------------------------------

void UPtInputSubsystem::CameraOrbit(double DeltaYaw, double DeltaPitch)
{
	if (DeltaYaw == 0.0 && DeltaPitch == 0.0)
	{
		return;
	}
	CameraLog.OrbitYaw += DeltaYaw;
	CameraLog.OrbitPitch += DeltaPitch;
	++CameraLog.NumOrbit;
	if (UPtCameraSubsystem* Camera = GetWorld() != nullptr ? GetWorld()->GetSubsystem<UPtCameraSubsystem>() : nullptr)
	{
		Camera->Orbit(static_cast<float>(DeltaYaw), static_cast<float>(DeltaPitch));
	}
}

void UPtInputSubsystem::CameraZoom(double S)
{
	if (S == 0.0)
	{
		return;
	}
	UPtCameraSubsystem* Camera = GetWorld() != nullptr ? GetWorld()->GetSubsystem<UPtCameraSubsystem>() : nullptr;
	if (GetCameraMode() == EPtCameraMode::Free)
	{
		const FVector Delta(S * 100.0, 0.0, 0.0);
		CameraLog.MoveFree += Delta;
		if (Camera != nullptr)
		{
			Camera->MoveFree(Delta);
		}
		return;
	}
	CameraLog.Zoom += S;
	++CameraLog.NumZoom;
	if (Camera != nullptr)
	{
		Camera->Zoom(static_cast<float>(S));
	}
}

void UPtInputSubsystem::CameraPan(const FVector2D& LookDelta)
{
	if (LookDelta.IsZero())
	{
		return;
	}
	// pooltool's move_fixation_via_mouse: 0.6 m per unit, mouse right to the right of the
	// view, mouse up away from the camera.
	const FVector2D Centimetres = LookDelta * (PtInputTuning::MoveSensitivityMetres * 100.0);
	UPtCameraSubsystem* Camera = GetWorld() != nullptr ? GetWorld()->GetSubsystem<UPtCameraSubsystem>() : nullptr;
	if (GetCameraMode() == EPtCameraMode::Free)
	{
		const FVector Delta(0.0, Centimetres.X, Centimetres.Y);
		CameraLog.MoveFree += Delta;
		if (Camera != nullptr)
		{
			Camera->MoveFree(Delta);
		}
		return;
	}
	CameraLog.Pan += Centimetres;
	++CameraLog.NumPan;
	if (Camera != nullptr)
	{
		Camera->Pan(Centimetres);
	}
}

void UPtInputSubsystem::CameraSetMode(EPtCameraMode CameraMode)
{
	CameraLog.Mode = CameraMode;
	if (UPtCameraSubsystem* Camera = GetWorld() != nullptr ? GetWorld()->GetSubsystem<UPtCameraSubsystem>() : nullptr)
	{
		Camera->SetMode(CameraMode);
	}
}

void UPtInputSubsystem::CameraAimYaw()
{
	const double Yaw = PtUnits::YawFromPhi(Stroke.PhiDegrees);
	CameraLog.AimYaw = Yaw;
	if (UPtCameraSubsystem* Camera = GetWorld() != nullptr ? GetWorld()->GetSubsystem<UPtCameraSubsystem>() : nullptr)
	{
		Camera->SetAimYaw(Yaw);
	}
}

void UPtInputSubsystem::CameraFocusCueBall()
{
	FVector Location;
	double Radius = PtInputTuning::DefaultBallRadiusMetres;
	if (!FindCueBall(Location, Radius))
	{
		return;
	}
	if (UPtCameraSubsystem* Camera = GetWorld() != nullptr ? GetWorld()->GetSubsystem<UPtCameraSubsystem>() : nullptr)
	{
		Camera->SetFocus(Location);
	}
}

EPtCameraMode UPtInputSubsystem::GetCameraMode() const
{
	const UWorld* World = GetWorld();
	const UPtCameraSubsystem* Camera = World != nullptr ? World->GetSubsystem<UPtCameraSubsystem>() : nullptr;
	return Camera != nullptr ? Camera->GetMode() : EPtCameraMode::Orbit;
}
