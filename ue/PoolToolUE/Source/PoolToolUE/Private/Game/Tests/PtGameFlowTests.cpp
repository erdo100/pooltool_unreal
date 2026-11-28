// Owner: C9 (game flow). Tests of the game flow with FPtMockLink (through FPtFlowTestLink,
// which adds fouls, game over and lost shots to the mock), in FPtTestWorld with the other
// packages' subsystems as they are in this tree (stubs until their packages land). The
// tests play the parts of C7 (menu events), C8 (input events), C11 and C12 (their link
// requests and result events) by firing those packages' frozen delegates.

#include "Core/Tests/PtTestUtils.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "BallInHand/PtBallInHandSubsystem.h"
#include "CallShot/PtCallShotSubsystem.h"
#include "Camera/PtCameraSubsystem.h"
#include "Core/PtUnits.h"
#include "Cue/PtCueActor.h"
#include "Cue/PtCueSubsystem.h"
#include "Engine/World.h"
#include "Game/PtGameFlowSubsystem.h"
#include "Game/PtGameMode.h"
#include "Game/Tests/PtFlowTestLink.h"
#include "HUD/PtHudSubsystem.h"
#include "Input/PtInputSubsystem.h"
#include "Input/PtPlayerController.h"
#include "Menu/PtMenuSubsystem.h"
#include "Mock/PtMockLink.h"
#include "Playback/PtPlaybackSubsystem.h"
#include "Table/PtBallActor.h"
#include "Table/PtTableSubsystem.h"

namespace PtFlowTest
{
	const TCHAR* const GameTypes[] = {TEXT("EIGHTBALL"), TEXT("NINEBALL"), TEXT("THREECUSHION"), TEXT("SNOOKER"), TEXT("SUMTOTHREE")};

	FString Name(EPtGamePhase Phase)
	{
		return UPtGameFlowSubsystem::PhaseName(Phase);
	}

	FString Name(EPtInputMode Mode)
	{
		return StaticEnum<EPtInputMode>()->GetNameStringByValue(static_cast<int64>(Mode));
	}

	FString Name(EPtCameraMode Mode)
	{
		return StaticEnum<EPtCameraMode>()->GetNameStringByValue(static_cast<int64>(Mode));
	}

	/** A test world, the mock behind FPtFlowTestLink, every subsystem, and what the flow reported. */
	struct FHarness
	{
		FPtTestWorld TestWorld;
		TSharedRef<FPtMockLink> MockLink;
		TSharedRef<FPtFlowTestLink> Link;
		UWorld* World = nullptr;
		UPtGameFlowSubsystem* Flow = nullptr;
		UPtMenuSubsystem* Menu = nullptr;
		UPtInputSubsystem* Input = nullptr;
		UPtHudSubsystem* Hud = nullptr;
		UPtTableSubsystem* Tables = nullptr;
		UPtPlaybackSubsystem* Playback = nullptr;
		UPtBallInHandSubsystem* BallInHand = nullptr;
		UPtCallShotSubsystem* CallShot = nullptr;
		UPtCameraSubsystem* Camera = nullptr;
		UPtCueSubsystem* Cue = nullptr;
		TArray<EPtGamePhase> Phases;
		int32 StatesChanged = 0;
		int32 ShotsPlayed = 0;

		explicit FHarness(EPtMode Mode = EPtMode::Game)
			: MockLink(MakeShared<FPtMockLink>())
			, Link(MakeShared<FPtFlowTestLink>(MockLink))
		{
			MockLink->SetAutoFlush(false);
			World = TestWorld.Get();
			Flow = World->GetSubsystem<UPtGameFlowSubsystem>();
			Menu = World->GetSubsystem<UPtMenuSubsystem>();
			Input = World->GetSubsystem<UPtInputSubsystem>();
			Hud = World->GetSubsystem<UPtHudSubsystem>();
			Tables = World->GetSubsystem<UPtTableSubsystem>();
			Playback = World->GetSubsystem<UPtPlaybackSubsystem>();
			BallInHand = World->GetSubsystem<UPtBallInHandSubsystem>();
			CallShot = World->GetSubsystem<UPtCallShotSubsystem>();
			Camera = World->GetSubsystem<UPtCameraSubsystem>();
			Cue = World->GetSubsystem<UPtCueSubsystem>();

			FPtLinkOptions Options;
			Options.Mode = Mode;
			Link->Connect(Options);
			MockLink->Flush();

			Flow->OnPhaseChanged.AddLambda([this](EPtGamePhase, EPtGamePhase New) { Phases.Add(New); });
			Flow->OnStateChanged.AddLambda([this](const FPtState&) { ++StatesChanged; });
			Flow->OnShotPlayed.AddLambda([this](const FPtShotData&) { ++ShotsPlayed; });
			Flow->BeginFlow(Link, Mode);
		}

		~FHarness()
		{
			Flow->OnPhaseChanged.Clear();
			Flow->OnStateChanged.Clear();
			Flow->OnShotPlayed.Clear();
			Flow->EndFlow();
			Link->Disconnect();
			MockLink->Flush();
		}

		FHarness(const FHarness&) = delete;
		FHarness& operator=(const FHarness&) = delete;

		FPtMockLink& Mock() const { return *MockLink; }
		int32 Flush() const { return MockLink->Flush(); }
		EPtGamePhase Phase() const { return Flow->GetPhase(); }
		int32 NumShootRequests() const { return MockLink->GetShootRequests().Num(); }
		const FPtState& State() const { return Flow->GetState().GetValue(); }

		FPtStroke Stroke(double V0, double Phi) const
		{
			FPtStroke Stroke = Input->GetStroke();
			Stroke.V0 = V0;
			Stroke.PhiDegrees = Phi;
			return Stroke;
		}

		/**
		 * Deliver the shot's answer, then tick until it plays: C4 reports the cue's contact from
		 * its tick (the stub at once), and the flow waits for both.
		 */
		int32 FlushShot()
		{
			const int32 Delivered = MockLink->Flush();
			for (int32 Tick = 0; Tick < 300 && Phase() == EPtGamePhase::Shooting; ++Tick)
			{
				TestWorld.Tick(1.0f / 30.0f);
			}
			return Delivered;
		}

		/** Tick the world (and C2's clock) until the phase is no longer Watching. */
		bool TickUntilWatched(float DeltaSeconds = 0.25f, int32 MaxTicks = 200)
		{
			for (int32 Tick = 0; Tick < MaxTicks && Phase() == EPtGamePhase::Watching; ++Tick)
			{
				TestWorld.Tick(DeltaSeconds);
			}
			return Phase() != EPtGamePhase::Watching;
		}

		bool IsCueHidden() const
		{
			const APtCueActor* Actor = Cue->GetCue();
			return Actor == nullptr || Actor->IsHidden();
		}
	};

	/** A spot for the cue ball that touches no other ball, inside the cushions (bFromFar: searched from the far end). */
	FPtVec2 FreeSpot(const FPtState& State, bool bFromFar = false)
	{
		const double W = State.Table.IsSet() ? State.Table->W : 1.0;
		const double L = State.Table.IsSet() ? State.Table->L : 2.0;
		const FPtBall* CueBall = State.Balls.FindByPredicate([&State](const FPtBall& Ball) { return Ball.Id == State.CueBall; });
		const double R = CueBall != nullptr ? CueBall->Radius : State.BallRadius;
		for (int32 Row = 1; Row < 20; ++Row)
		{
			const int32 IY = bFromFar ? 20 - Row : Row;
			for (int32 IX = 1; IX < 10; ++IX)
			{
				const double X = W * IX / 10.0;
				const double Y = L * IY / 20.0;
				bool bFree = X > R && X < W - R && Y > R && Y < L - R;
				for (const FPtBall& Ball : State.Balls)
				{
					if (Ball.Id != State.CueBall && Ball.bOnTable &&
						FMath::Square(Ball.Pos.X - X) + FMath::Square(Ball.Pos.Y - Y) <= 2.0 * FMath::Square(R + Ball.Radius))
					{
						bFree = false;
					}
				}
				if (bFree)
				{
					return FPtVec2{X, Y};
				}
			}
		}
		return FPtVec2{W / 2.0, L / 2.0};
	}

	/** The flow logs these as warnings on purpose; a test declares how often it provokes them. */
	void ExpectWarning(FAutomationTestBase& Test, const TCHAR* Text, int32 Occurrences)
	{
		Test.AddExpectedMessagePlain(Text, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, Occurrences);
	}

	bool IsPocketGame(const FString& GameType)
	{
		return GameType == TEXT("EIGHTBALL") || GameType == TEXT("NINEBALL") || GameType == TEXT("SNOOKER");
	}

