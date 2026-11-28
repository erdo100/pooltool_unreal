// Viewer tests (owner: C13). The viewer subsystem against FPtMockLink in a test world:
// the show request builds table and balls and starts playback, next and previous move
// through the list, parallel mode keeps one ball group per shot, Esc answers ack, a bad
// show is answered with an error. No window, no assets, no server.

#include "Core/Tests/PtTestUtils.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/World.h"
#include "Input/PtInputSubsystem.h"
#include "Mock/PtMockLink.h"
#include "Playback/PtPlaybackSubsystem.h"
#include "Table/PtBallActor.h"
#include "Table/PtTableActor.h"
#include "Table/PtTableSubsystem.h"
#include "Viewer/PtViewerSubsystem.h"

namespace PtViewerTestDetail
{
	TSharedRef<FPtMockLink> ViewerLink()
	{
		TSharedRef<FPtMockLink> Link = MakeShared<FPtMockLink>();
		Link->SetAutoFlush(false);
		FPtLinkOptions Options;
		Options.Mode = EPtMode::Viewer;
		Link->Connect(Options);
		Link->Flush();
		return Link;
	}

	int32 BallsInGroups(UPtTableSubsystem* Tables, int32 NumGroups)
	{
		int32 Total = 0;
		for (int32 Group = 0; Group < NumGroups; ++Group)
		{
			Total += Tables->GetBalls(Group).Num();
		}
		return Total;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtViewerShowTest, "PoolToolUE.Viewer.Show", PtTestFlags)

bool FPtViewerShowTest::RunTest(const FString& Parameters)
{
	TSharedRef<FPtMockLink> Link = PtViewerTestDetail::ViewerLink();
	FPtTestWorld TestWorld;
	UWorld* World = TestWorld.Get();
	UPtViewerSubsystem* Viewer = World->GetSubsystem<UPtViewerSubsystem>();
	UPtTableSubsystem* Tables = World->GetSubsystem<UPtTableSubsystem>();
	UPtPlaybackSubsystem* Playback = World->GetSubsystem<UPtPlaybackSubsystem>();
	UPtInputSubsystem* Input = World->GetSubsystem<UPtInputSubsystem>();
	Viewer->BindToLink(Link);
	Viewer->BindToInput();

	TestFalse(TEXT("closed before the request"), Viewer->IsOpen());
	const int64 Id = Link->SimulateShow({TEXT("pool_pot"), TEXT("threecushion_spin"), TEXT("snooker_pot")}, false, TEXT("three shots"));
	TestTrue(TEXT("request"), Id != 0);
	TestFalse(TEXT("nothing inside the call"), Viewer->IsOpen());
	Link->Flush();
	if (!TestTrue(TEXT("open after the request"), Viewer->IsOpen()))
	{
		return false;
	}
	TestEqual(TEXT("title"), Viewer->GetTitle(), FString(TEXT("three shots")));
	TestEqual(TEXT("shots"), Viewer->GetNumShots(), 3);
	TestEqual(TEXT("first shot"), Viewer->GetCurrentShot(), 0);
	TestFalse(TEXT("one at a time"), Viewer->IsParallel());
	TestEqual(TEXT("input mode"), Input->GetInputMode(), EPtInputMode::Viewer);

	// pool_pot: a pool table, the balls of its trajectory in group 0, playing.
	TestNotNull(TEXT("table"), Tables->GetTable());
	if (TestTrue(TEXT("geometry"), Tables->GetGeometry().IsSet()))
	{
		TestEqual(TEXT("pool table"), Tables->GetGeometry()->TableType, FString(TEXT("POCKET")));
	}
	FPtShotData Pot;
	FString Error;
	TestTrue(TEXT("fixture ") + Error, FPtMockLink::LoadFixtureShot(TEXT("pool_pot"), Pot, Error));
	TestEqual(TEXT("balls of shot 1"), Tables->GetBalls(0).Num(), Pot.Trajectory->NumBalls());
	TestTrue(TEXT("playing"), Playback->IsPlaying());
	TestEqual(TEXT("the label of shot 1 starts with its number"), Viewer->GetShotLabel(0).TrimStart().Left(1), FString(TEXT("1")));

	TestWorld.Tick(0.5f);
	TestTrue(TEXT("time advances"), Playback->GetTime() > 0.4);

	// next: a billiard table, its balls, playback from 0.
	const int32 BuildsBefore = Viewer->GetSceneBuilds();
	Input->OnNextShot.Broadcast();
	TestEqual(TEXT("second shot"), Viewer->GetCurrentShot(), 1);
	TestEqual(TEXT("scene rebuilt"), Viewer->GetSceneBuilds(), BuildsBefore + 1);
	TestEqual(TEXT("billiard table"), Tables->GetGeometry()->TableType, FString(TEXT("BILLIARD")));
	FPtShotData Spin;
	TestTrue(TEXT("fixture"), FPtMockLink::LoadFixtureShot(TEXT("threecushion_spin"), Spin, Error));
	TestEqual(TEXT("balls of shot 2"), Tables->GetBalls(0).Num(), Spin.Trajectory->NumBalls());
	TestTrue(TEXT("restarted"), Playback->IsPlaying() && Playback->GetTime() < 0.01);

	// previous twice wraps around to the last shot.
	Input->OnPreviousShot.Broadcast();
	TestEqual(TEXT("back to the first"), Viewer->GetCurrentShot(), 0);
	Viewer->PreviousShot();
	TestEqual(TEXT("wraps to the last"), Viewer->GetCurrentShot(), 2);
	Viewer->NextShot();
	TestEqual(TEXT("wraps to the first"), Viewer->GetCurrentShot(), 0);

	// Esc answers the request with ack and clears the scene.
	TestEqual(TEXT("no answer yet"), Link->GetAnswers().Num(), 0);
	Input->OnCancel.Broadcast();
	TestFalse(TEXT("closed"), Viewer->IsOpen());
	if (TestEqual(TEXT("one answer"), Link->GetAnswers().Num(), 1))
	{
		TestEqual(TEXT("ack"), Link->GetAnswers()[0].Type, FString(TEXT("ack")));
		TestEqual(TEXT("for the request"), Link->GetAnswers()[0].RequestId, Id);
	}
	TestNull(TEXT("table gone"), Tables->GetTable());
	TestFalse(TEXT("playback stopped"), Playback->HasShot());

	// Closing again, or keys after closing, do nothing.
	Viewer->Close();
	Input->OnNextShot.Broadcast();
	TestEqual(TEXT("still one answer"), Link->GetAnswers().Num(), 1);

	// A second show works after the first was closed.
	Link->SimulateShow({TEXT("pool_pot")}, false, TEXT("again"));
	Link->Flush();
	TestTrue(TEXT("reopened"), Viewer->IsOpen() && Viewer->GetNumShots() == 1);
	TestTrue(TEXT("single shot wraps onto itself"), (Viewer->NextShot(), Viewer->GetCurrentShot() == 0));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtViewerParallelTest, "PoolToolUE.Viewer.Parallel", PtTestFlags)

bool FPtViewerParallelTest::RunTest(const FString& Parameters)
{
	TSharedRef<FPtMockLink> Link = PtViewerTestDetail::ViewerLink();
	FPtTestWorld TestWorld;
	UWorld* World = TestWorld.Get();
	UPtViewerSubsystem* Viewer = World->GetSubsystem<UPtViewerSubsystem>();
	UPtTableSubsystem* Tables = World->GetSubsystem<UPtTableSubsystem>();
	UPtPlaybackSubsystem* Playback = World->GetSubsystem<UPtPlaybackSubsystem>();
	Viewer->BindToLink(Link);

	// A show that starts parallel: one ball group per shot, all of them on one table.
	const TArray<FString> Names = {TEXT("threecushion_spin"), TEXT("sumtothree_draw")};
	Link->SimulateShow(Names, true, TEXT("parallel"));
	Link->Flush();
	if (!TestTrue(TEXT("open"), Viewer->IsOpen()))
	{
		return false;
	}
	TestTrue(TEXT("parallel"), Viewer->IsParallel());
	int32 Expected = 0;
	for (int32 Group = 0; Group < Names.Num(); ++Group)
	{
		FPtShotData Shot;
		FString Error;
		TestTrue(TEXT("fixture ") + Error, FPtMockLink::LoadFixtureShot(Names[Group], Shot, Error));
		TestEqual(FString::Printf(TEXT("balls of group %d"), Group), Tables->GetBalls(Group).Num(), Shot.Trajectory->NumBalls());
		for (APtBallActor* Ball : Tables->GetBalls(Group))
		{
			TestEqual(TEXT("group of the ball"), Ball->Group, Group);
		}
		Expected += Shot.Trajectory->NumBalls();
	}
	TestEqual(TEXT("no other groups"), PtViewerTestDetail::BallsInGroups(Tables, 2), Expected);
	TestEqual(TEXT("nothing in group 2"), Tables->GetBalls(2).Num(), 0);
	TestTrue(TEXT("playing"), Playback->IsPlaying());

	// The playback ends at the longest of the shots.
	double Longest = 0.0;
	for (const FString& Name : Names)
	{
		FPtShotData Shot;
		FString Error;
		FPtMockLink::LoadFixtureShot(Name, Shot, Error);
		Longest = FMath::Max(Longest, Shot.Trajectory->GetEndTime());
	}
	TestNearlyEqual(TEXT("end of the longest"), Playback->GetEndTime(), Longest, 1e-6);

	// Next only moves the index: no rebuild.
	const int32 Builds = Viewer->GetSceneBuilds();
	Viewer->NextShot();
	TestEqual(TEXT("index moved"), Viewer->GetCurrentShot(), 1);
	TestEqual(TEXT("no rebuild"), Viewer->GetSceneBuilds(), Builds);

	// Back to one shot at a time: group 0 only, the marked shot.
	Viewer->SetParallel(false);
	TestFalse(TEXT("not parallel"), Viewer->IsParallel());
	FPtShotData Second;
	FString Error;
	FPtMockLink::LoadFixtureShot(Names[1], Second, Error);
	TestEqual(TEXT("group 0 holds the marked shot"), Tables->GetBalls(0).Num(), Second.Trajectory->NumBalls());
	TestEqual(TEXT("group 1 empty"), Tables->GetBalls(1).Num(), 0);

	// And again to parallel.
	Viewer->SetParallel(true);
	TestEqual(TEXT("all balls again"), PtViewerTestDetail::BallsInGroups(Tables, 2), Expected);
	Viewer->Close();
	TestEqual(TEXT("ack"), Link->GetAnswers().Num(), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtViewerPlaybackKeysTest, "PoolToolUE.Viewer.PlaybackKeys", PtTestFlags)

bool FPtViewerPlaybackKeysTest::RunTest(const FString& Parameters)
{
	TSharedRef<FPtMockLink> Link = PtViewerTestDetail::ViewerLink();
	FPtTestWorld TestWorld;
	UWorld* World = TestWorld.Get();
	UPtViewerSubsystem* Viewer = World->GetSubsystem<UPtViewerSubsystem>();
	UPtPlaybackSubsystem* Playback = World->GetSubsystem<UPtPlaybackSubsystem>();
	UPtInputSubsystem* Input = World->GetSubsystem<UPtInputSubsystem>();
	Viewer->BindToLink(Link);
	Viewer->BindToInput();

	// Keys before a show do nothing.
	Input->OnTogglePause.Broadcast();
	TestFalse(TEXT("no shot, no pause"), Playback->IsPaused());

	Link->SimulateShow({TEXT("threecushion_spin"), TEXT("pool_pot")}, false, TEXT("keys"));
	Link->Flush();
	TestTrue(TEXT("open"), Viewer->IsOpen());

	Input->OnTogglePause.Broadcast();
	TestTrue(TEXT("paused"), Playback->IsPaused());
	const double Time = Playback->GetTime();
	TestWorld.Tick(0.3f);
	TestEqual(TEXT("time stands still while paused"), Playback->GetTime(), Time);
	Input->OnTogglePause.Broadcast();
	TestFalse(TEXT("playing again"), Playback->IsPaused());

	Input->OnFaster.Broadcast();
	TestEqual(TEXT("faster"), Playback->GetSpeed(), 2.0);
	Input->OnFaster.Broadcast();
	TestEqual(TEXT("faster still"), Playback->GetSpeed(), 4.0);
	for (int32 Index = 0; Index < 10; ++Index)
	{
		Input->OnFaster.Broadcast();
	}
	TestTrue(TEXT("speed has a ceiling"), Playback->GetSpeed() <= 8.0);
	for (int32 Index = 0; Index < 20; ++Index)
	{
		Input->OnSlower.Broadcast();
	}
	TestTrue(TEXT("speed has a floor"), Playback->GetSpeed() > 0.0 && Playback->GetSpeed() <= 0.125);

	// The speed stays when the scene is rebuilt and when the next shot starts (E3.13: compare
	// with the speed the player chose, not with the viewer's own copy, which would follow a reset).
	const double Chosen = Playback->GetSpeed();
	TestEqual(TEXT("the slowest speed"), Chosen, 0.125);
	Viewer->SetParallel(true);
	TestEqual(TEXT("speed kept in parallel mode"), Playback->GetSpeed(), Chosen);
	TestEqual(TEXT("the viewer keeps it too"), Viewer->GetSpeed(), Chosen);
	Viewer->SetParallel(false);
	Input->OnNextShot.Broadcast();
	TestEqual(TEXT("the next shot"), Viewer->GetCurrentShot(), 1);
	TestEqual(TEXT("speed kept for the next shot"), Playback->GetSpeed(), Chosen);

	// Wave D's keys (E3.5): Enter toggles parallel mode, the arrows scrub.
	Input->OnToggleParallel.Broadcast();
	TestTrue(TEXT("Enter: parallel"), Viewer->IsParallel());
	Input->OnToggleParallel.Broadcast();
	TestFalse(TEXT("Enter again: one shot"), Viewer->IsParallel());
	Playback->Seek(0.2);
	Input->OnScrub.Broadcast(0.3);
	TestNearlyEqual(TEXT("scrubbed forward"), Playback->GetTime(), 0.5, 1e-9);
	Input->OnScrub.Broadcast(-100.0);
	TestEqual(TEXT("scrubbed back to the start"), Playback->GetTime(), 0.0);

	Playback->Seek(1.0);
	Input->OnRewind.Broadcast();
	TestEqual(TEXT("rewound"), Playback->GetTime(), 0.0);
	TestFalse(TEXT("rewind plays"), Playback->IsPaused());

	// Viewer events reach nobody after the subsystem is gone: Deinitialize unbinds (checked by not crashing).
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtViewerBadShowTest, "PoolToolUE.Viewer.BadShow", PtTestFlags)

bool FPtViewerBadShowTest::RunTest(const FString& Parameters)
{
	TSharedRef<FPtMockLink> Link = PtViewerTestDetail::ViewerLink();
	FPtTestWorld TestWorld;
	UPtViewerSubsystem* Viewer = TestWorld.Get()->GetSubsystem<UPtViewerSubsystem>();
	Viewer->BindToLink(Link);

	// No shots: error, not open.
	Viewer->ShowShots(41, FPtShow(), {});
	TestFalse(TEXT("not open"), Viewer->IsOpen());
	if (TestEqual(TEXT("answered"), Link->GetAnswers().Num(), 1))
	{
		TestEqual(TEXT("with an error"), Link->GetAnswers()[0].Type, FString(TEXT("error")));
		TestEqual(TEXT("for 41"), Link->GetAnswers()[0].RequestId, 41LL);
	}

	// A shot without table and balls (a game-mode shot): error too.
	FPtShotData Shot;
	FString Error;
	TestTrue(TEXT("fixture ") + Error, FPtMockLink::LoadFixtureShot(TEXT("pool_pot"), Shot, Error));
	Shot.Header.Table.Reset();
	Viewer->ShowShots(42, FPtShow(), {Shot});
	TestFalse(TEXT("not open"), Viewer->IsOpen());
	TestEqual(TEXT("second error"), Link->GetAnswers().Num(), 2);

	// Close without a show answers nothing.
	Viewer->Close();
	TestEqual(TEXT("nothing more"), Link->GetAnswers().Num(), 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtViewerLabelTest, "PoolToolUE.Viewer.Label", PtTestFlags)

bool FPtViewerLabelTest::RunTest(const FString& Parameters)
{
	FPtShotData Shot;
	FString Error;
	TestTrue(TEXT("fixture ") + Error, FPtMockLink::LoadFixtureShot(TEXT("pool_pot"), Shot, Error));
	int32 Pockets = 0;
	for (const FPtEvent& Event : Shot.Header.Events)
	{
		Pockets += Event.Type == TEXT("ball_pocket") ? 1 : 0;
	}
	const FString Label = UPtViewerSubsystem::MakeShotLabel(2, Shot.Header);
	TestTrue(TEXT("number is 1 based: ") + Label, Label.TrimStart().StartsWith(TEXT("3")));
	TestTrue(TEXT("duration shown: ") + Label, Label.Contains(FString::Printf(TEXT("%.1f s"), Shot.Header.Duration)));
	TestEqual(TEXT("a pocket is named only when there is one"), Label.Contains(TEXT("pockets")), Pockets > 0);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
