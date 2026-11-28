// Owner: C8 (input and stroke). See PtPlayerController.h.

#include "Input/PtPlayerController.h"

#include "Core/PtLog.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "EnhancedPlayerInput.h"
#include "Input/PtEnhancedInputBridge.h"
#include "Input/PtInputSubsystem.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "InputModifiers.h"

namespace PtPlayerControllerDetail
{
	constexpr int32 NumControls = static_cast<int32>(EPtInputControl::Count);
	constexpr int32 NumModes = static_cast<int32>(EPtInputMode::None) + 1;

	/** One rebuild for the whole swap, keeping held keys' state, and never ignoring a held key. */
	FModifyContextOptions SwapOptions(bool bForce)
	{
		FModifyContextOptions Options;
		Options.bIgnoreAllPressedKeysUntilRelease = false;
		Options.bForceImmediately = bForce;
		return Options;
	}
}

APtPlayerController::APtPlayerController()
{
	bShowMouseCursor = true;
	bEnableClickEvents = false;
	bEnableMouseOverEvents = false;
	OverridePlayerInputClass = UEnhancedPlayerInput::StaticClass();
}

// ---- Setup ---------------------------------------------------------------------------------

void APtPlayerController::SetupInputComponent()
{
	if (InputComponent == nullptr)
	{
		InputComponent = NewObject<UEnhancedInputComponent>(this, TEXT("PtInputComponent"));
		InputComponent->RegisterComponent();
	}
	Super::SetupInputComponent();
	CreateInputObjects();
	BindActions();
	bContextApplied = false;
	SyncInputMode();
}

void APtPlayerController::CreateInputObjects()
{
	using namespace PtPlayerControllerDetail;
	if (ControlActions.Num() == NumControls)
	{
		return;
	}
	ControlActions.SetNum(NumControls);
	for (int32 Index = 0; Index < NumControls; ++Index)
	{
		const FString Name = TEXT("IA_") + PtInput::ControlName(static_cast<EPtInputControl>(Index));
		UInputAction* Action = NewObject<UInputAction>(this, FName(*Name), RF_Transient);
		Action->ValueType = EInputActionValueType::Boolean;
		ControlActions[Index] = Action;
	}
	LookAction = NewObject<UInputAction>(this, TEXT("IA_Look"), RF_Transient);
	LookAction->ValueType = EInputActionValueType::Axis2D;
	WheelAction = NewObject<UInputAction>(this, TEXT("IA_Wheel"), RF_Transient);
	WheelAction->ValueType = EInputActionValueType::Axis1D;

	ModeContexts.SetNum(NumModes);
	for (const EPtInputMode Mode : PtInput::ModesWithInput())
	{
		const FString Name = TEXT("IMC_") + PtInput::ModeName(Mode);
		UInputMappingContext* Context = NewObject<UInputMappingContext>(this, FName(*Name), RF_Transient);
		const uint32 Bit = PtInput::ModeBit(Mode);
		for (const FPtKeyBinding& Binding : PtInput::GetKeyBindings())
		{
			if ((Binding.Modes & Bit) != 0)
			{
				Context->MapKey(ControlActions[static_cast<int32>(Binding.Control)], Binding.Key);
			}
		}
		for (const FPtAxisBinding& Binding : PtInput::GetAxisBindings())
		{
			if ((Binding.Modes & Bit) == 0)
			{
				continue;
			}
			UInputAction* Action = Binding.Axis == EPtInputAxis::Look ? LookAction.Get() : WheelAction.Get();
			FEnhancedActionKeyMapping& Mapping = Context->MapKey(Action, Binding.Key);
			if (Binding.bSwizzleToY)
			{
				UInputModifierSwizzleAxis* Swizzle = NewObject<UInputModifierSwizzleAxis>(Context);
				Swizzle->Order = EInputAxisSwizzle::YXZ;
				Mapping.Modifiers.Add(Swizzle);
			}
		}
		ModeContexts[static_cast<int32>(Mode)] = Context;
	}
}

