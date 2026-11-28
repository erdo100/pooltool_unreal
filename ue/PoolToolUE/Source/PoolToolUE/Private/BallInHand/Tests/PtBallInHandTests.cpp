// Owner: C11 (ball in hand). Tests with FPtMockLink::SetBallInHand in a test world: the
// area rules against ptserver's, the kitchen (BEHIND_LINE), anywhere, the D (SEMICIRCLE),
// a spot blocked by another ball, the server refusing a spot, and C8's pointer and confirm
// bound only while a turn is active.

#include "Core/Tests/PtTestUtils.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "BallInHand/PtBallInHandArea.h"
#include "BallInHand/PtBallInHandMarker.h"
#include "BallInHand/PtBallInHandSubsystem.h"
#include "Core/PtUnits.h"
#include "Engine/World.h"
#include "Input/PtInputSubsystem.h"
#include "Mock/PtMockLink.h"
#include "Table/PtBallActor.h"
#include "Table/PtTableSubsystem.h"

namespace PtBallInHandTestDetail
{
	/** A pointer on the cloth at pooltool's (X, Y). */
	FVector At(double X, double Y)
	{
		return PtUnits::ToUnrealLocation(FPtVec2{X, Y}, 0.0);
	}

	bool Near(const FPtVec2& A, double X, double Y, double Tolerance = 1e-9)
	{
		return FMath::Abs(A.X - X) <= Tolerance && FMath::Abs(A.Y - Y) <= Tolerance;
	}

	/** A test world with the mock link, the table and balls of a game type, and ball in hand. */
	struct FHandScene
	{
		FPtTestWorld TestWorld;
		TSharedRef<FPtMockLink> Link = MakeShared<FPtMockLink>();
		UPtBallInHandSubsystem* Hand = nullptr;
		UPtTableSubsystem* Tables = nullptr;
		UPtInputSubsystem* Input = nullptr;
		FPtTableGeometry Table;
		/** The state event that reports ball in hand (it carries no table, like a real one after a shot). */
		FPtState State;
		TArray<FPtPlaceCueBallAck> Placed;
		int32 Finished = 0;
		TArray<FPtBallInHandSpot> Spots;

		FHandScene() = default;
		FHandScene(const FHandScene&) = delete;
		FHandScene& operator=(const FHandScene&) = delete;

		bool Start(FAutomationTestBase& Test, const FString& GameType, const FString& Mode)
		{
			Link->SetAutoFlush(false);
			Link->Connect(FPtLinkOptions());
			Link->Flush();
			FPtNewGame Request;
			Request.GameType = GameType;
			TOptional<FPtState> Started;
			Link->NewGame(Request, [&Started](const TPtReply<FPtState>& Reply)
			{
				if (Reply.IsOk())
				{
					Started = Reply.Value;
				}
			});
			Link->Flush();
			if (!Test.TestTrue(GameType + TEXT(": new game with table"), Started.IsSet() && Started->Table.IsSet()))
			{
				return false;
			}
			Table = Started->Table.GetValue();
			UWorld* World = TestWorld.Get();
			Hand = World->GetSubsystem<UPtBallInHandSubsystem>();
			Tables = World->GetSubsystem<UPtTableSubsystem>();
			Input = World->GetSubsystem<UPtInputSubsystem>();
			if (!Test.TestTrue(TEXT("subsystems"), Hand != nullptr && Tables != nullptr && Input != nullptr))
			{
				return false;
			}
			Tables->SpawnTable(Started->TableName, Table);
			Tables->SyncBalls(Started->Balls);
			Link->SetBallInHand(Mode);
			Link->Flush();
			State = Link->GetLastState().GetValue();
			Hand->SetLink(Link);
			Hand->OnPlaced.AddLambda([this](const FPtPlaceCueBallAck& Ack) { Placed.Add(Ack); });
			Hand->OnFinished.AddLambda([this] { ++Finished; });
			Hand->OnSpotChanged.AddLambda([this](const FPtBallInHandSpot& Spot) { Spots.Add(Spot); });
			return Test.TestEqual(*(GameType + TEXT(": the state reports ball in hand")), State.BallInHand, Mode) &&
				Test.TestFalse(TEXT("the state event has no table"), State.Table.IsSet());
		}

		double Radius(const FString& Id) const
		{
			return PtBallInHand::BallRadius(State, Id);
		}

		/** Where the state has a ball (the fixtures hold float32 values, so never a round number). */
		FPtVec2 StatePoint(const FString& Id) const
		{
			const FPtBall* Ball = PtBallInHand::FindBall(State, Id);
			return Ball != nullptr ? FPtVec2{Ball->Pos.X, Ball->Pos.Y} : FPtVec2{-1.0, -1.0};
		}

