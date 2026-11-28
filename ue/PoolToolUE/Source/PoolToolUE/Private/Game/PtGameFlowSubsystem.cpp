// Owner: C9 (game flow). See PtGameFlowSubsystem.h for the overview.

#include "Game/PtGameFlowSubsystem.h"

#include "BallInHand/PtBallInHandSubsystem.h"
#include "CallShot/PtCallShotSubsystem.h"
#include "Camera/PtCameraSubsystem.h"
#include "Core/PtLog.h"
#include "CoreGlobals.h"
#include "Core/PtUnits.h"
#include "Cue/PtCueSubsystem.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "HUD/PtHudSubsystem.h"
#include "Input/PtInputSubsystem.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Menu/PtMenuSubsystem.h"
#include "Playback/PtPlaybackSubsystem.h"
#include "Settings/PtUserSettings.h"
#include "Table/PtBallActor.h"
#include "Table/PtTableSubsystem.h"

namespace PtGameFlowDetail
{
	/** How long a shot that came back waits for the cue to touch the ball (C4) before it plays anyway. */
	constexpr float StrikeTimeoutSeconds = 3.0f;
	/** Playback speed steps (faster, slower). */
	constexpr double MinSpeed = 0.125;
	constexpr double MaxSpeed = 8.0;
	/** A refresh that keeps changing the phase is a bug; stop after this many rounds. */
	constexpr int32 MaxRefreshRounds = 16;

	const FPtBall* FindBall(const FPtState& State, const FString& Id)
	{
		return State.Balls.FindByPredicate([&Id](const FPtBall& Ball) { return Ball.Id == Id; });
	}

	FString ErrorText(const FPtError& Error)
	{
		return Error.Message.IsEmpty() ? Error.Code : FString::Printf(TEXT("%s (%s)"), *Error.Message, *Error.Code);
	}
}

template <class T>
T* UPtGameFlowSubsystem::Sub() const
{
	const UWorld* World = GetWorld();
	return World != nullptr ? World->GetSubsystem<T>() : nullptr;
}

// ------------------------------------------------------------------------------------------
// Frozen API

EPtGamePhase UPtGameFlowSubsystem::GetPhase() const
{
	return Phase;
}

const TOptional<FPtState>& UPtGameFlowSubsystem::GetState() const
{
	return State;
}

void UPtGameFlowSubsystem::StartGame(const FPtNewGame& Request)
{
	if (!bFlowRunning || !Link.IsValid())
	{
		UE_LOG(LogPoolTool, Warning, TEXT("[Game] StartGame before BeginFlow: ignored"));
		return;
	}
	if (Mode != EPtMode::Game)
	{
		UE_LOG(LogPoolTool, Warning, TEXT("[Game] StartGame in %s mode: ignored"), PtLaunch::ModeName(Mode));
		return;
	}
	UE_LOG(LogPoolTool, Log, TEXT("[Game] new game: %s on %s, %d player(s)"), *Request.GameType,
		Request.Table.IsSet() ? *Request.Table.GetValue() : TEXT("the default table"),
		Request.Players.IsSet() ? Request.Players->Num() : 0);

	// Whatever ran (a game, from the pause menu) ends here; the Refresh below leaves its phase.
	++Generation;
	ResetGame();
	if (UPtPlaybackSubsystem* Playback = Sub<UPtPlaybackSubsystem>())
	{
		Playback->Stop();
	}
	bPaused = false;
	bInGame = true;
	bAwaitingNewGame = true;
	NewGameRequest = Request;
	if (UPtMenuSubsystem* Menu = Sub<UPtMenuSubsystem>())
	{
		Menu->SetNotice(FString()); // the reason the last game ended is old news now
	}
	if (UPtHudSubsystem* Hud = Sub<UPtHudSubsystem>())
	{
		if (const UPtUserSettings* Settings = UPtUserSettings::Get())
		{
			Hud->SetElements(Settings->Hud);
		}
	}

	const EPtLinkStatus Status = Link->GetStatus();
	if (Status == EPtLinkStatus::Connected)
	{
		SendNewGame();
	}
	else
	{
		bNewGameWaitsForLink = true;
		if (Status == EPtLinkStatus::Disconnected || Status == EPtLinkStatus::Failed)
		{
			FPtLinkOptions Options = Link->GetOptions();
			Options.Mode = EPtMode::Game;
			Options.Session.Reset();
			UE_LOG(LogPoolTool, Log, TEXT("[Game] the link is %s: connecting again"),
				Status == EPtLinkStatus::Failed ? TEXT("failed") : TEXT("disconnected"));
			Link->Connect(Options);
		}
	}
	Refresh();
}

void UPtGameFlowSubsystem::Shoot(const FPtStroke& Stroke)
{
	if (!bFlowRunning || !Link.IsValid() || Mode != EPtMode::Game || !State.IsSet())
	{
		UE_LOG(LogPoolTool, Warning, TEXT("[Game] Shoot without a running game: ignored"));
		return;
	}
	if (bPaused || EnteredPhase != EPtGamePhase::Aiming)
	{
		UE_LOG(LogPoolTool, Warning, TEXT("[Game] Shoot in phase %s: ignored"), *PhaseName(Phase));
		return;
	}

	FPtShoot Request;
	Request.V0 = Stroke.V0;
	Request.Phi = Stroke.PhiDegrees;
	Request.Theta = Stroke.ThetaDegrees;
	Request.A = Stroke.A;
	Request.B = Stroke.B;
	const FString CueBall = Stroke.CueBall.IsEmpty() ? GetCueBallId() : Stroke.CueBall;
	if (!CueBall.IsEmpty())
	{
		Request.CueBall = CueBall;
	}

	UE_LOG(LogPoolTool, Log, TEXT("[Game] shoot %s: V0 %.3f phi %.3f theta %.3f a %.3f b %.3f"), *CueBall, Request.V0, Request.Phi,
		Request.Theta, Request.A, Request.B);
	bShotInFlight = true;
	bAwaitingShotState = true;
	bStrikeContact = false;
	bShotLostInFlight = false;
	PendingShot.Reset();
	ShotNumberAtShoot = State->ShotNumber;
	SetMessage(FString());

	const int32 ShotGeneration = Generation;
	TWeakObjectPtr<UPtGameFlowSubsystem> WeakThis(this);
	Link->Shoot(Request, [WeakThis, ShotGeneration](const TPtReply<FPtShotData>& Reply)
	{
		if (UPtGameFlowSubsystem* This = WeakThis.Get())
		{
			This->HandleShotReply(ShotGeneration, Reply);
		}
	});
	Refresh();

	// The stroke animation runs while the server simulates; the shot plays once both are done.
	const int32 Strike = ++StrikeSerial;
	if (UPtCueSubsystem* Cue = Sub<UPtCueSubsystem>())
	{
		Cue->PlayStrike(Stroke, [WeakThis, ShotGeneration, Strike]
		{
			if (UPtGameFlowSubsystem* This = WeakThis.Get())
			{
				This->HandleStrikeContact(ShotGeneration, Strike);
			}
		});
	}
	else
	{
		HandleStrikeContact(ShotGeneration, Strike);
	}
}

void UPtGameFlowSubsystem::FinishPhase(EPtGamePhase Finished)
{
	if (!bFlowRunning || !bInGame || !State.IsSet())
	{
		return;
	}
	switch (Finished)
	{
	case EPtGamePhase::BallInHand:
		if (NeedsBallInHand())
		{
			bBallInHandDone = true;
			Refresh();
		}
		break;
	case EPtGamePhase::CallShot:
		if (NeedsCall())
		{
			bCallDone = true;
			Refresh();
		}
		break;
	case EPtGamePhase::PickBall:
		if (NeedsPick())
		{
			bPickDone = true;
			Refresh();
		}
		break;
	case EPtGamePhase::Watching:
		SkipWatching();
		break;
	case EPtGamePhase::GameOver:
		if (State->bGameOver)
		{
			QuitToMenu();
		}
		break;
	default:
		UE_LOG(LogPoolTool, Verbose, TEXT("[Game] FinishPhase(%s): nothing to finish"), *PhaseName(Finished));
		break;
	}
}

void UPtGameFlowSubsystem::SetPaused(bool bInPaused)
{
	if (bInPaused == bPaused)
	{
		return;
	}
	if (bInPaused && (!bFlowRunning || Mode != EPtMode::Game || !bInGame))
	{
		return; // nothing to pause in the menu, the viewer or an export
	}
	bPaused = bInPaused;
	UE_LOG(LogPoolTool, Log, TEXT("[Game] %s"), bPaused ? TEXT("paused") : TEXT("resumed"));
	Refresh();
}