	FPtNewGame MakeRequest(const FString& GameType)
	{
		FPtNewGame Request;
		Request.GameType = GameType;
		FPtPlayer Ann;
		Ann.Name = TEXT("Ann");
		FPtPlayer Ben;
		Ben.Name = TEXT("Ben");
		Request.Players = TArray<FPtPlayer>{Ann, Ben};
		Request.bEnforceRules = true;
		return Request;
	}

	/** Where a ball's actor is, in pooltool metres on the table (zero if there is none). */
	FPtVec2 ActorSpot(const FHarness& H, const FString& Id)
	{
		const APtBallActor* Ball = H.Tables->FindBall(Id);
		if (Ball == nullptr)
		{
			return FPtVec2{0.0, 0.0};
		}
		return PtUnits::ToPooltoolTablePoint(Ball->GetActorLocation());
	}

	/** The spot of a ball in the flow's state (zero if there is none). */
	FPtVec2 StateSpot(const FPtState& State, const FString& Id)
	{
		const FPtBall* Ball = State.Balls.FindByPredicate([&Id](const FPtBall& Entry) { return Entry.Id == Id; });
		return Ball != nullptr ? FPtVec2{Ball->Pos.X, Ball->Pos.Y} : FPtVec2{0.0, 0.0};
	}

	bool SameSpot(const FPtVec2& A, const FPtVec2& B)
	{
		return FMath::Abs(A.X - B.X) < 1e-6 && FMath::Abs(A.Y - B.Y) < 1e-6; // 1e-6 m = 1e-4 cm
	}

	FString SpotText(const FPtVec2& P)
	{
		return FString::Printf(TEXT("(%.5f, %.5f)"), P.X, P.Y);
	}

	/** Start a game, foul with the first shot (ball in hand anywhere), and stop in BallInHand with C11 active. */
	bool ReachBallInHand(FAutomationTestBase& Test, FHarness& H, const FString& GameType)
	{
		H.BallInHand->SetLink(H.Link);
		H.CallShot->SetLinkForTests(H.Link);
		H.Flow->StartGame(MakeRequest(GameType));
		H.Flush();
		if (!Test.TestEqual(TEXT("started"), Name(H.Phase()), Name(EPtGamePhase::Aiming)))
		{
			return false;
		}
		H.Link->ScriptNextShot(false, TEXT("the cue ball was pocketed"));
		H.Input->OnShootRequested.Broadcast(H.Stroke(4.0, 200.0));
		H.Mock().SetBallInHand(PtProtocol::BallInHand::Anywhere);
		H.FlushShot();
		H.Input->OnNextShot.Broadcast();
		return Test.TestEqual(TEXT("ball in hand after the foul"), Name(H.Phase()), Name(EPtGamePhase::BallInHand)) &&
			Test.TestTrue(TEXT("C11 active"), H.BallInHand->IsActive());
	}

	/** Place the ball in hand through C11 near Wanted; returns where C11 sent it. Leaves the answer queued unless bFlush. */
	FPtVec2 PlaceThroughC11(FHarness& H, const FPtVec2& Wanted, bool bFlush = true)
	{
		H.BallInHand->MoveTo(PtUnits::ToUnrealLocation(Wanted, 0.0));
		const FPtVec2 Spot = H.BallInHand->GetPosition();
		H.BallInHand->Confirm();
		if (bFlush)
		{
			H.Flush();
		}
		return Spot;
	}
}

#define PT_EXPECT_PHASE(Harness, Expected, Step) \
	TestEqual(FString::Printf(TEXT("%s: phase"), Step), PtFlowTest::Name((Harness).Phase()), PtFlowTest::Name(Expected))

#define PT_REQUIRE_PHASE(Harness, Expected, Step) \
	if (!PT_EXPECT_PHASE(Harness, Expected, Step)) \
	{ \
		return false; \
	}

// -------------------------------------------------------------------------------------------
// A whole game per game type: menu, new game, a shot watched to the end, pause and resume
// (focus, Esc, during playback), a foul with ball in hand, call shot (pocket games) or pick
// ball (carom games), a lost link resumed by C1, game over with a replay, back to the menu.

IMPLEMENT_COMPLEX_AUTOMATION_TEST(FPtGameFlowWholeGameTest, "PoolToolUE.Game.Flow", PtTestFlags)

void FPtGameFlowWholeGameTest::GetTests(TArray<FString>& OutBeautifiedNames, TArray<FString>& OutTestCommands) const
{
	for (const TCHAR* GameType : PtFlowTest::GameTypes)
	{
		OutBeautifiedNames.Add(GameType);
		OutTestCommands.Add(GameType);
	}
}

