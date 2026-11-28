// Owner: the game flow (C9); added in wave D by the integrator. The autoplay of
// UPtGameFlowSubsystem (-PtAutoplay=<n>, see PtGameFlowSubsystem.h): it plays a game without a
// person through the same packages a player uses (C7's menu, C11's placement, C12's call,
// C8's stroke, C4's strike), so the whole wiring can be checked end to end with the real
// server, offscreen, and photographed with ue\tools\screenshot.ps1 -EachLog.

#include "BallInHand/PtBallInHandSubsystem.h"
#include "CallShot/PtCallShotSubsystem.h"
#include "Core/PtLog.h"
#include "CoreGlobals.h"
#include "Core/PtUnits.h"
#include "Cue/PtCueSubsystem.h"
#include "Engine/World.h"
#include "Game/PtGameFlowSubsystem.h"
#include "Input/PtInputSubsystem.h"
#include "Menu/PtMenuSubsystem.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Playback/PtPlaybackSubsystem.h"
#include "Settings/PtUserSettings.h"
#include "Table/PtBallActor.h"
#include "Table/PtTableActor.h"
#include "Table/PtTableSubsystem.h"

namespace PtAutoplayDetail
{
	/** A phase that waits longer than this (seconds) stops the autoplay; Connecting covers a cold numba cache. */
	constexpr double MaxConnectingSeconds = 300.0;
	constexpr double MaxPhaseSeconds = 120.0;
	/** Every third shot (2, 5, 8, ...) aims away from every ball: a foul in the pocket games. */
	constexpr int32 FoulEvery = 3;
	constexpr double BreakSpeed = 5.0;
	constexpr double TargetSpeed = 2.5;
	constexpr double AwaySpeed = 0.8;

	const FPtBall* FindStateBall(const FPtState& State, const FString& Id)
	{
		return State.Balls.FindByPredicate([&Id](const FPtBall& Ball) { return Ball.Id == Id; });
	}

	double PhiTowards(const PoolToolCore::PtVector& From, const PoolToolCore::PtVector& To)
	{
		return FMath::RadiansToDegrees(FMath::Atan2(To.Y - From.Y, To.X - From.X));
	}

	/** Whether a ball rolling from Cue along Phi would meet another ball of the state. */
	bool PathHitsBall(const FPtState& State, const FString& CueId, const PoolToolCore::PtVector& Cue, double Radius, double PhiDegrees)
	{
		const double Dx = FMath::Cos(FMath::DegreesToRadians(PhiDegrees));
		const double Dy = FMath::Sin(FMath::DegreesToRadians(PhiDegrees));
		for (const FPtBall& Ball : State.Balls)
		{
			if (Ball.Id == CueId || !Ball.bOnTable)
			{
				continue;
			}
			const double Rx = Ball.Pos.X - Cue.X;
			const double Ry = Ball.Pos.Y - Cue.Y;
			const double Along = Rx * Dx + Ry * Dy;
			const double Across = FMath::Abs(Rx * Dy - Ry * Dx);
			if (Along > 0.0 && Across < Radius + Ball.Radius + 0.005)
			{
				return true;
			}
		}
		return false;
	}

	FString Joined(const TArray<FString>& Items)
	{
		return Items.Num() == 0 ? FString(TEXT("none")) : FString::Join(Items, TEXT(", "));
	}
}

void UPtGameFlowSubsystem::StartAutoplay(int32 Shots, float DelaySeconds, bool bQuit)
{
	StopAutoplay();
	bAutoplay = true;
	bAutoplayQuit = bQuit;
	AutoplayResult = FPtAutoplayResult();
	AutoplayShots = FMath::Max(1, Shots);
	AutoplayDelay = FMath::Max(0.1f, DelaySeconds);
	AutoplayShotsSent = 0;
	AutoplayShotsPlayed = 0;
	AutoplayFouls = 0;
	AutoplayPlacements = 0;
	AutoplayCalls = 0;
	AutoplayPicks = 0;
	AutoplayPotted = 0;
	AutoplayPhase = EPtGamePhase::None;
	AutoplayPhaseSeconds = 0.0;
	AutoplaySnapshots = 0;
	AutoplayAttempts = 0;
	bAutoplaySnapshotThisShot = false;
	AutoplayStartSeconds = 0.0;
	AutoplayShotHandle = OnShotPlayed.AddUObject(this, &UPtGameFlowSubsystem::AutoplayShotPlayed);
	AutoplayHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UPtGameFlowSubsystem::AutoplayTick));
	UE_LOG(LogPoolTool, Log, TEXT("[Game] autoplay: %d shot(s), %.1f s per decision"), AutoplayShots, AutoplayDelay);
}

