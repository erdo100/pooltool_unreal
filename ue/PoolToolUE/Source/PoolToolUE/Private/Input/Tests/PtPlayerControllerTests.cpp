// Owner: C8 (input and stroke). APtPlayerController end to end: keys and mouse motion go
// through the Enhanced Input objects it builds in C++ (actions, one mapping context per
// mode) into UPtInputSubsystem. No window: the controller has no local player, so its
// contexts are applied through UPtEnhancedInputBridge, and keys are injected as simulated
// key events, as Enhanced Input's own tests do.

#include "Core/Tests/PtTestUtils.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "EnhancedActionKeyMapping.h"
#include "EnhancedPlayerInput.h"
#include "Engine/World.h"
#include "GameFramework/PlayerInput.h"
#include "Input/PtInputSubsystem.h"
#include "Input/PtPlayerController.h"
#include "Input/Tests/PtInputTestUtils.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "InputKeyEventArgs.h"

namespace PtPlayerControllerTest
{
	constexpr float Dt = 1.0f / 60.0f;

	APtPlayerController* MakeController(FPtTestWorld& TestWorld)
	{
		FActorSpawnParameters Parameters;
		Parameters.ObjectFlags |= RF_Transient;
		APtPlayerController* Controller = TestWorld.Get()->SpawnActor<APtPlayerController>(Parameters);
		if (Controller != nullptr)
		{
			Controller->InitInputSystem();
		}
		return Controller;
	}

	void Press(APtPlayerController* Controller, const FKey& Key)
	{
		Controller->InputKey(FInputKeyEventArgs::CreateSimulated(Key, IE_Pressed, 1.0f));
		Controller->PlayerTick(Dt);
	}

	void Release(APtPlayerController* Controller, const FKey& Key)
	{
		Controller->InputKey(FInputKeyEventArgs::CreateSimulated(Key, IE_Released, 0.0f));
		Controller->PlayerTick(Dt);
	}

	void Tap(APtPlayerController* Controller, const FKey& Key)
	{
		Press(Controller, Key);
		Release(Controller, Key);
	}