bool FPtGameFlowWholeGameTest::RunTest(const FString& GameType)
{
	using namespace PtFlowTest;
	ExpectWarning(*this, TEXT("[Game] Shoot in phase"), IsPocketGame(GameType) ? 5 : 4);
	ExpectWarning(*this, TEXT("[Game] Server: mock: connection lost"), 1);
	FHarness H;

	// -- Menu ---------------------------------------------------------------------------
	PT_REQUIRE_PHASE(H, EPtGamePhase::Menu, TEXT("after BeginFlow"));
	TestTrue(TEXT("main menu open"), H.Menu->IsMenuOpen());
	TestEqual(TEXT("menu: input mode"), Name(H.Input->GetInputMode()), Name(EPtInputMode::Menu));
	TestFalse(TEXT("menu: HUD hidden"), H.Hud->IsHudVisible());
	H.Flow->NotifyWindowFocus(false);
	TestFalse(TEXT("no pause in the menu"), H.Flow->IsPaused());

	// -- New game, from C7's setup menu ----------------------------------------------------
	H.Menu->OnStartGame.Broadcast(MakeRequest(GameType));
	PT_REQUIRE_PHASE(H, EPtGamePhase::Connecting, TEXT("new_game sent"));
	TestFalse(TEXT("menu closed"), H.Menu->IsMenuOpen());
	H.Flush();
	PT_REQUIRE_PHASE(H, EPtGamePhase::Aiming, TEXT("new_game answered"));
	{
		const FPtState& State = H.State();
		TestEqual(TEXT("game type"), State.GameType, GameType);
		TestEqual(TEXT("two players"), State.Players.Num(), 2);
		TestEqual(TEXT("first player"), State.Players.Num() > 0 ? State.Players[0].Name : FString(), FString(TEXT("Ann")));
		TestEqual(TEXT("no shot yet"), State.ShotNumber, 0);
		TestTrue(TEXT("state keeps the table"), State.Table.IsSet());
		TestNotNull(TEXT("C3: table spawned"), H.Tables->GetTable());
		TestTrue(TEXT("C3: geometry"), H.Tables->GetGeometry().IsSet());
		TestEqual(TEXT("C3: every ball synced"), H.Tables->GetBalls().Num(), State.Balls.Num());
		TestEqual(TEXT("answer and its OnState copy count once"), H.StatesChanged, 1);
		TestEqual(TEXT("aim: input mode"), Name(H.Input->GetInputMode()), Name(EPtInputMode::Aim));
		TestEqual(TEXT("aim: camera mode"), Name(H.Camera->GetMode()), Name(EPtCameraMode::Aim));
		TestTrue(TEXT("aim: HUD visible"), H.Hud->IsHudVisible());
		TestFalse(TEXT("aim: cue shown"), H.IsCueHidden());
		TestEqual(TEXT("aim: stroke strikes the cue ball"), H.Input->GetStroke().CueBall, State.CueBall);
	}

	// -- Shot 1, watched to its end ----------------------------------------------------------
	H.Input->OnShootRequested.Broadcast(H.Stroke(3.5, 47.0));
	PT_REQUIRE_PHASE(H, EPtGamePhase::Shooting, TEXT("shoot sent"));
	H.FlushShot();
	PT_REQUIRE_PHASE(H, EPtGamePhase::Watching, TEXT("shot 1 came back"));
	TestEqual(TEXT("OnShotPlayed once"), H.ShotsPlayed, 1);
	TestTrue(TEXT("C2 plays it"), H.Playback->HasShot());
	TestTrue(TEXT("cue hidden while watching"), H.IsCueHidden());
	TestEqual(TEXT("watching: input mode"), Name(H.Input->GetInputMode()), Name(EPtInputMode::Watch));
	if (TestEqual(TEXT("one shoot request"), H.NumShootRequests(), 1))
	{
		const FPtShoot& Sent = H.Mock().GetShootRequests()[0];
		TestEqual(TEXT("V0 sent"), Sent.V0, 3.5);
		TestEqual(TEXT("phi sent"), Sent.Phi, 47.0);
		TestEqual(TEXT("cue ball sent"), Sent.CueBall.Get(FString()), H.State().CueBall);
	}
	TestEqual(TEXT("the next state waits for the end of the shot"), H.StatesChanged, 1);
	TestTrue(TEXT("shot 1 plays to its end"), H.TickUntilWatched());
	PT_REQUIRE_PHASE(H, EPtGamePhase::Aiming, TEXT("shot 1 watched"));
	TestEqual(TEXT("one shot played"), H.State().ShotNumber, 1);
	TestEqual(TEXT("state after shot 1"), H.StatesChanged, 2);

	// -- Pause while aiming: focus lost, Esc; resume from the pause menu -----------------------
	H.Flow->NotifyWindowFocus(false);
	PT_REQUIRE_PHASE(H, EPtGamePhase::Paused, TEXT("focus lost"));
	TestTrue(TEXT("pause menu open"), H.Menu->IsMenuOpen());
	TestEqual(TEXT("paused: input mode"), Name(H.Input->GetInputMode()), Name(EPtInputMode::Menu));
	TestFalse(TEXT("paused: HUD hidden"), H.Hud->IsHudVisible());
	H.Flow->Shoot(H.Stroke(2.0, 10.0));
	TestEqual(TEXT("no shot while paused"), H.NumShootRequests(), 1);
	H.Menu->OnResume.Broadcast();
	PT_REQUIRE_PHASE(H, EPtGamePhase::Aiming, TEXT("resumed"));
	TestFalse(TEXT("pause menu closed"), H.Menu->IsMenuOpen());
	TestEqual(TEXT("resumed: input mode"), Name(H.Input->GetInputMode()), Name(EPtInputMode::Aim));
	TestTrue(TEXT("resumed: HUD visible"), H.Hud->IsHudVisible());
	H.Input->OnCancel.Broadcast();
	PT_EXPECT_PHASE(H, EPtGamePhase::Paused, TEXT("Esc while aiming"));
	H.Flow->SetPaused(false);
	PT_REQUIRE_PHASE(H, EPtGamePhase::Aiming, TEXT("SetPaused(false)"));

	// -- Shot 2: paused while it plays, then skipped -------------------------------------------
	H.Input->OnShootRequested.Broadcast(H.Stroke(2.5, 120.0));
	H.FlushShot();
	PT_REQUIRE_PHASE(H, EPtGamePhase::Watching, TEXT("shot 2 came back"));
	H.TestWorld.Tick(0.25f);
	const double PlayedBeforePause = H.Playback->GetTime();
	TestTrue(TEXT("shot 2 runs"), PlayedBeforePause > 0.0);
	H.Flow->NotifyWindowFocus(false);
	PT_REQUIRE_PHASE(H, EPtGamePhase::Paused, TEXT("focus lost while watching"));
	TestTrue(TEXT("C2 paused"), H.Playback->IsPaused());
	H.TestWorld.Tick(1.0f);
	TestEqual(TEXT("no playback under the pause menu"), H.Playback->GetTime(), PlayedBeforePause);
	H.Menu->OnResume.Broadcast();
	PT_REQUIRE_PHASE(H, EPtGamePhase::Watching, TEXT("resumed while watching"));
	TestFalse(TEXT("C2 runs again"), H.Playback->IsPaused());
	H.Input->OnNextShot.Broadcast();
	PT_REQUIRE_PHASE(H, EPtGamePhase::Aiming, TEXT("shot 2 skipped"));
	TestEqual(TEXT("two shots played"), H.State().ShotNumber, 2);

	// -- Shot 3, a foul: ball in hand ----------------------------------------------------------
	H.Link->ScriptNextShot(false, TEXT("the cue ball was pocketed"));
	H.Input->OnShootRequested.Broadcast(H.Stroke(4.0, 200.0));
	H.Mock().SetBallInHand(PtProtocol::BallInHand::Anywhere); // the server's state after the foul
	H.FlushShot();
	PT_REQUIRE_PHASE(H, EPtGamePhase::Watching, TEXT("foul shot came back"));
	TestTrue(TEXT("result: a foul"), H.Flow->GetLastResult().IsSet() && !H.Flow->GetLastResult()->bLegal);
	TestTrue(TEXT("no foul message before the shot is seen"), !H.Flow->GetMessage().Contains(TEXT("Foul")));
	H.Input->OnNextShot.Broadcast();
	PT_REQUIRE_PHASE(H, EPtGamePhase::BallInHand, TEXT("after the foul"));
	TestTrue(TEXT("foul message"), H.Flow->GetMessage().Contains(TEXT("Foul: the cue ball was pocketed")));
	TestTrue(TEXT("C11 active"), H.BallInHand->IsActive());
	TestEqual(TEXT("ball in hand: input mode"), Name(H.Input->GetInputMode()), Name(EPtInputMode::BallInHand));
	TestEqual(TEXT("ball in hand: camera from the top"), Name(H.Camera->GetMode()), Name(EPtCameraMode::Top));
	TestTrue(TEXT("cue hidden while placing"), H.IsCueHidden());
	H.Flow->Shoot(H.Stroke(2.0, 10.0));
	TestEqual(TEXT("no shot during ball in hand"), H.NumShootRequests(), 3);
	H.Flow->NotifyWindowFocus(false);
	PT_EXPECT_PHASE(H, EPtGamePhase::Paused, TEXT("focus lost during ball in hand"));
	TestTrue(TEXT("C11 stays active under the pause menu"), H.BallInHand->IsActive());
	H.Menu->OnResume.Broadcast();
	PT_REQUIRE_PHASE(H, EPtGamePhase::BallInHand, TEXT("resumed during ball in hand"));
	TestEqual(TEXT("ball in hand again: input mode"), Name(H.Input->GetInputMode()), Name(EPtInputMode::BallInHand));
	{
		// What C11 does: place_cue_ball through the link, then OnFinished once it is placed.
		FPtPlaceCueBall Place;
		Place.Pos = FreeSpot(H.State());
		bool bPlaced = false;
		FString Reason;
		H.Link->PlaceCueBall(Place, [&bPlaced, &Reason](const TPtReply<FPtPlaceCueBallAck>& Reply)
		{
			bPlaced = Reply.IsOk() && Reply.Value->bOk;
			Reason = Reply.IsOk() ? Reply.Value->Reason : Reply.Error.Message;
		});
		H.Flush();
		TestTrue(TEXT("placed: ") + Reason, bPlaced);
		H.BallInHand->OnFinished.Broadcast();
	}
	PT_REQUIRE_PHASE(H, EPtGamePhase::Aiming, TEXT("ball placed"));
	TestFalse(TEXT("C11 ended"), H.BallInHand->IsActive());
	TestEqual(TEXT("aim after placing: camera"), Name(H.Camera->GetMode()), Name(EPtCameraMode::Aim));
	H.Mock().SetBallInHand(PtProtocol::BallInHand::None); // a state in the middle of the turn
	H.Flush();
	PT_REQUIRE_PHASE(H, EPtGamePhase::Aiming, TEXT("state during aiming"));

	if (IsPocketGame(GameType))
	{
		// -- Call shot: required, called through C12, needed again for the next shot -----------
		H.Mock().SetCallShotRequired(true);
		H.Flush();
		PT_REQUIRE_PHASE(H, EPtGamePhase::CallShot, TEXT("call required"));
		TestTrue(TEXT("C12 active"), H.CallShot->IsActive());
		TestEqual(TEXT("call shot: input mode"), Name(H.Input->GetInputMode()), Name(EPtInputMode::CallShot));
		H.Flow->Shoot(H.Stroke(2.0, 10.0));
		TestEqual(TEXT("no shot before the call"), H.NumShootRequests(), 3);
		// Wave D: Esc at C12's ball stage (nothing to step back from) comes back as C12's
		// OnBackOut and opens the pause menu; C12 stays active under it.
		H.Input->OnCancel.Broadcast();
		PT_EXPECT_PHASE(H, EPtGamePhase::Paused, TEXT("Esc at the ball stage pauses"));
		TestTrue(TEXT("C12 active under the pause menu"), H.CallShot->IsActive());
		H.Menu->OnResume.Broadcast();
		PT_REQUIRE_PHASE(H, EPtGamePhase::CallShot, TEXT("resumed into the call"));
		const FPtState& State = H.State();
		const FString Ball = State.LegalTargets.Num() > 0 ? State.LegalTargets[0] : FString();
		const FString Pocket = State.Table.IsSet() && State.Table->Pockets.Num() > 0 ? State.Table->Pockets[0].Id : FString();
		FPtCallShot Call;
		Call.Ball = Ball;
		Call.Pocket = Pocket;
		bool bCalled = false;
		H.Link->CallShot(Call, [&bCalled](const TPtReply<FPtCallShotAck>& Reply) { bCalled = Reply.IsOk() && Reply.Value->bOk; });
		H.Flush();
		TestTrue(FString::Printf(TEXT("call %s in %s accepted"), *Ball, *Pocket), bCalled);
		H.CallShot->OnCalled.Broadcast(Ball, Pocket);
		PT_REQUIRE_PHASE(H, EPtGamePhase::Aiming, TEXT("called"));
		TestFalse(TEXT("C12 ended"), H.CallShot->IsActive());
		TestEqual(TEXT("the call is in the state"), H.State().BallCall.Get(FString()), Ball);
		H.Input->OnShootRequested.Broadcast(H.Stroke(3.0, 80.0));
		H.FlushShot();
		PT_REQUIRE_PHASE(H, EPtGamePhase::Watching, TEXT("called shot came back"));
		H.Input->OnNextShot.Broadcast();
		PT_REQUIRE_PHASE(H, EPtGamePhase::CallShot, TEXT("the next shot needs a call too"));
		H.Mock().SetCallShotRequired(false);
		H.Flush();
		PT_REQUIRE_PHASE(H, EPtGamePhase::Aiming, TEXT("call no longer required"));
		TestFalse(TEXT("C12 ended again"), H.CallShot->IsActive());
	}
	else
	{
		// -- Pick ball: the state offers two balls to strike; C12 picks the second ----------------
		const FPtState& State = H.State();
		TArray<FString> Choice;
		for (const FPtBall& Ball : State.Balls)
		{
			if (Choice.Num() < 2 && Ball.bOnTable)
			{
				Choice.Add(Ball.Id);
			}
		}
		if (!TestEqual(TEXT("two balls to choose from"), Choice.Num(), 2))
		{
			return false;
		}
		H.Link->SetStateFilter([Choice](FPtState& Changed) { Changed.Cueable = Choice; });
		H.Mock().SetCallShotRequired(false); // any state event
		H.Flush();
		PT_REQUIRE_PHASE(H, EPtGamePhase::PickBall, TEXT("two cueable balls"));
		TestTrue(TEXT("C12 active"), H.CallShot->IsActive());
		TestEqual(TEXT("pick ball: input mode"), Name(H.Input->GetInputMode()), Name(EPtInputMode::CallShot));
		H.CallShot->OnPicked.Broadcast(Choice[1]);
		PT_REQUIRE_PHASE(H, EPtGamePhase::Aiming, TEXT("picked"));
		TestFalse(TEXT("C12 ended"), H.CallShot->IsActive());
		TestEqual(TEXT("cue ball picked"), H.Flow->GetCueBallId(), Choice[1]);
		TestEqual(TEXT("stroke strikes the picked ball"), H.Input->GetStroke().CueBall, Choice[1]);
		H.Link->SetStateFilter(nullptr);
		H.Input->OnShootRequested.Broadcast(H.Stroke(3.0, 80.0));
		TestEqual(TEXT("the picked ball is sent"), H.Mock().GetShootRequests().Last().CueBall.Get(FString()), Choice[1]);
		H.FlushShot();
		PT_REQUIRE_PHASE(H, EPtGamePhase::Watching, TEXT("picked shot came back"));
		H.Input->OnNextShot.Broadcast();
		PT_REQUIRE_PHASE(H, EPtGamePhase::Aiming, TEXT("after the picked shot"));
		TestEqual(TEXT("next turn: the state's cue ball"), H.Flow->GetCueBallId(), H.State().CueBall);
	}

	// -- Lost link: wait, then C1's resume brings the game back ---------------------------------
	{
		const FString Session = H.State().Session.Get(FString());
		const int32 ShotNumber = H.State().ShotNumber;
		const int32 StatesBefore = H.StatesChanged;
		H.Mock().SimulateConnectionLoss();
		H.Flush();
		PT_REQUIRE_PHASE(H, EPtGamePhase::Connecting, TEXT("link lost"));
		TestTrue(TEXT("message says so"), H.Flow->GetMessage().Contains(TEXT("Connection lost")));
		const int32 Requests = H.NumShootRequests();
		H.Flow->Shoot(H.Stroke(2.0, 10.0));
		TestEqual(TEXT("no shot without a link"), H.NumShootRequests(), Requests);
		TestTrue(TEXT("the game has a session"), !Session.IsEmpty());
		FPtLinkOptions Options = H.Mock().GetOptions();
		Options.Session = Session;
		H.Link->Connect(Options); // what C1 does after restarting the server
		H.Flush();
		PT_REQUIRE_PHASE(H, EPtGamePhase::Aiming, TEXT("resumed"));
		TestTrue(TEXT("resumed state"), H.State().Resumed.Get(false));
		TestEqual(TEXT("same shot number"), H.State().ShotNumber, ShotNumber);
		TestEqual(TEXT("one state for the resume"), H.StatesChanged, StatesBefore + 1);
		TestNotNull(TEXT("table still there"), H.Tables->GetTable());
		TestTrue(TEXT("message cleared"), H.Flow->GetMessage().IsEmpty());
	}

	// -- Game over, a replay of the last shot, back to the menu ----------------------------------
	H.Link->ScriptNextShot(true, FString(), true, TEXT("Ann"));
	H.Input->OnShootRequested.Broadcast(H.Stroke(5.0, 300.0));
	H.FlushShot();
	PT_REQUIRE_PHASE(H, EPtGamePhase::Watching, TEXT("last shot came back"));
	H.Input->OnNextShot.Broadcast();
	PT_REQUIRE_PHASE(H, EPtGamePhase::GameOver, TEXT("game over"));
	TestTrue(TEXT("state: game over"), H.State().bGameOver);
	TestTrue(TEXT("winner named"), H.Flow->GetMessage().Contains(TEXT("Ann wins")));
	TestEqual(TEXT("game over: input mode"), Name(H.Input->GetInputMode()), Name(EPtInputMode::Watch));
	const int32 RequestsAtEnd = H.NumShootRequests();
	H.Flow->Shoot(H.Stroke(2.0, 10.0));
	TestEqual(TEXT("no shot after game over"), H.NumShootRequests(), RequestsAtEnd);
	H.Input->OnPreviousShot.Broadcast();
	PT_REQUIRE_PHASE(H, EPtGamePhase::Shooting, TEXT("replay requested"));
	H.Flush();
	PT_REQUIRE_PHASE(H, EPtGamePhase::Watching, TEXT("replay came back"));
	TestTrue(TEXT("watching a replay"), H.Flow->GetWatchedShot().IsSet() && H.Flow->GetWatchedShot()->bReplay);
	TestTrue(TEXT("replay plays to its end"), H.TickUntilWatched());
	PT_REQUIRE_PHASE(H, EPtGamePhase::GameOver, TEXT("replay watched"));
	H.Input->OnConfirm.Broadcast();
	PT_REQUIRE_PHASE(H, EPtGamePhase::Menu, TEXT("confirmed game over"));
	TestTrue(TEXT("main menu open again"), H.Menu->IsMenuOpen());
	TestFalse(TEXT("no state in the menu"), H.Flow->GetState().IsSet());
	TestNull(TEXT("table cleared"), H.Tables->GetTable());
	TestFalse(TEXT("HUD hidden again"), H.Hud->IsHudVisible());

	// -- The phases reported, start and end -------------------------------------------------
	const TArray<EPtGamePhase> Start = {EPtGamePhase::Menu, EPtGamePhase::Connecting, EPtGamePhase::Aiming, EPtGamePhase::Shooting,
		EPtGamePhase::Watching, EPtGamePhase::Aiming, EPtGamePhase::Paused, EPtGamePhase::Aiming};
	for (int32 Index = 0; Index < Start.Num(); ++Index)
	{
		TestEqual(FString::Printf(TEXT("phase %d"), Index), H.Phases.IsValidIndex(Index) ? Name(H.Phases[Index]) : FString(), Name(Start[Index]));
	}
	for (int32 Index = 1; Index < H.Phases.Num(); ++Index)
	{
		if (H.Phases[Index] == H.Phases[Index - 1])
		{
			AddError(FString::Printf(TEXT("phase %s reported twice in a row at %d"), *Name(H.Phases[Index]), Index));
			break;
		}
	}
	TestFalse(TEXT("never None while running"), H.Phases.Contains(EPtGamePhase::None));
	return true;
}