void UPtGameFlowSubsystem::StopAutoplay()
{
	if (AutoplayHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(AutoplayHandle);
		AutoplayHandle.Reset();
	}
	if (AutoplayShotHandle.IsValid())
	{
		OnShotPlayed.Remove(AutoplayShotHandle);
		AutoplayShotHandle.Reset();
	}
	bAutoplay = false;
}

bool UPtGameFlowSubsystem::AutoplayTick(float DeltaTime)
{
	if (!bAutoplay || !bFlowRunning)
	{
		return true;
	}
	AutoplayStartSeconds += DeltaTime;
	if (Phase != AutoplayPhase)
	{
		AutoplayPhase = Phase;
		AutoplayPhaseSeconds = 0.0;
		AutoplayAttempts = 0;
	}
	else
	{
		AutoplayPhaseSeconds += DeltaTime;
	}

	const double Limit = Phase == EPtGamePhase::Connecting ? PtAutoplayDetail::MaxConnectingSeconds : PtAutoplayDetail::MaxPhaseSeconds;
	if (AutoplayPhaseSeconds > Limit)
	{
		FinishAutoplay(FString::Printf(TEXT("stuck in %s for %.0f s"), *PhaseName(Phase), AutoplayPhaseSeconds));
		return true;
	}

	switch (Phase)
	{
	case EPtGamePhase::Watching:
		if (!bAutoplaySnapshotThisShot && AutoplaySnapshots < AutoplayShots + 1)
		{
			// Once while each shot plays, about a third into it: the balls are spread out.
			const UPtPlaybackSubsystem* Playback = Sub<UPtPlaybackSubsystem>();
			const double End = Playback != nullptr ? Playback->GetEndTime() : 0.0;
			if (Playback == nullptr || End <= 0.0 || Playback->GetTime() >= 0.35 * End || AutoplayPhaseSeconds > 3.0)
			{
				bAutoplaySnapshotThisShot = true;
				++AutoplaySnapshots;
				UE_LOG(LogPoolTool, Log, TEXT("[Game] autoplay snapshot: shot %d playing"), AutoplayShotsPlayed);
			}
		}
		return true;
	case EPtGamePhase::Menu:
	case EPtGamePhase::Paused:
	case EPtGamePhase::Aiming:
	case EPtGamePhase::BallInHand:
	case EPtGamePhase::CallShot:
	case EPtGamePhase::PickBall:
	case EPtGamePhase::GameOver:
		break;
	default:
		return true; // Connecting, Shooting: the server or the cue is busy
	}

	if (AutoplayShotsSent == 0 && AutoplaySnapshots == 0 && Phase != EPtGamePhase::Menu && Phase != EPtGamePhase::Paused &&
		AutoplayPhaseSeconds >= 0.5 * AutoplayDelay)
	{
		// The first decision of the game (the break's ball in hand, or the first aim).
		++AutoplaySnapshots;
		UE_LOG(LogPoolTool, Log, TEXT("[Game] autoplay snapshot: before shot 1 (%s)"), *PhaseName(Phase));
	}
	if (AutoplayPhaseSeconds >= AutoplayDelay * static_cast<double>(AutoplayAttempts + 1))
	{
		AutoplayAct(Phase, AutoplayAttempts++);
	}
	return true;
}

