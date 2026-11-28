// Owner: C14 (frame export). Headless tests (no GPU): the export loop with a fake renderer
// that paints each frame's playback time into its pixels, so the answers can be checked
// frame by frame: count, parts, indices, sizes, channels, the time each frame shows, and
// where the balls were when it was captured. The rendering itself is PtExportGpuTests.cpp.

#include "Core/Tests/PtTestUtils.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Camera/PtCameraSubsystem.h"
#include "Core/PtImageFrame.h"
#include "Engine/World.h"
#include "Export/PtExportRenderer.h"
#include "Export/PtExportStandIns.h"
#include "Export/PtExportSubsystem.h"
#include "Export/Tests/PtExportTestUtils.h"
#include "Components/PrimitiveComponent.h"
#include "GameFramework/Actor.h"
#include "Mock/PtMockLink.h"
#include "Playback/PtPlaybackSubsystem.h"
#include "Table/PtBallActor.h"
#include "Table/PtTableSubsystem.h"

namespace PtExportTest
{
	/** Paints frame time (ms) into every pixel: R low byte, G high byte, B 77; the top-left pixel is pure red. */
	class FFakeRenderer : public IPtExportRenderer
	{
	public:
		explicit FFakeRenderer(UWorld* InWorld, int32 InBatch) : World(InWorld), Batch(InBatch) {}

		virtual bool Begin(UWorld& InWorld, int32 InWidth, int32 InHeight, const FTransform& /*View*/, float /*Fov*/, FString& /*OutError*/) override
		{
			Width = InWidth;
			Height = InHeight;
			SlotTimes.Init(-1.0, Batch);
			++Begins;
			return true;
		}
		virtual int32 GetBatchSize() const override { return Batch; }
		virtual void Capture(int32 Slot) override
		{
			const double Time = World->GetSubsystem<UPtPlaybackSubsystem>()->GetTime();
			SlotTimes[Slot] = Time;
			CaptureTimes.Add(Time);
			TArray<FVector> Locations;
			for (APtBallActor* Ball : World->GetSubsystem<UPtTableSubsystem>()->GetBalls(0))
			{
				Locations.Add(Ball->GetActorLocation());
				BallIds.AddUnique(Ball->GetBallId());
			}
			BallLocations.Add(Locations);
		}
		virtual bool Read(int32 Slot, TArray<FColor>& OutPixels, FString& OutError) override
		{
			const int32 Ms = FMath::RoundToInt32(SlotTimes[Slot] * 1000.0);
			OutPixels.Init(FColor(static_cast<uint8>(Ms & 0xFF), static_cast<uint8>((Ms >> 8) & 0xFF), 77, 255), Width * Height);
			OutPixels[0] = FColor(255, 0, 0, 255);
			return true;
		}
		virtual void End() override { ++Ends; }