// -------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtGameFlowPauseWhileShootingTest, "PoolToolUE.Game.PauseWhileShooting", PtTestFlags)

bool FPtGameFlowPauseWhileShootingTest::RunTest(const FString& Parameters)
{
	using namespace PtFlowTest;
	FHarness H;
	H.Flow->StartGame(MakeRequest(TEXT("THREECUSHION")));
	H.Flush();
	PT_REQUIRE_PHASE(H, EPtGamePhase::Aiming, TEXT("started"));

	// The shot comes back under the pause menu: it waits, paused, and plays on resume.
	H.Input->OnShootRequested.Broadcast(H.Stroke(3.0, 30.0));
	PT_REQUIRE_PHASE(H, EPtGamePhase::Shooting, TEXT("shoot sent"));
	H.Flow->SetPaused(true);
	PT_REQUIRE_PHASE(H, EPtGamePhase::Paused, TEXT("paused while shooting"));
	H.Flush();
	PT_REQUIRE_PHASE(H, EPtGamePhase::Paused, TEXT("shot came back while paused"));
	for (int32 Tick = 0; Tick < 3; ++Tick)
	{
		H.TestWorld.Tick(1.0f); // the cue's strike (C4) ends under the pause menu; playback must not run
	}
	PT_REQUIRE_PHASE(H, EPtGamePhase::Paused, TEXT("still paused"));
	TestTrue(TEXT("C2 has it, paused"), H.Playback->HasShot() && H.Playback->IsPaused());
	TestEqual(TEXT("it does not run"), H.Playback->GetTime(), 0.0);
	H.Flow->SetPaused(false);
	PT_REQUIRE_PHASE(H, EPtGamePhase::Watching, TEXT("resumed"));
	TestFalse(TEXT("C2 runs"), H.Playback->IsPaused());

	// The player's own playback pause (C8 TogglePause in Watch mode) is not the game's pause.
	H.Input->OnTogglePause.Broadcast();
	TestTrue(TEXT("playback paused by the player"), H.Playback->IsPaused());
	PT_EXPECT_PHASE(H, EPtGamePhase::Watching, TEXT("playback paused"));
	H.Flow->NotifyWindowFocus(false);
	H.Flow->SetPaused(false);
	TestTrue(TEXT("still paused by the player after the game's pause"), H.Playback->IsPaused());
	H.Input->OnTogglePause.Broadcast();
	TestFalse(TEXT("playback runs"), H.Playback->IsPaused());
	const double Speed = H.Playback->GetSpeed();
	H.Input->OnFaster.Broadcast();
	TestEqual(TEXT("faster"), H.Playback->GetSpeed(), Speed * 2.0);
	H.Input->OnSlower.Broadcast();
	H.Input->OnSlower.Broadcast();
	TestEqual(TEXT("slower"), H.Playback->GetSpeed(), Speed * 0.5);
	H.TestWorld.Tick(0.5f);
	H.Input->OnRewind.Broadcast();
	TestEqual(TEXT("rewound"), H.Playback->GetTime(), 0.0);
	TestTrue(TEXT("plays to its end"), H.TickUntilWatched(0.5f, 400));
	PT_EXPECT_PHASE(H, EPtGamePhase::Aiming, TEXT("watched"));
	TestEqual(TEXT("shot counted"), H.State().ShotNumber, 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtGameFlowLostShotTest, "PoolToolUE.Game.LostShot", PtTestFlags)

bool FPtGameFlowLostShotTest::RunTest(const FString& Parameters)
{
	using namespace PtFlowTest;
	ExpectWarning(*this, TEXT("[Game] Server: mock: connection lost"), 1);
	FHarness H;
	H.Flow->StartGame(MakeRequest(TEXT("EIGHTBALL")));
	H.Flush();
	PT_REQUIRE_PHASE(H, EPtGamePhase::Aiming, TEXT("started"));
	const FString Session = H.State().Session.Get(FString());

	// The server plays the shot, but the connection breaks before the answer arrives.
	H.Link->ScriptNextShot(false, TEXT("no ball hit"));
	H.Link->LoseNextShot();
	H.Input->OnShootRequested.Broadcast(H.Stroke(3.0, 90.0));
	H.Mock().SimulateConnectionLoss();
	H.Flush();
	PT_REQUIRE_PHASE(H, EPtGamePhase::Connecting, TEXT("shot lost with the link"));
	TestEqual(TEXT("nothing played yet"), H.ShotsPlayed, 0);

	// C1 resumes: the state says the shot was played, so the flow replays it, then goes on.
	FPtLinkOptions Options = H.Mock().GetOptions();
	Options.Session = Session;
	H.Link->Connect(Options);
	H.Flush(); // welcome, resumed state, replay request
	H.Flush(); // the replay
	PT_REQUIRE_PHASE(H, EPtGamePhase::Watching, TEXT("the lost shot is shown"));
	TestTrue(TEXT("as a replay of shot 0"), H.Flow->GetWatchedShot().IsSet() && H.Flow->GetWatchedShot()->Header.Index == 0);
	H.Input->OnNextShot.Broadcast();
	PT_REQUIRE_PHASE(H, EPtGamePhase::Aiming, TEXT("after the lost shot"));
	TestEqual(TEXT("the resumed state counts the shot"), H.State().ShotNumber, 1);
	TestTrue(TEXT("its result is known"), H.Flow->GetLastResult().IsSet());
	TestTrue(TEXT("its foul is shown"), H.Flow->GetMessage().StartsWith(TEXT("Foul")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtGameFlowErrorsTest, "PoolToolUE.Game.Errors", PtTestFlags)

bool FPtGameFlowErrorsTest::RunTest(const FString& Parameters)
{
	using namespace PtFlowTest;
	ExpectWarning(*this, TEXT("[Game] The game could not start: test: no game"), 1);
	ExpectWarning(*this, TEXT("[Game] Server: mock: connection lost"), 1);
	ExpectWarning(*this, TEXT("[Game] Server: no session no-such-session"), 1);
	ExpectWarning(*this, TEXT("[Game] The game could not be resumed"), 1);
	ExpectWarning(*this, TEXT("[Game] The link to the server was closed"), 1);
	{
		// new_game refused: back to the menu, with the reason for C7.
		FHarness H;
		H.Mock().FailNextRequest(PtProtocol::ErrorCode::Internal, TEXT("test: no game"));
		H.Flow->StartGame(MakeRequest(TEXT("SNOOKER")));
		H.Flush();
		PT_EXPECT_PHASE(H, EPtGamePhase::Menu, TEXT("new_game failed"));
		TestTrue(TEXT("main menu open"), H.Menu->IsMenuOpen());
		TestTrue(TEXT("reason kept"), H.Flow->GetMessage().Contains(TEXT("could not start")));
		TestTrue(TEXT("the main menu shows why"), H.Menu->GetNotice().Contains(TEXT("could not start")));

		// A shot the server cannot simulate: back to aiming, same position, a message.
		H.Flow->StartGame(MakeRequest(TEXT("SNOOKER")));
		H.Flush();
		PT_REQUIRE_PHASE(H, EPtGamePhase::Aiming, TEXT("second start"));
		H.Mock().FailNextRequest(PtProtocol::ErrorCode::Internal, TEXT("test: simulate failed"));
		H.Input->OnShootRequested.Broadcast(H.Stroke(3.0, 90.0));
		H.Flush();
		PT_EXPECT_PHASE(H, EPtGamePhase::Aiming, TEXT("shot failed"));
		TestTrue(TEXT("message"), H.Flow->GetMessage().Contains(TEXT("The shot failed")));
		TestEqual(TEXT("no shot played"), H.State().ShotNumber, 0);
		H.Input->OnShootRequested.Broadcast(H.Stroke(3.0, 90.0));
		H.FlushShot();
		PT_EXPECT_PHASE(H, EPtGamePhase::Watching, TEXT("the same shot again"));

		// A new game from the pause menu while a shot plays: the old one is forgotten.
		H.Flow->SetPaused(true);
		H.Menu->OnStartGame.Broadcast(MakeRequest(TEXT("NINEBALL")));
		H.Flush();
		PT_EXPECT_PHASE(H, EPtGamePhase::Aiming, TEXT("new game over a running one"));
		TestEqual(TEXT("the new game"), H.State().GameType, FString(TEXT("NINEBALL")));
		TestFalse(TEXT("not paused"), H.Flow->IsPaused());
		TestFalse(TEXT("pause menu closed"), H.Menu->IsMenuOpen());
	}
	{
		// A resume the server cannot do (unknown session): back to the menu.
		FHarness H;
		H.Flow->StartGame(MakeRequest(TEXT("SUMTOTHREE")));
		H.Flush();
		PT_REQUIRE_PHASE(H, EPtGamePhase::Aiming, TEXT("started"));
		H.Mock().SimulateConnectionLoss();
		H.Flush();
		PT_REQUIRE_PHASE(H, EPtGamePhase::Connecting, TEXT("lost"));
		FPtLinkOptions Options = H.Mock().GetOptions();
		Options.Session = TEXT("no-such-session");
		H.Link->Connect(Options);
		H.Flush();
		PT_EXPECT_PHASE(H, EPtGamePhase::Menu, TEXT("resume failed"));
		TestTrue(TEXT("reason kept"), H.Flow->GetMessage().Contains(TEXT("could not be resumed")));
		TestTrue(TEXT("the main menu shows why"), H.Menu->GetNotice().Contains(TEXT("could not be resumed")));
		TestNull(TEXT("table cleared"), H.Tables->GetTable());

		// A game started on a closed link connects it first.
		H.Link->Disconnect();
		H.Flush();
		H.Flow->StartGame(MakeRequest(TEXT("THREECUSHION")));
		PT_EXPECT_PHASE(H, EPtGamePhase::Connecting, TEXT("start on a closed link"));
		H.Flush();
		PT_EXPECT_PHASE(H, EPtGamePhase::Aiming, TEXT("connected and started"));
		TestEqual(TEXT("connected"), static_cast<int32>(H.Link->GetStatus()), static_cast<int32>(EPtLinkStatus::Connected));
	}
	{
		// The server is gone for good: the game ends.
		FHarness H;
		H.Flow->StartGame(MakeRequest(TEXT("EIGHTBALL")));
		H.Flush();
		PT_REQUIRE_PHASE(H, EPtGamePhase::Aiming, TEXT("started"));
		H.Link->Disconnect();
		H.Flush();
		PT_EXPECT_PHASE(H, EPtGamePhase::Menu, TEXT("link closed"));
		TestTrue(TEXT("the main menu shows why"), H.Menu->GetNotice().Contains(TEXT("link to the server was closed")));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtGameFlowModesTest, "PoolToolUE.Game.Modes", PtTestFlags)

bool FPtGameFlowModesTest::RunTest(const FString& Parameters)
{
	using namespace PtFlowTest;
	ExpectWarning(*this, TEXT("[Game] StartGame in viewer mode"), 1);
	ExpectWarning(*this, TEXT("[Game] StartGame before BeginFlow"), 1);
	{
		FHarness H(EPtMode::Viewer);
		PT_EXPECT_PHASE(H, EPtGamePhase::Viewer, TEXT("viewer mode"));
		H.Flow->StartGame(MakeRequest(TEXT("EIGHTBALL")));
		H.Flow->SetPaused(true);
		H.Flush();
		PT_EXPECT_PHASE(H, EPtGamePhase::Viewer, TEXT("no game in viewer mode"));
		TestFalse(TEXT("no pause in viewer mode"), H.Flow->IsPaused());
		TestFalse(TEXT("no menu in viewer mode"), H.Menu->IsMenuOpen());
	}
	{
		FHarness H(EPtMode::Export);
		PT_EXPECT_PHASE(H, EPtGamePhase::Export, TEXT("export mode"));
	}
	{
		// Before BeginFlow and after EndFlow nothing runs.
		FPtTestWorld TestWorld;
		UPtGameFlowSubsystem* Flow = TestWorld.Get()->GetSubsystem<UPtGameFlowSubsystem>();
		TestEqual(TEXT("idle"), Name(Flow->GetPhase()), Name(EPtGamePhase::None));
		Flow->StartGame(MakeRequest(TEXT("EIGHTBALL")));
		Flow->SetPaused(true);
		TestEqual(TEXT("still idle"), Name(Flow->GetPhase()), Name(EPtGamePhase::None));
		TestFalse(TEXT("not paused"), Flow->IsPaused());
	}

	// The game mode: C8's controller, no pawn.
	const APtGameMode* GameMode = GetDefault<APtGameMode>();
	TestTrue(TEXT("player controller"), GameMode->PlayerControllerClass == APtPlayerController::StaticClass());
	TestTrue(TEXT("no pawn"), GameMode->DefaultPawnClass == nullptr);
	return true;
}

// -------------------------------------------------------------------------------------------
// Wave E: a placement through C11 stays where the server has it (E1.1, E3.1).

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtGameFlowPlacementKeptTest, "PoolToolUE.Game.PlacementKept", PtTestFlags)

bool FPtGameFlowPlacementKeptTest::RunTest(const FString& Parameters)
{
	using namespace PtFlowTest;
	FHarness H;
	if (!ReachBallInHand(*this, H, TEXT("NINEBALL")))
	{
		return false;
	}
	const FString CueId = H.State().CueBall;
	const FPtVec2 Before = StateSpot(H.State(), CueId);
	const FPtVec2 Spot = PlaceThroughC11(H, FreeSpot(H.State()));
	PT_REQUIRE_PHASE(H, EPtGamePhase::Aiming, TEXT("placed"));
	TestFalse(TEXT("the spot differs from where the ball was"), SameSpot(Spot, Before));
	TestTrue(TEXT("the flow's state has the placed spot ") + SpotText(StateSpot(H.State(), CueId)), SameSpot(StateSpot(H.State(), CueId), Spot));
	TestTrue(TEXT("the actor is at the placed spot"), SameSpot(ActorSpot(H, CueId), Spot));

	// (a) A replay from aiming, then back to the game's position.
	H.Input->OnPreviousShot.Broadcast();
	PT_REQUIRE_PHASE(H, EPtGamePhase::Shooting, TEXT("replay requested"));
	H.Flush();
	PT_REQUIRE_PHASE(H, EPtGamePhase::Watching, TEXT("replay plays"));
	TestTrue(TEXT("replay ends"), H.TickUntilWatched());
	PT_REQUIRE_PHASE(H, EPtGamePhase::Aiming, TEXT("after the replay"));
	TestTrue(TEXT("after the replay the actor is at the placed spot ") + SpotText(ActorSpot(H, CueId)), SameSpot(ActorSpot(H, CueId), Spot));
	TestTrue(TEXT("after the replay the state is at the placed spot"), SameSpot(StateSpot(H.State(), CueId), Spot));

	// (b) g and its release without a click: the ball stays.
	H.Input->OnRequestBallInHand.Broadcast();
	PT_REQUIRE_PHASE(H, EPtGamePhase::BallInHand, TEXT("g"));
	TestTrue(TEXT("C11 starts from the placed spot"), SameSpot(ActorSpot(H, CueId), Spot));
	H.Input->OnRequestLeave.Broadcast();
	PT_REQUIRE_PHASE(H, EPtGamePhase::Aiming, TEXT("g released"));
	TestTrue(TEXT("after g the actor is at the placed spot ") + SpotText(ActorSpot(H, CueId)), SameSpot(ActorSpot(H, CueId), Spot));

	// The shot leaves from where the server has the ball, and the cue is posed there.
	const TOptional<FPtState>& Server = H.Mock().GetServerState();
	TestTrue(TEXT("the server has the placed spot"), Server.IsSet() && SameSpot(StateSpot(Server.GetValue(), CueId), Spot));
	if (const APtCueActor* Cue = H.Cue->GetCue())
	{
		const APtBallActor* Ball = H.Tables->FindBall(CueId);
		const double Gap = Ball != nullptr ? FVector::Dist(Cue->GetTipLocation(), Ball->GetActorLocation()) : -1.0;
		TestTrue(FString::Printf(TEXT("the cue tip is at the placed ball (%.2f cm from its centre)"), Gap),
			Ball != nullptr && Gap > 0.5 * Ball->GetRadiusCm() && Gap < 2.5 * Ball->GetRadiusCm());
	}
	H.Input->OnShootRequested.Broadcast(H.Stroke(2.0, 90.0));
	TestEqual(TEXT("shot sent"), H.NumShootRequests(), 2);
	return true;
}

// -------------------------------------------------------------------------------------------
// Wave E: C8's wave D events through C9 (E3.5): g, c held and released, Esc, a, scrubbing, the cue.

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtGameFlowHoldKeysTest, "PoolToolUE.Game.HoldKeys", PtTestFlags)

bool FPtGameFlowHoldKeysTest::RunTest(const FString& Parameters)
{
	using namespace PtFlowTest;
	{
		FHarness H;
		if (!ReachBallInHand(*this, H, TEXT("EIGHTBALL")))
		{
			return false;
		}
		const FString CueId = H.State().CueBall;
		const FPtVec2 First = PlaceThroughC11(H, FreeSpot(H.State()));
		PT_REQUIRE_PHASE(H, EPtGamePhase::Aiming, TEXT("placed"));

		// g in Aim again, released: back to aiming.
		H.Input->OnRequestBallInHand.Broadcast();
		PT_REQUIRE_PHASE(H, EPtGamePhase::BallInHand, TEXT("g"));
		H.Input->OnRequestLeave.Broadcast();
		PT_REQUIRE_PHASE(H, EPtGamePhase::Aiming, TEXT("g released"));

		// g released while the placement is in flight: its answer decides.
		H.Input->OnRequestBallInHand.Broadcast();
		PT_REQUIRE_PHASE(H, EPtGamePhase::BallInHand, TEXT("g again"));
		const FPtVec2 Second = PlaceThroughC11(H, FreeSpot(H.State(), true), false);
		TestTrue(TEXT("C11 waits for the answer"), H.BallInHand->GetStage() == EPtBallInHandStage::Waiting);
		H.Input->OnRequestLeave.Broadcast();
		PT_EXPECT_PHASE(H, EPtGamePhase::BallInHand, TEXT("released while placing"));
		H.Flush();
		PT_REQUIRE_PHASE(H, EPtGamePhase::Aiming, TEXT("the answer came"));
		TestFalse(TEXT("a new spot"), SameSpot(First, Second));
		TestTrue(TEXT("the ball at the new spot"), SameSpot(ActorSpot(H, CueId), Second));
		TestTrue(TEXT("the state at the new spot"), SameSpot(StateSpot(H.State(), CueId), Second));

		// Esc in ball in hand with the ball on the table: played where it lies, nothing sent.
		H.Input->OnRequestBallInHand.Broadcast();
		PT_REQUIRE_PHASE(H, EPtGamePhase::BallInHand, TEXT("g for Esc"));
		H.Input->OnCancel.Broadcast();
		PT_REQUIRE_PHASE(H, EPtGamePhase::Aiming, TEXT("Esc in ball in hand"));
		TestEqual(TEXT("Esc sends nothing"), H.Mock().NumPending(), 0);
		TestTrue(TEXT("the ball stays"), SameSpot(ActorSpot(H, CueId), Second));

		// c while a call is in flight (E1.4): the call's answer decides, and the HUD's call is the server's.
		H.Mock().SetCallShotRequired(true);
		H.Flush();
		PT_REQUIRE_PHASE(H, EPtGamePhase::CallShot, TEXT("call required"));
		auto Call = [&H](int32 TargetIndex) -> FString
		{
			const FPtState& State = H.State();
			const FString Ball = State.LegalTargets.IsValidIndex(TargetIndex) ? State.LegalTargets[TargetIndex] : FString();
			const FPtBall* Target = State.Balls.FindByPredicate([&Ball](const FPtBall& Entry) { return Entry.Id == Ball; });
			if (Target == nullptr || !State.Table.IsSet() || State.Table->Pockets.Num() == 0)
			{
				return FString();
			}
			H.CallShot->HoverAt(PtUnits::ToUnrealLocation(FPtVec2{Target->Pos.X, Target->Pos.Y}, 0.0));
			H.CallShot->Confirm();
			const FPtPocket& Pocket = State.Table->Pockets[0];
			H.CallShot->HoverAt(PtUnits::ToUnrealLocation(FPtVec2{Pocket.Center.X, Pocket.Center.Y}, 0.0));
			H.CallShot->Confirm();
			return Ball;
		};
		const FString FirstBall = Call(0);
		TestTrue(TEXT("first call sent"), H.CallShot->GetStage() == EPtCallShotStage::Waiting);
		H.Flush();
		PT_REQUIRE_PHASE(H, EPtGamePhase::Aiming, TEXT("called"));
		TestEqual(TEXT("first call in the state"), H.State().BallCall.Get(FString()), FirstBall);
		H.Input->OnRequestCallShot.Broadcast();
		PT_REQUIRE_PHASE(H, EPtGamePhase::CallShot, TEXT("c"));
		const FString SecondBall = Call(H.State().LegalTargets.Num() > 1 ? 1 : 0);
		TestTrue(TEXT("second call sent"), H.CallShot->GetStage() == EPtCallShotStage::Waiting);
		H.Input->OnRequestLeave.Broadcast();
		PT_EXPECT_PHASE(H, EPtGamePhase::CallShot, TEXT("c released while the call is in flight"));
		H.Flush();
		PT_REQUIRE_PHASE(H, EPtGamePhase::Aiming, TEXT("the second call's answer"));
		TestEqual(TEXT("the second call in the state"), H.State().BallCall.Get(FString()), SecondBall);
		TestEqual(TEXT("the same call as the server's"), H.State().BallCall.Get(FString()),
			H.Mock().GetServerState().IsSet() ? H.Mock().GetServerState()->BallCall.Get(FString()) : FString());

		// The cue: drawn back, hidden and shown as C8 says.
		H.Input->OnStrokeDraw.Broadcast(10.0);
		TestNearlyEqual(TEXT("drawn back 10 cm"), H.Cue->GetCue() != nullptr ? H.Cue->GetCue()->GetStrokeOffset() : -1.0, 0.10, 1e-9);
		H.Input->OnCueVisibilityChanged.Broadcast(false);
		TestTrue(TEXT("cue hidden"), H.IsCueHidden());
		H.Input->OnCueVisibilityChanged.Broadcast(true);
		TestFalse(TEXT("cue shown"), H.IsCueHidden());

		// Watching: scrub, then a ends the playback and the next state applies.
		const int32 ShotNumber = H.State().ShotNumber;
		H.Input->OnShootRequested.Broadcast(H.Stroke(3.0, 80.0));
		H.FlushShot();
		PT_REQUIRE_PHASE(H, EPtGamePhase::Watching, TEXT("watching"));
		const double Start = H.Playback->GetTime();
		H.Input->OnScrub.Broadcast(0.5);
		TestNearlyEqual(TEXT("scrubbed forward"), H.Playback->GetTime(), FMath::Min(Start + 0.5, H.Playback->GetEndTime()), 1e-9);
		H.Input->OnScrub.Broadcast(-100.0);
		TestEqual(TEXT("scrubbed to the start"), H.Playback->GetTime(), 0.0);
		H.Input->OnRequestAim.Broadcast();
		TestTrue(TEXT("a leaves watching"), H.Phase() != EPtGamePhase::Watching);
		TestEqual(TEXT("the next state applied"), H.State().ShotNumber, ShotNumber + 1);
	}
	{
		// The game's cue collision setting reaches C4.
		FHarness H;
		FPtNewGame Request = MakeRequest(TEXT("THREECUSHION"));
		Request.bCueCollision = false;
		H.Flow->StartGame(Request);
		H.Flush();
		PT_REQUIRE_PHASE(H, EPtGamePhase::Aiming, TEXT("started without cue collision"));
		TestFalse(TEXT("C4: cue collision off"), H.Cue->IsCueCollisionEnabled());
	}
	return true;
}

// -------------------------------------------------------------------------------------------
// Wave E: free play (enforce_rules false) through C9 (E3.9).

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtGameFlowFreePlayTest, "PoolToolUE.Game.FreePlay", PtTestFlags)

bool FPtGameFlowFreePlayTest::RunTest(const FString& Parameters)
{
	using namespace PtFlowTest;
	FHarness H;
	H.BallInHand->SetLink(H.Link);
	// Free play's states (test_free_play_moves_and_strikes_any_ball): ball in hand anywhere,
	// every ball movable (null) and every ball cueable (null), at every turn.
	H.Link->SetStateFilter([](FPtState& State)
	{
		State.BallInHand = PtProtocol::BallInHand::Anywhere;
		State.Movable.Reset();
		State.Cueable.Reset();
	});
	FPtNewGame Request = MakeRequest(TEXT("NINEBALL"));
	Request.bEnforceRules = false;
	H.Flow->StartGame(Request);
	H.Mock().SetBallInHand(PtProtocol::BallInHand::Anywhere);
	H.Mock().SetMovable(TOptional<TArray<FString>>());
	H.Flush();
	PT_REQUIRE_PHASE(H, EPtGamePhase::BallInHand, TEXT("free play starts with every ball in hand"));
	TestTrue(TEXT("C11: pick a ball first"), H.BallInHand->GetStage() == EPtBallInHandStage::Pick);

	// Pick a ball other than the cue ball, then place it.
	const FPtState& State = H.State();
	const FPtBall* Other = State.Balls.FindByPredicate([&State](const FPtBall& Ball) { return Ball.Id != State.CueBall && Ball.bOnTable; });
	if (!TestNotNull(TEXT("another ball"), Other))
	{
		return false;
	}
	const FString OtherId = Other->Id;
	H.BallInHand->MoveTo(PtUnits::ToUnrealLocation(FPtVec2{Other->Pos.X, Other->Pos.Y}, 0.0));
	TestEqual(TEXT("highlighted"), H.BallInHand->GetHighlightedBall(), OtherId);
	H.BallInHand->Confirm();
	TestEqual(TEXT("placing it"), H.BallInHand->GetBallId(), OtherId);
	const FPtVec2 Spot = PlaceThroughC11(H, FreeSpot(H.State()));
	TestTrue(TEXT("the server moved it"), H.Mock().GetServerState().IsSet() && SameSpot(StateSpot(H.Mock().GetServerState().GetValue(), OtherId), Spot));
	// The design (wave E): one placement per g. After it the player aims; g moves the next ball.
	PT_REQUIRE_PHASE(H, EPtGamePhase::Aiming, TEXT("after one placement: aiming"));
	TestTrue(TEXT("the flow knows where it is"), SameSpot(StateSpot(H.State(), OtherId), Spot));
	H.Input->OnRequestBallInHand.Broadcast();
	PT_REQUIRE_PHASE(H, EPtGamePhase::BallInHand, TEXT("g: another ball"));
	TestTrue(TEXT("pick again"), H.BallInHand->GetStage() == EPtBallInHandStage::Pick);
	H.Input->OnCancel.Broadcast();
	PT_REQUIRE_PHASE(H, EPtGamePhase::Aiming, TEXT("Esc: aiming"));

	// Any ball may be struck: the stroke's ball goes to the server.
	FPtStroke Stroke = H.Stroke(2.0, 45.0);
	Stroke.CueBall = OtherId;
	H.Flow->Shoot(Stroke);
	TestEqual(TEXT("the chosen ball is struck"), H.NumShootRequests() > 0 ? H.Mock().GetShootRequests().Last().CueBall.Get(FString()) : FString(), OtherId);
	H.FlushShot();
	H.Input->OnNextShot.Broadcast();
	PT_EXPECT_PHASE(H, EPtGamePhase::BallInHand, TEXT("the next turn: ball in hand again"));
	return true;
}

// -------------------------------------------------------------------------------------------
// Wave E: a lost link in the phases Game.Flow and Game.LostShot do not cover (E3.10).

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtGameFlowLostLinkPhasesTest, "PoolToolUE.Game.LostLinkPhases", PtTestFlags)