void UPtGameFlowSubsystem::AutoplayAct(EPtGamePhase InPhase, int32 Attempt)
{
	const bool bDecision = InPhase == EPtGamePhase::Aiming || InPhase == EPtGamePhase::BallInHand || InPhase == EPtGamePhase::CallShot ||
		InPhase == EPtGamePhase::PickBall;
	if (bDecision && AutoplayShotsPlayed >= AutoplayShots)
	{
		FinishAutoplay(FString::Printf(TEXT("%d shot(s) played"), AutoplayShotsPlayed));
		return;
	}
	switch (InPhase)
	{
	case EPtGamePhase::Menu:
	{
		// The main menu path: the setup page, then C7's own start (OnStartGame -> StartGame).
		UPtMenuSubsystem* Menu = Sub<UPtMenuSubsystem>();
		if (Menu == nullptr)
		{
			FinishAutoplay(TEXT("no menu"));
			return;
		}
		if (Attempt == 0)
		{
			FString GameType;
			if (FParse::Value(FCommandLine::Get(), TEXT("-PtGameType="), GameType))
			{
				if (UPtUserSettings* Settings = Menu->GetSettings())
				{
					Settings->Gameplay.GameType = GameType;
					Settings->Gameplay.TableName.Reset();
				}
			}
			UE_LOG(LogPoolTool, Log, TEXT("[Game] autoplay: main menu -> game setup"));
			Menu->ShowGameSetup();
			return;
		}
		FString Why;
		if (Menu->StartGame(Why))
		{
			UE_LOG(LogPoolTool, Log, TEXT("[Game] autoplay: started the game from the setup page"));
		}
		else if (Attempt % 5 == 1)
		{
			UE_LOG(LogPoolTool, Log, TEXT("[Game] autoplay: the setup page cannot start yet: %s"), *Why);
		}
		return;
	}
	case EPtGamePhase::Paused:
		if (Attempt == 0)
		{
			UE_LOG(LogPoolTool, Log, TEXT("[Game] autoplay: resuming from the pause menu"));
			SetPaused(false);
		}
		return;
	case EPtGamePhase::Aiming:
		if (Attempt >= 3)
		{
			FinishAutoplay(TEXT("the shot was not taken in aiming"));
			return;
		}
		AutoplayShoot();
		return;
	case EPtGamePhase::BallInHand:
		AutoplayPlaceBall(Attempt);
		return;
	case EPtGamePhase::CallShot:
		if (Attempt >= 5)
		{
			FinishAutoplay(TEXT("the call was never accepted"));
			return;
		}
		AutoplayCallShot();
		return;
	case EPtGamePhase::PickBall:
		AutoplayPickBall();
		return;
	case EPtGamePhase::GameOver:
		FinishAutoplay(FString::Printf(TEXT("game over, %s"), State.IsSet() && State->Winner.IsSet() ? *(State->Winner.GetValue() + TEXT(" wins")) : TEXT("no winner")));
		return;
	default:
		return;
	}
}