		/** Where the ball actor of C3 stands, in pooltool's table point. */
		FPtVec2 ActorPoint(const FString& Id) const
		{
			const APtBallActor* Actor = Tables->FindBall(Id);
			return Actor != nullptr ? PtUnits::ToPooltoolTablePoint(Actor->GetActorLocation()) : FPtVec2{-1.0, -1.0};
		}

		/** The server's position of a ball: the mock sends its own state with the next state event. */
		FPtVec2 ServerPoint(const FString& Id) const
		{
			Link->SetCallShotRequired(false);
			Link->Flush();
			const FPtBall* Ball = PtBallInHand::FindBall(Link->GetLastState().GetValue(), Id);
			return Ball != nullptr ? FPtVec2{Ball->Pos.X, Ball->Pos.Y} : FPtVec2{-1.0, -1.0};
		}
	};
}

using namespace PtBallInHandTestDetail;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtBallInHandAreaTest, "PoolToolUE.BallInHand.Area", PtTestFlags)

bool FPtBallInHandAreaTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("NONE"), FPtBallInHandArea::ParseKind(TEXT("NONE")), EPtBallInHandKind::None);
	TestEqual(TEXT("unknown"), FPtBallInHandArea::ParseKind(TEXT("SOMEWHERE")), EPtBallInHandKind::None);
	TestEqual(TEXT("BEHIND_LINE"), FPtBallInHandArea::ParseKind(TEXT("BEHIND_LINE")), EPtBallInHandKind::BehindLine);

	// The seven-foot pool table of the mock (w 0.9906, l 1.9812), pool balls.
	FPtTableGeometry Pool;
	Pool.W = 0.9906;
	Pool.L = 1.9812;
	const double R = 0.028575;
	const double Margin = PtBallInHand::EdgeMargin;
	TestFalse(TEXT("NONE is no area"), FPtBallInHandArea::Make(TEXT("NONE"), Pool).IsValid());

	const FPtBallInHandArea Kitchen = FPtBallInHandArea::Make(TEXT("BEHIND_LINE"), Pool);
	TestNearlyEqual(TEXT("head string at l / 4"), Kitchen.LineY, 0.4953, 1e-12);
	TestTrue(TEXT("on the head string"), Kitchen.Contains(FPtVec2{0.5, Kitchen.LineY}, R));
	TestFalse(TEXT("beyond the head string"), Kitchen.Contains(FPtVec2{0.5, Kitchen.LineY + 1e-6}, R));
	TestTrue(TEXT("head string reason as the server's"), Kitchen.OutsideReason(FPtVec2{0.5, 1.0}, R).StartsWith(TEXT("behind the head string only")));
	TestTrue(TEXT("one radius from the cushion"), Kitchen.Contains(FPtVec2{R, 0.3}, R));
	TestEqual(TEXT("closer than a radius"), Kitchen.OutsideReason(FPtVec2{R - 1e-6, 0.3}, R), FString(TEXT("outside the playing surface")));
	const FPtVec2 Beyond = Kitchen.Clamp(FPtVec2{0.5, 1.5}, R);
	TestTrue(TEXT("clamped to the head string"), Near(Beyond, 0.5, Kitchen.LineY - Margin, 1e-12) && Kitchen.Contains(Beyond, R));
	const FPtVec2 Corner = Kitchen.Clamp(FPtVec2{-1.0, -1.0}, R);
	TestTrue(TEXT("clamped into the corner"), Near(Corner, R + Margin, R + Margin, 1e-12) && Kitchen.Contains(Corner, R));
	TestTrue(TEXT("a point inside stays"), Near(Kitchen.Clamp(FPtVec2{0.4, 0.3}, R), 0.4, 0.3, 0.0));
	TestTrue(TEXT("default point in the kitchen"), Kitchen.Contains(Kitchen.DefaultPoint(R), R));

	const FPtBallInHandArea Anywhere = FPtBallInHandArea::Make(TEXT("ANYWHERE"), Pool);
	TestTrue(TEXT("anywhere: the foot end"), Anywhere.Contains(FPtVec2{0.5, Pool.L - R}, R));
	TestTrue(TEXT("anywhere: clamped to the far corner"), Near(Anywhere.Clamp(FPtVec2{2.0, 3.0}, R), Pool.W - R - Margin, Pool.L - R - Margin, 1e-12));

	// The snooker table of the mock and pooltool's D.
	FPtTableGeometry Snooker;
	Snooker.W = 1.778;
	Snooker.L = 3.569;
	const double Rs = 0.02619375;
	const FPtBallInHandArea D = FPtBallInHandArea::Make(TEXT("SEMICIRCLE"), Snooker);
	TestTrue(TEXT("D centre on the brown spot"), Near(D.Center, 0.5 * 1.778, 0.2045 * 3.569, 1e-12));
	TestNearlyEqual(TEXT("D radius: half green to yellow"), D.Radius, (0.666 - 0.333) / 2.0 * 1.778, 1e-12);
	TestTrue(TEXT("brown spot inside"), D.Contains(D.Center, Rs));
	TestFalse(TEXT("beyond the baulk line"), D.Contains(FPtVec2{D.Center.X, D.Center.Y + 1e-6}, Rs));
	TestFalse(TEXT("behind the D"), D.Contains(FPtVec2{D.Center.X, D.Center.Y - D.Radius - 1e-4}, Rs));
	TestEqual(TEXT("D reason as the server's"), D.OutsideReason(FPtVec2{0.1, 0.1}, Rs), FString(TEXT("inside the D only")));
	for (const FPtVec2& Pointer : {FPtVec2{0.1, 0.1}, FPtVec2{1.5, 2.0}, FPtVec2{0.889, 3.0}, FPtVec2{1.7, 0.73}})
	{
		const FPtVec2 In = D.Clamp(Pointer, Rs);
		const double Distance = FMath::Sqrt(FMath::Square(In.X - D.Center.X) + FMath::Square(In.Y - D.Center.Y));
		TestTrue(FString::Printf(TEXT("(%.2f, %.2f) clamped into the D"), Pointer.X, Pointer.Y), D.Contains(In, Rs) && In.Y <= D.LineY);
		TestTrue(FString::Printf(TEXT("(%.2f, %.2f) clamped to its border"), Pointer.X, Pointer.Y),
			FMath::Abs(Distance - D.Radius) <= 2.0 * Margin || FMath::Abs(In.Y - D.LineY) <= 2.0 * Margin);
	}

	// Spots: touching counts, as in pooltool and ptserver.
	FPtState State;
	State.BallRadius = R;
	State.Movable = TArray<FString>{TEXT("cue")};
	State.Balls.SetNum(3);
	State.Balls[0].Id = TEXT("cue");
	State.Balls[0].Pos = PoolToolCore::PtVector{0.6, 0.6, R};
	State.Balls[0].Radius = R;
	State.Balls[1].Id = TEXT("1");
	State.Balls[1].Pos = PoolToolCore::PtVector{0.2, 0.2, R};
	State.Balls[1].Radius = R;
	State.Balls[2].Id = TEXT("2");
	State.Balls[2].Pos = PoolToolCore::PtVector{0.3, 0.3, 0.0};
	State.Balls[2].Radius = R;
	State.Balls[2].bOnTable = false; // pocketed: never in the way
	const FPtBallInHandSpot Touching = PtBallInHand::CheckSpot(State, Kitchen, TEXT("cue"), FPtVec2{0.2 + 2.0 * R, 0.2});
	TestTrue(TEXT("touching is blocked"), !Touching.bFree && Touching.Problem == EPtBallInHandProblem::Overlap && Touching.OtherBall == TEXT("1"));
	TestEqual(TEXT("overlap reason as the server's"), Touching.Reason, FString(TEXT("overlaps the '1' ball")));
	TestTrue(TEXT("just apart is free"), PtBallInHand::CheckSpot(State, Kitchen, TEXT("cue"), FPtVec2{0.2 + 2.0 * R + 1e-5, 0.2}).bFree);
	TestTrue(TEXT("a pocketed ball is not in the way"), PtBallInHand::CheckSpot(State, Kitchen, TEXT("cue"), FPtVec2{0.3, 0.3}).bFree);
	TestEqual(TEXT("not movable"), PtBallInHand::CheckSpot(State, Kitchen, TEXT("1"), FPtVec2{0.5, 0.3}).Problem, EPtBallInHandProblem::NotMovable);
	TestEqual(TEXT("outside the area"), PtBallInHand::CheckSpot(State, Kitchen, TEXT("cue"), FPtVec2{0.5, 1.0}).Problem, EPtBallInHandProblem::OutsideArea);
	const TOptional<FPtVec2> Nearest = PtBallInHand::FindFreeSpot(State, Kitchen, TEXT("cue"), FPtVec2{0.2, 0.2});
	if (TestTrue(TEXT("a free spot next to the 1 ball"), Nearest.IsSet()))
	{
		const double Distance = FMath::Sqrt(FMath::Square(Nearest->X - 0.2) + FMath::Square(Nearest->Y - 0.2));
		TestTrue(FString::Printf(TEXT("nearest free spot %.4f m away"), Distance), Distance > 2.0 * R && Distance < 4.0 * R);
		TestTrue(TEXT("free spot in the area"), Kitchen.Contains(Nearest.GetValue(), R));
	}
	TestTrue(TEXT("the pick list skips pocketed and unmovable balls"), PtBallInHand::PickableBalls(State) == TArray<FString>{TEXT("cue")});
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtBallInHandKitchenTest, "PoolToolUE.BallInHand.Kitchen", PtTestFlags)

