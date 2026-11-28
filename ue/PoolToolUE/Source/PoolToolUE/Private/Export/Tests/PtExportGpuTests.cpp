// Owner: C14 (frame export). Rendering tests (`run_tests.ps1 -Gpu -Filter PoolToolGpu.Export`):
// real frames from the scene capture in a test world lit like the game's level. They check
// what only real pixels show: the balls are where the trajectory puts them in every frame
// (projected through the export's view), the protocol camera is applied, gray is
// pooltool's rgb2gray of the same frame, and how fast it goes. Pass -PtExportPng=<dir>
// through -ExtraArgs to look at the frames.

#include "Core/Tests/PtTestUtils.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/DirectionalLightComponent.h"
#include "Components/RectLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/PtImageFrame.h"
#include "DynamicRHI.h"
#include "Engine/DirectionalLight.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/RectLight.h"
#include "Engine/SkyLight.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "Export/PtExportSubsystem.h"
#include "Export/Tests/PtExportTestUtils.h"
#include "Misc/App.h"

namespace PtExportGpuTest
{
	using namespace PtExportTest;

	/** The light set of Scripts/build_level.py (lamp, fill, sky light, fixed exposure, floor), so frames look as in the game. */
	void LightLikeTheLevel(UWorld& World)
	{
		if (AStaticMeshActor* Floor = World.SpawnActor<AStaticMeshActor>(FVector(142.0, 71.0, -70.8), FRotator::ZeroRotator))
		{
			Floor->GetStaticMeshComponent()->SetMobility(EComponentMobility::Movable);
			Floor->GetStaticMeshComponent()->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane")));
			Floor->SetActorScale3D(FVector(30.0, 30.0, 1.0));
		}
		if (ARectLight* Lamp = World.SpawnActor<ARectLight>(FVector(142.0, 71.0, 199.0), FRotator(-90.0, 0.0, 0.0)))
		{
			URectLightComponent* Light = Lamp->RectLightComponent;
			Light->SetMobility(EComponentMobility::Movable);
			Light->SetSourceWidth(200.0f);
			Light->SetSourceHeight(60.0f);
			Light->SetIntensity(40.0f);
			Light->SetAttenuationRadius(1000.0f);
		}
		if (ADirectionalLight* Fill = World.SpawnActor<ADirectionalLight>(FVector(0.0, 0.0, 400.0), FRotator(-55.0, 30.0, 0.0)))
		{
			Fill->GetLightComponent()->SetMobility(EComponentMobility::Movable);
			Fill->GetLightComponent()->SetIntensity(1.5f);
		}
		if (ASkyLight* Sky = World.SpawnActor<ASkyLight>(FVector(0.0, 0.0, 300.0), FRotator::ZeroRotator))
		{
			Sky->GetLightComponent()->SetMobility(EComponentMobility::Movable);
			Sky->GetLightComponent()->SetIntensity(0.6f);
			Sky->GetLightComponent()->bLowerHemisphereIsBlack = false;
			Sky->GetLightComponent()->MarkRenderStateDirty();
		}
		if (APostProcessVolume* Exposure = World.SpawnActor<APostProcessVolume>())
		{
			Exposure->bUnbound = true;
			Exposure->Settings.bOverride_AutoExposureMethod = true;
			Exposure->Settings.AutoExposureMethod = EAutoExposureMethod::AEM_Manual;
			Exposure->Settings.bOverride_AutoExposureBias = true;
			Exposure->Settings.AutoExposureBias = 10.0f;
		}
	}

	bool CanRender(FAutomationTestBase& Test)
	{
		return Test.TestTrue(TEXT("this editor can render (run with run_tests.ps1 -Gpu)"),
			FApp::CanEverRender() && GDynamicRHI != nullptr && !FString(GDynamicRHI->GetName()).Contains(TEXT("Null")));
	}

	/** One export run and what came back. */
	struct FRun
	{
		TSharedPtr<FPtMockLink> Mock;
		FPtRenderFrames Request;
		FPtShotData Shot;
		FPtExportStats Stats;

		const TArray<TArray<uint8>>& Frames() const { return Mock->GetReceivedFrames(); }

		/** Luma (0 to 255) at pixel X, Y of frame Index, or -1 outside. */
		double Luma(int32 Index, int32 X, int32 Y) const
		{
			if (X < 0 || Y < 0 || X >= Request.Width || Y >= Request.Height)
			{
				return -1.0;
			}
			const int32 Channels = Request.bGray ? 1 : 3;
			const uint8* Pixel = Frames()[Index].GetData() + 20 + (static_cast<int64>(Y) * Request.Width + X) * Channels;
			return Channels == 1 ? Pixel[0] : 0.299 * Pixel[0] + 0.587 * Pixel[1] + 0.114 * Pixel[2];
		}

