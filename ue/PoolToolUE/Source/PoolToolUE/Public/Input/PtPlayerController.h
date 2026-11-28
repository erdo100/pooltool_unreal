// Owner: C8 (input and stroke). B1 wrote the stub; APtGameMode (C9) uses this class as its
// PlayerControllerClass, so the class name is frozen.
//
// The player controller creates the Enhanced Input objects in C++ (no assets): one boolean
// UInputAction per EPtInputControl, a 2D "Look" action (MouseX, MouseY) and a 1D "Wheel"
// action, and one UInputMappingContext per EPtInputMode built from the key map
// (PtInput::GetKeyBindings). It applies the context of UPtInputSubsystem's mode, shows or
// captures the mouse as the mode wants, and feeds the subsystem: controls down and up,
// mouse motion in pooltool's units (half the window), the wheel, the pointer ray. All
// behaviour lives in UPtInputSubsystem.

#pragma once

#include "CoreMinimal.h"
#include "Core/PtTypes.h"
#include "GameFramework/PlayerController.h"
#include "Input/PtInputControls.h"

#include "PtPlayerController.generated.h"

class IEnhancedInputSubsystemInterface;
class UInputAction;
class UInputMappingContext;
class UPtEnhancedInputBridge;
class UPtInputSubsystem;
struct FInputActionValue;

UCLASS()
class POOLTOOLUE_API APtPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	APtPlayerController();

	/** The action of a control (created with the controller's input component). */
	const UInputAction* GetControlAction(EPtInputControl Control) const;
	const UInputAction* GetLookAction() const { return LookAction; }
	const UInputAction* GetWheelAction() const { return WheelAction; }

	/** The mapping context of an input mode; none for None. */
	const UInputMappingContext* GetModeContext(EPtInputMode Mode) const;

	/** The mode whose mapping context is applied now (None before the first). */
	EPtInputMode GetAppliedInputMode() const { return AppliedMode; }

	/** Whether the mouse is captured and hidden now (relative, as pooltool's aim and shot modes). */
	bool IsMouseRelative() const { return bAppliedRelative; }

	/** The size mouse motion is measured against: the viewport, else pooltool's 1152 x 720 (no viewport: tests). */
	FVector2D GetMouseReferenceSize() const;

	/** Apply the subsystem's mode (mapping context, cursor) now; PlayerTick does it every frame. */
	void SyncInputMode();

	/**
	 * Forget the cursor and input mode applied last, so the next SyncInputMode (or PlayerTick)
	 * applies them again. For code that changed the cursor or the input mode behind the
	 * controller's back (C7's menu widget): the controller owns them.
	 */
	void InvalidateCursor() { bCursorApplied = false; }

	virtual void PlayerTick(float DeltaTime) override;

protected:
	virtual void SetupInputComponent() override;

private:
	void CreateInputObjects();
	void BindActions();
	void ApplyCursor();
	void UpdatePointer(UPtInputSubsystem& Input);
	IEnhancedInputSubsystemInterface* GetEnhancedInput();
	UPtInputSubsystem* GetInputSubsystem() const;

	void HandleControlStarted(EPtInputControl Control);
	void HandleControlEnded(EPtInputControl Control);
	void HandleLook(const FInputActionValue& Value);
	void HandleWheel(const FInputActionValue& Value);

	/** By EPtInputControl. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UInputAction>> ControlActions;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> LookAction;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> WheelAction;

	/** By EPtInputMode; null for None. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UInputMappingContext>> ModeContexts;

	/** Applies the contexts when there is no local player (tests). */
	UPROPERTY(Transient)
	TObjectPtr<UPtEnhancedInputBridge> Bridge;

	EPtInputMode AppliedMode = EPtInputMode::None;
	bool bContextApplied = false;
	bool bCursorApplied = false;
	bool bAppliedRelative = false;
	bool bBound = false;
};
