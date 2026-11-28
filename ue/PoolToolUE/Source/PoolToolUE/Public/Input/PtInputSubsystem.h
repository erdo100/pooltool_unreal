// Owner: C8 (input and stroke). B1 wrote this stub; the public API below is frozen for wave
// C (C4, C6, C9, C11, C12, C13 use it). C8 also owns APtPlayerController, which binds the
// Enhanced Input actions (created in C++, no assets) and calls into this subsystem and
// into C5's camera.
//
// Holds the stroke being set up (aim phi, elevation theta, contact point a/b, power V0)
// and reports what the player does in the current input mode.

#pragma once

#include "CoreMinimal.h"
#include "Core/PtTypes.h"
#include "Subsystems/WorldSubsystem.h"

#include "PtInputSubsystem.generated.h"

DECLARE_MULTICAST_DELEGATE_OneParam(FPtOnStroke, const FPtStroke& /*Stroke*/);
DECLARE_MULTICAST_DELEGATE_OneParam(FPtOnPointer, const FVector& /*WorldPointOnCloth*/);
DECLARE_MULTICAST_DELEGATE(FPtOnInputEvent);

UCLASS()
class POOLTOOLUE_API UPtInputSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	/** What the input does now (C9 switches it with the game phase). */
	void SetInputMode(EPtInputMode Mode);
	EPtInputMode GetInputMode() const;

	/** The stroke being set up. */
	const FPtStroke& GetStroke() const;
	/** Replace it (new shot, theta clamped by cue collision); fires OnStrokeChanged. */
	void SetStroke(const FPtStroke& Stroke);

	/** Where the mouse points on the cloth plane (Z = ball centre height is the caller's), false if off. */
	bool GetPointerOnCloth(FVector& OutWorldPoint) const;

	/** The stroke changed (aim, elevation, contact point, power). */
	FPtOnStroke OnStrokeChanged;
	/** The player struck (Aim mode). */
	FPtOnStroke OnShootRequested;
	/** The pointer moved over the cloth (BallInHand, CallShot modes). */
	FPtOnPointer OnPointerMoved;
	/** Confirm (click, Enter): place the ball, choose the ball or pocket. */
	FPtOnInputEvent OnConfirm;
	/** Back (Esc): leave a mode, close the viewer, open the pause menu. */
	FPtOnInputEvent OnCancel;
	/** Watch and Viewer modes: next and previous shot, pause, rewind, faster, slower. */
	FPtOnInputEvent OnNextShot;
	FPtOnInputEvent OnPreviousShot;
	FPtOnInputEvent OnTogglePause;
	FPtOnInputEvent OnRewind;
	FPtOnInputEvent OnFaster;
	FPtOnInputEvent OnSlower;
	/** Toggle the help overlay. */
	FPtOnInputEvent OnToggleHelp;

private:
	EPtInputMode Mode = EPtInputMode::None;
	FPtStroke Stroke;
};
