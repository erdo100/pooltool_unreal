// Call shot and pick ball tests (owner: C12). Headless: FPtMockLink for the server, a
// state from its canned games, FPtTestWorld for the world. No assets, no GPU.

#include "Core/Tests/PtTestUtils.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "CallShot/PtCallShotMarker.h"
#include "CallShot/PtCallShotSubsystem.h"
#include "Core/PtUnits.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Input/PtInputSubsystem.h"
#include "Mock/PtMockLink.h"

namespace PtCallShotTestDetail
{
	/** A connected mock link with a running game of this type; OutState is the new_game answer. */
	TSharedPtr<FPtMockLink> StartGame(const FString& GameType, FPtState& OutState, FString& OutError)
	{
		TSharedRef<FPtMockLink> Link = MakeShared<FPtMockLink>();
		Link->SetAutoFlush(false);
		Link->Connect(FPtLinkOptions());
		Link->Flush();
		FPtNewGame Request;
		Request.GameType = GameType;
		TOptional<TPtReply<FPtState>> Reply;
		Link->NewGame(Request, [&Reply](const TPtReply<FPtState>& InReply) { Reply = InReply; });
		Link->Flush();
		if (!Reply.IsSet() || !Reply->IsOk())
		{
			OutError = TEXT("new_game failed");
			return nullptr;
		}
		OutState = Reply->Value.GetValue();
		return Link;
	}

	const FPtBall* FindBall(const FPtState& State, const FString& Id)
	{
		return State.Balls.FindByPredicate([&Id](const FPtBall& Ball) { return Ball.Id == Id; });
	}

	FVector BallPoint(const FPtState& State, const FString& Id, double OffsetCm = 0.0)
	{
		const FPtBall* Ball = FindBall(State, Id);
		return Ball ? PtUnits::ToUnrealLocation(Ball->Pos) + FVector(OffsetCm, 0.0, 0.0) : FVector::ZeroVector;
	}

	FVector PocketPoint(const FPtState& State, const FString& Id)
	{
		for (const FPtPocket& Pocket : State.Table->Pockets)
		{
			if (Pocket.Id == Id)
			{
				FVector Point = PtUnits::ToUnrealLocation(Pocket.Center);
				Point.Z = 0.0;
				return Point;
			}
		}
		return FVector::ZeroVector;
	}