bool FPtBallInHandKitchenTest::RunTest(const FString& Parameters)
{
	FHandScene Scene;
	if (!Scene.Start(*this, TEXT("NINEBALL"), PtProtocol::BallInHand::BehindLine))
	{
		return false;
	}
	UPtBallInHandSubsystem* Hand = Scene.Hand;
	const double R = Scene.Radius(TEXT("cue"));
	Hand->Begin(Scene.State);
	TestTrue(TEXT("active"), Hand->IsActive());
	TestEqual(TEXT("placing"), Hand->GetStage(), EPtBallInHandStage::Place);
	TestEqual(TEXT("the cue ball"), Hand->GetBallId(), FString(TEXT("cue")));
	TestEqual(TEXT("area from C3's table"), Hand->GetArea().Kind, EPtBallInHandKind::BehindLine);
	// The cue ball lies at (0.6, 0.6), beyond the head string (l / 4 = 0.4953): it starts at the nearest free spot behind it.
	TestTrue(TEXT("starts in the kitchen"), Hand->GetArea().Contains(Hand->GetPosition(), R) && Hand->GetSpot().bFree);
	TestTrue(TEXT("starts below its old place"),
		Near(Hand->GetPosition(), Scene.StatePoint(TEXT("cue")).X, Hand->GetArea().LineY - PtBallInHand::EdgeMargin, 1e-12));
	TestTrue(TEXT("the ball actor moved along"), Near(Scene.ActorPoint(TEXT("cue")), Hand->GetPosition().X, Hand->GetPosition().Y));
	APtBallInHandMarker* Marker = Hand->GetMarker();
	if (TestNotNull(TEXT("marker"), Marker))
	{
		TestTrue(TEXT("marker free"), Marker->IsShowingFree());
		TestTrue(TEXT("head string shown"), Marker->IsAreaVisible());
		TestTrue(TEXT("old place shown"), Marker->IsOriginVisible());
	}

	// C8's pointer moves it.
	Scene.Input->OnPointerMoved.Broadcast(At(0.3, 0.3));
	TestTrue(TEXT("follows the pointer"), Near(Hand->GetPosition(), 0.3, 0.3) && Hand->GetSpot().bFree);
	TestTrue(TEXT("actor follows"), Near(Scene.ActorPoint(TEXT("cue")), 0.3, 0.3));
	const int32 SpotEvents = Scene.Spots.Num();
	Scene.Input->OnPointerMoved.Broadcast(At(0.7, 1.5));
	TestTrue(TEXT("stops at the head string"), Near(Hand->GetPosition(), 0.7, Hand->GetArea().LineY - PtBallInHand::EdgeMargin) && Hand->GetSpot().bFree);
	TestEqual(TEXT("free to free fires no spot event"), Scene.Spots.Num(), SpotEvents);
	Scene.Input->OnPointerMoved.Broadcast(At(-0.5, 0.3));
	TestTrue(TEXT("stays a radius off the cushion"), Near(Hand->GetPosition(), R + PtBallInHand::EdgeMargin, 0.3));

	// Confirm places it through the link; the answer comes later, never inside the call.
	Scene.Input->OnConfirm.Broadcast();
	TestEqual(TEXT("waiting for the server"), Hand->GetStage(), EPtBallInHandStage::Waiting);
	TestEqual(TEXT("one request"), Scene.Link->NumPending(), 1);
	TestEqual(TEXT("no answer inside the call"), Scene.Placed.Num(), 0);
	Scene.Input->OnPointerMoved.Broadcast(At(0.5, 0.2));
	TestTrue(TEXT("the ball waits while the request runs"), Near(Hand->GetPosition(), R + PtBallInHand::EdgeMargin, 0.3));
	Scene.Link->Flush();
	if (TestEqual(TEXT("placed once"), Scene.Placed.Num(), 1))
	{
		TestTrue(TEXT("ok"), Scene.Placed[0].bOk && Scene.Placed[0].Pos.IsSet());
		TestTrue(TEXT("server z is the radius"), Scene.Placed[0].Pos.IsSet() && FMath::IsNearlyEqual(Scene.Placed[0].Pos->Z, R));
	}
	TestEqual(TEXT("finished"), Scene.Finished, 1);
	TestFalse(TEXT("inactive"), Hand->IsActive());
	TestTrue(TEXT("marker hidden"), Marker != nullptr && !Marker->IsSpotVisible() && !Marker->IsAreaVisible() && !Marker->IsOriginVisible());
	TestTrue(TEXT("the server has it there"), Near(Scene.ServerPoint(TEXT("cue")), R + PtBallInHand::EdgeMargin, 0.3));
	TestTrue(TEXT("the actor stays there"), Near(Scene.ActorPoint(TEXT("cue")), R + PtBallInHand::EdgeMargin, 0.3));

	Scene.Input->OnPointerMoved.Broadcast(At(0.5, 0.2));
	TestTrue(TEXT("no pointer after the turn"), Near(Scene.ActorPoint(TEXT("cue")), R + PtBallInHand::EdgeMargin, 0.3));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtBallInHandAnywhereTest, "PoolToolUE.BallInHand.Anywhere", PtTestFlags)

