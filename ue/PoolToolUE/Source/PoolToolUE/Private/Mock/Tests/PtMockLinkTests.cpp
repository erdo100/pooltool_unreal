// Mock tests (owner: the integrator). FPtMockLink answers like the server for every game
// type, delivers nothing inside the call, and fires the viewer and export requests.

#include "Core/Tests/PtTestUtils.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Mock/PtMockLink.h"

namespace PtMockTestDetail
{
	TSharedRef<FPtMockLink> Connected(EPtMode Mode)
	{
		TSharedRef<FPtMockLink> Link = MakeShared<FPtMockLink>();
		Link->SetAutoFlush(false);
		FPtLinkOptions Options;
		Options.Mode = Mode;
		Link->Connect(Options);
		Link->Flush();
		return Link;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtMockGameTest, "PoolToolUE.Mock.Game", PtTestFlags)

bool FPtMockGameTest::RunTest(const FString& Parameters)
{
	TSharedRef<FPtMockLink> Link = MakeShared<FPtMockLink>();
	Link->SetAutoFlush(false);
	TArray<EPtLinkStatus> Statuses;
	Link->OnStatusChanged.AddLambda([&Statuses](EPtLinkStatus Status) { Statuses.Add(Status); });
	Link->Connect(FPtLinkOptions());
	TestEqual(TEXT("connecting until delivered"), Link->GetStatus(), EPtLinkStatus::Connecting);
	TestTrue(TEXT("no event inside Connect"), Statuses.Num() == 0);
	Link->Flush();
	TestEqual(TEXT("connected"), Link->GetStatus(), EPtLinkStatus::Connected);
	TestTrue(TEXT("status events"), Statuses == TArray<EPtLinkStatus>{EPtLinkStatus::Connecting, EPtLinkStatus::Connected});
	if (!TestTrue(TEXT("welcome with tables"), Link->GetWelcome().IsSet() && Link->GetWelcome()->TableGeometries.IsSet()))
	{
		return false;
	}
	TestEqual(TEXT("welcome mode"), Link->GetWelcome()->Mode, FString(TEXT("game")));

	int32 StateEvents = 0;
	Link->OnState.AddLambda([&StateEvents](const FPtState&) { ++StateEvents; });
	for (const FString& GameType : Link->GetWelcome()->GameTypes)
	{
		FPtNewGame Request;
		Request.GameType = GameType;
		Request.Players = TArray<FPtPlayer>{{TEXT("Ann")}, {TEXT("Bob")}};
		TOptional<TPtReply<FPtState>> NewGameReply;
		Link->NewGame(Request, [&NewGameReply](const TPtReply<FPtState>& Reply) { NewGameReply = Reply; });
		TestFalse(GameType + TEXT(": no answer inside the call"), NewGameReply.IsSet());
		Link->Flush();
		if (!TestTrue(GameType + TEXT(": state"), NewGameReply.IsSet() && NewGameReply->IsOk()))
		{
			continue;
		}
		const FPtState& State = NewGameReply->Value.GetValue();
		TestTrue(GameType + TEXT(": with table"), State.Table.IsSet());
		TestEqual(GameType + TEXT(": players"), State.Players.Num(), 2);
		TestTrue(GameType + TEXT(": balls"), State.Balls.Num() >= 2);

		FPtShoot Shoot;
		Shoot.V0 = 2.0;
		Shoot.Phi = 400.0;
		TOptional<TPtReply<FPtShotData>> ShotReply;
		Link->Shoot(Shoot, [&ShotReply](const TPtReply<FPtShotData>& Reply) { ShotReply = Reply; });
		const int32 EventsBefore = StateEvents;
		Link->Flush();
		if (!TestTrue(GameType + TEXT(": shot"), ShotReply.IsSet() && ShotReply->IsOk()))
		{
			continue;
		}
		const FPtShotData& Shot = ShotReply->Value.GetValue();
		TestTrue(GameType + TEXT(": trajectory"), Shot.IsValid() && Shot.Trajectory->NumBalls() == State.Balls.Num());
		TestTrue(GameType + TEXT(": phi echoed in [0, 360)"), Shot.Cue.IsSet() && FMath::IsNearlyEqual(Shot.Cue->Phi, 40.0));
		TestEqual(GameType + TEXT(": a state event follows"), StateEvents, EventsBefore + 1);
		TestEqual(GameType + TEXT(": shot number"), Link->GetLastState()->ShotNumber, 1);
		for (const FPtBall& Ball : State.Balls)
		{
			TestTrue(GameType + TEXT(": ball in the shot ") + Ball.Id, Shot.Trajectory->FindBall(Ball.Id) != INDEX_NONE);
		}

		TOptional<TPtReply<FPtShotData>> ReplayReply;
		Link->Replay(0, [&ReplayReply](const TPtReply<FPtShotData>& Reply) { ReplayReply = Reply; });
		Link->Flush();
		TestTrue(GameType + TEXT(": replay"), ReplayReply.IsSet() && ReplayReply->IsOk() && ReplayReply->Value->bReplay);
		Link->Replay(5, [&ReplayReply](const TPtReply<FPtShotData>& Reply) { ReplayReply = Reply; });
		Link->Flush();
		TestTrue(GameType + TEXT(": unknown replay"), ReplayReply.IsSet() && !ReplayReply->IsOk() && ReplayReply->Error.Code == PtProtocol::ErrorCode::NotFound);
	}

	// Bad strokes and failures on demand.
	FPtShoot Bad;
	Bad.V0 = 20.0;
	TOptional<TPtReply<FPtShotData>> BadReply;
	Link->Shoot(Bad, [&BadReply](const TPtReply<FPtShotData>& Reply) { BadReply = Reply; });
	Link->FailNextRequest(PtProtocol::ErrorCode::Internal, TEXT("test"));
	TOptional<TPtReply<FPtShotData>> FailedReply;
	FPtShoot Good;
	Link->Shoot(Good, [&FailedReply](const TPtReply<FPtShotData>& Reply) { FailedReply = Reply; });
	Link->Flush();
	TestTrue(TEXT("V0 > 15 refused"), BadReply.IsSet() && BadReply->Error.Code == PtProtocol::ErrorCode::InvalidField);
	TestTrue(TEXT("forced failure"), FailedReply.IsSet() && FailedReply->Error.Code == PtProtocol::ErrorCode::Internal);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtMockBallInHandAndCallsTest, "PoolToolUE.Mock.BallInHandAndCalls", PtTestFlags)

bool FPtMockBallInHandAndCallsTest::RunTest(const FString& Parameters)
{
	TSharedRef<FPtMockLink> Link = PtMockTestDetail::Connected(EPtMode::Game);
	FPtNewGame Request;
	Request.GameType = TEXT("NINEBALL");
	Link->NewGame(Request, [](const TPtReply<FPtState>&) {});
	Link->Flush();

	TOptional<TPtReply<FPtPlaceCueBallAck>> Place;
	FPtPlaceCueBall Placement;
	Placement.Pos = FPtVec2{0.5, 0.5};
	Link->PlaceCueBall(Placement, [&Place](const TPtReply<FPtPlaceCueBallAck>& Reply) { Place = Reply; });
	Link->Flush();
	TestTrue(TEXT("no ball in hand: not_allowed"), Place.IsSet() && Place->Error.Code == PtProtocol::ErrorCode::NotAllowed);

	Link->SetBallInHand(PtProtocol::BallInHand::Anywhere);
	Link->Flush();
	TestEqual(TEXT("state reports ball in hand"), Link->GetLastState()->BallInHand, FString(PtProtocol::BallInHand::Anywhere));
	Link->PlaceCueBall(Placement, [&Place](const TPtReply<FPtPlaceCueBallAck>& Reply) { Place = Reply; });
	Link->Flush();
	TestTrue(TEXT("placed"), Place.IsSet() && Place->IsOk() && Place->Value->bOk && Place->Value->Pos.IsSet() && Place->Value->Pos->Z > 0.0);
	Placement.Pos = FPtVec2{-1.0, 0.5};
	Link->PlaceCueBall(Placement, [&Place](const TPtReply<FPtPlaceCueBallAck>& Reply) { Place = Reply; });
	Link->Flush();
	TestTrue(TEXT("outside refused"), Place.IsSet() && Place->IsOk() && !Place->Value->bOk && Place->Value->Reason.Contains(TEXT("outside")));

	TOptional<TPtReply<FPtCallShotAck>> Call;
	FPtCallShot CallRequest;
	CallRequest.Ball = TEXT("1");
	CallRequest.Pocket = TEXT("lb");
	Link->CallShot(CallRequest, [&Call](const TPtReply<FPtCallShotAck>& Reply) { Call = Reply; });
	Link->Flush();
	TestTrue(TEXT("no call needed: not_allowed"), Call.IsSet() && Call->Error.Code == PtProtocol::ErrorCode::NotAllowed);
	Link->SetCallShotRequired(true);
	TOptional<TPtReply<FPtShotData>> Shot;
	Link->Shoot(FPtShoot{.V0 = 2.0}, [&Shot](const TPtReply<FPtShotData>& Reply) { Shot = Reply; });
	Link->Flush();
	TestTrue(TEXT("shoot without the call: not_allowed"), Shot.IsSet() && Shot->Error.Code == PtProtocol::ErrorCode::NotAllowed);
	Link->CallShot(CallRequest, [&Call](const TPtReply<FPtCallShotAck>& Reply) { Call = Reply; });
	Link->Flush();
	TestTrue(TEXT("called"), Call.IsSet() && Call->IsOk() && Call->Value->bOk);
	CallRequest.Pocket = TEXT("nowhere");
	Link->CallShot(CallRequest, [&Call](const TPtReply<FPtCallShotAck>& Reply) { Call = Reply; });
	Link->Flush();
	TestTrue(TEXT("unknown pocket"), Call.IsSet() && Call->Error.Code == PtProtocol::ErrorCode::NotFound);
	Link->Shoot(FPtShoot{.V0 = 2.0}, [&Shot](const TPtReply<FPtShotData>& Reply) { Shot = Reply; });
	Link->Flush();
	TestTrue(TEXT("shoot after the call"), Shot.IsSet() && Shot->IsOk());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtMockViewerExportTest, "PoolToolUE.Mock.ViewerAndExport", PtTestFlags)

bool FPtMockViewerExportTest::RunTest(const FString& Parameters)
{
	TSharedRef<FPtMockLink> Viewer = PtMockTestDetail::Connected(EPtMode::Viewer);
	TestEqual(TEXT("viewer welcome"), Viewer->GetWelcome()->Mode, FString(TEXT("viewer")));
	TestFalse(TEXT("viewer welcome has no game fields"), Viewer->GetWelcome()->TableGeometries.IsSet());
	int64 ShowId = 0;
	int32 ShotCount = 0;
	bool bScene = true;
	Viewer->OnShowRequest.AddLambda([&](int64 Id, const FPtShow& Show, const TArray<FPtShotData>& Shots)
	{
		ShowId = Id;
		ShotCount = Shots.Num();
		for (const FPtShotData& Shot : Shots)
		{
			bScene &= Shot.IsValid() && Shot.Header.Table.IsSet() && Shot.Header.Balls.IsSet() &&
				Shot.Header.Balls->Num() == Shot.Trajectory->NumBalls();
		}
		bScene &= Show.Shots.Num() == Shots.Num();
	});
	const int64 Requested = Viewer->SimulateShow();
	Viewer->Flush();
	TestTrue(TEXT("show request"), Requested != 0 && ShowId == Requested);
	TestEqual(TEXT("every golden shot"), ShotCount, PtTest::GoldenShotNames().Num());
	TestTrue(TEXT("shots with table and balls"), bScene);
	Viewer->AnswerShow(ShowId);
	TestTrue(TEXT("ack recorded"), Viewer->GetAnswers().Num() == 1 && Viewer->GetAnswers()[0].Type == TEXT("ack"));

	TOptional<TPtReply<FPtState>> NotGame;
	Viewer->NewGame(FPtNewGame(), [&NotGame](const TPtReply<FPtState>& Reply) { NotGame = Reply; });
	Viewer->Flush();
	TestTrue(TEXT("game requests refused in viewer mode"), NotGame.IsSet() && NotGame->Error.Code == PtProtocol::ErrorCode::NotAllowed);

	TSharedRef<FPtMockLink> Export = PtMockTestDetail::Connected(EPtMode::Export);
	int32 Expected = 0;
	int64 RenderId = 0;
	Export->OnRenderFramesRequest.AddLambda([&](int64 Id, const FPtRenderFrames& Request, const FPtShotData& Shot)
	{
		RenderId = Id;
		Expected = PtProtocol::ExpectedFrameCount(Shot.Trajectory->GetEndTime(), Request.Fps);
		TestTrue(TEXT("request size"), Request.Width == 64 && Request.Height == 32 && Request.bGray);
	});
	Export->SimulateRenderFrames(TEXT("threecushion_spin"), 64, 32, 10.0, true);
	Export->Flush();
	TestTrue(TEXT("render request"), RenderId != 0 && Expected > 10);
	Export->AnswerRenderFrames(RenderId, {TArray<uint8>{1, 2}, TArray<uint8>{3}}, true);
	Export->AnswerRenderFrames(RenderId, {}, false);
	TestEqual(TEXT("frames recorded"), Export->GetReceivedFrames().Num(), 2);
	TestTrue(TEXT("last part"), Export->GetAnswers().Last().Type == TEXT("frames") && !Export->GetAnswers().Last().bMore);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtMockResumeTest, "PoolToolUE.Mock.Resume", PtTestFlags)

bool FPtMockResumeTest::RunTest(const FString& Parameters)
{
	TSharedRef<FPtMockLink> Link = PtMockTestDetail::Connected(EPtMode::Game);
	FPtNewGame Request;
	Request.GameType = TEXT("SNOOKER");
	Link->NewGame(Request, [](const TPtReply<FPtState>&) {});
	Link->Shoot(FPtShoot{.V0 = 1.0}, [](const TPtReply<FPtShotData>&) {});
	Link->Flush();
	const FString Session = Link->GetLastState()->Session.Get(FString());
	TestFalse(TEXT("session id"), Session.IsEmpty());

	Link->SimulateConnectionLoss();
	Link->Flush();
	TestEqual(TEXT("lost"), Link->GetStatus(), EPtLinkStatus::Lost);
	TOptional<TPtReply<FPtShotData>> WhileLost;
	Link->Shoot(FPtShoot{.V0 = 1.0}, [&WhileLost](const TPtReply<FPtShotData>& Reply) { WhileLost = Reply; });
	Link->Flush();
	TestTrue(TEXT("requests fail while lost"), WhileLost.IsSet() && WhileLost->Error.Code == PtLinkError::NotConnected);

	FPtLinkOptions Options;
	Options.Session = Session;
	TOptional<FPtState> Resumed;
	Link->OnState.AddLambda([&Resumed](const FPtState& State) { Resumed = State; });
	Link->Connect(Options);
	Link->Flush();
	TestEqual(TEXT("reconnected"), Link->GetStatus(), EPtLinkStatus::Connected);
	TestTrue(TEXT("welcome resumed"), Link->GetWelcome()->Resumed.Get(false) && Link->GetWelcome()->Session == Session);
	TestTrue(TEXT("state resumed with table"), Resumed.IsSet() && Resumed->Resumed.Get(false) && Resumed->Table.IsSet() && Resumed->ShotNumber == 1);

	// Wave D: a loss while an answer is on its way fails it with Disconnected, as C1's link does.
	TOptional<TPtReply<FPtShotData>> InFlight;
	Link->Shoot(FPtShoot{.V0 = 1.0}, [&InFlight](const TPtReply<FPtShotData>& Reply) { InFlight = Reply; });
	Link->SimulateConnectionLoss();
	Link->Flush();
	TestTrue(TEXT("an answer in flight fails with disconnected"),
		InFlight.IsSet() && !InFlight->IsOk() && InFlight->Error.Code == PtLinkError::Disconnected);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
