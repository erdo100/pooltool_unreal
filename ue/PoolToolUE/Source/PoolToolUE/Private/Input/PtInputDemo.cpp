// Owner: C8 (input and stroke). See PtInputDemo.h.

#include "Input/PtInputDemo.h"

#include "Core/PtLog.h"
#include "Core/PtProtocol.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EnhancedInputSubsystems.h"
#include "Input/PtInputSubsystem.h"
#include "Input/PtPlayerController.h"
#include "InputKeyEventArgs.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Table/PtTableSubsystem.h"
#include "TimerManager.h"

namespace PtInputDemoDetail
{
	APtPlayerController* FindController(UWorld* World)
	{
		return World != nullptr ? Cast<APtPlayerController>(World->GetFirstPlayerController()) : nullptr;
	}

	void Key(APtPlayerController* Controller, const FKey& Key, EInputEvent Event, float Amount)
	{
		if (Controller != nullptr)
		{
			Controller->InputKey(FInputKeyEventArgs::CreateSimulated(Key, Event, Amount));
		}
	}

	bool ContextApplied(APtPlayerController* Controller, EPtInputMode Mode)
	{
		const ULocalPlayer* LocalPlayer = Controller != nullptr ? Controller->GetLocalPlayer() : nullptr;
		const UEnhancedInputLocalPlayerSubsystem* Subsystem =
			LocalPlayer != nullptr ? LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>() : nullptr;
		const UInputMappingContext* Context = Controller != nullptr ? Controller->GetModeContext(Mode) : nullptr;
		return Subsystem != nullptr && Context != nullptr && Subsystem->HasMappingContext(Context);
	}
}

bool UPtInputDemo::IsRequested()
{
	FString Demo;
	return FParse::Value(FCommandLine::Get(), TEXT("-PtDemo="), Demo) && Demo == TEXT("Input");
}

void UPtInputDemo::Start(UWorld& InWorld, UPtInputSubsystem& InInput)
{
	World = &InWorld;
	Input = &InInput;
	InInput.OnShootRequested.AddUObject(this, &UPtInputDemo::HandleShoot);
	InInput.OnTogglePause.AddUObject(this, &UPtInputDemo::HandlePause);
	InInput.OnConfirm.AddUObject(this, &UPtInputDemo::HandleConfirm);

	// A cue ball in the middle of a pool table's surface, aimed down the table.
	FPtBall Ball;
	Ball.Id = TEXT("cue");
	Ball.Pos = PoolToolCore::PtVector{0.4953, 0.9906, 0.028575};
	Ball.Radius = 0.028575;
	Ball.bOnTable = true;
	if (UPtTableSubsystem* Tables = InWorld.GetSubsystem<UPtTableSubsystem>())
	{
		Tables->SyncBalls({Ball});
	}
	FPtStroke Stroke;
	Stroke.PhiDegrees = 90.0;
	Stroke.CueBall = TEXT("cue");
	InInput.SetStroke(Stroke);
	InInput.SetInputMode(EPtInputMode::Aim);
	InWorld.GetTimerManager().SetTimer(Timer, FTimerDelegate::CreateUObject(this, &UPtInputDemo::Step), 0.25f, true, 0.5f);
	UE_LOG(LogPoolTool, Log, TEXT("[Input] demo started"));
}

void UPtInputDemo::Check(const TCHAR* What, bool bOk, const FString& Detail)
{
	Failures += bOk ? 0 : 1;
	UE_LOG(LogPoolTool, Log, TEXT("[Input] demo check %s: %s%s%s"), What, bOk ? TEXT("ok") : TEXT("FAILED"), Detail.IsEmpty() ? TEXT("") : TEXT(" "),
		*Detail);
}