bool FPtBallInHandAnywhereTest::RunTest(const FString& Parameters)
{
	FHandScene Scene;
	if (!Scene.Start(*this, TEXT("THREECUSHION"), PtProtocol::BallInHand::Anywhere))
	{
		return false;
	}
	UPtBallInHandSubsystem* Hand = Scene.Hand;
	const double R = Scene.Radius(TEXT("white"));
	Hand->Begin(Scene.State);
	TestEqual(TEXT("the white"), Hand->GetBallId(), FString(TEXT("white")));
	const FPtVec2 White = Scene.StatePoint(TEXT("white"));
	TestTrue(TEXT("a free ball stays where it lies"), Near(Hand->GetPosition(), White.X, White.Y, 0.0) && Hand->GetSpot().bFree);
	TestTrue(TEXT("no outline for anywhere"), Hand->GetMarker() != nullptr && !Hand->GetMarker()->IsAreaVisible());

	Hand->MoveTo(At(1.0, 2.5));
	TestTrue(TEXT("the far end"), Near(Hand->GetPosition(), 1.0, 2.5) && Hand->GetSpot().bFree);
	Hand->MoveTo(At(5.0, 5.0));
	const double X = Scene.Table.W - R - PtBallInHand::EdgeMargin;
	const double Y = Scene.Table.L - R - PtBallInHand::EdgeMargin;
	TestTrue(TEXT("clamped into the corner"), Near(Hand->GetPosition(), X, Y) && Hand->GetSpot().bFree);
	Hand->Confirm();
	Scene.Link->Flush();
	TestTrue(TEXT("placed"), Scene.Placed.Num() == 1 && Scene.Placed[0].bOk && Scene.Finished == 1);
	TestTrue(TEXT("the server has it in the corner"), Near(Scene.ServerPoint(TEXT("white")), X, Y));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtBallInHandSemicircleTest, "PoolToolUE.BallInHand.Semicircle", PtTestFlags)