		/** The brightest pixel within Radius of a point. */
		double BrightestNear(int32 Index, const FVector2D& Point, int32 Radius = 1) const
		{
			double Best = -1.0;
			for (int32 Dy = -Radius; Dy <= Radius; ++Dy)
			{
				for (int32 Dx = -Radius; Dx <= Radius; ++Dx)
				{
					Best = FMath::Max(Best, Luma(Index, FMath::RoundToInt32(Point.X) + Dx, FMath::RoundToInt32(Point.Y) + Dy));
				}
			}
			return Best;
		}

		/** Where a world point lands in the frame (the export's view, horizontal field of view). */
		bool Project(const FVector& WorldPoint, FVector2D& Out) const
		{
			const FVector Local = Stats.View.InverseTransformVectorNoScale(WorldPoint - Stats.View.GetLocation());
			if (Local.X <= 1.0)
			{
				return false;
			}
			const double TanH = FMath::Tan(FMath::DegreesToRadians(Stats.FovDegrees * 0.5));
			const double TanV = TanH * Request.Height / Request.Width;
			Out.X = (1.0 + Local.Y / (Local.X * TanH)) * 0.5 * Request.Width;
			Out.Y = (1.0 - Local.Z / (Local.X * TanV)) * 0.5 * Request.Height;
			return Out.X >= 2.0 && Out.Y >= 2.0 && Out.X < Request.Width - 2.0 && Out.Y < Request.Height - 2.0;
		}
	};

	bool Render(FAutomationTestBase& Test, UPtExportSubsystem& Export, const FString& Fixture, int32 Width, int32 Height, double Fps,
		bool bGray, const TOptional<FPtCamera>& Camera, FRun& Out)
	{
		if (!Test.TestTrue(Fixture + TEXT(": request"), MakeRequest(Fixture, Width, Height, Fps, bGray, Out.Request, Out.Shot)))
		{
			return false;
		}
		Out.Request.Camera = Camera;
		Out.Mock = MakeExportMock();
		Export.SetLink(Out.Mock);
		Export.RenderFrames(1, Out.Request, Out.Shot);
		Export.FinishNow();
		Out.Stats = Export.GetLastStats();
		const int32 Expected = PtProtocol::ExpectedFrameCount(Out.Shot.Trajectory->GetEndTime(), Fps);
		const FString What = FString::Printf(TEXT("%s %d x %d %s"), *Fixture, Width, Height, bGray ? TEXT("gray") : TEXT("rgb"));
		if (!Test.TestTrue(What + TEXT(": rendered without error ") + Out.Stats.Error, Out.Stats.Error.IsEmpty()) ||
			!Test.TestEqual(What + TEXT(": frame count"), Out.Frames().Num(), Expected))
		{
			return false;
		}
		for (int32 Index = 0; Index < Out.Frames().Num(); ++Index)
		{
			FHeader Header;
			if (!ReadHeader(Out.Frames()[Index], Header) || Header.Index != Index || Header.Width != Width || Header.Height != Height ||
				Header.Channels != (bGray ? 1 : 3))
			{
				Test.AddError(FString::Printf(TEXT("%s: frame %d has a wrong header"), *What, Index));
				return false;
			}
		}
		Test.TestFalse(What + TEXT(": last part says no more"), Out.Mock->GetAnswers().Last().bMore);
		Test.AddInfo(FString::Printf(TEXT("%s: %d frames in %d parts, prepare %.2f s, %.1f frames/s (batch %d)"), *What, Expected,
			Out.Stats.Parts, Out.Stats.PrepareSeconds, Out.Stats.FramesPerSecond(), Out.Stats.BatchSize));
		return true;
	}

	/** How far (pixels) the nearest visible ball is from Pixel in frame Index; a large number when none is in the frame. */
	double NearestBall(const FRun& Run, int32 Index, const FVector2D& Pixel)
	{
		const FPtTrajectory& Trajectory = *Run.Shot.Trajectory;
		double Nearest = 1.0e9;
		for (int32 Ball = 0; Ball < Trajectory.NumBalls(); ++Ball)
		{
			const FPtBallPose Pose = Trajectory.Sample(Ball, Index / Run.Request.Fps);
			FVector2D BallPixel;
			if (Pose.bVisible && Run.Project(Pose.Location, BallPixel))
			{
				Nearest = FMath::Min(Nearest, FVector2D::Distance(Pixel, BallPixel));
			}
		}
		return Nearest;
	}