void APtPlayerController::BindActions()
{
	using namespace PtPlayerControllerDetail;
	UEnhancedInputComponent* Component = Cast<UEnhancedInputComponent>(InputComponent);
	if (Component == nullptr)
	{
		UE_LOG(LogPoolTool, Error, TEXT("[Input] the input component is not an Enhanced Input component; no input"));
		return;
	}
	if (bBound)
	{
		Component->ClearActionEventBindings();
	}
	for (int32 Index = 0; Index < NumControls; ++Index)
	{
		const EPtInputControl Control = static_cast<EPtInputControl>(Index);
		const UInputAction* Action = ControlActions[Index];
		Component->BindAction(Action, ETriggerEvent::Started, this, &APtPlayerController::HandleControlStarted, Control);
		Component->BindAction(Action, ETriggerEvent::Completed, this, &APtPlayerController::HandleControlEnded, Control);
		// A held key whose mapping went away (mode change) ends as Canceled.
		Component->BindAction(Action, ETriggerEvent::Canceled, this, &APtPlayerController::HandleControlEnded, Control);
	}
	Component->BindAction(LookAction, ETriggerEvent::Triggered, this, &APtPlayerController::HandleLook);
	Component->BindAction(WheelAction, ETriggerEvent::Triggered, this, &APtPlayerController::HandleWheel);
	bBound = true;
}

// ---- Mode, contexts, cursor ------------------------------------------------------------

UPtInputSubsystem* APtPlayerController::GetInputSubsystem() const
{
	const UWorld* World = GetWorld();
	return World != nullptr ? World->GetSubsystem<UPtInputSubsystem>() : nullptr;
}

IEnhancedInputSubsystemInterface* APtPlayerController::GetEnhancedInput()
{
	if (const ULocalPlayer* LocalPlayer = GetLocalPlayer())
	{
		if (UEnhancedInputLocalPlayerSubsystem* Subsystem = LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>())
		{
			return Subsystem;
		}
	}
	UEnhancedPlayerInput* EnhancedInput = Cast<UEnhancedPlayerInput>(PlayerInput);
	if (EnhancedInput == nullptr)
	{
		return nullptr;
	}
	if (Bridge == nullptr)
	{
		Bridge = NewObject<UPtEnhancedInputBridge>(this, TEXT("PtEnhancedInputBridge"));
	}
	Bridge->Init(EnhancedInput);
	return Bridge;
}

void APtPlayerController::SyncInputMode()
{
	UPtInputSubsystem* Input = GetInputSubsystem();
	if (Input == nullptr || ModeContexts.Num() == 0)
	{
		return;
	}
	const EPtInputMode Wanted = Input->GetInputMode();
	if (!bContextApplied || Wanted != AppliedMode)
	{
		if (IEnhancedInputSubsystemInterface* EnhancedInput = GetEnhancedInput())
		{
			// Remove and add without rebuilding, then rebuild once: a key mapped in both
			// contexts keeps its state, so a held g (Aim -> BallInHand) neither starts again
			// nor ends; its release reaches the new mode.
			const FModifyContextOptions Deferred = PtPlayerControllerDetail::SwapOptions(false);
			for (const TObjectPtr<UInputMappingContext>& Context : ModeContexts)
			{
				if (Context != nullptr && Context != ModeContexts[static_cast<int32>(Wanted)])
				{
					EnhancedInput->RemoveMappingContext(Context, Deferred);
				}
			}
			if (const UInputMappingContext* Context = ModeContexts[static_cast<int32>(Wanted)])
			{
				EnhancedInput->AddMappingContext(Context, 0, Deferred);
			}
			EnhancedInput->RequestRebuildControlMappings(PtPlayerControllerDetail::SwapOptions(true));
			AppliedMode = Wanted;
			bContextApplied = true;
		}
	}
	ApplyCursor();
}