bool UPtGameFlowSubsystem::IsPaused() const
{
	return bPaused;
}

void UPtGameFlowSubsystem::QuitToMenu()
{
	if (!bFlowRunning || Mode != EPtMode::Game)
	{
		return;
	}
	UE_LOG(LogPoolTool, Log, TEXT("[Game] back to the main menu"));
	++Generation;
	bInGame = false;
	bPaused = false;
	Refresh();
	ResetGame();
	if (UPtPlaybackSubsystem* Playback = Sub<UPtPlaybackSubsystem>())
	{
		Playback->Stop();
	}
	if (UPtTableSubsystem* Tables = Sub<UPtTableSubsystem>())
	{
		Tables->ClearTable();
	}
}

// ------------------------------------------------------------------------------------------
// Added API

void UPtGameFlowSubsystem::BeginFlow(TSharedRef<IPtLink> InLink, EPtMode InMode)
{
	if (bFlowRunning)
	{
		EndFlow();
	}
	Link = InLink;
	Mode = InMode;
	bFlowRunning = true;
	++Generation;
	ResetGame();
	bInGame = false;
	bPaused = false;

	Link->OnStatusChanged.AddUObject(this, &UPtGameFlowSubsystem::HandleLinkStatus);
	Link->OnState.AddUObject(this, &UPtGameFlowSubsystem::HandleLinkState);
	Link->OnError.AddUObject(this, &UPtGameFlowSubsystem::HandleLinkError);
	if (Mode == EPtMode::Game)
	{
		BindPackages();
	}
	UE_LOG(LogPoolTool, Log, TEXT("[Game] flow started: %s mode, %s link"), PtLaunch::ModeName(Mode), *Link->GetName());
	Refresh();
}

void UPtGameFlowSubsystem::EndFlow()
{
	if (!bFlowRunning)
	{
		return;
	}
	StopStrikeTimeout();
	StopAutoplay();
	UnbindPackages();
	if (bWatchingFocus && FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().OnApplicationActivationStateChanged().RemoveAll(this);
	}
	bWatchingFocus = false;
	if (Link.IsValid())
	{
		Link->OnStatusChanged.RemoveAll(this);
		Link->OnState.RemoveAll(this);
		Link->OnError.RemoveAll(this);
	}
	Link.Reset();
	++Generation;
	bCueShown = false; // the world may be going away: touch no other package
	ResetGame();
	bInGame = false;
	bPaused = false;
	bFlowRunning = false;
	EnteredPhase = EPtGamePhase::None;
	Phase = EPtGamePhase::None;
	bDemo = false;
	bDemoReadyLogged = false;
}

void UPtGameFlowSubsystem::WatchWindowFocus()
{
	if (bWatchingFocus || !FSlateApplication::IsInitialized())
	{
		return;
	}
	FSlateApplication::Get().OnApplicationActivationStateChanged().AddUObject(this, &UPtGameFlowSubsystem::HandleWindowActivation);
	bWatchingFocus = true;
}

void UPtGameFlowSubsystem::NotifyWindowFocus(bool bHasFocus)
{
	if (!bHasFocus && bInGame && !bPaused)
	{
		UE_LOG(LogPoolTool, Log, TEXT("[Game] the window lost focus"));
		SetPaused(true);
	}
}

void UPtGameFlowSubsystem::StartDemo(const FPtNewGame& Request)
{
	bDemo = true;
	bDemoReadyLogged = false;
	StartGame(Request);
}

FString UPtGameFlowSubsystem::GetCueBallId() const
{
	if (!PickedCueBall.IsEmpty())
	{
		return PickedCueBall;
	}
	return State.IsSet() ? State->CueBall : FString();
}

FString UPtGameFlowSubsystem::PhaseName(EPtGamePhase InPhase)
{
	return StaticEnum<EPtGamePhase>()->GetNameStringByValue(static_cast<int64>(InPhase));
}

void UPtGameFlowSubsystem::Deinitialize()
{
	EndFlow();
	Super::Deinitialize();
}

// ------------------------------------------------------------------------------------------
// The phase

bool UPtGameFlowSubsystem::IsGamePhase(EPtGamePhase InPhase)
{
	switch (InPhase)
	{
	case EPtGamePhase::Connecting:
	case EPtGamePhase::Aiming:
	case EPtGamePhase::BallInHand:
	case EPtGamePhase::CallShot:
	case EPtGamePhase::PickBall:
	case EPtGamePhase::Shooting:
	case EPtGamePhase::Watching:
	case EPtGamePhase::GameOver:
		return true;
	default:
		return false;
	}
}

EPtGamePhase UPtGameFlowSubsystem::ComputePhase() const
{
	if (!bFlowRunning)
	{
		return EPtGamePhase::None;
	}
	if (Mode == EPtMode::Viewer)
	{
		return EPtGamePhase::Viewer;
	}
	if (Mode == EPtMode::Export)
	{
		return EPtGamePhase::Export;
	}
	if (!bInGame)
	{
		return EPtGamePhase::Menu;
	}
	if (bAwaitingNewGame || !State.IsSet())
	{
		return EPtGamePhase::Connecting;
	}
	if (bWatching)
	{
		return EPtGamePhase::Watching; // what came back plays, even while the link is away
	}
	if (bLinkLost)
	{
		return EPtGamePhase::Connecting;
	}
	if (bShotInFlight || bReplayInFlight || PendingShot.IsSet() || bAwaitingShotState)
	{
		return EPtGamePhase::Shooting;
	}
	if (State->bGameOver)
	{
		return EPtGamePhase::GameOver;
	}
	if (NeedsBallInHand())
	{
		return EPtGamePhase::BallInHand;
	}
	if (NeedsCall())
	{
		return EPtGamePhase::CallShot;
	}
	if (NeedsPick())
	{
		return EPtGamePhase::PickBall;
	}
	return EPtGamePhase::Aiming;
}

void UPtGameFlowSubsystem::Refresh()
{
	if (bRefreshing)
	{
		bRefreshAgain = true; // a handler called back while the phase changed: one more round
		return;
	}
	TGuardValue<bool> Guard(bRefreshing, true);
	int32 Rounds = 0;
	do
	{
		bRefreshAgain = false;
		const EPtGamePhase Target = ComputePhase();
		if (bPaused && !IsGamePhase(Target))
		{
			bPaused = false; // the game ended under the pause menu (quit, server gone)
		}
		const bool bWasPaused = Phase == EPtGamePhase::Paused;
		if (bWasPaused && !bPaused)
		{
			ExitPause();
		}
		if (!bPaused && Target != EnteredPhase)
		{
			const EPtGamePhase Left = EnteredPhase;
			EnteredPhase = Target;
			ExitPhase(Left);
			EnterPhase(Target);
		}
		else if (bWasPaused && !bPaused)
		{
			ApplyInputMode(EnteredPhase);
		}
		if (bPaused && !bWasPaused)
		{
			EnterPause();
		}

		const EPtGamePhase Reported = bPaused ? EPtGamePhase::Paused : EnteredPhase;
		if (Reported != Phase)
		{
			const EPtGamePhase Old = Phase;
			Phase = Reported;
			UE_LOG(LogPoolTool, Log, TEXT("[Game] phase %s -> %s"), *PhaseName(Old), *PhaseName(Reported));
			OnPhaseChanged.Broadcast(Old, Reported);
		}
	}
	while (bRefreshAgain && ++Rounds < PtGameFlowDetail::MaxRefreshRounds);
	if (bRefreshAgain)
	{
		UE_LOG(LogPoolTool, Error, TEXT("[Game] the phase did not settle after %d rounds (now %s)"), Rounds, *PhaseName(Phase));
		bRefreshAgain = false;
	}
}

void UPtGameFlowSubsystem::ApplyInputMode(EPtGamePhase InPhase)
{
	UPtInputSubsystem* Input = Sub<UPtInputSubsystem>();
	if (Input == nullptr)
	{
		return;
	}
	switch (InPhase)
	{
	case EPtGamePhase::Menu:
	case EPtGamePhase::Paused:
		Input->SetInputMode(EPtInputMode::Menu);
		break;
	case EPtGamePhase::Aiming:
		Input->SetInputMode(EPtInputMode::Aim);
		break;
	case EPtGamePhase::BallInHand:
		Input->SetInputMode(EPtInputMode::BallInHand);
		break;
	case EPtGamePhase::CallShot:
	case EPtGamePhase::PickBall:
		Input->SetInputMode(EPtInputMode::CallShot);
		break;
	case EPtGamePhase::Shooting:
	case EPtGamePhase::Watching:
	case EPtGamePhase::GameOver:
		Input->SetInputMode(EPtInputMode::Watch);
		break;
	case EPtGamePhase::Connecting:
	case EPtGamePhase::None:
		Input->SetInputMode(EPtInputMode::None);
		break;
	default:
		break; // Viewer and Export: C13 and C14 set their own input
	}
}

