// Owner: C6 (HUD). See PtHudSubsystem.h.

#include "HUD/PtHudSubsystem.h"

#include "Core/PtLog.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/PlatformTime.h"
#include "HUD/PtHudWidget.h"
#include "Misc/CommandLine.h"

namespace
{
	/** Z order of the HUD: below the menus (C7 uses the default 0 or higher). */
	constexpr int32 HudZOrder = -5;

	bool WantsHudDemo()
	{
		FString Demo;
		return FParse::Value(FCommandLine::Get(), TEXT("-PtDemo="), Demo) && Demo == TEXT("HUD");
	}
}

UPtHudSubsystem::UPtHudSubsystem() : Model(MakeShared<FPtHudModel>())
{
}

void UPtHudSubsystem::SetHudVisible(bool bInVisible)
{
	Model->bVisible = bInVisible;
	Changed();
}

bool UPtHudSubsystem::IsHudVisible() const
{
	return Model->bVisible;
}

void UPtHudSubsystem::SetElements(const FPtHudElements& Elements)
{
	Model->Elements = Elements;
	Changed();
}

void UPtHudSubsystem::SetStroke(const FPtStroke& Stroke)
{
	Model->Stroke = Stroke;
	Changed();
}

void UPtHudSubsystem::SetState(const FPtState& State)
{
	Model->SetState(State);
	Changed();
}

void UPtHudSubsystem::AddLogLines(const TArray<FString>& Lines)
{
	for (const FString& Line : Lines)
	{
		UE_LOG(LogPoolTool, Log, TEXT("[HUD] %s"), *Line);
	}
	Model->AddLogLines(Lines, FPlatformTime::Seconds());
	Changed();
}

void UPtHudSubsystem::SetHelpVisible(bool bInVisible)
{
	Model->bHelp = bInVisible;
	Changed();
}

void UPtHudSubsystem::SetBallInHandHint(bool bInVisible)
{
	Model->bBallInHandHint = bInVisible;
	Changed();
}

void UPtHudSubsystem::SetMessage(const FString& Message)
{
	if (!Message.IsEmpty())
	{
		UE_LOG(LogPoolTool, Log, TEXT("[HUD] message: %s"), *Message);
	}
	Model->Message = Message;
	Changed();
}

UUserWidget* UPtHudSubsystem::GetWidget() const
{
	return Widget;
}

void UPtHudSubsystem::EnsureWidget()
{
	UWorld* World = GetWorld();
	if (Widget != nullptr || World == nullptr || !World->IsGameWorld() || !Model->bVisible)
	{
		return;
	}
	// A world without a viewport (a test world, a dedicated server) has nothing to draw on.
	if (GEngine == nullptr || World->GetGameViewport() == nullptr)
	{
		return;
	}
	UPtHudWidget* Created = nullptr;
	if (APlayerController* Controller = World->GetFirstPlayerController())
	{
		Created = CreateWidget<UPtHudWidget>(Controller, UPtHudWidget::StaticClass());
	}
	else if (UGameInstance* GameInstance = World->GetGameInstance())
	{
		Created = CreateWidget<UPtHudWidget>(GameInstance, UPtHudWidget::StaticClass());
	}
	if (Created == nullptr)
	{
		return;
	}
	Created->Init(Model);
	Created->AddToViewport(HudZOrder);
	Created->SetVisibility(ESlateVisibility::HitTestInvisible);
	Widget = Created;
}

void UPtHudSubsystem::Changed()
{
	EnsureWidget();
	if (Widget != nullptr)
	{
		Widget->SetVisibility(Model->bVisible ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		Widget->Refresh();
	}
}

void UPtHudSubsystem::Deinitialize()
{
	if (Widget != nullptr)
	{
		Widget->RemoveFromParent();
		Widget = nullptr;
	}
	Super::Deinitialize();
}

void UPtHudSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (!InWorld.IsGameWorld() || !WantsHudDemo())
	{
		return;
	}

	// The sample values of ue/mockups/hud.html.
	FPtState State;
	State.GameType = TEXT("NINEBALL");
	FPtPlayer First;
	First.Name = TEXT("Player 1");
	FPtPlayer Second;
	Second.Name = TEXT("Player 2");
	State.Players = {First, Second};
	State.ActivePlayer = 0;
	State.Scores.Add(First.Name, 3.0);
	State.Scores.Add(Second.Name, 5.0);
	State.Inning = 4;
	State.ShotNumber = 11;
	for (int32 i = 0; i < 8; ++i)
	{
		FPtBall Ball;
		Ball.Id = FString::FromInt(i + 1);
		State.Balls.Add(Ball);
	}
	State.BallInHand = PtProtocol::BallInHand::Anywhere;

	FPtStroke Stroke;
	Stroke.V0 = 2.5;
	Stroke.ThetaDegrees = 18.0;
	Stroke.A = 0.25;
	Stroke.B = 0.4;

	const bool bOver = FParse::Param(FCommandLine::Get(), TEXT("PtDemoOver"));
	SetHudVisible(true);
	SetElements(FPtHudElements());
	SetStroke(Stroke);
	SetState(State);
	AddLogLines({TEXT("Player 2 must hit the 1 ball first."), TEXT("Ball in hand for Player 2."),
		TEXT("Scratch: the cue ball was pocketed."), TEXT("Player 1 broke. Ball 3 pocketed."),
		TEXT("Player 2 pocketed the 9 ball. Player 2 wins the rack.")});
	SetBallInHandHint(!bOver);
	SetHelpVisible(FParse::Param(FCommandLine::Get(), TEXT("PtDemoHelp")));
	SetMessage(bOver ? TEXT("Game over! Player 2 wins! Click to continue")
					 : TEXT("Aim mode. Press `s` and stroke to shoot."));
	if (Widget == nullptr)
	{
		UE_LOG(LogPoolTool, Error, TEXT("[HUD] demo: no viewport or player for the widget"));
		return;
	}
	UE_LOG(LogPoolTool, Log, TEXT("[HUD] demo ready"));
}