void UPtGameFlowSubsystem::AutoplayShoot()
{
	if (!State.IsSet())
	{
		return;
	}
	const FPtState& Current = State.GetValue();
	const FString CueId = GetCueBallId();
	FVector CueLocation;
	double CueRadiusCm = 0.0;
	if (!GetCueBallPose(CueLocation, CueRadiusCm))
	{
		FinishAutoplay(TEXT("no cue ball to strike"));
		return;
	}
	const PoolToolCore::PtVector Cue = PtUnits::ToPooltoolPosition(CueLocation);
	const double Radius = CueRadiusCm / PoolToolCore::CentimetresPerMetre;

	// The target: the nearest legal target on the table, else the nearest other ball.
	const FPtBall* Target = nullptr;
	double Best = TNumericLimits<double>::Max();
	for (int32 Pass = 0; Pass < 2 && Target == nullptr; ++Pass)
	{
		for (const FPtBall& Ball : Current.Balls)
		{
			if (Ball.Id == CueId || !Ball.bOnTable || (Pass == 0 && !Current.LegalTargets.Contains(Ball.Id)))
			{
				continue;
			}
			const double Distance = FMath::Square(Ball.Pos.X - Cue.X) + FMath::Square(Ball.Pos.Y - Cue.Y);
			if (Distance < Best)
			{
				Best = Distance;
				Target = &Ball;
			}
		}
	}
	const int32 ShotNumber = AutoplayShotsSent + 1;
	const bool bAway = ShotNumber % PtAutoplayDetail::FoulEvery == 2 || Target == nullptr;

	UPtInputSubsystem* Input = Sub<UPtInputSubsystem>();
	FPtStroke Stroke = Input != nullptr ? Input->GetStroke() : FPtStroke();
	Stroke.CueBall = CueId;
	Stroke.A = 0.0;
	Stroke.B = 0.0;
	Stroke.ThetaDegrees = 0.0;
	FString Aim;
	if (!bAway)
	{
		Stroke.PhiDegrees = PtAutoplayDetail::PhiTowards(Cue, Target->Pos);
		Stroke.V0 = ShotNumber == 1 ? PtAutoplayDetail::BreakSpeed : PtAutoplayDetail::TargetSpeed;
		Aim = FString::Printf(TEXT("at %s"), *Target->Id);
	}
	else
	{
		// Away from the target, turned until the path meets no ball (the cue ball only reaches a cushion).
		const double Base = Target != nullptr ? PtAutoplayDetail::PhiTowards(Cue, Target->Pos) + 180.0 : 90.0;
		Stroke.PhiDegrees = Base;
		for (int32 Step = 0; Step <= 36; ++Step)
		{
			const double Candidate = Base + (Step % 2 == 0 ? 1.0 : -1.0) * 5.0 * ((Step + 1) / 2);
			if (!PtAutoplayDetail::PathHitsBall(Current, CueId, Cue, Radius, Candidate))
			{
				Stroke.PhiDegrees = Candidate;
				break;
			}
		}
		Stroke.V0 = PtAutoplayDetail::AwaySpeed;
		Aim = TEXT("away from every ball");
	}
	Stroke.PhiDegrees = FMath::Fmod(Stroke.PhiDegrees + 720.0, 360.0);
	if (const UPtCueSubsystem* CueSubsystem = Sub<UPtCueSubsystem>())
	{
		Stroke.ThetaDegrees = FMath::Max(Stroke.ThetaDegrees, CueSubsystem->GetMinimumElevation(Stroke, CueLocation));
	}
	if (Input != nullptr)
	{
		Input->SetStroke(Stroke); // as a player sets it up: the cue, HUD and camera follow
		Stroke = Input->GetStroke();
	}
	++AutoplayShotsSent;
	UE_LOG(LogPoolTool, Log, TEXT("[Game] autoplay shoots %d: %s %s, phi %.1f, theta %.1f, V0 %.1f"), AutoplayShotsSent, *CueId, *Aim,
		Stroke.PhiDegrees, Stroke.ThetaDegrees, Stroke.V0);
	Shoot(Stroke);
}

void UPtGameFlowSubsystem::AutoplayPlaceBall(int32 Attempt)
{
	UPtBallInHandSubsystem* BallInHand = Sub<UPtBallInHandSubsystem>();
	if (BallInHand == nullptr || !BallInHand->IsActive())
	{
		if (IsCueBallOnTable())
		{
			bBallInHandDone = true;
			Refresh();
		}
		return;
	}
	switch (BallInHand->GetStage())
	{
	case EPtBallInHandStage::Waiting:
		return; // the server answers first
	case EPtBallInHandStage::Pick:
		BallInHand->Confirm(); // several movable balls: take the highlighted one
		return;
	default:
		break;
	}
	if (Attempt >= 6)
	{
		if (IsCueBallOnTable())
		{
			UE_LOG(LogPoolTool, Warning, TEXT("[Game] autoplay: the ball was not placed after %d tries; played where it lies"), Attempt);
			bBallInHandDone = true;
			Refresh();
		}
		else
		{
			FinishAutoplay(TEXT("the ball in hand could not be placed"));
		}
		return;
	}
	if (Attempt >= 1)
	{
		// C11's first spot was refused: try somewhere else on the cloth (C11 clamps it into the area).
		const UPtTableSubsystem* Tables = Sub<UPtTableSubsystem>();
		const APtTableActor* Table = Tables != nullptr ? Tables->GetTable() : nullptr;
		if (Table != nullptr)
		{
			const FBox2D Surface = Table->GetPlayingSurface();
			const FVector Spot(FMath::FRandRange(Surface.Min.X, Surface.Max.X), FMath::FRandRange(Surface.Min.Y, Surface.Max.Y), 0.0);
			BallInHand->MoveTo(Spot);
		}
	}
	const FPtVec2 At = BallInHand->GetPosition();
	UE_LOG(LogPoolTool, Log, TEXT("[Game] autoplay places %s at (%.3f, %.3f), try %d"), *BallInHand->GetBallId(), At.X, At.Y, Attempt + 1);
	BallInHand->Confirm();
}