void UPtGameFlowSubsystem::EnterPhase(EPtGamePhase InPhase)
{
	if (InPhase == EPtGamePhase::Viewer || InPhase == EPtGamePhase::Export || InPhase == EPtGamePhase::None)
	{
		return; // C13 and C14 drive these modes
	}
	ApplyInputMode(InPhase);
	UPtHudSubsystem* Hud = Sub<UPtHudSubsystem>();
	UPtCameraSubsystem* Camera = Sub<UPtCameraSubsystem>();
	UPtCueSubsystem* Cue = Sub<UPtCueSubsystem>();
	if (Hud != nullptr)
	{
		Hud->SetHudVisible(InPhase != EPtGamePhase::Menu);
	}
	if (InPhase != EPtGamePhase::Aiming && InPhase != EPtGamePhase::Shooting)
	{
		HideCue();
	}

	switch (InPhase)
	{
	case EPtGamePhase::Menu:
		if (UPtMenuSubsystem* Menu = Sub<UPtMenuSubsystem>())
		{
			Menu->ShowMainMenu();
		}
		break;
	case EPtGamePhase::Connecting:
		// E5: the first start in a new install place compiles pooltool for about 90 s.
		SetMessage(bLinkLost ? TEXT("Connection lost: waiting for the server to resume the game")
			: TEXT("Connecting to the server (the first start after an installation takes a minute or two)"));
		break;
	case EPtGamePhase::Aiming:
		PrepareStroke();
		if (bDemo && !bDemoReadyLogged)
		{
			bDemoReadyLogged = true;
			UE_LOG(LogPoolTool, Log, TEXT("[Game] demo ready"));
		}
		break;
	case EPtGamePhase::BallInHand:
		if (Camera != nullptr)
		{
			Camera->SetMode(EPtCameraMode::Top);
		}
		if (Hud != nullptr)
		{
			Hud->SetBallInHandHint(true);
		}
		if (UPtBallInHandSubsystem* BallInHand = Sub<UPtBallInHandSubsystem>())
		{
			BallInHand->Begin(State.GetValue());
		}
		break;
	case EPtGamePhase::CallShot:
		if (Camera != nullptr)
		{
			Camera->SetMode(EPtCameraMode::Top);
		}
		if (UPtCallShotSubsystem* CallShot = Sub<UPtCallShotSubsystem>())
		{
			CallShot->BeginCallShot(State.GetValue());
		}
		break;
	case EPtGamePhase::PickBall:
		if (Camera != nullptr)
		{
			Camera->SetMode(EPtCameraMode::Top);
		}
		if (UPtCallShotSubsystem* CallShot = Sub<UPtCallShotSubsystem>())
		{
			CallShot->BeginPickBall(State.GetValue());
		}
		break;
	case EPtGamePhase::Watching:
		if (Camera != nullptr && Camera->GetMode() == EPtCameraMode::Aim)
		{
			Camera->SetMode(EPtCameraMode::Orbit); // look around while the balls run; Top, Free stay
		}
		break;
	case EPtGamePhase::GameOver:
	{
		if (Camera != nullptr && Camera->GetMode() == EPtCameraMode::Aim)
		{
			Camera->SetMode(EPtCameraMode::Orbit);
		}
		const FString Winner = State.IsSet() ? State->Winner.Get(FString()) : FString();
		SetMessage(Winner.IsEmpty() ? FString(TEXT("Game over")) : FString::Printf(TEXT("Game over: %s wins"), *Winner));
		break;
	}
	default:
		break;
	}
}

void UPtGameFlowSubsystem::ExitPhase(EPtGamePhase InPhase)
{
	switch (InPhase)
	{
	case EPtGamePhase::Menu:
		if (UPtMenuSubsystem* Menu = Sub<UPtMenuSubsystem>())
		{
			Menu->CloseMenus();
		}
		break;
	case EPtGamePhase::Connecting:
		if (Message.StartsWith(TEXT("Connect")))
		{
			SetMessage(FString());
		}
		break;
	case EPtGamePhase::BallInHand:
		if (UPtHudSubsystem* Hud = Sub<UPtHudSubsystem>())
		{
			Hud->SetBallInHandHint(false);
		}
		if (UPtBallInHandSubsystem* BallInHand = Sub<UPtBallInHandSubsystem>(); BallInHand != nullptr && BallInHand->IsActive())
		{
			BallInHand->End();
		}
		break;
	case EPtGamePhase::CallShot:
	case EPtGamePhase::PickBall:
		if (UPtCallShotSubsystem* CallShot = Sub<UPtCallShotSubsystem>(); CallShot != nullptr && CallShot->IsActive())
		{
			CallShot->End();
		}
		break;
	case EPtGamePhase::GameOver:
		SetMessage(FString());
		break;
	default:
		break;
	}
}

void UPtGameFlowSubsystem::EnterPause()
{
	ApplyInputMode(EPtGamePhase::Paused);
	if (UPtPlaybackSubsystem* Playback = Sub<UPtPlaybackSubsystem>(); Playback != nullptr && Playback->HasShot())
	{
		Playback->SetPaused(true);
	}
	if (UPtHudSubsystem* Hud = Sub<UPtHudSubsystem>())
	{
		Hud->SetHudVisible(false);
	}
	if (UPtMenuSubsystem* Menu = Sub<UPtMenuSubsystem>())
	{
		Menu->ShowPauseMenu();
	}
}

void UPtGameFlowSubsystem::ExitPause()
{
	if (UPtMenuSubsystem* Menu = Sub<UPtMenuSubsystem>())
	{
		Menu->CloseMenus();
	}
	if (UPtPlaybackSubsystem* Playback = Sub<UPtPlaybackSubsystem>(); Playback != nullptr && Playback->HasShot())
	{
		Playback->SetPaused(bPlaybackPausedByPlayer);
	}
	if (UPtHudSubsystem* Hud = Sub<UPtHudSubsystem>())
	{
		Hud->SetHudVisible(true);
	}
}

bool UPtGameFlowSubsystem::NeedsBallInHand() const
{
	if (!State.IsSet() || bBallInHandDone || State->BallInHand.IsEmpty() || State->BallInHand == PtProtocol::BallInHand::None)
	{
		return false;
	}
	return !(State->Movable.IsSet() && State->Movable->Num() == 0); // nothing may be moved (pooltool says so and moves on)
}

bool UPtGameFlowSubsystem::NeedsCall() const
{
	if (!State.IsSet() || !State->bCallShot)
	{
		return false;
	}
	// c in Aim asks for the call again although one is made (C8's OnRequestCallShot).
	return bCallRequested || (!bCallDone && !(State->BallCall.IsSet() && State->PocketCall.IsSet()));
}

bool UPtGameFlowSubsystem::NeedsPick() const
{
	if (!State.IsSet() || bPickDone || !State->Cueable.IsSet())
	{
		return false;
	}
	int32 OnTable = 0;
	for (const FString& Id : State->Cueable.GetValue())
	{
		const FPtBall* Ball = PtGameFlowDetail::FindBall(*State, Id);
		OnTable += Ball != nullptr && Ball->bOnTable ? 1 : 0;
	}
	return OnTable >= 2; // a choice to make; null (all balls) is the sandbox's, never asked
}

bool UPtGameFlowSubsystem::IsCueBallOnTable() const
{
	const FPtBall* Ball = State.IsSet() ? PtGameFlowDetail::FindBall(*State, GetCueBallId()) : nullptr;
	return Ball != nullptr && Ball->bOnTable;
}

bool UPtGameFlowSubsystem::GetCueBallPose(FVector& OutLocation, double& OutRadiusCm) const
{
	const FString Id = GetCueBallId();
	if (Id.IsEmpty())
	{
		return false;
	}
	// The actor is where C11 put the ball; the state is where the server last had it.
	if (const UPtTableSubsystem* Tables = Sub<UPtTableSubsystem>())
	{
		if (const APtBallActor* Ball = Tables->FindBall(Id))
		{
			OutLocation = Ball->GetActorLocation();
			OutRadiusCm = Ball->GetRadiusCm();
			return true;
		}
	}
	if (const FPtBall* Ball = State.IsSet() ? PtGameFlowDetail::FindBall(*State, Id) : nullptr)
	{
		OutLocation = PtUnits::ToUnrealLocation(Ball->Pos);
		OutRadiusCm = Ball->Radius * PoolToolCore::CentimetresPerMetre;
		return true;
	}
	return false;
}