		UWorld* World = nullptr;
		int32 Batch = 1;
		int32 Width = 0;
		int32 Height = 0;
		TArray<double> SlotTimes;
		TArray<double> CaptureTimes;
		TArray<TArray<FVector>> BallLocations;
		TArray<FString> BallIds;
		int32 Begins = 0;
		int32 Ends = 0;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtExportPartsTest, "PoolToolUE.Export.Parts", PtTestFlags)

bool FPtExportPartsTest::RunTest(const FString& Parameters)
{
	using namespace PtExportTest;
	IgnoreStandInWarnings(*this);
	const FScopedCVar PartFrames(TEXT("pt.Export.PartFrames"), 7);
	FPtTestWorld TestWorld;
	UWorld* World = TestWorld.Get();
	UPtExportSubsystem* Export = World->GetSubsystem<UPtExportSubsystem>();
	TSharedRef<FFakeRenderer> Fake = MakeShared<FFakeRenderer>(World, 3);
	Export->SetRenderer(Fake);
	TSharedRef<FPtMockLink> Mock = MakeExportMock();
	Export->SetLink(Mock);

	// Through the link, as in export mode: the request arrives, the export answers in parts.
	const double Fps = 10.0;
	const int64 Id = Mock->SimulateRenderFrames(TEXT("threecushion_spin"), 64, 32, Fps);
	FPtShotData Shot;
	FPtRenderFrames Request;
	FString Error;
	if (!TestTrue(TEXT("request sent"), Id != 0 && MakeRequest(TEXT("threecushion_spin"), 64, 32, Fps, false, Request, Shot)))
	{
		return false;
	}
	Mock->Flush();
	TestTrue(TEXT("busy once the request came"), Export->IsBusy());
	Export->FinishNow();
	TestFalse(TEXT("not busy after FinishNow"), Export->IsBusy());

	const int32 Expected = PtProtocol::ExpectedFrameCount(Shot.Trajectory->GetEndTime(), Fps);
	const TArray<FPtMockLink::FAnswer>& Answers = Mock->GetAnswers();
	int32 Total = 0;
	for (int32 Index = 0; Index < Answers.Num(); ++Index)
	{
		const FPtMockLink::FAnswer& Answer = Answers[Index];
		TestEqual(TEXT("answers render_frames"), Answer.RequestId, Id);
		TestEqual(TEXT("a frames part"), Answer.Type, FString(TEXT("frames")));
		TestEqual(TEXT("more on every part but the last"), Answer.bMore, Index + 1 < Answers.Num());
		TestTrue(FString::Printf(TEXT("part %d has 1 to 7 frames (%d)"), Index, Answer.FrameCount), Answer.FrameCount >= 1 && Answer.FrameCount <= 7);
		Total += Answer.FrameCount;
	}
	TestEqual(TEXT("frame count = ExpectedFrameCount(t_end, fps)"), Total, Expected);
	TestTrue(TEXT("several parts"), Answers.Num() >= Expected / 7);

	const TArray<TArray<uint8>>& Frames = Mock->GetReceivedFrames();
	if (!TestEqual(TEXT("frames received"), Frames.Num(), Expected))
	{
		return false;
	}
	for (int32 Index = 0; Index < Frames.Num(); ++Index)
	{
		FHeader Header;
		if (!TestTrue(FString::Printf(TEXT("frame %d is an image frame"), Index), ReadHeader(Frames[Index], Header)))
		{
			return false;
		}
		TestEqual(TEXT("index without gaps"), Header.Index, Index);
		TestTrue(TEXT("64 x 32 RGB"), Header.Width == 64 && Header.Height == 32 && Header.Channels == 3);
		// Top-left pixel first and in RGB order; the rest carries the time the frame shows.
		const uint8* Pixels = Frames[Index].GetData() + 20;
		TestTrue(TEXT("top-left pixel red, RGB order"), Pixels[0] == 255 && Pixels[1] == 0 && Pixels[2] == 0);
		const int32 Ms = Pixels[3] | (Pixels[4] << 8);
		TestEqual(FString::Printf(TEXT("frame %d shows t = i / fps"), Index), Ms, FMath::RoundToInt32(Index / Fps * 1000.0));
	}

	// The balls were where the trajectory says when each frame was captured (C2, or the stand-in while C2 is a stub).
	int32 Checked = 0;
	for (int32 Capture = 0; Capture < Fake->CaptureTimes.Num(); ++Capture)
	{
		const double Time = Fake->CaptureTimes[Capture];
		for (int32 Ball = 0; Ball < Fake->BallIds.Num() && Ball < Fake->BallLocations[Capture].Num(); ++Ball)
		{
			const int32 TrackIndex = Shot.Trajectory->FindBall(Fake->BallIds[Ball]);
			const FVector Expect = Shot.Trajectory->Sample(TrackIndex, Time).Location;
			if (!TestTrue(FString::Printf(TEXT("%s at t = %.3f"), *Fake->BallIds[Ball], Time),
				FVector::Dist(Fake->BallLocations[Capture][Ball], Expect) < 0.01))
			{
				return false;
			}
			++Checked;
		}
	}
	TestTrue(TEXT("ball positions checked"), Checked >= Expected * 3);
	TestEqual(TEXT("renderer begun and ended once"), Fake->Begins * 10 + Fake->Ends, 11);
	TestEqual(TEXT("stats: frames"), Export->GetLastStats().Frames, Expected);
	TestEqual(TEXT("stats: parts"), Export->GetLastStats().Parts, Answers.Num());
	TestTrue(TEXT("stats: no error"), Export->GetLastStats().Error.IsEmpty());
	TestFalse(TEXT("the player is not left stepping by hand"), World->GetSubsystem<UPtPlaybackSubsystem>()->HasShot());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtExportEveryShotTest, "PoolToolUE.Export.EveryShot", PtTestFlags)

bool FPtExportEveryShotTest::RunTest(const FString& Parameters)
{
	using namespace PtExportTest;
	IgnoreStandInWarnings(*this);
	FPtTestWorld TestWorld;
	UWorld* World = TestWorld.Get();
	UPtExportSubsystem* Export = World->GetSubsystem<UPtExportSubsystem>();
	Export->SetRenderer(MakeShared<FFakeRenderer>(World, 5));
	const TArray<FString> Names = PtTest::GoldenShotNames();
	TestTrue(TEXT("golden shots"), Names.Num() >= 5);
	bool bGray = false;
	for (const FString& Name : Names)
	{
		bGray = !bGray;
		TSharedRef<FPtMockLink> Mock = MakeExportMock();
		Export->SetLink(Mock);
		FPtRenderFrames Request;
		FPtShotData Shot;
		if (!TestTrue(Name + TEXT(": request"), MakeRequest(Name, 23, 14, 30.0, bGray, Request, Shot)))
		{
			continue;
		}
		Export->RenderFrames(7, Request, Shot);
		Export->FinishNow();
		const int32 Expected = PtProtocol::ExpectedFrameCount(Shot.Trajectory->GetEndTime(), 30.0);
		const TArray<TArray<uint8>>& Frames = Mock->GetReceivedFrames();
		TestEqual(Name + TEXT(": frame count"), Frames.Num(), Expected);
		TestTrue(Name + TEXT(": last part says no more"), Mock->GetAnswers().Num() > 0 && !Mock->GetAnswers().Last().bMore);
		FHeader Header;
		TestTrue(Name + TEXT(": last frame"), Frames.Num() > 0 && ReadHeader(Frames.Last(), Header) && Header.Index == Expected - 1 &&
			Header.Channels == (bGray ? 1 : 3) && Header.Width == 23 && Header.Height == 14);
		if (bGray && Frames.Num() > 0)
		{
			// The gray value is pooltool's rgb2gray of the colour, as PtImageFrame computes it.
			TArray<uint8> Reference;
			FString Error;
			const TArray<FColor> Red = {FColor(255, 0, 0, 255)};
			PtImageFrame::Encode(Red, 1, 1, 0, true, Reference, Error);
			TestEqual(Name + TEXT(": gray of the red pixel"), Frames[0][20], Reference[20]);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtExportErrorsTest, "PoolToolUE.Export.Errors", PtTestFlags)

bool FPtExportErrorsTest::RunTest(const FString& Parameters)
{
	using namespace PtExportTest;
	IgnoreStandInWarnings(*this);
	AddExpectedMessage(TEXT(" refused: "), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 9, false);
	FPtTestWorld TestWorld;
	UWorld* World = TestWorld.Get();
	UPtExportSubsystem* Export = World->GetSubsystem<UPtExportSubsystem>();
	Export->SetRenderer(MakeShared<FFakeRenderer>(World, 2));
	TSharedRef<FPtMockLink> Mock = MakeExportMock();
	Export->SetLink(Mock);
	FPtRenderFrames Good;
	FPtShotData Shot;
	if (!TestTrue(TEXT("request"), MakeRequest(TEXT("pool_pot"), 32, 16, 30.0, false, Good, Shot)))
	{
		return false;
	}

	struct FCase
	{
		const TCHAR* Name;
		TFunction<void(FPtRenderFrames&, FPtShotData&)> Break;
	};
	const FCase Cases[] = {
		{TEXT("width 0"), [](FPtRenderFrames& R, FPtShotData&) { R.Width = 0; }},
		{TEXT("height too large"), [](FPtRenderFrames& R, FPtShotData&) { R.Height = 20000; }},
		{TEXT("frame larger than a message"), [](FPtRenderFrames& R, FPtShotData&) { R.Width = 16000; R.Height = 16000; }},
		{TEXT("fps 0"), [](FPtRenderFrames& R, FPtShotData&) { R.Fps = 0.0; }},
		{TEXT("fps negative"), [](FPtRenderFrames& R, FPtShotData&) { R.Fps = -30.0; }},
		{TEXT("too many frames"), [](FPtRenderFrames& R, FPtShotData&) { R.Fps = 1.0e9; }},
		{TEXT("no table"), [](FPtRenderFrames&, FPtShotData& S) { S.Header.Table.Reset(); }},
		{TEXT("no balls"), [](FPtRenderFrames&, FPtShotData& S) { S.Header.Balls.Reset(); }},
		{TEXT("no trajectory"), [](FPtRenderFrames&, FPtShotData& S) { S.Trajectory.Reset(); }},
	};
	int64 Id = 100;
	for (const FCase& Case : Cases)
	{
		FPtRenderFrames Request = Good;
		FPtShotData Broken = Shot;
		Case.Break(Request, Broken);
		Export->RenderFrames(++Id, Request, Broken);
		const FPtMockLink::FAnswer& Answer = Mock->GetAnswers().Last();
		TestTrue(FString::Printf(TEXT("%s: invalid_field"), Case.Name), Answer.RequestId == Id && Answer.Type == TEXT("error") &&
			Answer.ErrorCode == PtProtocol::ErrorCode::InvalidField);
		TestFalse(FString::Printf(TEXT("%s: not busy"), Case.Name), Export->IsBusy());
		TestFalse(FString::Printf(TEXT("%s: stats say why"), Case.Name), Export->GetLastStats().Error.IsEmpty());
	}

	// One request at a time: a second one while busy is refused, the first one completes.
	Export->RenderFrames(500, Good, Shot);
	Export->RenderFrames(501, Good, Shot);
	TestTrue(TEXT("second request: not_allowed"), Mock->GetAnswers().Last().RequestId == 501 &&
		Mock->GetAnswers().Last().ErrorCode == PtProtocol::ErrorCode::NotAllowed);
	Export->FinishNow();
	TestTrue(TEXT("first request answered to the end"), Mock->GetAnswers().Last().RequestId == 500 && !Mock->GetAnswers().Last().bMore &&
		Mock->GetReceivedFrames().Num() == PtProtocol::ExpectedFrameCount(Shot.Trajectory->GetEndTime(), 30.0));

	// A static shot (nothing moves, t_end 0) is one frame. Built from pool_pot's first samples.
	FPtRenderFrames Still = Good;
	FPtShotData StillShot = Shot;
	{
		TArray<uint8> Bytes;
		auto Put = [&Bytes](const void* Data, int32 Size) { Bytes.Append(static_cast<const uint8*>(Data), Size); };
		const uint16 Version = 1;
		const uint16 Count = static_cast<uint16>(Shot.Trajectory->NumBalls());
		const float Dt = 0.01f;
		const uint32 Zero = 0;
		Put("PTTR", 4);
		Put(&Version, 2);
		Put(&Count, 2);
		Put(&Dt, 4);
		Put(&Zero, 4);
		for (int32 Ball = 0; Ball < Count; ++Ball)
		{
			char Name[32] = {};
			const FTCHARToUTF8 Utf8(*Shot.Trajectory->GetBallId(Ball));
			FMemory::Memcpy(Name, Utf8.Get(), FMath::Min(Utf8.Length(), 31));
			const uint32 Samples = 2;
			Put(Name, 32);
			Put(&Samples, 4);
			Put(&Zero, 4);
		}
		for (int32 Ball = 0; Ball < Count; ++Ball)
		{
			const FPtBallPose Pose = Shot.Trajectory->Sample(Ball, 0.0);
			const PoolToolCore::PtVector P = PtUnits::ToPooltoolPosition(Pose.Location);
			const float Row[8] = {0.0f, static_cast<float>(P.X), static_cast<float>(P.Y), static_cast<float>(P.Z), 1.0f, 0.0f, 0.0f, 0.0f};
			Put(Row, sizeof(Row));
			Put(Row, sizeof(Row));
		}
		FPtShotData Parsed;
		FString Error;
		if (!TestTrue(TEXT("static trajectory parses ") + Error, FPtShotData::FromHeader(Shot.Header, Bytes, Parsed, Error)))
		{
			return false;
		}
		StillShot.Trajectory = Parsed.Trajectory;
	}
	const int32 Before = Mock->GetReceivedFrames().Num();
	Export->RenderFrames(600, Still, StillShot);
	Export->FinishNow();
	TestEqual(TEXT("a static shot is one frame"), Mock->GetReceivedFrames().Num() - Before, 1);
	TestTrue(TEXT("in one last part"), Mock->GetAnswers().Last().RequestId == 600 && Mock->GetAnswers().Last().FrameCount == 1 &&
		!Mock->GetAnswers().Last().bMore);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtExportStandInsTest, "PoolToolUE.Export.StandIns", PtTestFlags)

bool FPtExportStandInsTest::RunTest(const FString& Parameters)
{
	PtExportTest::IgnoreStandInWarnings(*this);
	// The default view frames every table of the welcome at both export sizes: every corner
	// of the table's box inside the frame, and the table not tiny.
	TSharedRef<FPtMockLink> Mock = MakeShared<FPtMockLink>();
	Mock->SetAutoFlush(false);
	Mock->Connect(FPtLinkOptions());
	Mock->Flush();
	if (!TestTrue(TEXT("welcome with table geometries"), Mock->GetWelcome().IsSet() && Mock->GetWelcome()->TableGeometries.IsSet()))
	{
		return false;
	}
	for (const TPair<FString, FPtTableGeometry>& Entry : Mock->GetWelcome()->TableGeometries.GetValue())
	{
		const FPtTableGeometry& Geometry = Entry.Value;
		for (const FIntPoint Size : {FIntPoint(230, 144), FIntPoint(1280, 720), FIntPoint(100, 200)})
		{
			FTransform View;
			float Fov = 0.0f;
			FPtExportStandIns::FramingView(Geometry, Size.X, Size.Y, View, Fov);
			const double TanH = FMath::Tan(FMath::DegreesToRadians(Fov * 0.5));
			const double TanV = TanH * Size.Y / Size.X;
			double Widest = 0.0;
			bool bInside = true;
			for (const double X : {Geometry.Box.YMin, Geometry.Box.YMax})
			{
				for (const double Y : {Geometry.Box.XMin, Geometry.Box.XMax})
				{
					const FVector Local = View.InverseTransformVectorNoScale(FVector(X, Y, Geometry.Box.Top) * 100.0 - View.GetLocation());
					const double U = Local.Y / (Local.X * TanH);
					const double V = Local.Z / (Local.X * TanV);
					bInside &= Local.X > 0.0 && FMath::Abs(U) <= 0.93 && FMath::Abs(V) <= 0.93;
					Widest = FMath::Max(Widest, FMath::Max(FMath::Abs(U), FMath::Abs(V)));
				}
			}
			const FString What = FString::Printf(TEXT("%s at %d x %d"), *Entry.Key, Size.X, Size.Y);
			TestTrue(What + TEXT(": the whole table in the frame"), bInside);
			TestTrue(What + FString::Printf(TEXT(": the table fills the frame (%.2f)"), Widest), Widest > 0.75);
		}
	}

	// Stand-in meshes only where C3 gave none.
	FPtTestWorld TestWorld;
	UWorld* World = TestWorld.Get();
	AActor* Bare = World->SpawnActor<APtBallActor>();
	TMap<FString, TWeakObjectPtr<AActor>> Balls;
	Balls.Add(TEXT("cue"), Bare);
	FPtExportStandIns::DressScene(nullptr, FPtTableGeometry(), Balls);
	TestNotNull(TEXT("a ball without a mesh gets one"), Bare->FindComponentByClass<UPrimitiveComponent>());
	const int32 Components = Bare->GetComponents().Num();
	FPtExportStandIns::DressScene(nullptr, FPtTableGeometry(), Balls);
	TestEqual(TEXT("a ball with a mesh is left alone"), Bare->GetComponents().Num(), Components);
	TestTrue(TEXT("cue and 1 differ"), FPtExportStandIns::BallColour(TEXT("cue")) != FPtExportStandIns::BallColour(TEXT("1")));
	TestTrue(TEXT("9 like 1"), FPtExportStandIns::BallColour(TEXT("9")) == FPtExportStandIns::BallColour(TEXT("1")));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
