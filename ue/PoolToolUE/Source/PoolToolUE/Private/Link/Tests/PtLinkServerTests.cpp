// Owner: C1 (link). Tests against the real ptserver, started by the link exactly as the game
// starts it (python -m ptserver --once ..., port line, hello), and the measurements of the
// C1 report. They need Python with pooltool's dependencies:
//
//   ue\tools\run_tests.ps1 -Filter PoolToolUE.Link.Server -ExtraArgs '-PtPython=<python.exe>'
//   (or set POOLTOOL_PYTHON before run_tests.ps1)
//
// Without either they pass with a warning saying they were skipped, so the headless run of
// every package stays free of Python. pooltool and ptserver come from this checkout
// (PtRuntimePaths: working directory and PYTHONPATH). Sessions go to a folder under
// Saved/LinkTests that the test deletes; the server log is Saved/Logs/ptserver-tests.log.
// POOLTOOL_TEST_NUMBA_CACHE_DIR points the server at another numba cache (an empty folder
// measures a cold start). While they run, t.MaxFPS is 1000, so that a time measured from a
// request to its callback is not rounded up to the editor's frame (17 ms at its usual 60).

#include "Core/Tests/PtTestUtils.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "BallInHand/PtBallInHandArea.h"
#include "Core/PtLog.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformProcess.h"
#include "Core/PtImageFrame.h"
#include "Link/PtServerProcess.h"
#include "Link/PtWebSocketLink.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace PtLinkServerTest
{
	/** python.exe for these tests: -PtPython, else POOLTOOL_PYTHON; empty (with why) if neither names a file. */
	FString FindPython(FString& OutWhy)
	{
		FString Python;
		if (const TOptional<FString> Override = PtLaunch::GetPythonOverride())
		{
			Python = Override.GetValue();
		}
		else
		{
			Python = FPlatformMisc::GetEnvironmentVariable(TEXT("POOLTOOL_PYTHON"));
		}
		if (Python.IsEmpty())
		{
			OutWhy = TEXT("skipped: no Python for the real ptserver (run_tests.ps1 -ExtraArgs '-PtPython=<python.exe>', or set POOLTOOL_PYTHON)");
			return FString();
		}
		if (!FPaths::FileExists(Python))
		{
			OutWhy = FString::Printf(TEXT("skipped: no Python at %s"), *Python);
			return FString();
		}
		return Python;
	}

	/** Size of a trajectory frame on the wire (CONTRACT.md 4.1). */
	int64 FrameBytes(const FPtTrajectory& Trajectory)
	{
		int64 Bytes = 16 + 40 * Trajectory.NumBalls();
		for (int32 Ball = 0; Ball < Trajectory.NumBalls(); ++Ball)
		{
			Bytes += 32ll * Trajectory.NumSamples(Ball);
		}
		return Bytes;
	}

	/** Everything a test shares with its latent steps. */
	struct FContext
	{
		FAutomationTestBase* Test = nullptr;
		TSharedPtr<FPtWebSocketLink> Link;
		FString SessionDir;
		bool bAborted = false;

		TArray<EPtLinkStatus> Statuses;
		TArray<FPtState> StateEvents;
		TArray<FPtError> Errors;
		/** When the link connected (status event), FPlatformTime::Seconds(). */
		double ConnectedAt = 0.0;

		// The request in flight and its timing.
		TOptional<TPtReply<FPtState>> StateReply;
		TOptional<TPtReply<FPtShotData>> ShotReply;
		int32 StatesBefore = 0;
		double RequestedAt = 0.0;
		double AnsweredAt = 0.0;
		double StateEventAt = 0.0;
		FPtShoot LastShoot;

		/** Kept from earlier steps. */
		TOptional<FPtState> Kept;
		TOptional<FPtShotData> KeptShot;
		TOptional<FString> KeptSession;
		uint32 KeptPid = 0;
		double MarkedAt = 0.0;
		/** t.MaxFPS before the test. */
		float SavedMaxFps = 0.0f;

		// Ball in hand and calls (wave E).
		TOptional<TPtReply<FPtPlaceCueBallAck>> PlaceReply;
		TOptional<TPtReply<FPtCallShotAck>> CallReply;
		FPtVec2 PlacedAt;

		// Viewer and export: the Python peer and what it asked for.
		TUniquePtr<FPtServerProcess> Peer;
		int32 Quits = 0;
		TOptional<FPtShow> Show;
		TArray<FPtShotData> Shots;
		int32 FramesSent = 0;

		void Abort(const FString& Why)
		{
			if (!bAborted)
			{
				Test->AddError(Why);
				bAborted = true;
			}
		}

		void Note(const FString& Line)
		{
			UE_LOG(LogPoolTool, Display, TEXT("[Link] measured: %s"), *Line);
			Test->AddInfo(Line);
		}

		void NewGame(const FString& GameType, bool bEnforceRules = false)
		{
			StateReply.Reset();
			StatesBefore = StateEvents.Num();
			RequestedAt = FPlatformTime::Seconds();
			FPtNewGame Request;
			Request.GameType = GameType;
			Request.Players = TArray<FPtPlayer>{{TEXT("Ann")}, {TEXT("Bob")}};
			Request.bEnforceRules = bEnforceRules;
			Link->NewGame(Request, [this](const TPtReply<FPtState>& Reply)
			{
				StateReply = Reply;
				AnsweredAt = FPlatformTime::Seconds();
			});
		}

		void Shoot(double V0, double Phi, double B)
		{
			ShotReply.Reset();
			StatesBefore = StateEvents.Num();
			StateEventAt = 0.0;
			LastShoot = FPtShoot();
			LastShoot.V0 = V0;
			LastShoot.Phi = Phi;
			LastShoot.B = B;
			RequestedAt = FPlatformTime::Seconds();
			Link->Shoot(LastShoot, [this](const TPtReply<FPtShotData>& Reply)
			{
				ShotReply = Reply;
				AnsweredAt = FPlatformTime::Seconds();
			});
		}

		void Replay(int32 Index)
		{
			ShotReply.Reset();
			RequestedAt = FPlatformTime::Seconds();
			Link->Replay(Index, [this](const TPtReply<FPtShotData>& Reply)
			{
				ShotReply = Reply;
				AnsweredAt = FPlatformTime::Seconds();
			});
		}

		/** The new game's answer: ok, with table and session. */
		bool CheckNewGame(const FString& GameType)
		{
			if (!StateReply->IsOk())
			{
				Abort(FString::Printf(TEXT("%s: new_game failed: %s %s"), *GameType, *StateReply->Error.Code, *StateReply->Error.Message));
				return false;
			}
			const FPtState& State = StateReply->Value.GetValue();
			Test->TestEqual(GameType + TEXT(": game type"), State.GameType, GameType);
			Test->TestTrue(GameType + TEXT(": table and session"), State.Table.IsSet() && State.Session.IsSet());
			Test->TestTrue(GameType + TEXT(": balls"), State.Balls.Num() >= 2);
			Test->TestEqual(GameType + TEXT(": link keeps the session"), Link->GetSession().Get(FString()), State.Session.Get(FString(TEXT("?"))));
			return true;
		}

		/** A shot answering shoot: its trajectory covers the state's balls, the stroke is echoed, a state event follows. */
		bool CheckShot(const FString& What, const FPtState& Before, int32 ExpectedIndex)
		{
			if (!ShotReply->IsOk())
			{
				Abort(FString::Printf(TEXT("%s: shoot failed: %s %s"), *What, *ShotReply->Error.Code, *ShotReply->Error.Message));
				return false;
			}
			const FPtShotData& Shot = ShotReply->Value.GetValue();
			Test->TestTrue(What + TEXT(": trajectory"), Shot.IsValid() && Shot.Trajectory->NumBalls() == Before.Balls.Num());
			for (const FPtBall& Ball : Before.Balls)
			{
				Test->TestTrue(What + TEXT(": ball in the frame ") + Ball.Id, Shot.IsValid() && Shot.Trajectory->FindBall(Ball.Id) != INDEX_NONE);
			}
			Test->TestEqual(What + TEXT(": shot index"), Shot.Header.Index, ExpectedIndex);
			Test->TestTrue(What + TEXT(": stroke echoed"), Shot.Cue.IsSet() && FMath::IsNearlyEqual(Shot.Cue->V0, LastShoot.V0) && Shot.Result.IsSet());
			Test->TestTrue(What + TEXT(": events"), Shot.Header.Events.Num() >= 2);
			Test->TestTrue(What + TEXT(": a state event follows"), StateEvents.Num() > StatesBefore && StateEvents.Last().ShotNumber == ExpectedIndex + 1);
			return true;
		}
	};

	/** Polls Done every frame until it is true; fails the test after TimeoutSeconds. Does nothing after a failure. */
	class FWaitFor : public IAutomationLatentCommand
	{
	public:
		FWaitFor(TSharedRef<FContext> InContext, FString InWhat, double InTimeoutSeconds, TFunction<bool()> InDone)
			: Context(InContext), What(MoveTemp(InWhat)), TimeoutSeconds(InTimeoutSeconds), Done(MoveTemp(InDone))
		{
		}

		virtual bool Update() override
		{
			if (Context->bAborted)
			{
				return true;
			}
			if (Context->Link.IsValid() && Context->Link->GetStatus() == EPtLinkStatus::Failed)
			{
				Context->Abort(FString::Printf(TEXT("waiting for %s: the link failed: %s"), *What, *Context->Link->GetLastError().Message));
				return true;
			}
			if (Done())
			{
				return true;
			}
			if (GetCurrentRunTime() > TimeoutSeconds)
			{
				Context->Abort(FString::Printf(TEXT("no %s within %.0f s"), *What, TimeoutSeconds));
				return true;
			}
			return false;
		}

	private:
		TSharedRef<FContext> Context;
		FString What;
		double TimeoutSeconds;
		TFunction<bool()> Done;
	};

	/** Runs Action once; skipped after a failure unless bAlways. */
	class FDo : public IAutomationLatentCommand
	{
	public:
		FDo(TSharedRef<FContext> InContext, TFunction<void()> InAction, bool bInAlways = false)
			: Context(InContext), Action(MoveTemp(InAction)), bAlways(bInAlways)
		{
		}

		virtual bool Update() override
		{
			if (!Context->bAborted || bAlways)
			{
				Action();
			}
			return true;
		}

	private:
		TSharedRef<FContext> Context;
		TFunction<void()> Action;
		bool bAlways;
	};

	TSharedRef<FContext> MakeContext(FAutomationTestBase& Test, const FString& Python, const TCHAR* Name)
	{
		TSharedRef<FContext> Context = MakeShared<FContext>();
		FContext* Raw = &Context.Get();
		Context->Test = &Test;
		Context->SessionDir = FPaths::ConvertRelativePathToFull(
			FPaths::ProjectSavedDir() / TEXT("LinkTests") / FString::Printf(TEXT("%s-%s"), Name, *FDateTime::Now().ToString(TEXT("%Y%m%d-%H%M%S"))));
		FPtServerLaunch Launch = FPtServerLaunch::FromRuntimePaths();
		Launch.Python = Python;
		Launch.SessionDir = Context->SessionDir;
		Launch.LogFile = FPaths::ConvertRelativePathToFull(FPaths::ProjectLogDir() / TEXT("ptserver-tests.log"));
		const FString NumbaCacheDir = FPlatformMisc::GetEnvironmentVariable(TEXT("POOLTOOL_TEST_NUMBA_CACHE_DIR"));
		if (!NumbaCacheDir.IsEmpty())
		{
			Launch.NumbaCacheDir = NumbaCacheDir;
		}
		Context->Link = MakeShared<FPtWebSocketLink>();
		Context->Link->SetServerLaunch(Launch);
		Context->Link->OnStatusChanged.AddLambda([Raw](EPtLinkStatus Status)
		{
			Raw->Statuses.Add(Status);
			if (Status == EPtLinkStatus::Connected)
			{
				Raw->ConnectedAt = FPlatformTime::Seconds();
			}
		});
		Context->Link->OnState.AddLambda([Raw](const FPtState& State)
		{
			Raw->StateEvents.Add(State);
			if (Raw->StateEventAt == 0.0)
			{
				Raw->StateEventAt = FPlatformTime::Seconds();
			}
		});
		Context->Link->OnError.AddLambda([Raw](const FPtError& Error) { Raw->Errors.Add(Error); });
		if (IConsoleVariable* MaxFps = IConsoleManager::Get().FindConsoleVariable(TEXT("t.MaxFPS")))
		{
			Context->SavedMaxFps = MaxFps->GetFloat();
			MaxFps->Set(1000.0f, ECVF_SetByCode);
		}
		UE_LOG(LogPoolTool, Display, TEXT("[Link] test %s: Python %s, numba cache %s"), Name, *Python, *Launch.NumbaCacheDir);
		return Context;
	}

	/** Connect in game mode and wait for the welcome; notes the start-up times. */
	void AddConnect(const TSharedRef<FContext>& Context)
	{
		ADD_LATENT_AUTOMATION_COMMAND(FDo(Context, [Context] { Context->Link->Connect(FPtLinkOptions()); }));
		ADD_LATENT_AUTOMATION_COMMAND(FWaitFor(Context, TEXT("welcome"), 120.0, [Context] { return Context->Link->GetStatus() == EPtLinkStatus::Connected; }));
		ADD_LATENT_AUTOMATION_COMMAND(FDo(Context, [Context]
		{
			const FPtWebSocketLink::FTimings& T = Context->Link->GetTimings();
			const TOptional<FPtWelcome>& Welcome = Context->Link->GetWelcome();
			Context->Test->TestTrue(TEXT("welcome"), Welcome.IsSet() && Welcome->Protocol == 1 && Welcome->Mode == TEXT("game") && Welcome->TableGeometries.IsSet() &&
				Welcome->GameTypes.Contains(TEXT("THREECUSHION")) && Welcome->GameTypes.Contains(TEXT("NINEBALL")));
			Context->Test->TestTrue(TEXT("a server was started"), Context->Link->GetServerProcessId() != 0);
			Context->Note(FString::Printf(TEXT("Connect to port line %.2f s, to open socket %.2f s, to welcome %.2f s (ready in the welcome: %s)"),
				T.PortLine - T.Start, T.Opened - T.Start, T.Welcome - T.Start, Welcome.IsSet() && Welcome->bReady ? TEXT("yes") : TEXT("no")));
		}));
	}

	/** Disconnect, check that the server is gone, delete the session folder. Always runs. */
	void AddCleanup(const TSharedRef<FContext>& Context)
	{
		ADD_LATENT_AUTOMATION_COMMAND(FDo(Context, [Context]
		{
			if (Context->Link.IsValid())
			{
				const uint32 Pid = Context->Link->GetServerProcessId();
				Context->Link->Disconnect();
				Context->Test->TestTrue(TEXT("disconnected"), Context->Link->GetStatus() == EPtLinkStatus::Disconnected);
				if (Pid != 0)
				{
					Context->Test->TestFalse(TEXT("no server outlives the link"), FPlatformProcess::IsApplicationRunning(Pid));
				}
				Context->Link.Reset();
			}
			Context->Peer.Reset();
			IFileManager::Get().DeleteDirectory(*Context->SessionDir, false, true);
			if (IConsoleVariable* MaxFps = IConsoleManager::Get().FindConsoleVariable(TEXT("t.MaxFPS")))
			{
				MaxFps->Set(Context->SavedMaxFps, ECVF_SetByCode);
			}
		}, true));
	}

	/**
	 * Wave E (E3.3): a game that opens with ball in hand (eight-ball, snooker): place the cue
	 * ball on the border of the area C11 offers (PtBallInHandArea::Clamp of a point outside
	 * it), which the real server must accept; for eight-ball also a foul and then a call, as
	 * C12 sends it. The real acks and the state after a foul go through the link's parsers.
	 */
	void AddBallInHandAndCall(const TSharedRef<FContext>& Context, const FString& GameType, bool bFoulAndCall)
	{
		// With the rules: the break's ball in hand is behind the head string, and a foul gives a call.
		ADD_LATENT_AUTOMATION_COMMAND(FDo(Context, [Context, GameType] { Context->NewGame(GameType, true); }));
		ADD_LATENT_AUTOMATION_COMMAND(FWaitFor(Context, GameType + TEXT(" new_game answer"), 240.0, [Context] { return Context->StateReply.IsSet(); }));
		ADD_LATENT_AUTOMATION_COMMAND(FDo(Context, [Context, GameType]
		{
			if (!Context->CheckNewGame(GameType))
			{
				return;
			}
			const FPtState& State = Context->StateReply->Value.GetValue();
			Context->Kept = State;
			const FPtBallInHandArea Area = FPtBallInHandArea::Make(State.BallInHand, State.Table.GetValue());
			const FPtBall* Cue = State.Balls.FindByPredicate([&State](const FPtBall& Ball) { return Ball.Id == State.CueBall; });
			if (!Area.IsValid() || Cue == nullptr)
			{
				Context->Abort(FString::Printf(TEXT("%s: no ball in hand at the start (%s)"), *GameType, *State.BallInHand));
				return;
			}
			const FPtVec2 Outside = Area.Kind == EPtBallInHandKind::Semicircle ? FPtVec2{Area.Center.X, Area.Center.Y - 2.0 * Area.Radius}
				: FPtVec2{Area.W / 2.0, Area.L / 2.0};
			FPtPlaceCueBall Request;
			Request.Pos = Area.Clamp(Outside, Cue->Radius);
			Context->PlacedAt = Request.Pos;
			Context->PlaceReply.Reset();
			FContext* Raw = &Context.Get();
			Context->Link->PlaceCueBall(Request, [Raw](const TPtReply<FPtPlaceCueBallAck>& Reply) { Raw->PlaceReply = Reply; });
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FWaitFor(Context, GameType + TEXT(" place_cue_ball ack"), 60.0, [Context] { return Context->PlaceReply.IsSet(); }));
		ADD_LATENT_AUTOMATION_COMMAND(FDo(Context, [Context, GameType]
		{
			const TPtReply<FPtPlaceCueBallAck>& Reply = Context->PlaceReply.GetValue();
			if (!Context->Test->TestTrue(GameType + TEXT(": place_cue_ball answered"), Reply.IsOk()))
			{
				Context->Abort(FString::Printf(TEXT("%s: place_cue_ball failed: %s"), *GameType, *Reply.Error.Message));
				return;
			}
			const FPtPlaceCueBallAck& Ack = Reply.Value.GetValue();
			const double R = Context->Kept->BallRadius > 0.0 ? Context->Kept->BallRadius : 0.0;
			Context->Test->TestTrue(FString::Printf(TEXT("%s: the server takes the border spot C11 offers (%.6f, %.6f): %s"), *GameType,
				Context->PlacedAt.X, Context->PlacedAt.Y, *Ack.Reason), Ack.bOk);
			Context->Test->TestTrue(GameType + TEXT(": placed with z = radius"), Ack.Pos.IsSet() && R > 0.0 && FMath::IsNearlyEqual(Ack.Pos->Z, R, 1e-9));
		}));
		if (!bFoulAndCall)
		{
			return;
		}
		// A foul (a slow stroke toward the head cushion touches nothing), then the call the state asks for.
		ADD_LATENT_AUTOMATION_COMMAND(FDo(Context, [Context] { Context->Shoot(0.1, 270.0, 0.0); }));
		ADD_LATENT_AUTOMATION_COMMAND(FWaitFor(Context, GameType + TEXT(" foul and its state"), 120.0,
			[Context] { return Context->ShotReply.IsSet() && (!Context->ShotReply->IsOk() || Context->StateEvents.Num() > Context->StatesBefore); }));
		ADD_LATENT_AUTOMATION_COMMAND(FDo(Context, [Context, GameType]
		{
			if (!Context->ShotReply->IsOk())
			{
				Context->Abort(FString::Printf(TEXT("%s: the foul shot failed: %s"), *GameType, *Context->ShotReply->Error.Message));
				return;
			}
			Context->Test->TestFalse(GameType + TEXT(": a foul"), Context->ShotReply->Value->Result.IsSet() && Context->ShotReply->Value->Result->bLegal);
			const FPtState& After = Context->StateEvents.Last();
			Context->Test->TestEqual(GameType + TEXT(": ball in hand anywhere after the foul"), After.BallInHand, FString(PtProtocol::BallInHand::Anywhere));
			if (!Context->Test->TestTrue(GameType + TEXT(": a call is required"), After.bCallShot && After.LegalTargets.Num() > 0))
			{
				Context->bAborted = true;
				return;
			}
			FPtCallShot Call;
			Call.Ball = After.LegalTargets[0];
			Call.Pocket = Context->Kept->Table->Pockets[0].Id;
			Context->CallReply.Reset();
			FContext* Raw = &Context.Get();
			Context->Link->CallShot(Call, [Raw](const TPtReply<FPtCallShotAck>& Reply) { Raw->CallReply = Reply; });
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FWaitFor(Context, GameType + TEXT(" call_shot ack"), 60.0, [Context] { return Context->CallReply.IsSet(); }));
		ADD_LATENT_AUTOMATION_COMMAND(FDo(Context, [Context, GameType]
		{
			const TPtReply<FPtCallShotAck>& Reply = Context->CallReply.GetValue();
			Context->Test->TestTrue(GameType + TEXT(": call accepted: ") + (Reply.IsOk() ? Reply.Value->Reason : Reply.Error.Message),
				Reply.IsOk() && Reply.Value->bOk);
		}));
	}

	/** new_game, then shoot from the rack: notes the times; keeps the state and shot. */
	void AddGameAndShot(const TSharedRef<FContext>& Context, const FString& GameType, double V0, double Phi, double B, const FString& Label)
	{
		ADD_LATENT_AUTOMATION_COMMAND(FDo(Context, [Context, GameType] { Context->NewGame(GameType); }));
		ADD_LATENT_AUTOMATION_COMMAND(FWaitFor(Context, GameType + TEXT(" new_game answer"), 240.0, [Context] { return Context->StateReply.IsSet(); }));
		ADD_LATENT_AUTOMATION_COMMAND(FDo(Context, [Context, GameType, V0, Phi, B]
		{
			if (Context->CheckNewGame(GameType))
			{
				Context->Kept = Context->StateReply->Value;
				Context->MarkedAt = Context->AnsweredAt - Context->RequestedAt;
				Context->Shoot(V0, Phi, B);
			}
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FWaitFor(Context, GameType + TEXT(" shot and state"), 240.0,
			[Context] { return Context->ShotReply.IsSet() && (!Context->ShotReply->IsOk() || Context->StateEvents.Num() > Context->StatesBefore); }));
		ADD_LATENT_AUTOMATION_COMMAND(FDo(Context, [Context, GameType, Label]
		{
			if (Context->CheckShot(GameType + TEXT(" ") + Label, Context->Kept.GetValue(), 0))
			{
				const FPtShotData& Shot = Context->ShotReply->Value.GetValue();
				Context->KeptShot = Shot;
				Context->Note(FString::Printf(TEXT("%s %s: new_game to state %.3f s; shoot to shot %.3f s, to the state event %.3f s; %d balls, %.2f s of play, frame %lld bytes, %d events"),
					*GameType, *Label, Context->MarkedAt, Context->AnsweredAt - Context->RequestedAt, Context->StateEventAt - Context->RequestedAt,
					Shot.Trajectory->NumBalls(), Shot.Trajectory->GetEndTime(), FrameBytes(*Shot.Trajectory), Shot.Header.Events.Num()));
			}
		}));
	}
}

using namespace PtLinkServerTest;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtLinkServerGameTest, "PoolToolUE.Link.Server.Game", PtTestFlags)

bool FPtLinkServerGameTest::RunTest(const FString& Parameters)
{
	FString Why;
	const FString Python = FindPython(Why);
	if (Python.IsEmpty())
	{
		AddWarning(Why);
		return true;
	}
	TSharedRef<FContext> Context = MakeContext(*this, Python, TEXT("game"));
	AddConnect(Context);

	// A player who starts at once: the first shot may come before the warm-up is done.
	ADD_LATENT_AUTOMATION_COMMAND(FDo(Context, [Context]
	{
		Context->Note(FString::Printf(TEXT("first new_game sent with the server %s"), Context->Link->IsServerReady() ? TEXT("ready") : TEXT("still warming up")));
	}));
	AddGameAndShot(Context, TEXT("THREECUSHION"), 3.5, 80.0, 0.2, TEXT("at once after the welcome"));
	AddGameAndShot(Context, TEXT("NINEBALL"), 6.0, 90.0, 0.0, TEXT("next, still at the start"));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFor(Context, TEXT("ready"), 240.0, [Context] { return Context->Link->IsServerReady(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FDo(Context, [Context]
	{
		const FPtWebSocketLink::FTimings& T = Context->Link->GetTimings();
		Context->Note(FString::Printf(TEXT("Connect to ready (warm-up done) %.2f s"), T.Ready - T.Start));
	}));

	// Warm: each game type twice, a new game each time so the shot is always from the rack.
	for (const TCHAR* Round : {TEXT("warm 1"), TEXT("warm 2")})
	{
		AddGameAndShot(Context, TEXT("THREECUSHION"), 3.5, 80.0, 0.2, Round);
		AddGameAndShot(Context, TEXT("NINEBALL"), 6.0, 90.0, 0.0, Round);
	}
	// Wave E: the other three game types from the rack, and what C11 and C12 send.
	AddGameAndShot(Context, TEXT("SUMTOTHREE"), 3.0, 90.0, 0.0, TEXT("from the rack"));
	AddBallInHandAndCall(Context, TEXT("EIGHTBALL"), true);
	AddBallInHandAndCall(Context, TEXT("SNOOKER"), false);
	AddGameAndShot(Context, TEXT("EIGHTBALL"), 6.0, 90.0, 0.0, TEXT("from the rack"));
	AddGameAndShot(Context, TEXT("SNOOKER"), 6.0, 90.0, 0.0, TEXT("from the rack"));

	// replay answers the same shot again, with replay: true and the same frame.
	ADD_LATENT_AUTOMATION_COMMAND(FDo(Context, [Context] { Context->Replay(0); }));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFor(Context, TEXT("replay"), 60.0, [Context] { return Context->ShotReply.IsSet(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FDo(Context, [Context]
	{
		const bool bOk = Context->ShotReply->IsOk() && Context->KeptShot.IsSet();
		if (Context->Test->TestTrue(TEXT("replay answered"), bOk))
		{
			const FPtShotData& Replayed = Context->ShotReply->Value.GetValue();
			const FPtShotData& Original = Context->KeptShot.GetValue();
			Context->Test->TestTrue(TEXT("replay: true"), Replayed.bReplay);
			Context->Test->TestEqual(TEXT("replay: same frame"), FrameBytes(*Replayed.Trajectory), FrameBytes(*Original.Trajectory));
			Context->Test->TestEqual(TEXT("replay: same end"), Replayed.Trajectory->GetEndTime(), Original.Trajectory->GetEndTime());
			Context->Note(FString::Printf(TEXT("replay to shot %.3f s"), Context->AnsweredAt - Context->RequestedAt));
		}
		Context->Test->TestEqual(TEXT("no error events"), Context->Errors.Num(), 0);
	}));
	AddCleanup(Context);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtLinkServerResumeTest, "PoolToolUE.Link.Server.Resume", PtTestFlags)

bool FPtLinkServerResumeTest::RunTest(const FString& Parameters)
{
	FString Why;
	const FString Python = FindPython(Why);
	if (Python.IsEmpty())
	{
		AddWarning(Why);
		return true;
	}
	AddExpectedMessagePlain(TEXT("[Link] killing ptserver"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	AddExpectedMessagePlain(TEXT("[Link] connection to ptserver lost"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);

	TSharedRef<FContext> Context = MakeContext(*this, Python, TEXT("resume"));
	AddConnect(Context);
	AddGameAndShot(Context, TEXT("NINEBALL"), 6.0, 90.0, 0.0, TEXT("before the kill"));

	// Kill the server as a crash would.
	ADD_LATENT_AUTOMATION_COMMAND(FDo(Context, [Context]
	{
		Context->Kept = Context->StateEvents.Last(); // the position after the shot
		Context->KeptSession = Context->Link->GetSession();
		Context->KeptPid = Context->Link->GetServerProcessId();
		Context->Statuses.Reset();
		Context->StateEvents.Reset();
		Context->Errors.Reset();
		Context->ConnectedAt = 0.0;
		Context->StateEventAt = 0.0;
		Context->MarkedAt = FPlatformTime::Seconds();
		Context->Link->KillServer();
		Context->Test->TestFalse(TEXT("the old server is dead"), FPlatformProcess::IsApplicationRunning(Context->KeptPid));
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFor(Context, TEXT("the resumed game"), 180.0, [Context]
	{
		return Context->Link->GetStatus() == EPtLinkStatus::Connected && Context->StateEvents.Num() > 0;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FDo(Context, [Context]
	{
		FContext& C = Context.Get();
		C.Test->TestTrue(TEXT("lost, then connected"), C.Statuses.Num() >= 2 && C.Statuses[0] == EPtLinkStatus::Lost && C.Statuses.Last() == EPtLinkStatus::Connected);
		C.Test->TestTrue(TEXT("lost reported"), C.Errors.Num() > 0 && C.Errors[0].Code == PtLinkError::Disconnected);
		C.Test->TestTrue(TEXT("a new server"), C.Link->GetServerProcessId() != 0 && C.Link->GetServerProcessId() != C.KeptPid);
		const TOptional<FPtWelcome>& Welcome = C.Link->GetWelcome();
		C.Test->TestTrue(TEXT("welcome: resumed"), Welcome.IsSet() && Welcome->Resumed.Get(false) && Welcome->Session == C.KeptSession);
		const FPtState& Resumed = C.StateEvents[0];
		C.Test->TestTrue(TEXT("state: resumed, with table"), Resumed.Resumed.Get(false) && Resumed.Table.IsSet());
		C.Test->TestTrue(TEXT("a session"), C.KeptSession.IsSet());
		C.Test->TestEqual(TEXT("same session"), Resumed.Session.Get(FString()), C.KeptSession.Get(FString(TEXT("?"))));
		C.Test->TestEqual(TEXT("the link keeps it"), C.Link->GetSession().Get(FString()), C.KeptSession.Get(FString(TEXT("?"))));
		C.Test->TestEqual(TEXT("shots played"), Resumed.ShotNumber, C.Kept->ShotNumber);
		C.Test->TestEqual(TEXT("same balls"), Resumed.Balls.Num(), C.Kept->Balls.Num());
		for (const FPtBall& Before : C.Kept->Balls)
		{
			const FPtBall* After = Resumed.Balls.FindByPredicate([&Before](const FPtBall& Ball) { return Ball.Id == Before.Id; });
			C.Test->TestTrue(TEXT("same place: ") + Before.Id, After != nullptr && After->bOnTable == Before.bOnTable &&
				FMath::Abs(After->Pos.X - Before.Pos.X) < 1e-9 && FMath::Abs(After->Pos.Y - Before.Pos.Y) < 1e-9 && FMath::Abs(After->Pos.Z - Before.Pos.Z) < 1e-9);
		}
		const FPtWebSocketLink::FTimings& T = C.Link->GetTimings();
		C.Note(FString::Printf(TEXT("kill to port line of the new server %.2f s, to resumed welcome %.2f s, to resumed state %.2f s"),
			T.PortLine - C.MarkedAt, C.ConnectedAt - C.MarkedAt, C.StateEventAt - C.MarkedAt));
		C.Replay(0);
	}));
	// The resumed server has the shot: replay gives the same trajectory as before the kill.
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFor(Context, TEXT("replay after the resume"), 60.0, [Context] { return Context->ShotReply.IsSet(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FDo(Context, [Context]
	{
		FContext& C = Context.Get();
		if (C.Test->TestTrue(TEXT("replay after the resume"), C.ShotReply->IsOk() && C.KeptShot.IsSet()))
		{
			const FPtTrajectory& Before = *C.KeptShot->Trajectory;
			const FPtTrajectory& After = *C.ShotReply->Value->Trajectory;
			bool bSame = Before.NumBalls() == After.NumBalls() && Before.GetEndTime() == After.GetEndTime();
			for (int32 Ball = 0; bSame && Ball < Before.NumBalls(); ++Ball)
			{
				bSame = Before.GetBallId(Ball) == After.GetBallId(Ball) && Before.NumSamples(Ball) == After.NumSamples(Ball);
			}
			C.Test->TestTrue(TEXT("the same shot as before the kill"), bSame);
		}
	}));
	AddCleanup(Context);
	return true;
}

namespace PtLinkServerTest
{
	/** Python's side of pt.show and of the frame export, built from ptserver's own messages. */
	const TCHAR* PeerScript = TEXT(R"PY("""Python's side of pt.show and the frame export for PoolToolUE.Link.Server.ViewerExport.

Written and run by that test, with the repository on PYTHONPATH. Serves viewer or export
mode, prints the port line, waits for Unreal, sends one show or render_frames request
built by ptserver itself, checks the answer and reports on stderr. Leaving the server
closes the connection, after which Unreal quits.
"""

import sys

import pooltool as pt
from ptserver import frames, viewer
from ptserver import protocol as P
from ptserver.server import serve_in_background


def report(text):
    print(text, file=sys.stderr, flush=True)


async def collect(conn, request, trajectory):
    images = []
    async for part in conn.request_parts(request, [trajectory], timeout=120):
        if part.type != P.MsgType.FRAMES or part["count"] != len(part.binaries):
            raise ValueError(f"bad part {part.data}")
        for blob in part.binaries:
            index, pixels = frames.decode_image(blob)
            if index != len(images):
                raise ValueError(f"image {index} where {len(images)} was due")
            images.append(pixels)
    return images


def main():
    mode = sys.argv[1]
    system = pt.simulate(pt.System.example())
    with serve_in_background(mode) as background:
        print(f"{P.PORT_LINE_PREFIX}{background.port}", flush=True)
        conn = background.wait_for_client(timeout=120)
        if mode == P.Mode.VIEWER:
            request, trajectories = viewer.show_message([system, system], title="link test", parallel=True)
            answer = background.run(conn.request(request, trajectories, timeout=120), timeout=130)
            report(f"OK viewer: {answer.type} {sorted(answer.data)}")
        else:
            request, trajectories = viewer.show_message(system)
            render = P.make(P.MsgType.RENDER_FRAMES, shot=request["shots"][0], width=8, height=6, fps=10.0,
                            camera=None, gray=False, hud=False)
            images = background.run(collect(conn, render, trajectories[0]), timeout=130)
            last = images[-1]
            report(f"OK export: {len(images)} frames of {last.shape[1]} x {last.shape[0]}, last pixel {last[5, 7].tolist()}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
)PY");

	/** Start the peer script in Mode and connect a link to it, as Python's viewer and export do with Unreal. */
	void AddPeer(const TSharedRef<FContext>& Context, const FString& Python, const FString& Mode)
	{
		ADD_LATENT_AUTOMATION_COMMAND(FDo(Context, [Context, Python, Mode]
		{
			const FString Script = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("LinkTests") / TEXT("link_test_peer.py"));
			if (!FFileHelper::SaveStringToFile(PeerScript, *Script, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
			{
				Context->Abort(FString::Printf(TEXT("cannot write %s"), *Script));
				return;
			}
			FPtServerLaunch Launch = FPtServerLaunch::FromRuntimePaths();
			Launch.Python = Python;
			Launch.ArgumentsOverride = FString::Printf(TEXT("\"%s\" %s"), *Script, *Mode);
			// The script is no `python -m ptserver`, so it gets the numba cache the way numba reads it.
			const FString NumbaCacheDir = FPlatformMisc::GetEnvironmentVariable(TEXT("POOLTOOL_TEST_NUMBA_CACHE_DIR"));
			Launch.Environment.Add(TEXT("NUMBA_CACHE_DIR"), NumbaCacheDir.IsEmpty() ? Launch.NumbaCacheDir : NumbaCacheDir);
			Context->Peer = MakeUnique<FPtServerProcess>();
			FString Error;
			if (!Context->Peer->Start(Launch, Error))
			{
				Context->Abort(Error);
			}
			Context->MarkedAt = FPlatformTime::Seconds();
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FWaitFor(Context, Mode + TEXT(" peer's port line"), 120.0, [Context]
		{
			if (Context->Peer->PollPort().IsSet())
			{
				return true;
			}
			if (!Context->Peer->IsRunning())
			{
				Context->Abort(FString::Printf(TEXT("the peer exited: %s"), *Context->Peer->GetOutputTail()));
			}
			return false;
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FDo(Context, [Context, Mode]
		{
			FContext* Raw = &Context.Get();
			Raw->Quits = 0;
			Raw->Show.Reset();
			Raw->Shots.Reset();
			Raw->FramesSent = 0;
			Raw->Link = MakeShared<FPtWebSocketLink>();
			Raw->Link->SetQuitHandler([Raw] { ++Raw->Quits; });
			Raw->Link->OnShowRequest.AddLambda([Raw](int64 Id, const FPtShow& Show, const TArray<FPtShotData>& Shots)
			{
				Raw->Show = Show;
				Raw->Shots = Shots;
				Raw->Link->AnswerShow(Id); // the user closed the viewer at once
			});
			Raw->Link->OnRenderFramesRequest.AddLambda([Raw](int64 Id, const FPtRenderFrames& Request, const FPtShotData& Shot)
			{
				// N frames of the requested size, in two parts; pixel (x, y) of frame i is (i, 10 x, 10 y).
				const int32 Count = PtProtocol::ExpectedFrameCount(Shot.Trajectory->GetEndTime(), Request.Fps);
				TArray<TArray<uint8>> Part;
				for (int32 Index = 0; Index < Count; ++Index)
				{
					TArray<FColor> Pixels;
					for (int32 Y = 0; Y < Request.Height; ++Y)
					{
						for (int32 X = 0; X < Request.Width; ++X)
						{
							Pixels.Add(FColor(static_cast<uint8>(Index % 256), static_cast<uint8>(10 * X), static_cast<uint8>(10 * Y)));
						}
					}
					FString Error;
					verify(PtImageFrame::Encode(Pixels, Request.Width, Request.Height, Index, Request.bGray, Part.AddDefaulted_GetRef(), Error));
					if (Index == Count / 2)
					{
						Raw->Link->AnswerRenderFrames(Id, Part, true);
						Part.Reset();
					}
				}
				Raw->Link->AnswerRenderFrames(Id, Part, false);
				Raw->FramesSent = Count;
			});
			FPtLinkOptions Options;
			PtLaunch::ParseMode(Mode, Options.Mode);
			Options.ServerUrl = FString::Printf(TEXT("ws://%s:%d"), PtProtocol::Host, Raw->Peer->PollPort().GetValue());
			Raw->Link->Connect(Options);
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FWaitFor(Context, Mode + TEXT(": the connection closes and the link quits"), 180.0, [Context] { return Context->Quits > 0; }));
		ADD_LATENT_AUTOMATION_COMMAND(FWaitFor(Context, Mode + TEXT(" peer's exit"), 60.0, [Context]
		{
			Context->Peer->PollPort();
			return !Context->Peer->IsRunning();
		}));
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtLinkServerViewerExportTest, "PoolToolUE.Link.Server.ViewerExport", PtTestFlags)

bool FPtLinkServerViewerExportTest::RunTest(const FString& Parameters)
{
	FString Why;
	const FString Python = FindPython(Why);
	if (Python.IsEmpty())
	{
		AddWarning(Why);
		return true;
	}
	TSharedRef<FContext> Context = MakeContext(*this, Python, TEXT("peer"));
	Context->Link.Reset();

	AddPeer(Context, Python, TEXT("viewer"));
	ADD_LATENT_AUTOMATION_COMMAND(FDo(Context, [Context]
	{
		FContext& C = Context.Get();
		C.Test->TestTrue(TEXT("show: title, parallel, two shots"), C.Show.IsSet() && C.Show->Title == TEXT("link test") && C.Show->bParallel && C.Shots.Num() == 2);
		C.Test->TestTrue(TEXT("show: shots with table, balls and frames"), C.Shots.Num() == 2 && C.Shots[0].IsValid() && C.Shots[1].IsValid() &&
			C.Shots[0].Header.Table.IsSet() && C.Shots[0].Header.Balls.IsSet() && C.Shots[1].Header.Index == 1);
		C.Test->TestEqual(TEXT("viewer: disconnected after the server stopped"), C.Link->GetStatus(), EPtLinkStatus::Disconnected);
		C.Test->TestEqual(TEXT("viewer peer exit code"), C.Peer->GetExitCode().Get(-1), 0);
		C.Test->TestTrue(TEXT("viewer peer got its ack"), C.Peer->GetOutputTail().Contains(TEXT("OK viewer: ack")));
		C.Note(FString::Printf(TEXT("viewer: peer start to quit %.2f s"), FPlatformTime::Seconds() - C.MarkedAt));
		C.Link.Reset();
	}));
	AddPeer(Context, Python, TEXT("export"));
	ADD_LATENT_AUTOMATION_COMMAND(FDo(Context, [Context]
	{
		FContext& C = Context.Get();
		const FString Expected = FString::Printf(TEXT("OK export: %d frames of 8 x 6, last pixel [%d, 70, 50]"), C.FramesSent, (C.FramesSent - 1) % 256);
		C.Test->TestTrue(TEXT("frames sent"), C.FramesSent > 1);
		C.Test->TestEqual(TEXT("export peer exit code"), C.Peer->GetExitCode().Get(-1), 0);
		C.Test->TestTrue(FString::Printf(TEXT("export peer checked every frame (%s)"), *C.Peer->GetOutputTail()), C.Peer->GetOutputTail().Contains(Expected));
		C.Note(FString::Printf(TEXT("export: peer start to quit %.2f s, %d frames"), FPlatformTime::Seconds() - C.MarkedAt, C.FramesSent));
	}));
	AddCleanup(Context);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