void UPtInputDemo::Step()
{
	using namespace PtInputDemoDetail;
	UPtInputSubsystem* Subsystem = Input.Get();
	APtPlayerController* Controller = FindController(World.Get());
	if (Subsystem == nullptr || Controller == nullptr)
	{
		Check(TEXT("player controller"), false, TEXT("no APtPlayerController or input subsystem"));
		Finish();
		return;
	}
	const FVector2D Size = Controller->GetMouseReferenceSize();
	switch (StepIndex++)
	{
	case 0:
		Check(TEXT("local player"), Controller->GetLocalPlayer() != nullptr);
		Check(TEXT("aim context on the local player's Enhanced Input"), ContextApplied(Controller, EPtInputMode::Aim));
		Check(TEXT("mouse captured in aim"), Controller->IsMouseRelative() && !Controller->bShowMouseCursor);
		Key(Controller, EKeys::SpaceBar, IE_Pressed, 1.0f);
		break;
	case 1:
		Key(Controller, EKeys::SpaceBar, IE_Released, 0.0f);
		break;
	case 2:
		Check(TEXT("space shoots"), Shots == 1, FString::Printf(TEXT("%d shot(s)"), Shots));
		PhiBefore = Subsystem->GetStroke().PhiDegrees;
		Key(Controller, EKeys::MouseX, IE_Axis, 128.0f);
		break;
	case 3:
	{
		const double Expected = PhiBefore - PtInputTuning::RotateSensitivityX * 2.0 * 128.0 / Size.X;
		Check(TEXT("mouse turns the cue"), FMath::IsNearlyEqual(Subsystem->GetStroke().PhiDegrees, Expected, 1e-3),
			FString::Printf(TEXT("phi %.4f, expected %.4f, viewport %.0f x %.0f"), Subsystem->GetStroke().PhiDegrees, Expected, Size.X, Size.Y));
		Key(Controller, EKeys::B, IE_Pressed, 1.0f);
		break;
	}
	case 4:
		Key(Controller, EKeys::MouseY, IE_Axis, 72.0f);
		break;
	case 5:
	{
		const double Expected = PtInputTuning::ElevateSensitivity * 2.0 * 72.0 / Size.Y;
		Check(TEXT("b and mouse up raise the cue"), FMath::IsNearlyEqual(Subsystem->GetStroke().ThetaDegrees, Expected, 1e-3),
			FString::Printf(TEXT("theta %.4f, expected %.4f"), Subsystem->GetStroke().ThetaDegrees, Expected));
		Key(Controller, EKeys::B, IE_Released, 0.0f);
		Subsystem->SetInputMode(EPtInputMode::Watch);
		break;
	}
	case 6:
		Check(TEXT("watch context"), ContextApplied(Controller, EPtInputMode::Watch) && !ContextApplied(Controller, EPtInputMode::Aim));
		Key(Controller, EKeys::SpaceBar, IE_Pressed, 1.0f);
		break;
	case 7:
		Key(Controller, EKeys::SpaceBar, IE_Released, 0.0f);
		break;
	case 8:
		Check(TEXT("space pauses in watch"), Pauses == 1 && Shots == 1, FString::Printf(TEXT("%d pause(s), %d shot(s)"), Pauses, Shots));
		Subsystem->SetInputMode(EPtInputMode::BallInHand);
		break;
	case 9:
	{
		Check(TEXT("ball in hand context"), ContextApplied(Controller, EPtInputMode::BallInHand));
		Check(TEXT("cursor shown for the pointer"), !Controller->IsMouseRelative() && Controller->bShowMouseCursor);
		FVector Point;
		const bool bPointer = Subsystem->GetPointerOnCloth(Point);
		UE_LOG(LogPoolTool, Log, TEXT("[Input] demo pointer on the cloth: %s %s"), bPointer ? TEXT("yes") : TEXT("no"),
			bPointer ? *Point.ToString() : TEXT("(no cursor over the offscreen window)"));
		Key(Controller, EKeys::LeftMouseButton, IE_Pressed, 1.0f);
		break;
	}
	case 10:
		Key(Controller, EKeys::LeftMouseButton, IE_Released, 0.0f);
		break;
	case 11:
		Check(TEXT("click confirms in ball in hand"), Confirms == 1, FString::Printf(TEXT("%d confirm(s)"), Confirms));
		Subsystem->SetInputMode(EPtInputMode::Aim);
		Finish();
		break;
	default:
		Finish();
		break;
	}
}

void UPtInputDemo::Finish()
{
	if (UWorld* CurrentWorld = World.Get())
	{
		CurrentWorld->GetTimerManager().ClearTimer(Timer);
	}
	if (UPtInputSubsystem* Subsystem = Input.Get())
	{
		Subsystem->OnShootRequested.RemoveAll(this);
		Subsystem->OnTogglePause.RemoveAll(this);
		Subsystem->OnConfirm.RemoveAll(this);
	}
	UE_LOG(LogPoolTool, Log, TEXT("[Input] demo: %d check(s) failed"), Failures);
	UE_LOG(LogPoolTool, Log, TEXT("[Input] demo ready"));
}

void UPtInputDemo::HandleShoot(const FPtStroke& /*Stroke*/)
{
	++Shots;
}

void UPtInputDemo::HandlePause()
{
	++Pauses;
}

void UPtInputDemo::HandleConfirm()
{
	++Confirms;
}