	void Move(APtPlayerController* Controller, const FKey& Axis, float Counts)
	{
		Controller->InputKey(FInputKeyEventArgs::CreateSimulated(Axis, IE_Axis, Counts));
		Controller->PlayerTick(Dt);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtPlayerControllerContextsTest, "PoolToolUE.Input.Controller.Contexts", PtTestFlags)

bool FPtPlayerControllerContextsTest::RunTest(const FString& Parameters)
{
	using namespace PtPlayerControllerTest;
	FPtTestWorld TestWorld;
	APtPlayerController* Controller = MakeController(TestWorld);
	if (!TestNotNull(TEXT("controller"), Controller))
	{
		return false;
	}
	TestTrue(TEXT("enhanced player input"), Controller->PlayerInput != nullptr && Controller->PlayerInput->IsA<UEnhancedPlayerInput>());

	// One boolean action per control, Look 2D, Wheel 1D; one context per mode but None,
	// holding exactly the key map's rows for that mode.
	for (int32 Index = 0; Index < static_cast<int32>(EPtInputControl::Count); ++Index)
	{
		const UInputAction* Action = Controller->GetControlAction(static_cast<EPtInputControl>(Index));
		TestTrue(TEXT("boolean action for ") + PtInput::ControlName(static_cast<EPtInputControl>(Index)),
			Action != nullptr && Action->ValueType == EInputActionValueType::Boolean);
	}
	TestTrue(TEXT("look is 2D"), Controller->GetLookAction() != nullptr && Controller->GetLookAction()->ValueType == EInputActionValueType::Axis2D);
	TestTrue(TEXT("wheel is 1D"), Controller->GetWheelAction() != nullptr && Controller->GetWheelAction()->ValueType == EInputActionValueType::Axis1D);
	TestNull(TEXT("no context for None"), Controller->GetModeContext(EPtInputMode::None));
	for (const EPtInputMode Mode : PtInput::ModesWithInput())
	{
		const UInputMappingContext* Context = Controller->GetModeContext(Mode);
		if (!TestNotNull(TEXT("context for ") + PtInput::ModeName(Mode), Context))
		{
			continue;
		}
		int32 Expected = 0;
		for (const FPtKeyBinding& Binding : PtInput::GetKeyBindings())
		{
			if ((Binding.Modes & PtInput::ModeBit(Mode)) == 0)
			{
				continue;
			}
			++Expected;
			const UInputAction* Action = Controller->GetControlAction(Binding.Control);
			TestTrue(FString::Printf(TEXT("%s: %s -> %s"), *PtInput::ModeName(Mode), *Binding.Key.ToString(), *PtInput::ControlName(Binding.Control)),
				Context->GetMappings().ContainsByPredicate([&](const FEnhancedActionKeyMapping& Mapping) { return Mapping.Action == Action && Mapping.Key == Binding.Key; }));
		}
		for (const FPtAxisBinding& Binding : PtInput::GetAxisBindings())
		{
			Expected += (Binding.Modes & PtInput::ModeBit(Mode)) != 0 ? 1 : 0;
		}
		TestEqual(TEXT("mappings in ") + PtInput::ModeName(Mode), Context->GetMappings().Num(), Expected);
	}

	// The subsystem's mode decides the applied context and the mouse.
	UPtInputSubsystem* Input = TestWorld.Get()->GetSubsystem<UPtInputSubsystem>();
	TestTrue(TEXT("None at first"), Controller->GetAppliedInputMode() == EPtInputMode::None);
	TestFalse(TEXT("cursor free at first"), Controller->IsMouseRelative());
	Input->SetInputMode(EPtInputMode::Aim);
	Controller->PlayerTick(Dt);
	TestTrue(TEXT("aim context"), Controller->GetAppliedInputMode() == EPtInputMode::Aim);
	TestTrue(TEXT("relative mouse in aim"), Controller->IsMouseRelative());
	Input->SetInputMode(EPtInputMode::BallInHand);
	Controller->PlayerTick(Dt);
	TestTrue(TEXT("ball in hand context"), Controller->GetAppliedInputMode() == EPtInputMode::BallInHand);
	TestFalse(TEXT("cursor in ball in hand"), Controller->IsMouseRelative());
	TestTrue(TEXT("cursor shown"), Controller->bShowMouseCursor);

	// E1.2: something else hides the cursor (C7's menu restoring the cursor it saw when it
	// opened, which was older than the controller's): the controller shows it again, or the
	// pointer stays cleared and the ball in hand cannot be moved.
	Controller->SetShowMouseCursor(false);
	Controller->PlayerTick(Dt);
	TestTrue(TEXT("cursor shown again after someone hid it"), Controller->bShowMouseCursor);
	Input->SetInputMode(EPtInputMode::Aim);
	Controller->PlayerTick(Dt);
	Controller->SetShowMouseCursor(true);
	Controller->PlayerTick(Dt);
	TestFalse(TEXT("cursor hidden again in aim"), Controller->bShowMouseCursor);
	Controller->InvalidateCursor();
	Controller->PlayerTick(Dt);
	TestTrue(TEXT("relative after an invalidate"), Controller->IsMouseRelative() && !Controller->bShowMouseCursor);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtPlayerControllerKeysTest, "PoolToolUE.Input.Controller.Keys", PtTestFlags)

bool FPtPlayerControllerKeysTest::RunTest(const FString& Parameters)
{
	using namespace PtPlayerControllerTest;
	PtInputTest::FRecorder Recorder;
	FPtTestWorld TestWorld;
	PtInputTest::PlaceBall(TestWorld.Get(), TEXT("cue"), 0.5, 1.0);
	APtPlayerController* Controller = MakeController(TestWorld);
	if (!TestNotNull(TEXT("controller"), Controller))
	{
		return false;
	}
	UPtInputSubsystem* Input = TestWorld.Get()->GetSubsystem<UPtInputSubsystem>();
	Recorder.Bind(Input);
	FPtStroke Stroke;
	Stroke.PhiDegrees = 90.0;
	Stroke.CueBall = TEXT("cue");
	Input->SetStroke(Stroke);
	Input->SetInputMode(EPtInputMode::Aim);
	Controller->PlayerTick(Dt);
	Recorder.Reset();

	// Space shoots in aim.
	Tap(Controller, EKeys::SpaceBar);
	TestEqual(TEXT("space in aim"), Recorder.Joined(), FString(TEXT("Shoot")));

	// Mouse motion arrives as counts and is measured in half windows (1152 x 720 without a
	// viewport): 57.6 counts right are 0.1, the cue turns right by 1.9 degrees.
	TestTrue(TEXT("reference size"), Controller->GetMouseReferenceSize().Equals(FVector2D(1152.0, 720.0)));
	Move(Controller, EKeys::MouseX, 57.6f);
	TestNearlyEqual(TEXT("mouse x turns the cue"), Input->GetStroke().PhiDegrees, 90.0 - 1.9, 1e-4);
	// 36 counts up are 0.1: with b held the cue rises 1.3 degrees.
	Press(Controller, EKeys::B);
	TestTrue(TEXT("b held"), Input->IsControlDown(EPtInputControl::Elevation));
	Move(Controller, EKeys::MouseY, 36.0f);
	TestNearlyEqual(TEXT("mouse y with b raises the cue"), Input->GetStroke().ThetaDegrees, 1.3, 1e-4);
	Release(Controller, EKeys::B);
	TestFalse(TEXT("b released"), Input->IsControlDown(EPtInputControl::Elevation));

	// Keys of another mode do nothing here: n is for the playback.
	Recorder.Reset();
	Tap(Controller, EKeys::N);
	TestEqual(TEXT("n in aim"), Recorder.Joined(), FString());

	// pooltool's hold g: the press asks for ball in hand; the game switches the mode while g
	// is held; a click places; releasing g asks to leave. Nothing starts or ends twice on the
	// switch of mapping contexts.
	Input->OnRequestBallInHand.AddLambda([Input]() { Input->SetInputMode(EPtInputMode::BallInHand); });
	Recorder.Reset();
	Press(Controller, EKeys::G);
	Controller->PlayerTick(Dt);
	TestTrue(TEXT("ball in hand context"), Controller->GetAppliedInputMode() == EPtInputMode::BallInHand);
	TestTrue(TEXT("g still held"), Input->IsControlDown(EPtInputControl::BallInHand));
	Tap(Controller, EKeys::LeftMouseButton);
	Release(Controller, EKeys::G);
	TestEqual(TEXT("hold g, click, release g"), Recorder.Joined(), FString(TEXT("RequestBallInHand,Confirm,RequestLeave")));

	// The same key means another control in another mode: space pauses the playback.
	Input->SetInputMode(EPtInputMode::Watch);
	Controller->PlayerTick(Dt);
	Recorder.Reset();
	Tap(Controller, EKeys::SpaceBar);
	Tap(Controller, EKeys::Up);
	Tap(Controller, EKeys::R);
	Tap(Controller, EKeys::N);
	TestEqual(TEXT("watch keys"), Recorder.Joined(), FString(TEXT("TogglePause,Faster,Rewind,NextShot")));

	// Viewer: Enter toggles parallel mode, Esc closes.
	Input->SetInputMode(EPtInputMode::Viewer);
	Controller->PlayerTick(Dt);
	Recorder.Reset();
	Tap(Controller, EKeys::Enter);
	Tap(Controller, EKeys::Escape);
	TestEqual(TEXT("viewer keys"), Recorder.Joined(), FString(TEXT("ToggleParallel,Cancel")));

	// Menus: Esc only; None: nothing.
	Input->SetInputMode(EPtInputMode::Menu);
	Controller->PlayerTick(Dt);
	Recorder.Reset();
	Tap(Controller, EKeys::H);
	Tap(Controller, EKeys::Escape);
	TestEqual(TEXT("menu keys"), Recorder.Joined(), FString(TEXT("Cancel")));
	Input->SetInputMode(EPtInputMode::None);
	Controller->PlayerTick(Dt);
	Recorder.Reset();
	Tap(Controller, EKeys::Escape);
	Tap(Controller, EKeys::SpaceBar);
	TestEqual(TEXT("no keys in None"), Recorder.Joined(), FString());
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