bool FPtGameFlowLostLinkPhasesTest::RunTest(const FString& Parameters)
{
	using namespace PtFlowTest;
	ExpectWarning(*this, TEXT("[Game] Server: mock: connection lost"), 4);
	ExpectWarning(*this, TEXT("[BallInHand] place_cue_ball failed"), 1);
	auto Resume = [](FHarness& H)
	{
		FPtLinkOptions Options = H.Mock().GetOptions();
		Options.Session = H.State().Session;
		H.Link->Connect(Options);
		H.Flush();
	};
	{
		// (a) Watching: the shot came back, then the link is lost; the shot plays on, then the resume.
		FHarness H;
		H.Flow->StartGame(MakeRequest(TEXT("THREECUSHION")));
		H.Flush();
		PT_REQUIRE_PHASE(H, EPtGamePhase::Aiming, TEXT("a: started"));
		const int32 ShotNumber = H.State().ShotNumber;
		H.Input->OnShootRequested.Broadcast(H.Stroke(3.0, 30.0));
		H.FlushShot();
		PT_REQUIRE_PHASE(H, EPtGamePhase::Watching, TEXT("a: watching"));
		H.Mock().SimulateConnectionLoss();
		H.Flush();
		PT_EXPECT_PHASE(H, EPtGamePhase::Watching, TEXT("a: lost while watching, the shot plays on"));
		TestTrue(TEXT("a: watched"), H.TickUntilWatched());
		PT_EXPECT_PHASE(H, EPtGamePhase::Connecting, TEXT("a: waits for the resume"));
		Resume(H);
		PT_REQUIRE_PHASE(H, EPtGamePhase::Aiming, TEXT("a: resumed"));
		TestEqual(TEXT("a: the shot counts"), H.State().ShotNumber, ShotNumber + 1);
		for (const FPtBall& Ball : H.State().Balls)
		{
			if (Ball.bOnTable)
			{
				TestTrue(TEXT("a: C3 has the resumed position of ") + Ball.Id, SameSpot(ActorSpot(H, Ball.Id), FPtVec2{Ball.Pos.X, Ball.Pos.Y}));
			}
		}
	}
	{
		// (b) Ball in hand with a placement in flight: back in ball in hand, the ball where the server has it.
		FHarness H;
		if (!ReachBallInHand(*this, H, TEXT("NINEBALL")))
		{
			return false;
		}
		const FString CueId = H.State().CueBall;
		PlaceThroughC11(H, FreeSpot(H.State()), false);
		H.Mock().SimulateConnectionLoss();
		H.Flush();
		PT_REQUIRE_PHASE(H, EPtGamePhase::Connecting, TEXT("b: lost while placing"));
		Resume(H);
		PT_REQUIRE_PHASE(H, EPtGamePhase::BallInHand, TEXT("b: resumed into ball in hand"));
		TestTrue(TEXT("b: C11 active"), H.BallInHand->IsActive());
		const TOptional<FPtState>& Server = H.Mock().GetServerState();
		TestTrue(TEXT("b: the state is the server's"), Server.IsSet() && SameSpot(StateSpot(H.State(), CueId), StateSpot(Server.GetValue(), CueId)));
	}
	{
		// (c) Paused while aiming, lost and resumed under the pause menu: resume goes back to aiming.
		FHarness H;
		H.Flow->StartGame(MakeRequest(TEXT("SNOOKER")));
		H.Flush();
		PT_REQUIRE_PHASE(H, EPtGamePhase::Aiming, TEXT("c: started"));
		H.Flow->SetPaused(true);
		H.Mock().SimulateConnectionLoss();
		H.Flush();
		PT_EXPECT_PHASE(H, EPtGamePhase::Paused, TEXT("c: still paused"));
		Resume(H);
		PT_EXPECT_PHASE(H, EPtGamePhase::Paused, TEXT("c: resumed under the pause menu"));
		H.Menu->OnResume.Broadcast();
		PT_EXPECT_PHASE(H, EPtGamePhase::Aiming, TEXT("c: aiming, not connecting"));
	}
	{
		// (d) Game over with a replay in flight: back to game over, not stuck in Shooting.
		FHarness H;
		H.Flow->StartGame(MakeRequest(TEXT("EIGHTBALL")));
		H.Flush();
		H.Link->ScriptNextShot(true, FString(), true, TEXT("Ann"));
		H.Input->OnShootRequested.Broadcast(H.Stroke(5.0, 300.0));
		H.FlushShot();
		H.Input->OnNextShot.Broadcast();
		PT_REQUIRE_PHASE(H, EPtGamePhase::GameOver, TEXT("d: game over"));
		H.Input->OnPreviousShot.Broadcast();
		PT_REQUIRE_PHASE(H, EPtGamePhase::Shooting, TEXT("d: replay requested"));
		H.Mock().SimulateConnectionLoss();
		H.Flush();
		PT_EXPECT_PHASE(H, EPtGamePhase::Connecting, TEXT("d: lost with the replay"));
		Resume(H);
		PT_EXPECT_PHASE(H, EPtGamePhase::GameOver, TEXT("d: game over again"));
	}
	return true;
}