	/**
	 * The ball is in every checked frame where the trajectory puts it: the pixels at its
	 * projected centre are clearly brighter (a white ball on dark cloth) than the same
	 * pixels in a frame where no ball is near them.
	 */
	void CheckBallFollowsTrajectory(FAutomationTestBase& Test, const FRun& Run, const FString& BallId)
	{
		const FPtTrajectory& Trajectory = *Run.Shot.Trajectory;
		const int32 Ball = Trajectory.FindBall(BallId);
		const int32 Count = Run.Frames().Num();
		int32 Checked = 0;
		for (const int32 Index : {0, Count / 8, Count / 4, Count / 2, Count - 1})
		{
			const FPtBallPose Here = Trajectory.Sample(Ball, Index / Run.Request.Fps);
			FVector2D Pixel;
			if (!Here.bVisible || !Run.Project(Here.Location, Pixel))
			{
				continue;
			}
			int32 Away = INDEX_NONE;
			double Clearest = 0.0;
			for (int32 Other = 0; Other < Count; ++Other)
			{
				const double Clearance = NearestBall(Run, Other, Pixel);
				if (Clearance > Clearest)
				{
					Clearest = Clearance;
					Away = Other;
				}
			}
			if (Away == INDEX_NONE || Clearest < 6.0)
			{
				continue;
			}
			// Where the brightest pixel near the point is, for the message when this fails.
			FIntPoint Peak(0, 0);
			double PeakLuma = -1.0;
			for (int32 Dy = -6; Dy <= 6; ++Dy)
			{
				for (int32 Dx = -6; Dx <= 6; ++Dx)
				{
					const double Value = Run.Luma(Index, FMath::RoundToInt32(Pixel.X) + Dx, FMath::RoundToInt32(Pixel.Y) + Dy);
					if (Value > PeakLuma)
					{
						PeakLuma = Value;
						Peak = FIntPoint(Dx, Dy);
					}
				}
			}
			const double Present = Run.BrightestNear(Index, Pixel);
			const double Absent = Run.BrightestNear(Away, Pixel);
			Test.TestTrue(FString::Printf(TEXT("%s in frame %d at (%.1f, %.1f): luma %.0f, in frame %d without a ball %.0f (brightest within 6 px: %.0f at %+d, %+d)"),
				*BallId, Index, Pixel.X, Pixel.Y, Present, Away, Absent, PeakLuma, Peak.X, Peak.Y), Present > Absent + 25.0);
			++Checked;
		}
		Test.TestTrue(TEXT("frames checked for the ball"), Checked >= 3);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtExportGpuFramesTest, "PoolToolGpu.Export.Frames", PtTestFlags)

bool FPtExportGpuFramesTest::RunTest(const FString& Parameters)
{
	using namespace PtExportGpuTest;
	IgnoreStandInWarnings(*this);
	if (!CanRender(*this))
	{
		return false;
	}
	FPtTestWorld TestWorld;
	UWorld* World = TestWorld.Get();
	LightLikeTheLevel(*World);
	TestWorld.Tick(0.016f);
	UPtExportSubsystem* Export = World->GetSubsystem<UPtExportSubsystem>();

	// The default view (camera null), as pooltool's render() sends it by default.
	FRun Run;
	if (!Render(*this, *Export, TEXT("pool_pot"), 230, 144, 30.0, false, {}, Run))
	{
		return false;
	}
	// The picture is a scene, not a flat colour.
	double Sum = 0.0;
	double SumSquares = 0.0;
	for (int32 Y = 0; Y < 144; ++Y)
	{
		for (int32 X = 0; X < 230; ++X)
		{
			const double Value = Run.Luma(0, X, Y);
			Sum += Value;
			SumSquares += Value * Value;
		}
	}
	const double Mean = Sum / (230 * 144);
	const double Deviation = FMath::Sqrt(FMath::Max(0.0, SumSquares / (230 * 144) - Mean * Mean));
	TestTrue(FString::Printf(TEXT("frame 0 shows a scene (mean luma %.0f, deviation %.0f)"), Mean, Deviation), Deviation > 10.0 && Mean > 5.0);
	CheckBallFollowsTrajectory(*this, Run, TEXT("cue"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtExportGpuGrayCameraTest, "PoolToolGpu.Export.GrayAndCamera", PtTestFlags)

bool FPtExportGpuGrayCameraTest::RunTest(const FString& Parameters)
{
	using namespace PtExportGpuTest;
	IgnoreStandInWarnings(*this);
	if (!CanRender(*this))
	{
		return false;
	}
	FPtTestWorld TestWorld;
	UWorld* World = TestWorld.Get();
	LightLikeTheLevel(*World);
	TestWorld.Tick(0.016f);
	UPtExportSubsystem* Export = World->GetSubsystem<UPtExportSubsystem>();

	// A protocol camera straight down over the table (pooltool's frame, metres; fov horizontal).
	FPtRenderFrames Probe;
	FPtShotData ProbeShot;
	if (!TestTrue(TEXT("pool_pot"), MakeRequest(TEXT("pool_pot"), 8, 8, 1.0, false, Probe, ProbeShot)))
	{
		return false;
	}
	const FPtTableGeometry& Table = ProbeShot.Header.Table.GetValue();
	FPtCamera Camera;
	Camera.Position = PoolToolCore::PtVector{Table.W * 0.5, Table.L * 0.5, 2.2};
	Camera.LookAt = PoolToolCore::PtVector{Table.W * 0.5, Table.L * 0.5, 0.0};
	Camera.Up = PoolToolCore::PtVector{0.0, 1.0, 0.0};
	Camera.Fov = 80.0;

	FRun Rgb;
	FRun Gray;
	if (!Render(*this, *Export, TEXT("pool_pot"), 160, 100, 15.0, false, Camera, Rgb) ||
		!Render(*this, *Export, TEXT("pool_pot"), 160, 100, 15.0, true, Camera, Gray))
	{
		return false;
	}
	TestTrue(TEXT("the protocol camera is used"),
		FVector::Dist(Rgb.Stats.View.GetLocation(), PtUnits::ToUnrealLocation(Camera.Position)) < 0.1 &&
		FMath::IsNearlyEqual(Rgb.Stats.FovDegrees, 80.0f, 0.01f));
	CheckBallFollowsTrajectory(*this, Rgb, TEXT("cue"));

	// Gray is pooltool's rgb2gray of the same frame (frames depend on t only, so the two runs match).
	int32 Off = 0;
	int32 Total = 0;
	for (int32 Index = 0; Index < Rgb.Frames().Num(); ++Index)
	{
		const TArray<uint8>& Colour = Rgb.Frames()[Index];
		TArray<FColor> Pixels;
		Pixels.SetNumUninitialized(160 * 100);
		for (int32 Pixel = 0; Pixel < Pixels.Num(); ++Pixel)
		{
			Pixels[Pixel] = FColor(Colour[20 + Pixel * 3], Colour[21 + Pixel * 3], Colour[22 + Pixel * 3], 255);
		}
		TArray<uint8> Expected;
		FString Error;
		PtImageFrame::Encode(Pixels, 160, 100, Index, true, Expected, Error);
		const TArray<uint8>& Actual = Gray.Frames()[Index];
		for (int32 Pixel = 20; Pixel < Actual.Num(); ++Pixel)
		{
			Off += FMath::Abs(static_cast<int32>(Actual[Pixel]) - static_cast<int32>(Expected[Pixel])) > 2 ? 1 : 0;
			++Total;
		}
	}
	TestTrue(FString::Printf(TEXT("gray = rgb2gray(rgb) within 2 levels (%d of %d pixels off)"), Off, Total), Off <= Total / 500);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtExportGpuThroughputTest, "PoolToolGpu.Export.Throughput", PtTestFlags)

bool FPtExportGpuThroughputTest::RunTest(const FString& Parameters)
{
	using namespace PtExportGpuTest;
	IgnoreStandInWarnings(*this);
	if (!CanRender(*this))
	{
		return false;
	}
	FPtTestWorld TestWorld;
	UWorld* World = TestWorld.Get();
	LightLikeTheLevel(*World);
	TestWorld.Tick(0.016f);
	UPtExportSubsystem* Export = World->GetSubsystem<UPtExportSubsystem>();
	for (const FIntPoint Size : {FIntPoint(230, 144), FIntPoint(1280, 720)})
	{
		FRun Run;
		if (!Render(*this, *Export, TEXT("threecushion_spin"), Size.X, Size.Y, 30.0, false, {}, Run))
		{
			return false;
		}
		TestTrue(TEXT("frames per second measured"), Run.Stats.FramesPerSecond() > 0.0);
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
