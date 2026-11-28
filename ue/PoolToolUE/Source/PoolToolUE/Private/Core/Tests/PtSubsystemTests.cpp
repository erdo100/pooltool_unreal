// Core tests (owner: the integrator). The skeleton every wave C package plugs into: each
// package's world subsystem exists in a game world, the test world ticks tickable
// subsystems, and the table stub puts balls where PtUnits says.

#include "Core/Tests/PtTestUtils.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "BallInHand/PtBallInHandSubsystem.h"
#include "CallShot/PtCallShotSubsystem.h"
#include "Camera/PtCameraSubsystem.h"
#include "Cue/PtCueSubsystem.h"
#include "Engine/World.h"
#include "Export/PtExportSubsystem.h"
#include "Game/PtGameFlowSubsystem.h"
#include "HUD/PtHudSubsystem.h"
#include "Input/PtInputSubsystem.h"
#include "Menu/PtMenuSubsystem.h"
#include "Mock/PtMockLink.h"
#include "Playback/PtPlaybackSubsystem.h"
#include "Table/PtBallActor.h"
#include "Table/PtTableSubsystem.h"
#include "Viewer/PtViewerSubsystem.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtSubsystemsExistTest, "PoolToolUE.Core.Subsystems", PtTestFlags)

bool FPtSubsystemsExistTest::RunTest(const FString& Parameters)
{
	FPtTestWorld TestWorld;
	UWorld* World = TestWorld.Get();
	TestNotNull(TEXT("C2 playback"), World->GetSubsystem<UPtPlaybackSubsystem>());
	TestNotNull(TEXT("C3 table"), World->GetSubsystem<UPtTableSubsystem>());
	TestNotNull(TEXT("C4 cue"), World->GetSubsystem<UPtCueSubsystem>());
	TestNotNull(TEXT("C5 camera"), World->GetSubsystem<UPtCameraSubsystem>());
	TestNotNull(TEXT("C6 HUD"), World->GetSubsystem<UPtHudSubsystem>());
	TestNotNull(TEXT("C7 menus"), World->GetSubsystem<UPtMenuSubsystem>());
	TestNotNull(TEXT("C8 input"), World->GetSubsystem<UPtInputSubsystem>());
	TestNotNull(TEXT("C9 game flow"), World->GetSubsystem<UPtGameFlowSubsystem>());
	TestNotNull(TEXT("C11 ball in hand"), World->GetSubsystem<UPtBallInHandSubsystem>());
	TestNotNull(TEXT("C12 call shot"), World->GetSubsystem<UPtCallShotSubsystem>());
	TestNotNull(TEXT("C13 viewer"), World->GetSubsystem<UPtViewerSubsystem>());
	TestNotNull(TEXT("C14 export"), World->GetSubsystem<UPtExportSubsystem>());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtTestWorldTest, "PoolToolUE.Core.TestWorld", PtTestFlags)

bool FPtTestWorldTest::RunTest(const FString& Parameters)
{
	FPtShotData Shot;
	FString Error;
	if (!TestTrue(TEXT("threecushion_spin ") + Error, FPtMockLink::LoadFixtureShot(TEXT("threecushion_spin"), Shot, Error)))
	{
		return false;
	}
	FPtTestWorld TestWorld;
	UPtTableSubsystem* Tables = TestWorld.Get()->GetSubsystem<UPtTableSubsystem>();
	FPtBall White;
	White.Id = TEXT("white");
	White.Pos = PoolToolCore::PtVector{0.71, 0.71, 0.03075};
	White.Radius = 0.03075;
	Tables->SyncBalls({White});
	APtBallActor* Ball = Tables->FindBall(TEXT("white"));
	if (TestNotNull(TEXT("ball spawned"), Ball))
	{
		TestTrue(TEXT("ball at PtUnits location"), Ball->GetActorLocation().Equals(FVector(71.0, 71.0, 3.075), 1e-9));
		TestNearlyEqual(TEXT("radius in cm"), Ball->GetRadiusCm(), 3.075, 1e-12);
	}

	// Ticking the world advances a tickable world subsystem (the playback clock).
	UPtPlaybackSubsystem* Playback = TestWorld.Get()->GetSubsystem<UPtPlaybackSubsystem>();
	Playback->Play(Shot);
	TestTrue(TEXT("playing"), Playback->IsPlaying());
	TestWorld.Tick(0.25f);
	TestTrue(FString::Printf(TEXT("time advanced to %.3f"), Playback->GetTime()), Playback->GetTime() > 0.2 && Playback->GetTime() < 0.3);
	Tables->ClearTable();
	TestNull(TEXT("balls cleared"), Tables->FindBall(TEXT("white")));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