	/** A state of the three-cushion game where white and yellow may be struck, red not. */
	FPtState PickState(FString& OutError, TSharedPtr<FPtMockLink>& OutLink)
	{
		FPtState State;
		OutLink = StartGame(TEXT("THREECUSHION"), State, OutError);
		State.Cueable = TArray<FString>{TEXT("white"), TEXT("yellow")};
		return State;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtCallShotPickBallTest, "PoolToolUE.CallShot.PickBall", PtTestFlags)

bool FPtCallShotPickBallTest::RunTest(const FString& Parameters)
{
	using namespace PtCallShotTestDetail;
	FString Error;
	TSharedPtr<FPtMockLink> Link;
	const FPtState State = PickState(Error, Link);
	if (!TestNotNull(TEXT("game ") + Error, Link.Get()))
	{
		return false;
	}
	TestTrue(TEXT("three balls"), State.Balls.Num() == 3);

	FPtTestWorld TestWorld;
	UPtCallShotSubsystem* CallShot = TestWorld.Get()->GetSubsystem<UPtCallShotSubsystem>();
	TArray<FString> Picked;
	CallShot->OnPicked.AddLambda([&Picked](const FString& Ball) { Picked.Add(Ball); });

	TestFalse(TEXT("inactive at first"), CallShot->IsActive());
	CallShot->BeginPickBall(State);
	TestTrue(TEXT("active"), CallShot->IsActive());
	TestEqual(TEXT("stage"), CallShot->GetStage(), EPtCallShotStage::PickBall);
	TestTrue(TEXT("candidates are the cueable balls"), CallShot->GetCandidateBalls() == TArray<FString>({TEXT("white"), TEXT("yellow")}));
	APtCallShotMarker* Marker = CallShot->GetMarker();
	if (TestNotNull(TEXT("marker"), Marker))
	{
		TestEqual(TEXT("one ring per candidate"), Marker->GetNumRings(), 2);
	}

	// Under the pointer: a cueable ball; not a ball that may not be struck; nothing far away.
	CallShot->HoverAt(BallPoint(State, TEXT("yellow"), 1.0));
	TestEqual(TEXT("hover yellow"), CallShot->GetHoveredBall(), FString(TEXT("yellow")));
	CallShot->HoverAt(BallPoint(State, TEXT("red")));
	TestEqual(TEXT("red is not cueable"), CallShot->GetHoveredBall(), FString());
	CallShot->HoverAt(BallPoint(State, TEXT("white"), 40.0));
	TestEqual(TEXT("nothing far from a ball"), CallShot->GetHoveredBall(), FString());

	// Confirm without anything under the pointer does nothing.
	CallShot->Confirm();
	TestTrue(TEXT("still active"), CallShot->IsActive());
	TestEqual(TEXT("nothing picked"), Picked.Num(), 0);

	CallShot->HoverAt(BallPoint(State, TEXT("white")));
	TestEqual(TEXT("hover white"), CallShot->GetHoveredBall(), FString(TEXT("white")));
	if (Marker != nullptr)
	{
		// The hovered ring is thicker and orange; the other stays a thin blue ring.
		const FPtMarkerRing& First = Marker->GetRings()[0];
		const FPtMarkerRing& Second = Marker->GetRings()[1];
		TestTrue(TEXT("hover ring is thicker"), (First.OuterRadius - First.InnerRadius) > (Second.OuterRadius - Second.InnerRadius));
		TestTrue(TEXT("hover and candidate differ in colour"), First.Color != Second.Color);
	}
	CallShot->Confirm();
	TestTrue(TEXT("picked white"), Picked == TArray<FString>({TEXT("white")}));
	TestFalse(TEXT("ended after the pick"), CallShot->IsActive());
	TestTrue(TEXT("marker removed"), CallShot->GetMarker() == nullptr);

	// cueable null: every ball on the table can be struck.
	FPtState All = State;
	All.Cueable.Reset();
	All.Balls[2].bOnTable = false;
	CallShot->BeginPickBall(All);
	TestEqual(TEXT("candidates: all balls on the table"), CallShot->GetCandidateBalls().Num(), 2);
	CallShot->End();
	TestFalse(TEXT("ended"), CallShot->IsActive());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtCallShotCallTest, "PoolToolUE.CallShot.Call", PtTestFlags)

bool FPtCallShotCallTest::RunTest(const FString& Parameters)
{
	using namespace PtCallShotTestDetail;
	FString Error;
	FPtState State;
	TSharedPtr<FPtMockLink> Link = StartGame(TEXT("EIGHTBALL"), State, Error);
	if (!TestNotNull(TEXT("game ") + Error, Link.Get()) || !TestTrue(TEXT("pockets"), State.Table.IsSet() && State.Table->Pockets.Num() == 6))
	{
		return false;
	}
	Link->SetCallShotRequired(true);
	Link->Flush();
	State.bCallShot = true;
	TestTrue(TEXT("legal targets"), State.LegalTargets == TArray<FString>({TEXT("1")}));

	FPtTestWorld TestWorld;
	UPtCallShotSubsystem* CallShot = TestWorld.Get()->GetSubsystem<UPtCallShotSubsystem>();
	CallShot->SetLinkForTests(Link);
	TArray<TPair<FString, FString>> Called;
	CallShot->OnCalled.AddLambda([&Called](const FString& Ball, const FString& Pocket) { Called.Add({Ball, Pocket}); });

	CallShot->BeginCallShot(State);
	TestEqual(TEXT("stage ball"), CallShot->GetStage(), EPtCallShotStage::Ball);
	TestTrue(TEXT("only the legal target"), CallShot->GetCandidateBalls() == TArray<FString>({TEXT("1")}));
	TestEqual(TEXT("six pockets"), CallShot->GetPockets().Num(), 6);

	CallShot->HoverAt(BallPoint(State, TEXT("cue")));
	TestEqual(TEXT("the cue ball is no target"), CallShot->GetHoveredBall(), FString());
	CallShot->Confirm();
	TestEqual(TEXT("still choosing the ball"), CallShot->GetStage(), EPtCallShotStage::Ball);

	CallShot->HoverAt(BallPoint(State, TEXT("1")));
	CallShot->Confirm();
	TestEqual(TEXT("stage pocket"), CallShot->GetStage(), EPtCallShotStage::Pocket);
	TestEqual(TEXT("ball chosen"), CallShot->GetSelectedBall(), FString(TEXT("1")));
	// Marker: the chosen ball (a double ring) and six pockets.
	TestEqual(TEXT("rings: 2 for the ball, 6 pockets"), CallShot->GetMarker() ? CallShot->GetMarker()->GetNumRings() : -1, 8);

	CallShot->HoverAt(BallPoint(State, TEXT("1")));
	CallShot->Confirm();
	TestEqual(TEXT("a ball is no pocket"), CallShot->GetStage(), EPtCallShotStage::Pocket);

	// A pocket cannot be taken by pointing next to it (far away) but by pointing near its centre.
	CallShot->HoverAt(FVector(State.Table->L * 50.0, State.Table->W * 50.0, 0.0)); // the middle of the cloth
	TestEqual(TEXT("far from every pocket"), CallShot->GetHoveredPocket(), FString());
	CallShot->HoverAt(PocketPoint(State, TEXT("rt")) + FVector(0.5, -0.5, 0.0));
	TestEqual(TEXT("hover rt"), CallShot->GetHoveredPocket(), FString(TEXT("rt")));

	CallShot->Confirm();
	TestEqual(TEXT("waiting for the answer"), CallShot->GetStage(), EPtCallShotStage::Waiting);
	TestEqual(TEXT("no answer inside the call"), Called.Num(), 0);
	CallShot->HoverAt(PocketPoint(State, TEXT("lb")));
	CallShot->Confirm();
	TestEqual(TEXT("input is ignored while waiting"), CallShot->GetStage(), EPtCallShotStage::Waiting);

	Link->Flush();
	TestEqual(TEXT("called"), Called.Num(), 1);
	if (Called.Num() == 1)
	{
		TestEqual(TEXT("called ball"), Called[0].Key, FString(TEXT("1")));
		TestEqual(TEXT("called pocket"), Called[0].Value, FString(TEXT("rt")));
	}
	TestFalse(TEXT("ended after the call"), CallShot->IsActive());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtCallShotRejectedTest, "PoolToolUE.CallShot.Rejected", PtTestFlags)

bool FPtCallShotRejectedTest::RunTest(const FString& Parameters)
{
	using namespace PtCallShotTestDetail;
	FString Error;
	FPtState State;
	TSharedPtr<FPtMockLink> Link = StartGame(TEXT("EIGHTBALL"), State, Error);
	if (!TestNotNull(TEXT("game ") + Error, Link.Get()))
	{
		return false;
	}
	Link->SetCallShotRequired(true);
	Link->Flush();
	State.bCallShot = true;
	// A state that offers the cue ball as target, which the server refuses.
	State.LegalTargets.Add(TEXT("cue"));

	FPtTestWorld TestWorld;
	UPtCallShotSubsystem* CallShot = TestWorld.Get()->GetSubsystem<UPtCallShotSubsystem>();
	CallShot->SetLinkForTests(Link);
	int32 Called = 0;
	TArray<FString> Rejections;
	CallShot->OnCalled.AddLambda([&Called](const FString&, const FString&) { ++Called; });
	CallShot->OnRejected.AddLambda([&Rejections](const FString& Reason) { Rejections.Add(Reason); });

	auto Choose = [&](const FString& Ball)
	{
		CallShot->HoverAt(BallPoint(State, Ball));
		CallShot->Confirm();
		CallShot->HoverAt(PocketPoint(State, TEXT("lt")));
		CallShot->Confirm();
	};

	CallShot->BeginCallShot(State);
	Choose(TEXT("cue"));
	Link->Flush();
	TestEqual(TEXT("not called"), Called, 0);
	TestEqual(TEXT("one rejection"), Rejections.Num(), 1);
	TestTrue(TEXT("reason from the server"), Rejections.Num() == 1 && Rejections[0].Contains(TEXT("legal")));
	TestEqual(TEXT("last rejection kept"), CallShot->GetLastRejection(), Rejections.IsEmpty() ? FString() : Rejections[0]);
	TestTrue(TEXT("still active"), CallShot->IsActive());
	TestEqual(TEXT("choosing the ball again"), CallShot->GetStage(), EPtCallShotStage::Ball);
	TestEqual(TEXT("choice cleared"), CallShot->GetSelectedBall(), FString());

	// A failed request (error answer) is a rejection too, and the next try goes through.
	Link->FailNextRequest(PtProtocol::ErrorCode::NotAllowed, TEXT("this shot needs no call"));
	Choose(TEXT("1"));
	Link->Flush();
	TestEqual(TEXT("second rejection"), Rejections.Num(), 2);
	TestTrue(TEXT("error message as reason"), Rejections.Num() == 2 && Rejections[1].Contains(TEXT("needs no call")));
	Choose(TEXT("1"));
	Link->Flush();
	TestEqual(TEXT("called at last"), Called, 1);
	TestFalse(TEXT("ended"), CallShot->IsActive());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtCallShotInputTest, "PoolToolUE.CallShot.Input", PtTestFlags)

bool FPtCallShotInputTest::RunTest(const FString& Parameters)
{
	using namespace PtCallShotTestDetail;
	FString Error;
	FPtState State;
	TSharedPtr<FPtMockLink> Link = StartGame(TEXT("EIGHTBALL"), State, Error);
	if (!TestNotNull(TEXT("game ") + Error, Link.Get()))
	{
		return false;
	}
	Link->SetCallShotRequired(true);
	Link->Flush();
	State.bCallShot = true;

	FPtTestWorld TestWorld;
	UPtCallShotSubsystem* CallShot = TestWorld.Get()->GetSubsystem<UPtCallShotSubsystem>();
	UPtInputSubsystem* Input = TestWorld.Get()->GetSubsystem<UPtInputSubsystem>();
	CallShot->SetLinkForTests(Link);
	int32 Called = 0;
	CallShot->OnCalled.AddLambda([&Called](const FString&, const FString&) { ++Called; });

	// Before Begin the pointer events do nothing.
	Input->OnPointerMoved.Broadcast(BallPoint(State, TEXT("1")));
	TestEqual(TEXT("not listening before begin"), CallShot->GetHoveredBall(), FString());

	CallShot->BeginCallShot(State);
	Input->OnPointerMoved.Broadcast(BallPoint(State, TEXT("1")));
	TestEqual(TEXT("pointer moves the hover"), CallShot->GetHoveredBall(), FString(TEXT("1")));
	Input->OnConfirm.Broadcast();
	TestEqual(TEXT("confirm takes the ball"), CallShot->GetStage(), EPtCallShotStage::Pocket);
	Input->OnCancel.Broadcast();
	TestEqual(TEXT("cancel steps back to the ball"), CallShot->GetStage(), EPtCallShotStage::Ball);
	TestEqual(TEXT("the choice is gone"), CallShot->GetSelectedBall(), FString());
	Input->OnCancel.Broadcast();
	TestTrue(TEXT("cancel in the ball choice leaves the phase to C9"), CallShot->IsActive());

	Input->OnPointerMoved.Broadcast(BallPoint(State, TEXT("1")));
	Input->OnConfirm.Broadcast();
	Input->OnPointerMoved.Broadcast(PocketPoint(State, TEXT("lc")));
	Input->OnConfirm.Broadcast();
	Link->Flush();
	TestEqual(TEXT("called through the input events"), Called, 1);

	// Ended: no longer listening, and a late answer after End is ignored.
	Input->OnPointerMoved.Broadcast(BallPoint(State, TEXT("1")));
	TestEqual(TEXT("not listening after the end"), CallShot->GetHoveredBall(), FString());

	CallShot->BeginCallShot(State);
	CallShot->HoverAt(BallPoint(State, TEXT("1")));
	CallShot->Confirm();
	CallShot->HoverAt(PocketPoint(State, TEXT("lc")));
	CallShot->Confirm();
	CallShot->End();
	Link->Flush();
	TestEqual(TEXT("an answer after End is ignored"), Called, 1);
	TestFalse(TEXT("inactive"), CallShot->IsActive());

	// A second Begin replaces the first without leaving a second marker behind.
	CallShot->BeginCallShot(State);
	CallShot->BeginCallShot(State);
	int32 Markers = 0;
	for (TActorIterator<APtCallShotMarker> It(TestWorld.Get()); It; ++It)
	{
		if (!It->IsActorBeingDestroyed())
		{
			++Markers;
		}
	}
	TestEqual(TEXT("one marker"), Markers, 1);
	CallShot->End();
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