void UPtGameFlowSubsystem::PrepareStroke()
{
	UPtInputSubsystem* Input = Sub<UPtInputSubsystem>();
	UPtCameraSubsystem* Camera = Sub<UPtCameraSubsystem>();
	UPtCueSubsystem* Cue = Sub<UPtCueSubsystem>();
	FPtStroke Stroke = Input != nullptr ? Input->GetStroke() : FPtStroke();
	Stroke.CueBall = GetCueBallId();
	FVector Location;
	double RadiusCm = 0.0;
	if (GetCueBallPose(Location, RadiusCm))
	{
		if (Camera != nullptr)
		{
			Camera->SetFocus(Location);
		}
		if (Cue != nullptr)
		{
			// The cue ball moved since the last stroke: lift the cue over what is in the way now.
			Stroke.ThetaDegrees = FMath::Max(Stroke.ThetaDegrees, Cue->GetMinimumElevation(Stroke, Location));
		}
	}
	if (Camera != nullptr)
	{
		Camera->SetMode(EPtCameraMode::Aim);
	}
	if (Input != nullptr)
	{
		Input->SetStroke(Stroke); // fires OnStrokeChanged: the cue, HUD and camera follow
	}
	else
	{
		HandleStrokeChanged(Stroke);
	}
}

// ------------------------------------------------------------------------------------------
// Game data

void UPtGameFlowSubsystem::ResetGame()
{
	StopStrikeTimeout();
	State.Reset();
	NewGameRequest.Reset();
	bAwaitingNewGame = false;
	bNewGameWaitsForLink = false;
	bSkipNewGameState = false;
	bLinkLost = false;
	bBallInHandDone = false;
	bCallDone = false;
	bCallRequested = false;
	bPickDone = false;
	PickedCueBall.Reset();
	bShotInFlight = false;
	bAwaitingShotState = false;
	bStrikeContact = false;
	bShotLostInFlight = false;
	ShotNumberAtShoot = 0;
	PendingShot.Reset();
	WatchedShot.Reset();
	bWatching = false;
	bReplayInFlight = false;
	PendingState.Reset();
	bPendingStateAfterShot = false;
	LastResult.Reset();
	bPlaybackPausedByPlayer = false;
	Message.Reset();
	HideCue();
}

void UPtGameFlowSubsystem::SendNewGame()
{
	if (!NewGameRequest.IsSet() || !Link.IsValid())
	{
		return;
	}
	bNewGameWaitsForLink = false;
	bSkipNewGameState = false;
	const int32 GameGeneration = Generation;
	TWeakObjectPtr<UPtGameFlowSubsystem> WeakThis(this);
	Link->NewGame(NewGameRequest.GetValue(), [WeakThis, GameGeneration](const TPtReply<FPtState>& Reply)
	{
		if (UPtGameFlowSubsystem* This = WeakThis.Get())
		{
			This->HandleNewGameReply(GameGeneration, Reply);
		}
	});
}

void UPtGameFlowSubsystem::ApplyState(const FPtState& NewState, bool bAfterShot)
{
	const TOptional<FPtState> Previous = State;
	FPtState Next = NewState;
	if (!Next.Table.IsSet() && Previous.IsSet() && Previous->Table.IsSet())
	{
		Next.Table = Previous->Table; // only new_game and resume carry it; keep it for GetState()
	}

	UPtTableSubsystem* Tables = Sub<UPtTableSubsystem>();
	const bool bTableKnown = Tables != nullptr && Tables->GetGeometry().IsSet() && Tables->GetTable() != nullptr;
	const bool bNewTable = NewState.Table.IsSet() && (!bTableKnown || !Previous.IsSet() || Previous->TableName != NewState.TableName);
	if (Tables != nullptr)
	{
		if (bNewTable)
		{
			Tables->ClearTable();
			// C3's carom style and cloth from the settings (C7), before the table is built.
			if (const UPtUserSettings* Settings = UPtUserSettings::Get())
			{
				Settings->ApplyCaromLook(*Tables);
			}
			Tables->SpawnTable(NewState.TableName, NewState.Table.GetValue());
			if (UPtCameraSubsystem* Camera = Sub<UPtCameraSubsystem>())
			{
				Camera->ApplyDefaultView(NewState.Table.GetValue());
			}
		}
		Tables->SyncBalls(Next.Balls);
	}
	if (UPtCueSubsystem* Cue = Sub<UPtCueSubsystem>())
	{
		Cue->SetCueCollisionEnabled(Next.Settings.bCueCollision);
	}

	// What the player did this turn stays done unless the server changed what it asks for.
	const bool bNewTurn = !Previous.IsSet() || Previous->ShotNumber != Next.ShotNumber || Next.Resumed.Get(false) || bNewTable;
	if (bNewTurn || Previous->BallInHand != Next.BallInHand || Previous->Movable != Next.Movable)
	{
		bBallInHandDone = false;
	}
	bCallDone = false; // the state carries the call itself (ball_call, pocket_call)
	bCallRequested = false;
	if (bNewTurn || Previous->Cueable != Next.Cueable || Previous->CueBall != Next.CueBall)
	{
		bPickDone = false;
		PickedCueBall.Reset();
	}

	State = MoveTemp(Next);
	if (UPtHudSubsystem* Hud = Sub<UPtHudSubsystem>())
	{
		Hud->SetState(State.GetValue());
		if (State->Log.Num() > 0)
		{
			Hud->AddLogLines(State->Log);
		}
	}
	if (bAfterShot && LastResult.IsSet() && !LastResult->bLegal)
	{
		SetMessage(LastResult->Reason.IsEmpty() ? FString(TEXT("Foul")) : FString::Printf(TEXT("Foul: %s"), *LastResult->Reason));
	}
	UE_LOG(LogPoolTool, Log, TEXT("[Game] state: shot %d, %s to play, cue ball %s, ball in hand %s, call %s%s"), State->ShotNumber,
		State->Players.IsValidIndex(State->ActivePlayer) ? *State->Players[State->ActivePlayer].Name : TEXT("?"), *State->CueBall,
		*State->BallInHand, State->bCallShot ? TEXT("required") : TEXT("no"), State->bGameOver ? TEXT(", game over") : TEXT(""));
	const EPtGamePhase Before = EnteredPhase;
	OnStateChanged.Broadcast(State.GetValue());
	Refresh();
	if (Before == EPtGamePhase::Aiming && EnteredPhase == EPtGamePhase::Aiming && !bPaused)
	{
		PrepareStroke(); // still aiming, but the balls may have moved: pose the cue again
	}
}

void UPtGameFlowSubsystem::QueueState(const FPtState& NewState, bool bAfterShot)
{
	FPtState Queued = NewState;
	if (PendingState.IsSet())
	{
		// The newer state wins; the log lines of the older one still reach the HUD.
		Queued.Log.Insert(PendingState->Log, 0);
		if (!Queued.Table.IsSet())
		{
			Queued.Table = PendingState->Table;
		}
	}
	PendingState = MoveTemp(Queued);
	bPendingStateAfterShot = bPendingStateAfterShot || bAfterShot;
	Refresh();
}

void UPtGameFlowSubsystem::HideCue()
{
	if (!bCueShown)
	{
		return; // never shown: do not make C4 spawn a cue just to hide it
	}
	bCueShown = false;
	if (UPtCueSubsystem* Cue = Sub<UPtCueSubsystem>())
	{
		Cue->SetCueVisible(false);
	}
}

void UPtGameFlowSubsystem::SetMessage(const FString& Text)
{
	if (Text == Message)
	{
		return;
	}
	Message = Text;
	if (UPtHudSubsystem* Hud = Sub<UPtHudSubsystem>())
	{
		Hud->SetMessage(Text);
	}
}

void UPtGameFlowSubsystem::AddLog(const FString& Line)
{
	UE_LOG(LogPoolTool, Log, TEXT("[Game] %s"), *Line);
	if (UPtHudSubsystem* Hud = Sub<UPtHudSubsystem>())
	{
		Hud->AddLogLines({Line});
	}
}

// ------------------------------------------------------------------------------------------
// Shots and replays

void UPtGameFlowSubsystem::TryStartWatching()
{
	if (!PendingShot.IsSet() || !bStrikeContact)
	{
		return;
	}
	StopStrikeTimeout();
	const FPtShotData Shot = MoveTemp(PendingShot.GetValue());
	PendingShot.Reset();
	WatchShot(Shot);
}

