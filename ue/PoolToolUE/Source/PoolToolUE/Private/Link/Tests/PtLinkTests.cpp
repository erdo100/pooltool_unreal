// Owner: C1 (link). Headless tests of the WebSocket link against fakes of the socket and
// the server process (no Python, no network): the game flow with every request, binary
// frames, event order, errors and timeouts; a lost connection with restart and resume; the
// viewer and export requests with their answers; the server's port line and command line;
// the link subsystem. The real server is in PtLinkServerTests.cpp.

#include "Link/Tests/PtLinkTestFakes.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/GameInstance.h"
#include "Link/PtLinkSubsystem.h"
#include "Link/PtServerProcess.h"
#include "Link/PtWebSocketTransport.h"
#include "Mock/PtMockLink.h"

using namespace PtLinkTest;

namespace PtLinkTestDetail
{
	FString Str(const TSharedPtr<FJsonObject>& Json, const TCHAR* Field)
	{
		FString Value;
		return Json.IsValid() && Json->TryGetStringField(Field, Value) ? Value : FString(TEXT("<none>"));
	}

	int64 Int(const TSharedPtr<FJsonObject>& Json, const TCHAR* Field)
	{
		int64 Value = -1;
		return Json.IsValid() && Json->TryGetNumberField(Field, Value) ? Value : -1;
	}
}

using namespace PtLinkTestDetail;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtLinkGameTest, "PoolToolUE.Link.Game", PtTestFlags)