void UPtGameFlowSubsystem::AutoplayCallShot()
{
	UPtCallShotSubsystem* CallShot = Sub<UPtCallShotSubsystem>();
	const UPtTableSubsystem* Tables = Sub<UPtTableSubsystem>();
	if (CallShot == nullptr || !CallShot->IsActive() || Tables == nullptr || !Tables->GetGeometry().IsSet() ||
		CallShot->GetStage() == EPtCallShotStage::Waiting)
	{
		return;
	}
	const TArray<FString> Candidates = CallShot->GetCandidateBalls();
	if (Candidates.Num() == 0)
	{
		FinishAutoplay(TEXT("no ball to call"));
		return;
	}
	// The candidate nearest the cue ball: the ball AutoplayShoot will aim at.
	FString BallId = Candidates[0];
	FVector CueLocation;
	double CueRadiusCm = 0.0;
	if (GetCueBallPose(CueLocation, CueRadiusCm))
	{
		double Nearest = TNumericLimits<double>::Max();
		for (const FString& Candidate : Candidates)
		{
			if (const APtBallActor* Actor = Tables->FindBall(Candidate))
			{
				const double Distance = FVector::DistSquaredXY(Actor->GetActorLocation(), CueLocation);
				if (Distance < Nearest)
				{
					Nearest = Distance;
					BallId = Candidate;
				}
			}
		}
	}
	const APtBallActor* Ball = Tables->FindBall(BallId);
	const FPtBall* StateBall = State.IsSet() ? PtAutoplayDetail::FindStateBall(*State, BallId) : nullptr;
	const FVector BallAt = Ball != nullptr ? FVector(Ball->GetActorLocation().X, Ball->GetActorLocation().Y, 0.0)
		: (StateBall != nullptr ? PtUnits::ToUnrealLocation(FPtVec2{StateBall->Pos.X, StateBall->Pos.Y}, 0.0) : FVector::ZeroVector);
	// The pocket nearest the ball.
	const FPtPocket* Pocket = nullptr;
	double Best = TNumericLimits<double>::Max();
	for (const FPtPocket& Candidate : Tables->GetGeometry()->Pockets)
	{
		const FVector At = PtUnits::ToUnrealLocation(FPtVec2{Candidate.Center.X, Candidate.Center.Y}, 0.0);
		const double Distance = FVector::DistSquaredXY(At, BallAt);
		if (Distance < Best)
		{
			Best = Distance;
			Pocket = &Candidate;
		}
	}
	if (Pocket == nullptr)
	{
		FinishAutoplay(TEXT("a call without pockets"));
		return;
	}
	if (CallShot->GetStage() == EPtCallShotStage::Ball)
	{
		CallShot->HoverAt(BallAt);
		CallShot->Confirm();
	}
	if (CallShot->GetStage() == EPtCallShotStage::Pocket)
	{
		CallShot->HoverAt(PtUnits::ToUnrealLocation(FPtVec2{Pocket->Center.X, Pocket->Center.Y}, 0.0));
		CallShot->Confirm();
		++AutoplayCalls;
		UE_LOG(LogPoolTool, Log, TEXT("[Game] autoplay calls %s in %s"), *CallShot->GetSelectedBall(), *Pocket->Id);
	}
}

void UPtGameFlowSubsystem::AutoplayPickBall()
{
	UPtCallShotSubsystem* CallShot = Sub<UPtCallShotSubsystem>();
	const UPtTableSubsystem* Tables = Sub<UPtTableSubsystem>();
	if (CallShot == nullptr || !CallShot->IsActive() || Tables == nullptr)
	{
		return;
	}
	const TArray<FString> Candidates = CallShot->GetCandidateBalls();
	if (Candidates.Num() == 0)
	{
		bPickDone = true; // nothing to choose: strike state.cue_ball
		Refresh();
		return;
	}
	const FString Choice = State.IsSet() && Candidates.Contains(State->CueBall) ? State->CueBall : Candidates[0];
	if (const APtBallActor* Ball = Tables->FindBall(Choice))
	{
		CallShot->HoverAt(FVector(Ball->GetActorLocation().X, Ball->GetActorLocation().Y, 0.0));
		CallShot->Confirm();
		++AutoplayPicks;
		UE_LOG(LogPoolTool, Log, TEXT("[Game] autoplay picks %s"), *Choice);
	}
}