void APtPlayerController::ApplyCursor()
{
	const UPtInputSubsystem* Input = GetInputSubsystem();
	const bool bRelative = Input != nullptr && Input->WantsRelativeMouse();
	const EPtInputMode Mode = Input != nullptr ? Input->GetInputMode() : EPtInputMode::None;
	CurrentMouseCursor = Mode == EPtInputMode::BallInHand || Mode == EPtInputMode::CallShot ? EMouseCursor::Crosshairs : EMouseCursor::Default;
	// The cursor's visibility is checked too: whoever hid or showed it meanwhile (a menu that
	// restored an older cursor), the mode decides, or the pointer would stay cleared (E1.2).
	if (bCursorApplied && bRelative == bAppliedRelative && bShowMouseCursor == !bRelative)
	{
		return;
	}
	bCursorApplied = true;
	bAppliedRelative = bRelative;
	if (bRelative)
	{
		// pooltool's relative mouse: hidden, captured, every motion steers.
		bShowMouseCursor = false;
		FInputModeGameOnly InputMode;
		InputMode.SetConsumeCaptureMouseDown(true);
		SetInputMode(InputMode);
	}
	else
	{
		// A visible cursor for the pointer, the menus and buttons; motion arrives while a button is held.
		bShowMouseCursor = true;
		FInputModeGameAndUI InputMode;
		InputMode.SetHideCursorDuringCapture(false);
		InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		SetInputMode(InputMode);
	}
}

FVector2D APtPlayerController::GetMouseReferenceSize() const
{
	int32 SizeX = 0;
	int32 SizeY = 0;
	GetViewportSize(SizeX, SizeY);
	if (SizeX > 0 && SizeY > 0)
	{
		return FVector2D(SizeX, SizeY);
	}
	return FVector2D(PtInputTuning::ReferenceViewportWidth, PtInputTuning::ReferenceViewportHeight);
}

// ---- Every frame ---------------------------------------------------------------------------

void APtPlayerController::PlayerTick(float DeltaTime)
{
	// The context of a mode set during the previous frame applies before this frame's input.
	SyncInputMode();
	Super::PlayerTick(DeltaTime);
	if (UPtInputSubsystem* Input = GetInputSubsystem())
	{
		UpdatePointer(*Input);
		Input->Update(DeltaTime);
	}
	ApplyCursor();
}

void APtPlayerController::UpdatePointer(UPtInputSubsystem& Input)
{
	float X = 0.0f;
	float Y = 0.0f;
	if (!bShowMouseCursor || !GetMousePosition(X, Y))
	{
		Input.ClearPointer();
		return;
	}
	int32 SizeX = 0;
	int32 SizeY = 0;
	GetViewportSize(SizeX, SizeY);
	if (SizeX > 0 && SizeY > 0)
	{
		Input.SetPointerScreen(FVector2D(X / SizeX, Y / SizeY));
	}
	FVector Origin;
	FVector Direction;
	if (DeprojectScreenPositionToWorld(X, Y, Origin, Direction))
	{
		Input.SetPointerRay(Origin, Direction);
	}
}

// ---- Action handlers -------------------------------------------------------------------------

void APtPlayerController::HandleControlStarted(EPtInputControl Control)
{
	if (UPtInputSubsystem* Input = GetInputSubsystem())
	{
		Input->SetControl(Control, true);
	}
}

void APtPlayerController::HandleControlEnded(EPtInputControl Control)
{
	if (UPtInputSubsystem* Input = GetInputSubsystem())
	{
		Input->SetControl(Control, false);
	}
}

void APtPlayerController::HandleLook(const FInputActionValue& Value)
{
	UPtInputSubsystem* Input = GetInputSubsystem();
	if (Input == nullptr)
	{
		return;
	}
	// Mouse counts to pooltool's normalised units: the window spans 2 in each direction.
	const FVector2D Counts = Value.Get<FVector2D>();
	const FVector2D Size = GetMouseReferenceSize();
	Input->AddLookDelta(FVector2D(2.0 * Counts.X / Size.X, 2.0 * Counts.Y / Size.Y));
}

void APtPlayerController::HandleWheel(const FInputActionValue& Value)
{
	if (UPtInputSubsystem* Input = GetInputSubsystem())
	{
		Input->AddWheel(Value.Get<float>());
	}
}

// ---- Accessors -----------------------------------------------------------------------------

const UInputAction* APtPlayerController::GetControlAction(EPtInputControl Control) const
{
	const int32 Index = static_cast<int32>(Control);
	return ControlActions.IsValidIndex(Index) ? ControlActions[Index].Get() : nullptr;
}

const UInputMappingContext* APtPlayerController::GetModeContext(EPtInputMode Mode) const
{
	const int32 Index = static_cast<int32>(Mode);
	return ModeContexts.IsValidIndex(Index) ? ModeContexts[Index].Get() : nullptr;
}