void UPtGameFlowSubsystem::WatchShot(const FPtShotData& Shot)
{
	WatchedShot = Shot;
	bWatching = true;
	bPlaybackPausedByPlayer = false;
	HideCue();
	if (UPtPlaybackSubsystem* Playback = Sub<UPtPlaybackSubsystem>())
	{
		Playback->Play(Shot);
		if (bPaused)
		{
			Playback->SetPaused(true); // it came back under the pause menu: starts on resume
		}
	}
	UE_LOG(LogPoolTool, Log, TEXT("[Game] watching shot %d%s"), Shot.Header.Index, Shot.bReplay ? TEXT(" (replay)") : TEXT(""));
	Refresh();
	OnShotPlayed.Broadcast(Shot);
}

void UPtGameFlowSubsystem::FinishWatching()
{
	if (!bWatching)
	{
		return;
	}
	bWatching = false;
	WatchedShot.Reset();
	if (UPtPlaybackSubsystem* Playback = Sub<UPtPlaybackSubsystem>())
	{
		// Release the balls: C2 would otherwise pose them once more on its next tick (after a
		// Seek to the exact end) and undo SyncBalls. C2 allows Stop inside OnFinished.
		Playback->Stop();
	}
	if (PendingState.IsSet())
	{
		const FPtState Next = MoveTemp(PendingState.GetValue());
		const bool bAfterShot = bPendingStateAfterShot;
		PendingState.Reset();
		bPendingStateAfterShot = false;
		ApplyState(Next, bAfterShot);
		return;
	}
	if (State.IsSet() && !bAwaitingShotState)
	{
		// After a replay: back to the position of the game.
		if (UPtTableSubsystem* Tables = Sub<UPtTableSubsystem>())
		{
			Tables->SyncBalls(State->Balls);
		}
	}
	Refresh();
}

void UPtGameFlowSubsystem::SkipWatching()
{
	if (!bWatching)
	{
		return;
	}
	if (UPtPlaybackSubsystem* Playback = Sub<UPtPlaybackSubsystem>(); Playback != nullptr && Playback->HasShot())
	{
		Playback->Seek(Playback->GetEndTime()); // the balls at their end; C2 may report the end at once
	}
	FinishWatching();
}

void UPtGameFlowSubsystem::RequestReplay(int32 ShotIndex, bool bAsPlayedShot)
{
	if (bReplayInFlight || !Link.IsValid() || ShotIndex < 0)
	{
		return;
	}
	bReplayInFlight = true;
	const int32 ReplayGeneration = Generation;
	TWeakObjectPtr<UPtGameFlowSubsystem> WeakThis(this);
	UE_LOG(LogPoolTool, Log, TEXT("[Game] replay of shot %d%s"), ShotIndex, bAsPlayedShot ? TEXT(" (lost with the connection)") : TEXT(""));
	Link->Replay(ShotIndex, [WeakThis, ReplayGeneration, bAsPlayedShot](const TPtReply<FPtShotData>& Reply)
	{
		if (UPtGameFlowSubsystem* This = WeakThis.Get())
		{
			This->HandleReplayReply(ReplayGeneration, bAsPlayedShot, Reply);
		}
	});
	Refresh();
}

int32 UPtGameFlowSubsystem::GetLatestShotIndex() const
{
	const int32 Played = PendingState.IsSet() ? PendingState->ShotNumber : (State.IsSet() ? State->ShotNumber : 0);
	return Played - 1;
}

void UPtGameFlowSubsystem::StartStrikeTimeout()
{
	StopStrikeTimeout();
	const int32 StrikeGeneration = Generation;
	const int32 Strike = StrikeSerial;
	TWeakObjectPtr<UPtGameFlowSubsystem> WeakThis(this);
	StrikeTimeoutHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([WeakThis, StrikeGeneration, Strike](float)
	{
		if (UPtGameFlowSubsystem* This = WeakThis.Get())
		{
			This->StrikeTimeoutHandle.Reset();
			This->HandleStrikeTimeout(StrikeGeneration, Strike);
		}
		return false; // once
	}), PtGameFlowDetail::StrikeTimeoutSeconds);
}

void UPtGameFlowSubsystem::StopStrikeTimeout()
{
	if (StrikeTimeoutHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(StrikeTimeoutHandle);
		StrikeTimeoutHandle.Reset();
	}
}

// ------------------------------------------------------------------------------------------
// Link handlers

void UPtGameFlowSubsystem::HandleNewGameReply(int32 InGeneration, const TPtReply<FPtState>& Reply)
{
	if (InGeneration != Generation || !bAwaitingNewGame)
	{
		return;
	}
	if (!Reply.IsOk())
	{
		if (Reply.Error.Code == PtLinkError::Disconnected || Reply.Error.Code == PtLinkError::NotConnected)
		{
			UE_LOG(LogPoolTool, Log, TEXT("[Game] new_game lost with the connection: sent again once the server is back"));
			if (Link.IsValid() && Link->GetStatus() == EPtLinkStatus::Connected)
			{
				SendNewGame();
			}
			else
			{
				bNewGameWaitsForLink = true;
			}
			Refresh();
			return;
		}
		const FString Text = FString::Printf(TEXT("The game could not start: %s"), *PtGameFlowDetail::ErrorText(Reply.Error));
		UE_LOG(LogPoolTool, Warning, TEXT("[Game] %s"), *Text);
		bAwaitingNewGame = false;
		bInGame = false;
		Refresh(); // back to the menu
		ResetGame();
		NoteForMenu(Text);
		return;
	}
	bAwaitingNewGame = false;
	bLinkLost = false;
	bSkipNewGameState = true; // OnState brings the same state again
	ApplyState(Reply.Value.GetValue(), false);
}

void UPtGameFlowSubsystem::HandleShotReply(int32 InGeneration, const TPtReply<FPtShotData>& Reply)
{
	if (InGeneration != Generation)
	{
		return;
	}
	bShotInFlight = false;
	if (!Reply.IsOk())
	{
		bStrikeContact = false;
		if (Reply.Error.Code == PtLinkError::Disconnected)
		{
			// Played or not, the resumed state tells (HandleResumedState); until then the
			// phase stays Shooting, and Connecting once the link reports Lost.
			bShotLostInFlight = true;
			UE_LOG(LogPoolTool, Log, TEXT("[Game] the shot was lost with the connection"));
		}
		else
		{
			bAwaitingShotState = false;
			SetMessage(FString::Printf(TEXT("The shot failed: %s"), *PtGameFlowDetail::ErrorText(Reply.Error)));
			AddLog(Message);
		}
		Refresh();
		return;
	}
	PendingShot = Reply.Value.GetValue();
	LastResult = PendingShot->Result;
	if (!bStrikeContact)
	{
		StartStrikeTimeout();
	}
	TryStartWatching();
	Refresh();
}

void UPtGameFlowSubsystem::HandleReplayReply(int32 InGeneration, bool bAsPlayedShot, const TPtReply<FPtShotData>& Reply)
{
	if (InGeneration != Generation)
	{
		return;
	}
	bReplayInFlight = false;
	if (!Reply.IsOk())
	{
		AddLog(FString::Printf(TEXT("The replay failed: %s"), *PtGameFlowDetail::ErrorText(Reply.Error)));
		if (!bWatching && PendingState.IsSet())
		{
			const FPtState Next = MoveTemp(PendingState.GetValue());
			const bool bAfterShot = bPendingStateAfterShot;
			PendingState.Reset();
			bPendingStateAfterShot = false;
			ApplyState(Next, bAfterShot);
			return;
		}
		Refresh();
		return;
	}
	if (bAsPlayedShot)
	{
		LastResult = Reply.Value->Result;
		bPendingStateAfterShot = true;
	}
	WatchShot(Reply.Value.GetValue());
}

void UPtGameFlowSubsystem::HandleStrikeContact(int32 InGeneration, int32 InStrike)
{
	if (InGeneration != Generation || InStrike != StrikeSerial || bStrikeContact)
	{
		return;
	}
	bStrikeContact = true;
	TryStartWatching();
}

void UPtGameFlowSubsystem::HandleStrikeTimeout(int32 InGeneration, int32 InStrike)
{
	if (InGeneration != Generation || InStrike != StrikeSerial || bStrikeContact || !PendingShot.IsSet())
	{
		return;
	}
	UE_LOG(LogPoolTool, Warning, TEXT("[Game] the cue did not report contact within %.0f s: the shot plays anyway"),
		PtGameFlowDetail::StrikeTimeoutSeconds);
	HandleStrikeContact(InGeneration, InStrike);
}