void UPtGameFlowSubsystem::AutoplayShotPlayed(const FPtShotData& Shot)
{
	if (Shot.bReplay)
	{
		return;
	}
	++AutoplayShotsPlayed;
	bAutoplaySnapshotThisShot = false;
	const FPtShotResult Result = Shot.Result.Get(FPtShotResult());
	AutoplayFouls += Result.bLegal ? 0 : 1;
	AutoplayPotted += Result.Potted.Num();
	TArray<FString> Scores;
	for (const TPair<FString, double>& Score : Result.Score)
	{
		Scores.Add(FString::Printf(TEXT("%s %g"), *Score.Key, Score.Value));
	}
	UE_LOG(LogPoolTool, Log, TEXT("[Game] autoplay shot %d (server index %d): %s, %s%s, potted %s, %d events, %.2f s; score %s"),
		AutoplayShotsPlayed, Shot.Header.Index, *Result.Player, Result.bLegal ? TEXT("legal") : TEXT("foul"),
		Result.Reason.IsEmpty() ? TEXT("") : *FString::Printf(TEXT(" (%s)"), *Result.Reason), *PtAutoplayDetail::Joined(Result.Potted),
		Shot.Header.Events.Num(), Shot.Header.Duration, *PtAutoplayDetail::Joined(Scores));
}

void UPtGameFlowSubsystem::FinishAutoplay(const FString& Why)
{
	if (!bAutoplay)
	{
		return;
	}
	const FString Game = State.IsSet() ? State->GameType : FString(TEXT("no game"));
	// It played what it was asked to, or the game ended on the table: anything else (no
	// server, stuck in a phase, a ball that could not be placed) is a failure (E3.2).
	const bool bOk = AutoplayShotsPlayed >= AutoplayShots || (State.IsSet() && State->bGameOver && AutoplayShotsPlayed > 0);
	// Snapshots: one per shot played, one before the first and one now; pad to that count so
	// that screenshot.ps1 -EachLog -Count <shots + 2> always ends, even after an early game over.
	const int32 Expected = AutoplayShots + 2;
	for (int32 Index = AutoplaySnapshots; Index < Expected; ++Index)
	{
		UE_LOG(LogPoolTool, Log, TEXT("[Game] autoplay snapshot: end"));
	}
	UE_LOG(LogPoolTool, Log,
		TEXT("[Game] autoplay done: %s, %d shot(s) played, %d foul(s), %d ball in hand placement(s), %d call(s), %d pick(s), %d ball(s) potted, %.0f s; %s"),
		*Game, AutoplayShotsPlayed, AutoplayFouls, AutoplayPlacements, AutoplayCalls, AutoplayPicks, AutoplayPotted, AutoplayStartSeconds, *Why);
	if (!bOk)
	{
		// screenshot.ps1 and autoplay_check.py fail on this line; with -PtAutoplayQuit the exit code is 1.
		UE_LOG(LogPoolTool, Error, TEXT("[Game] autoplay failed: %s after %d of %d shot(s)"), *Why, AutoplayShotsPlayed, AutoplayShots);
	}
	AutoplayResult.bFinished = true;
	AutoplayResult.bOk = bOk;
	AutoplayResult.ShotsPlayed = AutoplayShotsPlayed;
	AutoplayResult.Fouls = AutoplayFouls;
	AutoplayResult.Placements = AutoplayPlacements;
	AutoplayResult.Calls = AutoplayCalls;
	AutoplayResult.Picks = AutoplayPicks;
	AutoplayResult.Why = Why;
	const bool bQuit = bAutoplayQuit;
	StopAutoplay();
	if (bQuit && !GIsAutomationTesting)
	{
		FPlatformMisc::RequestExitWithStatus(false, bOk ? 0 : 1, TEXT("PtAutoplay"));
	}
}