bool FPtLinkGameTest::RunTest(const FString& Parameters)
{
	AddExpectedMessagePlain(TEXT("[Link] not a protocol message"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	AddExpectedMessagePlain(TEXT("[Link] ptserver: error internal"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	AddExpectedMessagePlain(TEXT("[Link] no answer to new_game"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);

	FHarness H(EPtMode::Game);
	H.Link->Connect(H.Options);
	TestEqual(TEXT("one server started"), H.Net->ServersStarted, 1);
	TestEqual(TEXT("with the given Python"), H.Net->Launches.Num() > 0 ? H.Net->Launches[0].Python : FString(), FString(TEXT("fake-python")));
	TestEqual(TEXT("connecting"), H.Link->GetStatus(), EPtLinkStatus::Connecting);
	TestEqual(TEXT("no event inside Connect"), H.Events.Num(), 0);

	// A request before the welcome fails, but not inside the call.
	TOptional<TPtReply<FPtState>> Early;
	FPtNewGame NineBall;
	NineBall.GameType = TEXT("NINEBALL");
	H.Link->NewGame(NineBall, [&Early](const TPtReply<FPtState>& Reply) { Early = Reply; });
	TestFalse(TEXT("no answer inside the call"), Early.IsSet());
	H.Link->Tick(); // delivers it; reads the port line; opens the transport
	TestTrue(TEXT("early request fails: not connected"), Early.IsSet() && Early->Error.Code == PtLinkError::NotConnected);
	if (!TestEqual(TEXT("connects to the server's port"), H.Net->Urls.Num() > 0 ? H.Net->Urls[0] : FString(), FString(TEXT("ws://127.0.0.1:50123"))))
	{
		return false;
	}

	// hello
	H.Transport().Accept();
	TSharedPtr<FJsonObject> Hello = LastSent(*H.Net);
	TestEqual(TEXT("hello"), Str(Hello, TEXT("type")), FString(TEXT("hello")));
	TestEqual(TEXT("hello id 1"), Int(Hello, TEXT("id")), 1ll);
	TestEqual(TEXT("hello protocol"), Int(Hello, TEXT("protocol")), 1ll);
	TestEqual(TEXT("hello mode"), Str(Hello, TEXT("mode")), FString(TEXT("game")));
	TestEqual(TEXT("hello client"), Str(Hello, TEXT("client")), FString(TEXT("PoolToolUE")));
	TestFalse(TEXT("no session in a fresh hello"), Hello.IsValid() && Hello->HasField(TEXT("session")));

	// welcome (not ready), then ready
	FPtWelcome Welcome;
	if (!TestTrue(TEXT("welcome sample"), SampleBody(TEXT("welcome"), 0, Welcome)))
	{
		return false;
	}
	Welcome.bReady = false;
	H.Transport().Receive(PtProtocol::BuildAnswer(Welcome, 1));
	TestEqual(TEXT("connected"), H.Link->GetStatus(), EPtLinkStatus::Connected);
	TestTrue(TEXT("status events"), H.Statuses == TArray<EPtLinkStatus>{EPtLinkStatus::Connecting, EPtLinkStatus::Connected});
	TestTrue(TEXT("welcome kept"), H.Link->GetWelcome().IsSet() && H.Link->GetWelcome()->GameTypes.Num() == 5);
	TestFalse(TEXT("not ready yet"), H.Link->IsServerReady());
	H.Transport().Receive(TEXT("{\"type\":\"ready\"}"));
	TestTrue(TEXT("ready event"), H.Events.Contains(TEXT("ready")) && H.Link->IsServerReady());

	// new_game -> state (answer), passed to the callback, then OnState
	H.Events.Reset();
	TOptional<TPtReply<FPtState>> NewGameReply;
	NineBall.Players = TArray<FPtPlayer>{{TEXT("Ann")}, {TEXT("Bob")}};
	H.Link->NewGame(NineBall, [&](const TPtReply<FPtState>& Reply)
	{
		NewGameReply = Reply;
		H.Events.Add(TEXT("reply:new_game"));
	});
	TSharedPtr<FJsonObject> Sent = LastSent(*H.Net);
	TestEqual(TEXT("new_game sent"), Str(Sent, TEXT("type")), FString(TEXT("new_game")));
	TestEqual(TEXT("new_game id 2 (hello was 1)"), Int(Sent, TEXT("id")), 2ll);
	TestEqual(TEXT("new_game game type"), Str(Sent, TEXT("game_type")), FString(TEXT("NINEBALL")));
	FPtState Answer;
	if (!TestTrue(TEXT("state sample"), SampleBody(TEXT("state"), 0, Answer)))
	{
		return false;
	}
	H.Transport().Receive(PtProtocol::BuildAnswer(Answer, 2));
	TestTrue(TEXT("new_game answered"), NewGameReply.IsSet() && NewGameReply->IsOk() && NewGameReply->Value->Table.IsSet());
	TestTrue(TEXT("callback before OnState"), H.Events == TArray<FString>{TEXT("reply:new_game"), TEXT("state")});
	TestTrue(TEXT("last state"), H.Link->GetLastState().IsSet() && H.Link->GetLastState()->ShotNumber == 0);
	TestEqual(TEXT("session noted"), H.Link->GetSession().Get(FString()), FString(TEXT("20261128-085900-0cac56")));

	// shoot -> shot + 1 binary, then the state event; nothing until the frame is in
	H.Events.Reset();
	FPtShot GoldenShotMessage;
	TArray<uint8> Frame;
	if (!TestTrue(TEXT("golden shot pool_pot"), GoldenShot(TEXT("pool_pot"), GoldenShotMessage, Frame)))
	{
		return false;
	}
	TOptional<TPtReply<FPtShotData>> ShotReply;
	FPtShoot Shoot;
	Shoot.V0 = 2.0;
	Shoot.Phi = 95.0;
	H.Link->Shoot(Shoot, [&](const TPtReply<FPtShotData>& Reply)
	{
		ShotReply = Reply;
		H.Events.Add(TEXT("reply:shoot"));
	});
	Sent = LastSent(*H.Net);
	TestEqual(TEXT("shoot sent"), Str(Sent, TEXT("type")), FString(TEXT("shoot")));
	TestEqual(TEXT("shoot id 3"), Int(Sent, TEXT("id")), 3ll);
	FPtState AfterShot;
	SampleBody(TEXT("state"), 1, AfterShot);
	H.Transport().Receive(PtProtocol::BuildAnswer(GoldenShotMessage, 3, 1));
	TestFalse(TEXT("no shot before its frame"), ShotReply.IsSet());
	H.Transport().ReceiveBinary(Frame);
	H.Transport().Receive(PtProtocol::Build(AfterShot));
	if (TestTrue(TEXT("shot answered"), ShotReply.IsSet() && ShotReply->IsOk()))
	{
		const FPtShotData& Shot = ShotReply->Value.GetValue();
		TestTrue(TEXT("trajectory parsed"), Shot.IsValid() && Shot.Trajectory->NumBalls() == 2 && Shot.Trajectory->FindBall(TEXT("1")) != INDEX_NONE);
		TestTrue(TEXT("pocketed flag"), Shot.IsValid() && Shot.Trajectory->IsPocketed(Shot.Trajectory->FindBall(TEXT("1"))));
		TestTrue(TEXT("cue and result"), Shot.Cue.IsSet() && Shot.Result.IsSet() && !Shot.bReplay);
	}
	TestTrue(TEXT("shot, then state"), H.Events == TArray<FString>{TEXT("reply:shoot"), TEXT("state")});
	TestEqual(TEXT("shot number after the shot"), H.Link->GetLastState().IsSet() ? H.Link->GetLastState()->ShotNumber : -1, 1);

	// place_cue_ball -> ack
	TOptional<TPtReply<FPtPlaceCueBallAck>> PlaceReply;
	FPtPlaceCueBall Place;
	Place.Pos = FPtVec2{0.5, 0.4};
	H.Link->PlaceCueBall(Place, [&PlaceReply](const TPtReply<FPtPlaceCueBallAck>& Reply) { PlaceReply = Reply; });
	TestEqual(TEXT("place_cue_ball id 4"), Int(LastSent(*H.Net), TEXT("id")), 4ll);
	FPtPlaceCueBallAck PlaceAck;
	SampleBody(TEXT("place_cue_ball_ack"), 0, PlaceAck);
	H.Transport().Receive(PtProtocol::BuildAnswer(PlaceAck, 4));
	TestTrue(TEXT("placed"), PlaceReply.IsSet() && PlaceReply->IsOk() && PlaceReply->Value->bOk && PlaceReply->Value->Pos.IsSet());

	// call_shot -> error answer
	TOptional<TPtReply<FPtCallShotAck>> CallReply;
	FPtCallShot Call;
	Call.Ball = TEXT("1");
	Call.Pocket = TEXT("lb");
	H.Link->CallShot(Call, [&CallReply](const TPtReply<FPtCallShotAck>& Reply) { CallReply = Reply; });
	FPtError Refusal;
	SampleBody(TEXT("error"), 0, Refusal);
	H.Transport().Receive(PtProtocol::BuildAnswer(Refusal, 5));
	TestTrue(TEXT("call refused with the server's code"), CallReply.IsSet() && !CallReply->IsOk() && CallReply->Error.Code == PtProtocol::ErrorCode::NotAllowed &&
		!CallReply->Error.Message.IsEmpty());

	// replay -> shot with replay: true
	TOptional<TPtReply<FPtShotData>> ReplayReply;
	H.Link->Replay(0, [&ReplayReply](const TPtReply<FPtShotData>& Reply) { ReplayReply = Reply; });
	Sent = LastSent(*H.Net);
	TestTrue(TEXT("replay sent"), Str(Sent, TEXT("type")) == TEXT("replay") && Int(Sent, TEXT("shot_index")) == 0 && Int(Sent, TEXT("id")) == 6);
	FPtShot Replayed = GoldenShotMessage;
	Replayed.bReplay = true;
	H.Transport().Receive(PtProtocol::BuildAnswer(Replayed, 6, 1));
	H.Transport().ReceiveBinary(Frame);
	TestTrue(TEXT("replayed"), ReplayReply.IsSet() && ReplayReply->IsOk() && ReplayReply->Value->bReplay);

	// Answers nobody waits for are dropped; error events go to OnError.
	H.Events.Reset();
	H.Transport().Receive(PtProtocol::BuildAnswer(PlaceAck, 99));
	FPtError Event;
	Event.Code = PtProtocol::ErrorCode::Internal;
	Event.Message = TEXT("test");
	H.Transport().Receive(PtProtocol::Build(Event));
	TestTrue(TEXT("only the error event"), H.Events == TArray<FString>{TEXT("error:internal")});
	TestEqual(TEXT("last error"), H.Link->GetLastError().Code, FString(PtProtocol::ErrorCode::Internal));

	// Not a protocol message: the link says bad_message.
	H.Transport().Receive(TEXT("this is not json"));
	Sent = LastSent(*H.Net);
	TestTrue(TEXT("bad_message sent"), Str(Sent, TEXT("type")) == TEXT("error") && Str(Sent, TEXT("code")) == TEXT("bad_message") && !Sent->HasField(TEXT("re")));

	// A wrong answer type, and a shot whose frame is broken.
	TOptional<TPtReply<FPtState>> WrongReply;
	H.Link->NewGame(NineBall, [&WrongReply](const TPtReply<FPtState>& Reply) { WrongReply = Reply; });
	H.Transport().Receive(PtProtocol::BuildAnswer(PlaceAck, Int(LastSent(*H.Net), TEXT("id"))));
	TestTrue(TEXT("ack for new_game is a bad answer"), WrongReply.IsSet() && WrongReply->Error.Code == PtLinkError::BadAnswer);
	TOptional<TPtReply<FPtShotData>> BrokenReply;
	H.Link->Shoot(Shoot, [&BrokenReply](const TPtReply<FPtShotData>& Reply) { BrokenReply = Reply; });
	H.Transport().Receive(PtProtocol::BuildAnswer(GoldenShotMessage, Int(LastSent(*H.Net), TEXT("id")), 1));
	H.Transport().ReceiveBinary(TArray<uint8>{1, 2, 3});
	TestTrue(TEXT("a broken frame is a bad answer"), BrokenReply.IsSet() && BrokenReply->Error.Code == PtLinkError::BadAnswer);

	// Timeout; the late answer is dropped.
	H.Link->SetRequestTimeout(1e-6);
	TOptional<TPtReply<FPtState>> SlowReply;
	H.Link->NewGame(NineBall, [&SlowReply](const TPtReply<FPtState>& Reply) { SlowReply = Reply; });
	const int64 SlowId = Int(LastSent(*H.Net), TEXT("id"));
	FPlatformProcess::Sleep(0.005f);
	H.Link->Tick();
	TestTrue(TEXT("timed out"), SlowReply.IsSet() && SlowReply->Error.Code == PtLinkError::Timeout);
	SlowReply.Reset();
	H.Transport().Receive(PtProtocol::BuildAnswer(Answer, SlowId));
	TestFalse(TEXT("late answer dropped"), SlowReply.IsSet());
	H.Link->SetRequestTimeout(600.0);

	// Disconnect: pending requests fail, the server is stopped, status Disconnected.
	TOptional<TPtReply<FPtShotData>> Orphan;
	H.Link->Shoot(Shoot, [&Orphan](const TPtReply<FPtShotData>& Reply) { Orphan = Reply; });
	FFakeTransport* Open = &H.Transport();
	H.Link->Disconnect();
	TestTrue(TEXT("transport closed"), Open->IsClosed());
	TestEqual(TEXT("server stopped"), H.Net->Stops, 1);
	TestFalse(TEXT("nothing inside Disconnect"), Orphan.IsSet());
	H.Link->Flush();
	TestTrue(TEXT("pending request failed"), Orphan.IsSet() && Orphan->Error.Code == PtLinkError::Disconnected);
	TestEqual(TEXT("disconnected"), H.Link->GetStatus(), EPtLinkStatus::Disconnected);
	TestEqual(TEXT("no quit in game mode"), H.Quits, 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtLinkResumeTest, "PoolToolUE.Link.Resume", PtTestFlags)

bool FPtLinkResumeTest::RunTest(const FString& Parameters)
{
	AddExpectedMessagePlain(TEXT("[Link] connection to ptserver lost"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 3);
	AddExpectedMessagePlain(TEXT("cannot resume session"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	AddExpectedMessagePlain(TEXT("to restore the connection failed"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 3);
	AddExpectedMessagePlain(TEXT("gave up after 3 attempts"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);

	FHarness H(EPtMode::Game);
	if (!H.ConnectThrough(*this, true))
	{
		return false;
	}
	FPtState Started;
	SampleBody(TEXT("state"), 0, Started);
	const FString SessionId = Started.Session.Get(FString());
	H.Link->NewGame(FPtNewGame(), [](const TPtReply<FPtState>&) {});
	H.Transport().Receive(PtProtocol::BuildAnswer(Started, 2));
	TestEqual(TEXT("session"), H.Link->GetSession().Get(FString()), SessionId);

	// The server crashes during a shot: --once ends the process, the connection breaks.
	TOptional<TPtReply<FPtShotData>> Lost;
	H.Link->Shoot(FPtShoot(), [&Lost](const TPtReply<FPtShotData>& Reply) { Lost = Reply; });
	H.Events.Reset();
	H.Server().End();
	H.Transport().Drop(TEXT("fake: crash"));
	TestTrue(TEXT("shot fails: disconnected"), Lost.IsSet() && Lost->Error.Code == PtLinkError::Disconnected);
	TestTrue(TEXT("status lost"), H.Statuses.Num() > 0 && H.Statuses.Last() == EPtLinkStatus::Lost);
	TestTrue(TEXT("error event"), H.Events.Contains(TEXT("error:disconnected")));
	TestTrue(TEXT("recovering"), H.Link->IsRecovering());
	TestEqual(TEXT("a new server"), H.Net->ServersStarted, 2);
	TOptional<TPtReply<FPtState>> WhileLost;
	H.Link->NewGame(FPtNewGame(), [&WhileLost](const TPtReply<FPtState>& Reply) { WhileLost = Reply; });
	H.Link->Tick(); // port line, open
	TestTrue(TEXT("requests fail while lost"), WhileLost.IsSet() && WhileLost->Error.Code == PtLinkError::NotConnected);
	if (!TestEqual(TEXT("second connection"), H.Net->Urls.Num(), 2))
	{
		return false;
	}
	H.Transport().Accept();
	TSharedPtr<FJsonObject> Hello = LastSent(*H.Net);
	TestEqual(TEXT("hello resumes the session"), Str(Hello, TEXT("session")), SessionId);
	TestEqual(TEXT("new connection, ids from 1"), Int(Hello, TEXT("id")), 1ll);
	FPtWelcome Resumed;
	FPtState ResumedState;
	SampleBody(TEXT("welcome"), 1, Resumed);
	SampleBody(TEXT("state"), 2, ResumedState);
	H.Events.Reset();
	H.Transport().Receive(PtProtocol::BuildAnswer(Resumed, 1));
	H.Transport().Receive(PtProtocol::Build(ResumedState));
	TestEqual(TEXT("connected again"), H.Link->GetStatus(), EPtLinkStatus::Connected);
	TestFalse(TEXT("not recovering"), H.Link->IsRecovering());
	TestTrue(TEXT("connected, then the resumed state"), H.Events == TArray<FString>{TEXT("status:2"), TEXT("state")});
	TestTrue(TEXT("resumed state"), H.States.Num() > 0 && H.States.Last().Resumed.Get(false) && H.States.Last().ShotNumber == 1);

	// The next server cannot resume it: OnError, then a plain hello on the same connection.
	H.Server().End();
	H.Transport().Drop();
	H.Link->Tick();
	H.Transport().Accept();
	TestEqual(TEXT("hello with the session again"), Str(LastSent(*H.Net), TEXT("session")), SessionId);
	FPtError NotFound;
	NotFound.Code = PtProtocol::ErrorCode::NotFound;
	NotFound.Message = TEXT("no such session");
	H.Events.Reset();
	H.Transport().Receive(PtProtocol::BuildAnswer(NotFound, 1));
	TestTrue(TEXT("resume failure reported"), H.Events.Contains(TEXT("error:not_found")));
	Hello = LastSent(*H.Net);
	TestTrue(TEXT("plain hello follows"), Str(Hello, TEXT("type")) == TEXT("hello") && Int(Hello, TEXT("id")) == 2 && !Hello->HasField(TEXT("session")));
	FPtWelcome Plain;
	SampleBody(TEXT("welcome"), 0, Plain);
	H.Transport().Receive(PtProtocol::BuildAnswer(Plain, 2));
	TestEqual(TEXT("connected without a game"), H.Link->GetStatus(), EPtLinkStatus::Connected);
	TestFalse(TEXT("session dropped"), H.Link->GetSession().IsSet());

	// No server can be started any more: three attempts, then Failed.
	H.Net->bFailStart = true;
	H.Server().End();
	H.Transport().Drop();
	for (int32 Tick = 0; Tick < 5; ++Tick)
	{
		H.Link->Tick();
	}
	TestEqual(TEXT("failed"), H.Link->GetStatus(), EPtLinkStatus::Failed);
	TestTrue(TEXT("why"), H.Link->GetLastError().Message.Contains(TEXT("gave up after 3 attempts")));
	TestEqual(TEXT("no quit in game mode"), H.Quits, 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtLinkViewerTest, "PoolToolUE.Link.Viewer", PtTestFlags)

bool FPtLinkViewerTest::RunTest(const FString& Parameters)
{
	AddExpectedMessagePlain(TEXT("no request 1 of the server waits"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	AddExpectedMessagePlain(TEXT("[Link] refusing render_frames"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	AddExpectedMessagePlain(TEXT("[Link] refusing show"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);

	FHarness H(EPtMode::Viewer, true);
	H.Link->OnShowRequest.Clear(); // the viewer binds later (when its world begins play)
	if (!H.ConnectThrough(*this, true))
	{
		return false;
	}
	TestEqual(TEXT("no server started"), H.Net->ServersStarted, 0);
	TestEqual(TEXT("connects to -PtServer"), H.Net->Urls[0], FString(TEXT("ws://127.0.0.1:50999")));
	TestEqual(TEXT("hello mode"), H.Net->Texts.Num() > 0 ? Str(PtTest::ParseJson(H.Net->Texts[0])->AsObject(), TEXT("mode")) : FString(), FString(TEXT("viewer")));

	TOptional<TPtReply<FPtState>> GameReply;
	H.Link->NewGame(FPtNewGame(), [&GameReply](const TPtReply<FPtState>& Reply) { GameReply = Reply; });
	H.Link->Flush();
	TestTrue(TEXT("no game requests in viewer mode"), GameReply.IsSet() && GameReply->Error.Code == PtProtocol::ErrorCode::NotAllowed);

	// show with two shots: held until the viewer listens
	FPtShow Show;
	FPtShot Pot;
	FPtShot Spin;
	TArray<uint8> PotFrame;
	TArray<uint8> SpinFrame;
	if (!TestTrue(TEXT("samples"), SampleBody(TEXT("show"), 0, Show) && Show.Shots.Num() == 2 && GoldenShot(TEXT("pool_pot"), Pot, PotFrame) &&
		GoldenShot(TEXT("threecushion_spin"), Spin, SpinFrame)))
	{
		return false;
	}
	H.Transport().Receive(PtProtocol::BuildRequest(Show, 1, 2));
	H.Transport().ReceiveBinary(PotFrame);
	H.Transport().ReceiveBinary(SpinFrame);
	H.Link->Tick();
	TestFalse(TEXT("held while nobody listens"), H.Events.ContainsByPredicate([](const FString& Event) { return Event.StartsWith(TEXT("show")); }));
	TOptional<int64> ShowId;
	TArray<FPtShotData> Shots;
	FString Title;
	H.Link->OnShowRequest.AddLambda([&](int64 Id, const FPtShow& Request, const TArray<FPtShotData>& InShots)
	{
		ShowId = Id;
		Shots = InShots;
		Title = Request.Title;
	});
	H.Link->Tick();
	TestEqual(TEXT("show delivered once bound"), ShowId.Get(-1), 1ll);
	TestEqual(TEXT("title"), Title, FString(TEXT("two shots")));
	TestTrue(TEXT("both shots with their frames"), Shots.Num() == 2 && Shots[0].IsValid() && Shots[1].IsValid() &&
		Shots[1].Trajectory->NumBalls() == 3 && Shots[0].Header.Table.IsSet() && Shots[0].Header.Balls.IsSet());

	H.Link->AnswerShow(1);
	TSharedPtr<FJsonObject> Ack = LastSent(*H.Net);
	TestTrue(TEXT("ack"), Str(Ack, TEXT("type")) == TEXT("ack") && Int(Ack, TEXT("re")) == 1 && Ack->Values.Num() == 2);
	const int32 SentBefore = H.Net->Texts.Num();
	H.Link->AnswerShow(1);
	TestEqual(TEXT("answered once"), H.Net->Texts.Num(), SentBefore);

	// render_frames is not for a viewer; a show with a frame missing is refused.
	FPtRenderFrames Render;
	SampleBody(TEXT("render_frames"), 0, Render);
	H.Transport().Receive(PtProtocol::BuildRequest(Render, 2, 1));
	H.Transport().ReceiveBinary(PotFrame);
	TestTrue(TEXT("render_frames refused"), Str(LastSent(*H.Net), TEXT("code")) == TEXT("not_allowed") && Int(LastSent(*H.Net), TEXT("re")) == 2);
	H.Transport().Receive(PtProtocol::BuildRequest(Show, 3, 1));
	H.Transport().ReceiveBinary(PotFrame);
	TestTrue(TEXT("show without its frames refused"), Str(LastSent(*H.Net), TEXT("code")) == TEXT("invalid_field") && Int(LastSent(*H.Net), TEXT("re")) == 3);

	// The script ends: the connection closes and Unreal quits.
	H.Transport().Drop(TEXT("fake: the script stopped the server"));
	TestEqual(TEXT("disconnected"), H.Link->GetStatus(), EPtLinkStatus::Disconnected);
	TestEqual(TEXT("quit"), H.Quits, 1);
	TestEqual(TEXT("no restart"), H.Net->TransportsMade, 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtLinkExportTest, "PoolToolUE.Link.Export", PtTestFlags)

bool FPtLinkExportTest::RunTest(const FString& Parameters)
{
	AddExpectedMessagePlain(TEXT("[Link] refusing show"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);

	FHarness H(EPtMode::Export, true);
	if (!H.ConnectThrough(*this, true))
	{
		return false;
	}
	FPtRenderFrames Render;
	TArray<uint8> Frame;
	FPtShot Pot;
	if (!TestTrue(TEXT("samples"), SampleBody(TEXT("render_frames"), 0, Render) && GoldenShot(TEXT("pool_pot"), Pot, Frame)))
	{
		return false;
	}
	TOptional<FPtRenderFrames> Got;
	TOptional<FPtShotData> GotShot;
	H.Link->OnRenderFramesRequest.AddLambda([&](int64 Id, const FPtRenderFrames& Request, const FPtShotData& Shot)
	{
		Got = Request;
		GotShot = Shot;
	});
	H.Transport().Receive(PtProtocol::BuildRequest(Render, 7, 1));
	H.Transport().ReceiveBinary(Frame);
	TestTrue(TEXT("render_frames delivered"), Got.IsSet() && Got->Width == Render.Width && Got->Height == Render.Height && GotShot.IsSet() && GotShot->IsValid());
	TestTrue(TEXT("event"), H.Events.Contains(TEXT("render:7")));

	// Two parts: two frames with more: true, then the last part without frames.
	TArray<TArray<uint8>> Images;
	Images.Add(TArray<uint8>{'P', 'T', 'I', 'M', 1});
	Images.Add(TArray<uint8>{'P', 'T', 'I', 'M', 2});
	const int32 Before = H.Net->Texts.Num();
	H.Link->AnswerRenderFrames(7, Images, true);
	H.Link->AnswerRenderFrames(7, TArray<TArray<uint8>>(), false);
	if (TestEqual(TEXT("four messages"), H.Net->Texts.Num() - Before, 4))
	{
		const TSharedPtr<FJsonObject> First = PtTest::ParseJson(H.Net->Texts[Before])->AsObject();
		bool bMore = false;
		TestTrue(TEXT("first part"), Str(First, TEXT("type")) == TEXT("frames") && Int(First, TEXT("re")) == 7 && Int(First, TEXT("count")) == 2 &&
			Int(First, TEXT("binary_follows")) == 2 && First->TryGetBoolField(TEXT("more"), bMore) && bMore && First->Values.Num() == 5);
		TestTrue(TEXT("frames as binary, in order"), H.Net->IsBinary[Before + 1] && H.Net->IsBinary[Before + 2] && H.Net->Binaries[Before + 1] == Images[0] &&
			H.Net->Binaries[Before + 2] == Images[1]);
		const TSharedPtr<FJsonObject> Last = PtTest::ParseJson(H.Net->Texts[Before + 3])->AsObject();
		TestTrue(TEXT("last part: no frames, no more, no binary_follows"),
			Str(Last, TEXT("type")) == TEXT("frames") && Int(Last, TEXT("re")) == 7 && Int(Last, TEXT("count")) == 0 && Last->Values.Num() == 3);
	}

	// An export that fails is answered with error.
	H.Transport().Receive(PtProtocol::BuildRequest(Render, 8, 1));
	H.Transport().ReceiveBinary(Frame);
	H.Link->AnswerError(8, PtProtocol::ErrorCode::Internal, TEXT("no GPU"));
	TSharedPtr<FJsonObject> Error = LastSent(*H.Net);
	TestTrue(TEXT("error answer"), Str(Error, TEXT("type")) == TEXT("error") && Int(Error, TEXT("re")) == 8 && Str(Error, TEXT("code")) == TEXT("internal"));

	// show is not for an exporter.
	FPtShow Show;
	SampleBody(TEXT("show"), 1, Show);
	H.Transport().Receive(PtProtocol::BuildRequest(Show, 9, Show.Shots.Num()));
	for (int32 Index = 0; Index < Show.Shots.Num(); ++Index)
	{
		H.Transport().ReceiveBinary(Frame);
	}
	TestTrue(TEXT("show refused"), Str(LastSent(*H.Net), TEXT("code")) == TEXT("not_allowed"));

	H.Transport().Drop();
	TestEqual(TEXT("quit when the connection closes"), H.Quits, 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtLinkFailuresTest, "PoolToolUE.Link.Failures", PtTestFlags)

bool FPtLinkFailuresTest::RunTest(const FString& Parameters)
{
	AddExpectedMessagePlain(TEXT("[Link] no PTSERVER_PORT= line"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	AddExpectedMessagePlain(TEXT("[Link] ptserver exited (code 3) before its PTSERVER_PORT= line"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	AddExpectedMessagePlain(TEXT("[Link] fake: the server cannot start"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	AddExpectedMessagePlain(TEXT("[Link] ptserver refused hello"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	AddExpectedMessagePlain(TEXT("[Link] viewer mode connects to -PtServer"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	AddExpectedMessagePlain(TEXT("[Link] cannot connect: refused"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);

	{
		// No port line in time.
		FHarness H(EPtMode::Game);
		H.Net->bWithholdPort = true;
		FPtServerLaunch Launch;
		Launch.Python = TEXT("fake-python");
		Launch.PortTimeoutSeconds = 0.0;
		H.Link->SetServerLaunch(Launch);
		H.Link->Connect(H.Options);
		FPlatformProcess::Sleep(0.002f);
		H.Link->Tick();
		TestEqual(TEXT("port timeout: failed"), H.Link->GetStatus(), EPtLinkStatus::Failed);
		TestEqual(TEXT("port timeout: code"), H.Link->GetLastError().Code, FString(PtLinkError::Timeout));
		TestEqual(TEXT("port timeout: server killed"), H.Net->Kills, 1);
		TestTrue(TEXT("port timeout: error event"), H.Events.Contains(TEXT("error:timeout")));
	}
	{
		// The server exits before its port line (an import error, say).
		FHarness H(EPtMode::Game);
		H.Net->bExitAtOnce = true;
		H.Link->Connect(H.Options);
		H.Link->Tick();
		TestEqual(TEXT("early exit: failed"), H.Link->GetStatus(), EPtLinkStatus::Failed);
		TestTrue(TEXT("early exit: the server's last words"), H.Link->GetLastError().Message.Contains(TEXT("fake: last words")));
	}
	{
		// No Python.
		FHarness H(EPtMode::Game);
		H.Net->bFailStart = true;
		H.Link->Connect(H.Options);
		TestEqual(TEXT("cannot start: failed"), H.Link->GetStatus(), EPtLinkStatus::Failed);
		TestTrue(TEXT("cannot start: no event inside Connect"), H.Events.Num() == 0);
		H.Link->Flush();
		TestTrue(TEXT("cannot start: events"), H.Events == TArray<FString>{TEXT("status:1"), TEXT("status:4"), TEXT("error:not_connected")});

		// Connect again on the failed link (C9's StartGame after the server died): straight to
		// Connecting, with no Disconnected in between (E1.3), and on to Connected.
		H.Net->bFailStart = false;
		H.Statuses.Reset();
		H.Link->Connect(H.Options);
		H.Link->Flush();
		TestTrue(TEXT("again after failed: Connecting only"), H.Statuses == TArray<EPtLinkStatus>{EPtLinkStatus::Connecting});
		H.Link->Disconnect();
		H.Link->Flush();
		H.Statuses.Reset();
		if (H.ConnectThrough(*this, true)) // from Disconnected, the same
		{
			H.Link->Flush();
			TestTrue(TEXT("after disconnect: Connecting, Connected"),
				H.Statuses == TArray<EPtLinkStatus>{EPtLinkStatus::Connecting, EPtLinkStatus::Connected});
		}
	}
	{
		// Protocol mismatch.
		FHarness H(EPtMode::Game);
		H.Link->Connect(H.Options);
		H.Link->Tick();
		H.Transport().Accept();
		FPtError Mismatch;
		Mismatch.Code = PtProtocol::ErrorCode::ProtocolMismatch;
		Mismatch.Message = TEXT("server speaks protocol 2, client 1");
		H.Transport().Receive(PtProtocol::BuildAnswer(Mismatch, 1));
		TestEqual(TEXT("mismatch: failed"), H.Link->GetStatus(), EPtLinkStatus::Failed);
		TestEqual(TEXT("mismatch: code"), H.Link->GetLastError().Code, FString(PtProtocol::ErrorCode::ProtocolMismatch));
	}
	{
		// Viewer mode needs -PtServer, and quits when it cannot connect.
		FHarness H(EPtMode::Viewer);
		H.Link->Connect(H.Options);
		H.Link->Flush();
		TestEqual(TEXT("viewer without url: failed"), H.Link->GetStatus(), EPtLinkStatus::Failed);
		TestEqual(TEXT("viewer without url: quit"), H.Quits, 1);
		FHarness Refused(EPtMode::Export, true);
		Refused.Link->Connect(Refused.Options);
		Refused.Transport().Drop(TEXT("cannot connect: refused"));
		TestEqual(TEXT("export refused: failed"), Refused.Link->GetStatus(), EPtLinkStatus::Failed);
		TestEqual(TEXT("export refused: quit"), Refused.Quits, 1);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtLinkServerProcessTest, "PoolToolUE.Link.ServerProcess", PtTestFlags)

bool FPtLinkServerProcessTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("port line"), FPtServerProcess::ParsePortLine(TEXT("PTSERVER_PORT=50123")).Get(-1), 50123);
	TestEqual(TEXT("port line with CR"), FPtServerProcess::ParsePortLine(TEXT("PTSERVER_PORT=8\r")).Get(-1), 8);
	for (const TCHAR* Bad : {TEXT("PTSERVER_PORT="), TEXT("PTSERVER_PORT=0"), TEXT("PTSERVER_PORT=70000"), TEXT("PTSERVER_PORT=12a"),
		TEXT("ptserver_port=1"), TEXT("listening on 1"), TEXT("PTSERVER_PORT=-5")})
	{
		TestFalse(FString::Printf(TEXT("not a port line: %s"), Bad), FPtServerProcess::ParsePortLine(Bad).IsSet());
	}

	FPtServerLaunch Launch;
	Launch.Python = TEXT("C:/x/python.exe");
	Launch.LogFile = TEXT("C:\\logs\\ptserver.log");
	Launch.NumbaCacheDir = TEXT("C:/Users/me/AppData/Local/pt/nc/");
	Launch.SessionDir = FString(TEXT("D:/saves with space/sessions"));
	TestEqual(TEXT("arguments"), Launch.BuildArguments(),
		FString(TEXT("-m ptserver --once --log-file \"C:/logs/ptserver.log\" --numba-cache-dir \"C:/Users/me/AppData/Local/pt/nc\" ")
			TEXT("--session-dir \"D:/saves with space/sessions\"")));
	Launch.SessionDir = FString();
	Launch.LogFile.Reset();
	Launch.NumbaCacheDir.Reset();
	Launch.bWarmup = false;
	TestEqual(TEXT("saving off, no warm-up"), Launch.BuildArguments(), FString(TEXT("-m ptserver --once --session-dir \"\" --no-warmup")));

	const FPtServerLaunch Game = FPtServerLaunch::FromRuntimePaths();
	TestFalse(TEXT("runtime paths: python"), Game.Python.IsEmpty());
	TestTrue(TEXT("runtime paths: session dir"), Game.SessionDir.IsSet() && !Game.SessionDir->IsEmpty());
	TestTrue(TEXT("runtime paths: numba cache dir at most 99 characters"), !Game.NumbaCacheDir.IsEmpty() && FPaths::ConvertRelativePathToFull(Game.NumbaCacheDir).Len() <= 99);
	TestTrue(TEXT("runtime paths: log file"), !Game.LogFile.IsEmpty());
	TestTrue(TEXT("runtime paths: PYTHONPATH"), Game.Environment.Contains(TEXT("PYTHONPATH")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtLinkSubsystemTest, "PoolToolUE.Link.Subsystem", PtTestFlags)

bool FPtLinkSubsystemTest::RunTest(const FString& Parameters)
{
	const TSharedPtr<IPtLink> WebSocket = PtCreateWebSocketLink();
	if (!TestTrue(TEXT("the WebSocket link exists"), WebSocket.IsValid()))
	{
		return false;
	}
	TestEqual(TEXT("its name"), WebSocket->GetName(), FString(TEXT("websocket")));
	TestEqual(TEXT("not connected"), WebSocket->GetStatus(), EPtLinkStatus::Disconnected);

	// A game instance without a world: the subsystem's outer, not initialized (so it connects nothing).
	UGameInstance* GameInstance = NewObject<UGameInstance>(GetTransientPackage());
	UPtLinkSubsystem* Subsystem = NewObject<UPtLinkSubsystem>(GameInstance);
	TSharedRef<FPtMockLink> Mock = MakeShared<FPtMockLink>();
	Mock->SetAutoFlush(false);
	Mock->Connect(FPtLinkOptions());
	Mock->Flush();
	Subsystem->SetLink(Mock);
	TestTrue(TEXT("mock"), Subsystem->IsMock());
	TestTrue(TEXT("GetLink"), &Subsystem->GetLink() == &Mock.Get());
	Subsystem->SetLink(WebSocket.ToSharedRef());
	TestFalse(TEXT("websocket is no mock"), Subsystem->IsMock());
	TestTrue(TEXT("GetLinkRef"), Subsystem->GetLinkRef() == WebSocket.ToSharedRef());
	Mock->Flush();
	TestEqual(TEXT("the old link was disconnected"), Mock->GetStatus(), EPtLinkStatus::Disconnected);
	TestTrue(TEXT("no subsystem without a world"), UPtLinkSubsystem::Get(Subsystem) == nullptr);
	TestTrue(TEXT("none for null"), UPtLinkSubsystem::Get(nullptr) == nullptr);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtLinkTransportChunksTest, "PoolToolUE.Link.Transport.Chunks", PtTestFlags)

bool FPtLinkTransportChunksTest::RunTest(const FString& Parameters)
{
	// Wave E (E3.3): the engine hands a frame over in chunks of up to 64 KB with the bytes still
	// to come; the transport joins them into one message. Only the real-server tests reached
	// this before, and they are skipped without Python.
	AddExpectedMessagePlain(TEXT("[Link] a message exceeds 1000 bytes"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TArray<uint8> Message;
	Message.SetNumUninitialized(150000);
	for (int32 Index = 0; Index < Message.Num(); ++Index)
	{
		Message[Index] = static_cast<uint8>((Index * 131) ^ (Index >> 7));
	}
	{
		FPtWebSocketTransport Transport;
		TArray<TArray<uint8>> Received;
		Transport.OnMessage = [&Received](TArray<uint8>&& Bytes) { Received.Add(MoveTemp(Bytes)); };
		const uint8* Data = Message.GetData();
		Transport.ReceiveRawForTests(Data, 65536, Message.Num() - 65536);
		Transport.ReceiveRawForTests(Data + 65536, 65536, Message.Num() - 131072);
		TestEqual(TEXT("nothing before the last chunk"), Received.Num(), 0);
		Transport.ReceiveRawForTests(Data + 131072, Message.Num() - 131072, 0);
		if (TestEqual(TEXT("one message from three chunks"), Received.Num(), 1))
		{
			TestTrue(TEXT("byte for byte"), Received[0] == Message);
		}

		// A frame that ends with an empty chunk, then a short one in one chunk.
		Transport.ReceiveRawForTests(Data, 100, 1);
		Transport.ReceiveRawForTests(nullptr, 0, 0);
		Transport.ReceiveRawForTests(Data + 100, 7, 0);
		if (TestEqual(TEXT("two more messages"), Received.Num(), 3))
		{
			TestTrue(TEXT("ended by the empty chunk"), Received[1] == TArray<uint8>(Data, 100));
			TestTrue(TEXT("the next one starts fresh"), Received[2] == TArray<uint8>(Data + 100, 7));
		}
	}
	{
		// Larger than the limit: the connection closes and says why.
		FPtWebSocketTransport Transport;
		Transport.SetMaxMessageBytesForTests(1000);
		int32 Messages = 0;
		FString Why;
		Transport.OnMessage = [&Messages](TArray<uint8>&&) { ++Messages; };
		Transport.OnClosed = [&Why](const FString& Reason) { Why = Reason; };
		Transport.ReceiveRawForTests(Message.GetData(), 600, 401);
		Transport.ReceiveRawForTests(Message.GetData() + 600, 401, 0);
		TestEqual(TEXT("too large: no message"), Messages, 0);
		TestTrue(TEXT("too large: closed with the reason"), Why.Contains(TEXT("too large")));
		Transport.ReceiveRawForTests(Message.GetData(), 10, 0);
		TestEqual(TEXT("nothing after the close"), Messages, 0);
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