void UPtGameFlowSubsystem::HandleLinkStatus(EPtLinkStatus Status)
{
	switch (Status)
	{
	case EPtLinkStatus::Lost:
		if (bInGame)
		{
			bLinkLost = true;
			if (bShotInFlight)
			{
				bShotLostInFlight = true;
			}
			AddLog(TEXT("Connection to the server lost; waiting for it to resume the game"));
		}
		break;
	case EPtLinkStatus::Connected:
		if (bNewGameWaitsForLink)
		{
			bLinkLost = false;
			SendNewGame();
		}
		else if (bAwaitingNewGame)
		{
			bLinkLost = false; // the new_game answer (or its failure) comes through the callback
		}
		else if (bLinkLost && bInGame)
		{
			const TOptional<FPtWelcome>& Welcome = Link->GetWelcome();
			if (Welcome.IsSet() && Welcome->Resumed.Get(false))
			{
				UE_LOG(LogPoolTool, Log, TEXT("[Game] connected again: session %s resumes"), *Welcome->Session.Get(FString()));
			}
			else
			{
				GiveUpGame(FString::Printf(TEXT("The game could not be resumed: %s"), *PtGameFlowDetail::ErrorText(Link->GetLastError())));
				return;
			}
		}
		break;
	case EPtLinkStatus::Failed:
		if (bInGame)
		{
			GiveUpGame(FString::Printf(TEXT("The server is gone: %s"), *PtGameFlowDetail::ErrorText(Link->GetLastError())));
			return;
		}
		break;
	case EPtLinkStatus::Disconnected:
		if (bInGame)
		{
			GiveUpGame(TEXT("The link to the server was closed"));
			return;
		}
		break;
	default:
		break;
	}
	Refresh();
}

void UPtGameFlowSubsystem::HandleLinkState(const FPtState& NewState)
{
	if (!bFlowRunning || Mode != EPtMode::Game)
	{
		return;
	}
	if (!bInGame || bAwaitingNewGame)
	{
		// No game on this side, or the new game's answer comes through its callback.
		UE_LOG(LogPoolTool, Verbose, TEXT("[Game] state ignored (no game running here)"));
		return;
	}
	const bool bResumed = NewState.Resumed.Get(false);
	if (bSkipNewGameState && NewState.Table.IsSet() && !bResumed)
	{
		bSkipNewGameState = false; // the new_game answer again, as the event
		return;
	}
	bSkipNewGameState = false;
	if (bResumed || bLinkLost)
	{
		HandleResumedState(NewState);
		return;
	}
	const bool bAfterShot = bAwaitingShotState;
	bAwaitingShotState = false;
	if (bWatching || bShotInFlight || PendingShot.IsSet())
	{
		QueueState(NewState, bAfterShot);
		return;
	}
	ApplyState(NewState, bAfterShot);
}

void UPtGameFlowSubsystem::HandleResumedState(const FPtState& NewState)
{
	const bool bShotWasPlayed = bShotLostInFlight && NewState.ShotNumber > ShotNumberAtShoot;
	bLinkLost = false;
	bAwaitingShotState = false;
	bShotLostInFlight = false;
	if (Message.StartsWith(TEXT("Connect")))
	{
		SetMessage(FString());
	}
	AddLog(FString::Printf(TEXT("Connected again: the game resumed at shot %d"), NewState.ShotNumber));
	if (bWatching || PendingShot.IsSet())
	{
		QueueState(NewState, false);
		return;
	}
	if (bShotWasPlayed)
	{
		// The shot was simulated before the connection broke: show it, then go on.
		PendingState = NewState;
		bPendingStateAfterShot = true;
		RequestReplay(NewState.ShotNumber - 1, true);
		return;
	}
	ApplyState(NewState, false);
}

void UPtGameFlowSubsystem::HandleLinkError(const FPtError& Error)
{
	if (!bFlowRunning || Mode != EPtMode::Game)
	{
		return;
	}
	const FString Line = FString::Printf(TEXT("Server: %s"), *PtGameFlowDetail::ErrorText(Error));
	UE_LOG(LogPoolTool, Warning, TEXT("[Game] %s"), *Line);
	if (bInGame)
	{
		if (UPtHudSubsystem* Hud = Sub<UPtHudSubsystem>())
		{
			Hud->AddLogLines({Line});
		}
	}
}

void UPtGameFlowSubsystem::GiveUpGame(const FString& Reason)
{
	UE_LOG(LogPoolTool, Warning, TEXT("[Game] %s"), *Reason);
	QuitToMenu();
	NoteForMenu(Reason);
	if (bAutoplay)
	{
		FinishAutoplay(Reason);
	}
}

void UPtGameFlowSubsystem::NoteForMenu(const FString& Text)
{
	Message = Text; // GetMessage(); the HUD is hidden in the menu
	if (UPtMenuSubsystem* Menu = Sub<UPtMenuSubsystem>())
	{
		Menu->SetNotice(Text);
	}
}

// ------------------------------------------------------------------------------------------
// Package events (game mode)

void UPtGameFlowSubsystem::BindPackages()
{
	if (bPackagesBound)
	{
		return;
	}
	bPackagesBound = true;
	if (UPtMenuSubsystem* Menu = Sub<UPtMenuSubsystem>())
	{
		Menu->OnStartGame.AddUObject(this, &UPtGameFlowSubsystem::HandleMenuStartGame);
		Menu->OnResume.AddUObject(this, &UPtGameFlowSubsystem::HandleMenuResume);
		Menu->OnQuitToMenu.AddUObject(this, &UPtGameFlowSubsystem::HandleMenuQuitToMenu);
		Menu->OnQuitGame.AddUObject(this, &UPtGameFlowSubsystem::HandleMenuQuitGame);
	}
	if (UPtInputSubsystem* Input = Sub<UPtInputSubsystem>())
	{
		Input->OnStrokeChanged.AddUObject(this, &UPtGameFlowSubsystem::HandleStrokeChanged);
		Input->OnShootRequested.AddUObject(this, &UPtGameFlowSubsystem::HandleShootRequested);
		Input->OnConfirm.AddUObject(this, &UPtGameFlowSubsystem::HandleConfirm);
		Input->OnCancel.AddUObject(this, &UPtGameFlowSubsystem::HandleCancel);
		Input->OnNextShot.AddUObject(this, &UPtGameFlowSubsystem::HandleNextShot);
		Input->OnPreviousShot.AddUObject(this, &UPtGameFlowSubsystem::HandlePreviousShot);
		Input->OnTogglePause.AddUObject(this, &UPtGameFlowSubsystem::HandleTogglePlaybackPause);
		Input->OnRewind.AddUObject(this, &UPtGameFlowSubsystem::HandleRewind);
		Input->OnFaster.AddUObject(this, &UPtGameFlowSubsystem::HandleFaster);
		Input->OnSlower.AddUObject(this, &UPtGameFlowSubsystem::HandleSlower);
		Input->OnToggleHelp.AddUObject(this, &UPtGameFlowSubsystem::HandleToggleHelp);
		// C8's additions (wave D): pooltool's g, c, q holds, a in Watch, scrubbing, the cue.
		Input->OnRequestBallInHand.AddUObject(this, &UPtGameFlowSubsystem::HandleRequestBallInHand);
		Input->OnRequestCallShot.AddUObject(this, &UPtGameFlowSubsystem::HandleRequestCallShot);
		Input->OnRequestPickBall.AddUObject(this, &UPtGameFlowSubsystem::HandleRequestPickBall);
		Input->OnRequestLeave.AddUObject(this, &UPtGameFlowSubsystem::HandleRequestLeave);
		Input->OnRequestAim.AddUObject(this, &UPtGameFlowSubsystem::HandleRequestAim);
		Input->OnScrub.AddUObject(this, &UPtGameFlowSubsystem::HandleScrub);
		Input->OnCueVisibilityChanged.AddUObject(this, &UPtGameFlowSubsystem::HandleCueVisibilityChanged);
		Input->OnStrokeDraw.AddUObject(this, &UPtGameFlowSubsystem::HandleStrokeDraw);
		// OnUndoShot stays unbound: the protocol has no undo.
	}
	if (UPtBallInHandSubsystem* BallInHand = Sub<UPtBallInHandSubsystem>())
	{
		BallInHand->OnPlaced.AddUObject(this, &UPtGameFlowSubsystem::HandleBallPlaced);
		BallInHand->OnFinished.AddUObject(this, &UPtGameFlowSubsystem::HandleBallInHandFinished);
	}
	if (UPtCallShotSubsystem* CallShot = Sub<UPtCallShotSubsystem>())
	{
		CallShot->OnCalled.AddUObject(this, &UPtGameFlowSubsystem::HandleShotCalled);
		CallShot->OnPicked.AddUObject(this, &UPtGameFlowSubsystem::HandleCueBallPicked);
		CallShot->OnBackOut.AddUObject(this, &UPtGameFlowSubsystem::HandleCallShotBackOut);
	}
	if (UPtPlaybackSubsystem* Playback = Sub<UPtPlaybackSubsystem>())
	{
		Playback->OnFinished.AddUObject(this, &UPtGameFlowSubsystem::HandlePlaybackFinished);
	}
}