// -------------------------------------------------------------------------------------------
// Wave E: the autoplay ends with a result a tool can check (E3.2).

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtGameFlowAutoplayTest, "PoolToolUE.Game.Autoplay", PtTestFlags)

bool FPtGameFlowAutoplayTest::RunTest(const FString& Parameters)
{
	using namespace PtFlowTest;
	AddExpectedMessagePlain(TEXT("[Game] autoplay failed: The link to the server was closed"), ELogVerbosity::Error,
		EAutomationExpectedMessageFlags::Contains, 1);
	ExpectWarning(*this, TEXT("[Game] The link to the server was closed"), 1);
	auto Run = [](FHarness& H, int32 MaxTicks)
	{
		for (int32 Tick = 0; Tick < MaxTicks && H.Flow->IsAutoplaying(); ++Tick)
		{
			H.Flow->TickAutoplayForTests(0.25f);
			H.Flush();
			H.TestWorld.Tick(0.25f);
		}
	};
	{
		// Eight-ball from ball in hand with a call: the autoplay places, calls and shoots through C11, C12 and C8.
		FHarness H;
		H.BallInHand->SetLink(H.Link);
		H.CallShot->SetLinkForTests(H.Link);
		H.Flow->StartGame(MakeRequest(TEXT("EIGHTBALL")));
		H.Flush();
		H.Mock().SetBallInHand(PtProtocol::BallInHand::Anywhere);
		H.Mock().SetCallShotRequired(true);
		H.Flush();
		PT_REQUIRE_PHASE(H, EPtGamePhase::BallInHand, TEXT("ball in hand first"));
		H.Flow->StartAutoplay(3, 0.25f, false);
		Run(H, 2000);
		const FPtAutoplayResult& Result = H.Flow->GetAutoplayResult();
		TestTrue(TEXT("finished"), Result.bFinished);
		TestTrue(TEXT("ok: ") + Result.Why, Result.bOk);
		TestEqual(TEXT("three shots"), Result.ShotsPlayed, 3);
		TestTrue(TEXT("a placement"), Result.Placements >= 1);
		TestTrue(TEXT("a call"), Result.Calls >= 1);
		TestEqual(TEXT("the shots reached the server"), H.NumShootRequests(), 3);
	}
	{
		// The game is given up (the link closed): the autoplay fails, and says so.
		FHarness H;
		H.Flow->StartGame(MakeRequest(TEXT("NINEBALL")));
		H.Flush();
		H.Flow->StartAutoplay(3, 0.25f, false);
		H.Link->Disconnect();
		H.Flush();
		const FPtAutoplayResult& Result = H.Flow->GetAutoplayResult();
		TestTrue(TEXT("failed: finished"), Result.bFinished);
		TestFalse(TEXT("failed: not ok"), Result.bOk);
		TestEqual(TEXT("failed: no shot"), Result.ShotsPlayed, 0);
	}
	return true;
}

#undef PT_REQUIRE_PHASE
#undef PT_EXPECT_PHASE

#endif // WITH_DEV_AUTOMATION_TESTS