bool FPtBallInHandSemicircleTest::RunTest(const FString& Parameters)
{
	FHandScene Scene;
	if (!Scene.Start(*this, TEXT("SNOOKER"), PtProtocol::BallInHand::Semicircle))
	{
		return false;
	}
	UPtBallInHandSubsystem* Hand = Scene.Hand;
	const double R = Scene.Radius(TEXT("white"));
	Hand->Begin(Scene.State);
	const FPtBallInHandArea& D = Hand->GetArea();
	TestEqual(TEXT("the D"), D.Kind, EPtBallInHandKind::Semicircle);
	// The white lies at the far end (y 3.0): it starts at a free spot in the D.
	TestTrue(TEXT("starts in the D, free"), D.Contains(Hand->GetPosition(), R) && Hand->GetSpot().bFree);
	TestTrue(TEXT("D drawn"), Hand->GetMarker() != nullptr && Hand->GetMarker()->IsAreaVisible());

	// Toward the table's middle: held at the baulk line, where the black lies (0.889, 0.714).
	Hand->MoveTo(At(0.889, 1.8));
	TestTrue(TEXT("held at the baulk line"), Hand->GetPosition().Y <= D.LineY && D.Contains(Hand->GetPosition(), R));
	TestTrue(TEXT("blocked by the black"), !Hand->GetSpot().bFree && Hand->GetSpot().OtherBall == TEXT("black"));
	TestTrue(TEXT("blocked marker and the black marked"), Hand->GetMarker()->IsShowingBlocked() && Hand->GetMarker()->IsBlockerVisible());

	Hand->MoveTo(At(0.1, 0.1));
	const double Distance = FMath::Sqrt(FMath::Square(Hand->GetPosition().X - D.Center.X) + FMath::Square(Hand->GetPosition().Y - D.Center.Y));
	TestTrue(TEXT("on the arc of the D"), FMath::Abs(Distance - D.Radius) <= 2.0 * PtBallInHand::EdgeMargin && Hand->GetSpot().bFree);
	TestTrue(TEXT("free marker"), Hand->GetMarker()->IsShowingFree() && !Hand->GetMarker()->IsBlockerVisible());

	Hand->MoveTo(At(0.70, 0.60));
	TestTrue(TEXT("inside the D, free"), Near(Hand->GetPosition(), 0.70, 0.60) && Hand->GetSpot().bFree);
	Hand->Confirm();
	Scene.Link->Flush();
	TestTrue(TEXT("placed in the D"), Scene.Placed.Num() == 1 && Scene.Placed[0].bOk && Scene.Finished == 1);
	TestTrue(TEXT("the server has it there"), Near(Scene.ServerPoint(TEXT("white")), 0.70, 0.60));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtBallInHandBlockedTest, "PoolToolUE.BallInHand.Blocked", PtTestFlags)