void UPtGameFlowSubsystem::UnbindPackages()
{
	if (!bPackagesBound)
	{
		return;
	}
	bPackagesBound = false;
	if (UPtMenuSubsystem* Menu = Sub<UPtMenuSubsystem>())
	{
		Menu->OnStartGame.RemoveAll(this);
		Menu->OnResume.RemoveAll(this);
		Menu->OnQuitToMenu.RemoveAll(this);
		Menu->OnQuitGame.RemoveAll(this);
	}
	if (UPtInputSubsystem* Input = Sub<UPtInputSubsystem>())
	{
		Input->OnStrokeChanged.RemoveAll(this);
		Input->OnShootRequested.RemoveAll(this);
		Input->OnConfirm.RemoveAll(this);
		Input->OnCancel.RemoveAll(this);
		Input->OnNextShot.RemoveAll(this);
		Input->OnPreviousShot.RemoveAll(this);
		Input->OnTogglePause.RemoveAll(this);
		Input->OnRewind.RemoveAll(this);
		Input->OnFaster.RemoveAll(this);
		Input->OnSlower.RemoveAll(this);
		Input->OnToggleHelp.RemoveAll(this);
		Input->OnRequestBallInHand.RemoveAll(this);
		Input->OnRequestCallShot.RemoveAll(this);
		Input->OnRequestPickBall.RemoveAll(this);
		Input->OnRequestLeave.RemoveAll(this);
		Input->OnRequestAim.RemoveAll(this);
		Input->OnScrub.RemoveAll(this);
		Input->OnCueVisibilityChanged.RemoveAll(this);
		Input->OnStrokeDraw.RemoveAll(this);
	}
	if (UPtBallInHandSubsystem* BallInHand = Sub<UPtBallInHandSubsystem>())
	{
		BallInHand->OnPlaced.RemoveAll(this);
		BallInHand->OnFinished.RemoveAll(this);
	}
	if (UPtCallShotSubsystem* CallShot = Sub<UPtCallShotSubsystem>())
	{
		CallShot->OnCalled.RemoveAll(this);
		CallShot->OnPicked.RemoveAll(this);
		CallShot->OnBackOut.RemoveAll(this);
	}
	if (UPtPlaybackSubsystem* Playback = Sub<UPtPlaybackSubsystem>())
	{
		Playback->OnFinished.RemoveAll(this);
	}
}

void UPtGameFlowSubsystem::HandleMenuStartGame(const FPtNewGame& Request)
{
	StartGame(Request);
}

void UPtGameFlowSubsystem::HandleMenuResume()
{
	SetPaused(false);
}

void UPtGameFlowSubsystem::HandleMenuQuitToMenu()
{
	QuitToMenu();
}

void UPtGameFlowSubsystem::HandleMenuQuitGame()
{
	UE_LOG(LogPoolTool, Log, TEXT("[Game] quit"));
	if (GIsAutomationTesting)
	{
		return; // a test must not end the editor it runs in
	}
	UKismetSystemLibrary::QuitGame(GetWorld(), nullptr, EQuitPreference::Quit, false);
}

void UPtGameFlowSubsystem::HandleStrokeChanged(const FPtStroke& Stroke)
{
	if (bPaused || EnteredPhase != EPtGamePhase::Aiming)
	{
		return;
	}
	FVector Location;
	double RadiusCm = 0.0;
	if (UPtCueSubsystem* Cue = Sub<UPtCueSubsystem>(); Cue != nullptr && GetCueBallPose(Location, RadiusCm))
	{
		Cue->SetStroke(Stroke, Location, RadiusCm); // poses and shows it
		bCueShown = true;
		// pooltool hides the cue in the view (v) unless b, e or x is held (C8 says when).
		const UPtInputSubsystem* Input = Sub<UPtInputSubsystem>();
		if (Input != nullptr && Input->GetInputMode() == EPtInputMode::Aim && !Input->WantsCueVisible())
		{
			Cue->SetCueVisible(false);
		}
	}
	if (UPtHudSubsystem* Hud = Sub<UPtHudSubsystem>())
	{
		Hud->SetStroke(Stroke);
	}
	if (UPtCameraSubsystem* Camera = Sub<UPtCameraSubsystem>(); Camera != nullptr && Camera->GetMode() == EPtCameraMode::Aim)
	{
		Camera->SetAimYaw(PtUnits::YawFromPhi(Stroke.PhiDegrees));
	}
}

void UPtGameFlowSubsystem::HandleShootRequested(const FPtStroke& Stroke)
{
	Shoot(Stroke);
}

void UPtGameFlowSubsystem::HandleConfirm()
{
	if (!bPaused && EnteredPhase == EPtGamePhase::GameOver)
	{
		QuitToMenu();
	}
}

void UPtGameFlowSubsystem::HandleCancel()
{
	if (!bInGame || bPaused)
	{
		return; // menus (C7) handle their own Esc
	}
	switch (EnteredPhase)
	{
	case EPtGamePhase::BallInHand:
		if (IsCueBallOnTable())
		{
			bBallInHandDone = true; // play the ball where it lies
			Refresh();
			return;
		}
		break;
	case EPtGamePhase::PickBall:
		bPickDone = true; // keep state.cue_ball
		Refresh();
		return;
	case EPtGamePhase::CallShot:
		// C12 binds Esc while active (back from the pocket to the ball choice) and C9 cannot
		// see its stage through the frozen API, so Esc stays C12's here; the pause menu
		// comes with focus loss. needs_from_others: pause at C12's ball stage.
		return;
	default:
		break;
	}
	SetPaused(true);
}

void UPtGameFlowSubsystem::HandleNextShot()
{
	if (bPaused || EnteredPhase != EPtGamePhase::Watching || !WatchedShot.IsSet())
	{
		return;
	}
	const int32 Index = WatchedShot->Header.Index;
	if (WatchedShot->bReplay && Index < GetLatestShotIndex())
	{
		RequestReplay(Index + 1, false);
		return;
	}
	SkipWatching();
}

void UPtGameFlowSubsystem::HandlePreviousShot()
{
	if (bPaused)
	{
		return;
	}
	if (EnteredPhase == EPtGamePhase::Watching && WatchedShot.IsSet())
	{
		if (WatchedShot->Header.Index > 0)
		{
			RequestReplay(WatchedShot->Header.Index - 1, false);
		}
		return;
	}
	if ((EnteredPhase == EPtGamePhase::Aiming || EnteredPhase == EPtGamePhase::GameOver) && GetLatestShotIndex() >= 0)
	{
		RequestReplay(GetLatestShotIndex(), false);
	}
}

void UPtGameFlowSubsystem::HandleTogglePlaybackPause()
{
	UPtPlaybackSubsystem* Playback = Sub<UPtPlaybackSubsystem>();
	if (bPaused || EnteredPhase != EPtGamePhase::Watching || Playback == nullptr)
	{
		return;
	}
	bPlaybackPausedByPlayer = !bPlaybackPausedByPlayer;
	Playback->SetPaused(bPlaybackPausedByPlayer);
}

void UPtGameFlowSubsystem::HandleRewind()
{
	UPtPlaybackSubsystem* Playback = Sub<UPtPlaybackSubsystem>();
	if (!bPaused && EnteredPhase == EPtGamePhase::Watching && Playback != nullptr)
	{
		Playback->Rewind();
	}
}

void UPtGameFlowSubsystem::HandleFaster()
{
	UPtPlaybackSubsystem* Playback = Sub<UPtPlaybackSubsystem>();
	if (!bPaused && EnteredPhase == EPtGamePhase::Watching && Playback != nullptr)
	{
		Playback->SetSpeed(FMath::Min(Playback->GetSpeed() * 2.0, PtGameFlowDetail::MaxSpeed));
	}
}

void UPtGameFlowSubsystem::HandleSlower()
{
	UPtPlaybackSubsystem* Playback = Sub<UPtPlaybackSubsystem>();
	if (!bPaused && EnteredPhase == EPtGamePhase::Watching && Playback != nullptr)
	{
		Playback->SetSpeed(FMath::Max(Playback->GetSpeed() * 0.5, PtGameFlowDetail::MinSpeed));
	}
}