bool FPtBallInHandBlockedTest::RunTest(const FString& Parameters)
{
	FHandScene Scene;
	if (!Scene.Start(*this, TEXT("NINEBALL"), PtProtocol::BallInHand::BehindLine))
	{
		return false;
	}
	UPtBallInHandSubsystem* Hand = Scene.Hand;
	const double R = Scene.Radius(TEXT("cue"));
	Hand->Begin(Scene.State);
	const FPtVec2 Before = Scene.ServerPoint(TEXT("cue"));

	// Onto the 1 ball at (0.2, 0.2), in the kitchen.
	Hand->MoveTo(At(0.2 + R, 0.2));
	const FPtBallInHandSpot Spot = Hand->GetSpot();
	TestTrue(TEXT("blocked by the 1 ball"), !Spot.bFree && Spot.Problem == EPtBallInHandProblem::Overlap && Spot.OtherBall == TEXT("1"));
	TestEqual(TEXT("reason"), Spot.Reason, FString(TEXT("overlaps the '1' ball")));
	TestTrue(TEXT("the ball goes where the pointer is"), Near(Hand->GetPosition(), 0.2 + R, 0.2));
	TestTrue(TEXT("spot event says blocked"), Scene.Spots.Num() > 0 && !Scene.Spots.Last().bFree);
	APtBallInHandMarker* Marker = Hand->GetMarker();
	TestTrue(TEXT("blocked marker, the 1 ball marked"), Marker != nullptr && Marker->IsShowingBlocked() && Marker->IsBlockerVisible());

	// Confirm on a blocked spot sends nothing and says why at once.
	Hand->Confirm();
	TestEqual(TEXT("nothing sent"), Scene.Link->NumPending(), 0);
	TestTrue(TEXT("refused locally"), Scene.Placed.Num() == 1 && !Scene.Placed[0].bOk && Scene.Placed[0].Reason == Spot.Reason);
	TestTrue(TEXT("still placing"), Hand->IsActive() && Hand->GetStage() == EPtBallInHandStage::Place && Scene.Finished == 0);
	TestTrue(TEXT("the server's ball did not move"), Near(Scene.ServerPoint(TEXT("cue")), Before.X, Before.Y, 0.0));

	Hand->MoveTo(At(0.2 + 2.0 * R, 0.2));
	TestFalse(TEXT("touching is blocked"), Hand->GetSpot().bFree);
	Hand->MoveTo(At(0.2 + 2.0 * R + 0.001, 0.2));
	TestTrue(TEXT("just apart is free"), Hand->GetSpot().bFree && Scene.Spots.Last().bFree);
	TestTrue(TEXT("free marker, no blocker"), Marker != nullptr && Marker->IsShowingFree() && !Marker->IsBlockerVisible());
	Hand->Confirm();
	Scene.Link->Flush();
	TestTrue(TEXT("placed next to the 1 ball"), Scene.Placed.Num() == 2 && Scene.Placed[1].bOk && Scene.Finished == 1);
	TestTrue(TEXT("the server has it there"), Near(Scene.ServerPoint(TEXT("cue")), 0.2 + 2.0 * R + 0.001, 0.2));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtBallInHandRefusalTest, "PoolToolUE.BallInHand.ServerRefusal", PtTestFlags)

bool FPtBallInHandRefusalTest::RunTest(const FString& Parameters)
{
	FHandScene Scene;
	if (!Scene.Start(*this, TEXT("NINEBALL"), PtProtocol::BallInHand::BehindLine))
	{
		return false;
	}
	UPtBallInHandSubsystem* Hand = Scene.Hand;
	APtBallInHandMarker* Marker = nullptr;

	// An error answer: the server refuses, the player keeps placing.
	Hand->Begin(Scene.State);
	Marker = Hand->GetMarker();
	Hand->MoveTo(At(0.5, 0.3));
	AddExpectedMessagePlain(TEXT("[BallInHand] place_cue_ball failed: not_allowed"), ELogVerbosity::Warning);
	Scene.Link->FailNextRequest(PtProtocol::ErrorCode::NotAllowed, TEXT("the player has no ball in hand"));
	Hand->Confirm();
	Scene.Link->Flush();
	TestTrue(TEXT("error reported"), Scene.Placed.Num() == 1 && !Scene.Placed[0].bOk && Scene.Placed[0].Reason.StartsWith(TEXT("not_allowed")));
	TestTrue(TEXT("still placing after the error"), Hand->IsActive() && Hand->GetStage() == EPtBallInHandStage::Place && Scene.Finished == 0);
	TestEqual(TEXT("spot refused"), Hand->GetSpot().Problem, EPtBallInHandProblem::Refused);
	TestTrue(TEXT("refused looks blocked"), Marker != nullptr && Marker->IsShowingBlocked());

	// The client's state is out of date: it has the 1 ball elsewhere, the server at (0.2, 0.2).
	FPtState Stale = Scene.State;
	for (FPtBall& Ball : Stale.Balls)
	{
		if (Ball.Id == TEXT("1"))
		{
			Ball.Pos = PoolToolCore::PtVector{0.8, 1.6, Ball.Pos.Z};
		}
	}
	Scene.Placed.Reset();
	Hand->Begin(Stale);
	Hand->MoveTo(At(0.2, 0.2));
	TestTrue(TEXT("free by the client's state"), Hand->GetSpot().bFree);
	Hand->Confirm();
	Scene.Link->Flush();
	TestTrue(TEXT("the server refuses: overlap"), Scene.Placed.Num() == 1 && !Scene.Placed[0].bOk &&
		Scene.Placed[0].Reason == TEXT("overlaps the '1' ball"));
	TestTrue(TEXT("still placing"), Hand->IsActive() && Hand->GetStage() == EPtBallInHandStage::Place && Scene.Finished == 0);
	TestTrue(TEXT("shown refused with the server's reason"), !Hand->GetSpot().bFree && Hand->GetSpot().Reason == TEXT("overlaps the '1' ball") &&
		Marker->IsShowingBlocked());
	Hand->Confirm();
	TestEqual(TEXT("a refused spot is not sent again"), Scene.Link->NumPending(), 0);
	Hand->MoveTo(At(0.5, 0.3));
	TestTrue(TEXT("free again after moving"), Hand->GetSpot().bFree && Marker->IsShowingFree());
	Hand->Confirm();
	Scene.Link->Flush();
	TestTrue(TEXT("placed"), Scene.Placed.Num() == 3 && Scene.Placed[2].bOk && Scene.Finished == 1);

	// movable null on this side (pooltool's play without rules): pick a ball first. The
	// server only lets the cue ball move.
	FPtState All = Scene.State;
	All.Movable.Reset();
	Scene.Placed.Reset();
	Hand->Begin(All);
	TestEqual(TEXT("pick first"), Hand->GetStage(), EPtBallInHandStage::Pick);
	TestEqual(TEXT("the cue ball offered first"), Hand->GetHighlightedBall(), FString(TEXT("cue")));
	TestTrue(TEXT("pick marker"), Marker->IsPickVisible() && !Marker->IsSpotVisible());
	Hand->MoveTo(At(0.21, 0.19));
	TestEqual(TEXT("the nearest ball"), Hand->GetHighlightedBall(), FString(TEXT("1")));
	Hand->Confirm();
	TestTrue(TEXT("picked the 1 ball"), Hand->GetStage() == EPtBallInHandStage::Place && Hand->GetBallId() == TEXT("1"));
	TestTrue(TEXT("pick marker gone"), !Marker->IsPickVisible() && Marker->IsSpotVisible());
	Hand->MoveTo(At(0.7, 0.3));
	TestTrue(TEXT("free by the client's state"), Hand->GetSpot().bFree);
	Hand->Confirm();
	Scene.Link->Flush();
	TestTrue(TEXT("the server refuses: not movable"), Scene.Placed.Num() == 1 && !Scene.Placed[0].bOk && Scene.Placed[0].Reason.Contains(TEXT("may not be moved")));
	TestTrue(TEXT("still placing"), Hand->IsActive());
	Hand->End();
	TestTrue(TEXT("the 1 ball goes back"), Near(Scene.ActorPoint(TEXT("1")), Scene.StatePoint(TEXT("1")).X, Scene.StatePoint(TEXT("1")).Y));
	TestEqual(TEXT("one finished turn in all"), Scene.Finished, 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtBallInHandInputTest, "PoolToolUE.BallInHand.InputBinding", PtTestFlags)

bool FPtBallInHandInputTest::RunTest(const FString& Parameters)
{
	FHandScene Scene;
	if (!Scene.Start(*this, TEXT("NINEBALL"), PtProtocol::BallInHand::BehindLine))
	{
		return false;
	}
	UPtBallInHandSubsystem* Hand = Scene.Hand;
	UPtInputSubsystem* Input = Scene.Input;
	auto Bound = [Input, Hand] { return Input->OnPointerMoved.IsBoundToObject(Hand) || Input->OnConfirm.IsBoundToObject(Hand); };
	TestFalse(TEXT("not bound before"), Bound());

	FPtState None = Scene.State;
	None.BallInHand = PtProtocol::BallInHand::None;
	AddExpectedMessagePlain(TEXT("[BallInHand] no ball in hand in this state"), ELogVerbosity::Warning);
	Hand->Begin(None);
	TestFalse(TEXT("no ball in hand: inactive"), Hand->IsActive());
	TestFalse(TEXT("no ball in hand: not bound"), Bound());

	Hand->Begin(Scene.State);
	TestTrue(TEXT("pointer and confirm bound"), Input->OnPointerMoved.IsBoundToObject(Hand) && Input->OnConfirm.IsBoundToObject(Hand));
	Input->OnPointerMoved.Broadcast(At(0.3, 0.3));
	TestTrue(TEXT("pointer moves the ball"), Near(Scene.ActorPoint(TEXT("cue")), 0.3, 0.3));
	Hand->End();
	TestFalse(TEXT("ended: inactive"), Hand->IsActive());
	TestFalse(TEXT("ended: not bound"), Bound());
	TestTrue(TEXT("ended: the ball back where the state has it"), Near(Scene.ActorPoint(TEXT("cue")), Scene.StatePoint(TEXT("cue")).X, Scene.StatePoint(TEXT("cue")).Y));
	TestFalse(TEXT("ended: marker hidden"), Hand->GetMarker()->IsSpotVisible());
	Input->OnPointerMoved.Broadcast(At(0.4, 0.4));
	Input->OnConfirm.Broadcast();
	TestTrue(TEXT("ended: the pointer does nothing"), Near(Scene.ActorPoint(TEXT("cue")), Scene.StatePoint(TEXT("cue")).X, Scene.StatePoint(TEXT("cue")).Y));
	TestEqual(TEXT("ended: confirm sends nothing"), Scene.Link->NumPending(), 0);

	// Ended while the request runs: the server's answer still moves the ball, the turn stays over.
	Hand->Begin(Scene.State);
	Hand->MoveTo(At(0.3, 0.3));
	Hand->Confirm();
	Hand->End();
	TestTrue(TEXT("ended while waiting: back"), Near(Scene.ActorPoint(TEXT("cue")), Scene.StatePoint(TEXT("cue")).X, Scene.StatePoint(TEXT("cue")).Y));
	Scene.Link->Flush();
	TestTrue(TEXT("the late answer is reported"), Scene.Placed.Num() == 1 && Scene.Placed[0].bOk);
	TestEqual(TEXT("no finish after End"), Scene.Finished, 0);
	TestTrue(TEXT("the ball where the server put it"), Near(Scene.ActorPoint(TEXT("cue")), 0.3, 0.3));

	// A new turn drops the answer to the old one.
	Hand->Begin(Scene.State);
	Hand->Confirm();
	Hand->Begin(Scene.State);
	Scene.Link->Flush();
	TestEqual(TEXT("an old turn's answer is dropped"), Scene.Placed.Num(), 1);
	TestTrue(TEXT("the new turn goes on"), Hand->IsActive() && Hand->GetStage() == EPtBallInHandStage::Place);
	Hand->End();
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