void UPtGameFlowSubsystem::HandleToggleHelp()
{
	if (!bInGame)
	{
		return;
	}
	bHelpVisible = !bHelpVisible;
	if (UPtHudSubsystem* Hud = Sub<UPtHudSubsystem>())
	{
		Hud->SetHelpVisible(bHelpVisible);
	}
}

void UPtGameFlowSubsystem::HandleBallPlaced(const FPtPlaceCueBallAck& Ack)
{
	if (bAutoplay && Ack.bOk)
	{
		++AutoplayPlacements;
	}
	if (!Ack.bOk)
	{
		AddLog(FString::Printf(TEXT("The ball cannot go there: %s"), *Ack.Reason));
		return;
	}
	if (!bInGame || !State.IsSet())
	{
		return;
	}
	// The server has the ball at the placed spot now and sends no state for it (CONTRACT
	// 3.3): note it here, as HandleShotCalled does for a call. Otherwise a replay
	// (FinishWatching's SyncBalls) or g again (C11 Begin and End) would put the ball back
	// where it was before, and the player would aim from a spot the server does not use.
	const UPtBallInHandSubsystem* BallInHand = Sub<UPtBallInHandSubsystem>();
	const FString Id = BallInHand != nullptr && !BallInHand->GetBallId().IsEmpty() ? BallInHand->GetBallId() : State->CueBall;
	FPtBall* Ball = State->Balls.FindByPredicate([&Id](const FPtBall& Entry) { return Entry.Id == Id; });
	if (Ball == nullptr)
	{
		return;
	}
	if (Ack.Pos.IsSet())
	{
		Ball->Pos = Ack.Pos.GetValue();
	}
	else if (const UPtTableSubsystem* Tables = Sub<UPtTableSubsystem>(); Tables != nullptr && Tables->FindBall(Id) != nullptr)
	{
		Ball->Pos = PtUnits::ToPooltoolPosition(Tables->FindBall(Id)->GetActorLocation());
	}
	Ball->bOnTable = true;
	Ball->Motion = static_cast<int32>(EPtMotion::Stationary);
	if (UPtHudSubsystem* Hud = Sub<UPtHudSubsystem>())
	{
		Hud->SetState(State.GetValue());
	}
	UE_LOG(LogPoolTool, Log, TEXT("[Game] placed %s at (%.4f, %.4f)"), *Id, Ball->Pos.X, Ball->Pos.Y);
}

void UPtGameFlowSubsystem::HandleBallInHandFinished()
{
	FinishPhase(EPtGamePhase::BallInHand);
}

void UPtGameFlowSubsystem::HandleShotCalled(const FString& Ball, const FString& Pocket)
{
	if (!bInGame || !State.IsSet())
	{
		return;
	}
	// The server has the call now (call_shot ack ok); no state follows, so note it here.
	State->BallCall = Ball;
	State->PocketCall = Pocket;
	bCallDone = true;
	bCallRequested = false;
	if (UPtHudSubsystem* Hud = Sub<UPtHudSubsystem>())
	{
		Hud->SetState(State.GetValue());
	}
	UE_LOG(LogPoolTool, Log, TEXT("[Game] called %s in %s"), *Ball, *Pocket);
	Refresh();
}

void UPtGameFlowSubsystem::HandleCueBallPicked(const FString& Ball)
{
	if (!bInGame || !State.IsSet())
	{
		return;
	}
	PickedCueBall = Ball;
	bPickDone = true;
	UE_LOG(LogPoolTool, Log, TEXT("[Game] picked %s to strike"), *Ball);
	Refresh();
}

void UPtGameFlowSubsystem::HandlePlaybackFinished()
{
	FinishWatching();
}

void UPtGameFlowSubsystem::HandleWindowActivation(const bool bActive)
{
	NotifyWindowFocus(bActive);
}

// ------------------------------------------------------------------------------------------
// Wave D: C8's added events and C12's back-out

void UPtGameFlowSubsystem::HandleRequestBallInHand()
{
	// g in Aim: move the ball again, when the state gives ball in hand this turn.
	if (bPaused || EnteredPhase != EPtGamePhase::Aiming || !State.IsSet() || !bBallInHandDone)
	{
		return;
	}
	bBallInHandDone = false;
	if (NeedsBallInHand())
	{
		Refresh();
	}
	else
	{
		bBallInHandDone = true; // no ball in hand now: ignored, as pooltool does
	}
}

void UPtGameFlowSubsystem::HandleRequestCallShot()
{
	// c in Aim: call again (a call shot game whose call is made).
	if (bPaused || EnteredPhase != EPtGamePhase::Aiming || !State.IsSet() || !State->bCallShot)
	{
		return;
	}
	bCallRequested = true;
	Refresh();
}

void UPtGameFlowSubsystem::HandleRequestPickBall()
{
	// q in Aim: choose the ball to strike again, when there is a choice.
	if (bPaused || EnteredPhase != EPtGamePhase::Aiming || !State.IsSet() || !bPickDone)
	{
		return;
	}
	bPickDone = false;
	if (NeedsPick())
	{
		Refresh();
	}
	else
	{
		bPickDone = true;
	}
}

void UPtGameFlowSubsystem::HandleRequestLeave()
{
	// The g, c or q that asked for the phase was released: back to aiming (pooltool's hold).
	if (bPaused || !bInGame)
	{
		return;
	}
	switch (EnteredPhase)
	{
	case EPtGamePhase::BallInHand:
	{
		const UPtBallInHandSubsystem* BallInHand = Sub<UPtBallInHandSubsystem>();
		if (BallInHand != nullptr && BallInHand->GetStage() == EPtBallInHandStage::Waiting)
		{
			return; // a placement is in flight: its answer decides (C8's open point)
		}
		if (IsCueBallOnTable())
		{
			bBallInHandDone = true; // play the ball where it lies
			Refresh();
		}
		break;
	}
	case EPtGamePhase::CallShot:
	{
		const UPtCallShotSubsystem* CallShot = Sub<UPtCallShotSubsystem>();
		if (CallShot != nullptr && CallShot->GetStage() == EPtCallShotStage::Waiting)
		{
			// A call is in flight: its answer decides, as for a placement. Leaving now would
			// end C12, which then drops the ack, and the server would judge the shot against
			// a call the HUD does not show.
			return;
		}
		bCallRequested = false; // a call made before stays; without one the phase stays
		Refresh();
		break;
	}
	case EPtGamePhase::PickBall:
		bPickDone = true; // keep the ball picked before, else state.cue_ball
		Refresh();
		break;
	default:
		break;
	}
}

void UPtGameFlowSubsystem::HandleRequestAim()
{
	// a in Watch: end the playback and take the next shot.
	if (!bPaused && EnteredPhase == EPtGamePhase::Watching)
	{
		SkipWatching();
	}
}

void UPtGameFlowSubsystem::HandleScrub(double PlaybackSeconds)
{
	UPtPlaybackSubsystem* Playback = Sub<UPtPlaybackSubsystem>();
	if (bPaused || EnteredPhase != EPtGamePhase::Watching || Playback == nullptr || !Playback->HasShot())
	{
		return;
	}
	Playback->Seek(FMath::Clamp(Playback->GetTime() + PlaybackSeconds, 0.0, Playback->GetEndTime()));
}

void UPtGameFlowSubsystem::HandleCueVisibilityChanged(bool bVisible)
{
	if (bPaused || EnteredPhase != EPtGamePhase::Aiming)
	{
		return;
	}
	if (bVisible)
	{
		if (const UPtInputSubsystem* Input = Sub<UPtInputSubsystem>())
		{
			HandleStrokeChanged(Input->GetStroke()); // poses and shows it
		}
	}
	else if (bCueShown)
	{
		if (UPtCueSubsystem* Cue = Sub<UPtCueSubsystem>())
		{
			Cue->SetCueVisible(false);
		}
	}
}

void UPtGameFlowSubsystem::HandleStrokeDraw(double DrawBackCm)
{
	if (bPaused || EnteredPhase != EPtGamePhase::Aiming || !bCueShown)
	{
		return;
	}
	if (UPtCueSubsystem* Cue = Sub<UPtCueSubsystem>())
	{
		Cue->SetDrawBack(DrawBackCm);
	}
}

void UPtGameFlowSubsystem::HandleCallShotBackOut()
{
	// Esc at C12's ball stage: nothing to step back from, so the pause menu (as in aiming).
	if (!bPaused && bInGame && EnteredPhase == EPtGamePhase::CallShot)
	{
		SetPaused(true);
	}
}
