// Camera tests (owner: C5). Headless: no viewport, so the aspect ratio is 16:9.

#include "Core/Tests/PtTestUtils.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Camera/PtCameraSubsystem.h"
#include "Core/PtUnits.h"
#include "Engine/World.h"

namespace
{
	FPtTableGeometry MakeTable(double W, double L)
	{
		FPtTableGeometry Table;
		Table.TableType = TEXT("BILLIARD");
		Table.W = W;
		Table.L = L;
		Table.Box.XMin = -0.15;
		Table.Box.XMax = W + 0.15;
		Table.Box.YMin = -0.15;
		Table.Box.YMax = L + 0.15;
		Table.Box.Top = 0.05;
		Table.Box.Floor = -0.708;
		return Table;
	}

	/** Is the world point inside the view of the camera (horizontal fov, 16:9)? */
	bool InView(const FTransform& View, float HFov, const FVector& Point, float Aspect = 16.0f / 9.0f)
	{
		const FRotationMatrix Axes(View.Rotator());
		const FVector Rel = Point - View.GetLocation();
		const double Depth = FVector::DotProduct(Rel, Axes.GetUnitAxis(EAxis::X));
		const double Half = FMath::Tan(FMath::DegreesToRadians(HFov * 0.5));
		return Depth > 0.0 && FMath::Abs(FVector::DotProduct(Rel, Axes.GetUnitAxis(EAxis::Y))) <= Half * Depth
			&& FMath::Abs(FVector::DotProduct(Rel, Axes.GetUnitAxis(EAxis::Z))) <= Half / Aspect * Depth;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtCameraOrbitTest, "PoolToolUE.Camera.Orbit", PtTestFlags)

bool FPtCameraOrbitTest::RunTest(const FString& Parameters)
{
	FPtTestWorld TestWorld;
	UPtCameraSubsystem* Cameras = TestWorld.Get()->GetSubsystem<UPtCameraSubsystem>();
	const FVector Focus(60.0, 40.0, 3.0);
	Cameras->SetFocus(Focus);
	Cameras->SetMode(EPtCameraMode::Orbit);
	TestEqual(TEXT("mode"), Cameras->GetMode(), EPtCameraMode::Orbit);
	TestNotNull(TEXT("camera actor"), Cameras->GetCameraActor());

	auto LooksAtFocus = [&](const TCHAR* What)
	{
		const FTransform View = Cameras->GetViewTransform();
		const FVector Ahead = View.GetLocation() + View.GetRotation().GetForwardVector() * Cameras->GetDistance();
		TestTrue(FString::Printf(TEXT("%s: looks at the focus (%s)"), What, *(Ahead - Focus).ToString()), Ahead.Equals(Focus, 1e-3));
	};
	LooksAtFocus(TEXT("start"));

	// pooltool's mouse: yaw to the right, theta up, clamped to 0..90.
	const double Yaw0 = Cameras->GetYaw();
	Cameras->Orbit(30.0f, 10.0f);
	TestNearlyEqual(TEXT("yaw"), Cameras->GetYaw(), FRotator::NormalizeAxis(Yaw0 + 30.0), 1e-9);
	LooksAtFocus(TEXT("after orbit"));
	Cameras->Orbit(0.0f, 500.0f);
	TestNearlyEqual(TEXT("theta clamped at the zenith"), Cameras->GetTheta(), 90.0, 1e-9);
	TestNearlyEqual(TEXT("pitch straight down"), Cameras->GetViewTransform().Rotator().Pitch, -90.0, 1e-3);
	Cameras->Orbit(0.0f, -500.0f);
	TestNearlyEqual(TEXT("theta clamped at the horizon"), Cameras->GetTheta(), 0.0, 1e-9);
	TestTrue(TEXT("camera above the cloth"), Cameras->GetViewTransform().GetLocation().Z >= Focus.Z - 1e-6);

	// Zoom multiplies the distance by (1 - s).
	const double Distance = Cameras->GetDistance();
	Cameras->Zoom(0.25f);
	TestNearlyEqual(TEXT("zoom in"), Cameras->GetDistance(), Distance * 0.75, 1e-9);
	Cameras->Zoom(-0.5f);
	TestNearlyEqual(TEXT("zoom out"), Cameras->GetDistance(), Distance * 0.75 * 1.5, 1e-9);
	Cameras->Zoom(0.9f);
	for (int32 I = 0; I < 40; ++I)
	{
		Cameras->Zoom(0.9f);
	}
	TestTrue(TEXT("zoom has a lower limit"), Cameras->GetDistance() >= 15.0);
	LooksAtFocus(TEXT("after zoom"));

	// Pan moves the focus on the cloth relative to the view direction.
	Cameras->Orbit(0.0f, 20.0f);
	const double Yaw = FMath::DegreesToRadians(Cameras->GetYaw());
	const FVector Before = Cameras->GetFocus();
	Cameras->Pan(FVector2D(0.0, 10.0));
	TestTrue(TEXT("pan away"), (Cameras->GetFocus() - Before).Equals(FVector(10.0 * FMath::Cos(Yaw), 10.0 * FMath::Sin(Yaw), 0.0), 1e-6));
	const FVector Mid = Cameras->GetFocus();
	Cameras->Pan(FVector2D(10.0, 0.0));
	TestTrue(TEXT("pan right"), (Cameras->GetFocus() - Mid).Equals(FVector(-10.0 * FMath::Sin(Yaw), 10.0 * FMath::Cos(Yaw), 0.0), 1e-6));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtCameraAimTest, "PoolToolUE.Camera.Aim", PtTestFlags)

bool FPtCameraAimTest::RunTest(const FString& Parameters)
{
	FPtTestWorld TestWorld;
	UPtCameraSubsystem* Cameras = TestWorld.Get()->GetSubsystem<UPtCameraSubsystem>();
	const FVector Ball = PtUnits::ToUnrealLocation(PoolToolCore::PtVector{0.5, 0.6, 0.02858});
	Cameras->SetFocus(Ball);
	Cameras->SetMode(EPtCameraMode::Aim);

	// The cue shoots along pooltool's phi = 30; the camera is behind the ball, looking along it.
	const double Yaw = PtUnits::YawFromPhi(30.0);
	Cameras->SetAimYaw(Yaw);
	const FTransform View = Cameras->GetViewTransform();
	TestNearlyEqual(TEXT("looks along the aim"), FRotator::NormalizeAxis(View.Rotator().Yaw - Yaw), 0.0, 1e-3);
	const FVector Ahead = View.GetLocation() + View.GetRotation().GetForwardVector() * Cameras->GetDistance();
	TestTrue(TEXT("looks at the cue ball"), Ahead.Equals(Ball, 1e-3));
	// Behind the ball: in pooltool terms, the camera sits at phi + 180.
	const PoolToolCore::PtVector CameraPt = PtUnits::ToPooltoolPosition(View.GetLocation());
	const double BackPhi = FMath::RadiansToDegrees(FMath::Atan2(CameraPt.Y - 0.6, CameraPt.X - 0.5));
	TestNearlyEqual(TEXT("camera at phi + 180"), FMath::Fmod(BackPhi + 360.0, 360.0), 210.0, 1e-3);

	// The camera stays above the cue (elevation + 2 degrees).
	Cameras->SetCueElevation(25.0f);
	TestTrue(TEXT("theta lifted above the cue"), Cameras->GetTheta() >= 27.0 - 1e-9);
	Cameras->Orbit(0.0f, -80.0f);
	TestNearlyEqual(TEXT("theta stops at the cue"), Cameras->GetTheta(), 27.0, 1e-9);
	Cameras->SetCueElevation(0.0f);
	Cameras->Orbit(0.0f, -80.0f);
	TestNearlyEqual(TEXT("theta lower with a flat cue"), Cameras->GetTheta(), 2.0, 1e-9);

	// Orbit changes the aim direction (C8 reads it back), pan does nothing in aim mode.
	Cameras->Orbit(15.0f, 0.0f);
	TestNearlyEqual(TEXT("yaw after orbit"), Cameras->GetYaw(), FRotator::NormalizeAxis(Yaw + 15.0), 1e-9);
	const FVector Focus = Cameras->GetFocus();
	Cameras->Pan(FVector2D(30.0, 30.0));
	TestTrue(TEXT("no pan in aim mode"), Cameras->GetFocus().Equals(Focus, 1e-9));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtCameraProtocolTest, "PoolToolUE.Camera.ApplyCamera", PtTestFlags)

bool FPtCameraProtocolTest::RunTest(const FString& Parameters)
{
	FPtTestWorld TestWorld;
	UPtCameraSubsystem* Cameras = TestWorld.Get()->GetSubsystem<UPtCameraSubsystem>();

	FPtCamera Protocol;
	Protocol.Position = PoolToolCore::PtVector{0.5, -1.0, 1.2};
	Protocol.LookAt = PoolToolCore::PtVector{0.5, 1.0, 0.0};
	Protocol.Fov = 60.0;
	Cameras->ApplyCamera(Protocol);
	TestEqual(TEXT("mode Fixed"), Cameras->GetMode(), EPtCameraMode::Fixed);
	const FTransform View = Cameras->GetViewTransform();
	TestTrue(TEXT("position in cm"), View.GetLocation().Equals(FVector(-100.0, 50.0, 120.0), 1e-6));
	const FVector Forward = View.GetRotation().GetForwardVector();
	const FVector Wanted = (FVector(100.0, 50.0, 0.0) - FVector(-100.0, 50.0, 120.0)).GetSafeNormal();
	TestTrue(TEXT("looks at the point"), Forward.Equals(Wanted, 1e-6));
	TestNearlyEqual(TEXT("horizontal fov"), Cameras->GetFieldOfView(), 60.0f, 1e-4f);
	ACameraActor* Actor = Cameras->GetCameraActor();
	TestFalse(TEXT("no aspect constraint by default"), Actor->GetCameraComponent()->bConstrainAspectRatio);

	// An export's aspect ratio is constrained, and a camera without fov gets pooltool's lens.
	Protocol.Fov.Reset();
	Cameras->ApplyCamera(Protocol, 230.0f / 144.0f);
	TestTrue(TEXT("aspect constrained"), Actor->GetCameraComponent()->bConstrainAspectRatio);
	TestNearlyEqual(TEXT("aspect"), Actor->GetCameraComponent()->AspectRatio, 230.0f / 144.0f, 1e-5f);
	TestNearlyEqual(TEXT("default fov at 1.6"), Cameras->GetFieldOfView(), UPtCameraSubsystem::DefaultHorizontalFov(230.0f / 144.0f), 1e-3f);
	TestNearlyEqual(TEXT("46.5 degrees at 1.6"), UPtCameraSubsystem::DefaultHorizontalFov(1.6f), 46.4f, 0.2f);

	// A view straight down with up = +y of the table: the image's top is pooltool's +y.
	FPtCamera Down;
	Down.Position = PoolToolCore::PtVector{0.5, 1.0, 3.0};
	Down.LookAt = PoolToolCore::PtVector{0.5, 1.0, 0.0};
	Down.Up = PoolToolCore::PtVector{0.0, 1.0, 0.0};
	Cameras->ApplyCamera(Down);
	const FRotationMatrix Axes(Cameras->GetViewTransform().Rotator());
	TestTrue(TEXT("looks down"), Axes.GetUnitAxis(EAxis::X).Equals(FVector(0, 0, -1), 1e-6));
	TestTrue(TEXT("up is pooltool +y (Unreal +X)"), Axes.GetUnitAxis(EAxis::Z).Equals(FVector(1, 0, 0), 1e-6));
	Down.Up = PoolToolCore::PtVector{1.0, 0.0, 0.0};
	Cameras->ApplyCamera(Down);
	const FRotationMatrix Axes2(Cameras->GetViewTransform().Rotator());
	TestTrue(TEXT("up is pooltool +x (Unreal +Y)"), Axes2.GetUnitAxis(EAxis::Z).Equals(FVector(0, 1, 0), 1e-6));

	// Input does not move a protocol camera.
	const FTransform Before = Cameras->GetViewTransform();
	Cameras->Orbit(40.0f, 10.0f);
	Cameras->Zoom(0.3f);
	Cameras->Pan(FVector2D(20.0, 20.0));
	Cameras->MoveFree(FVector(10.0, 10.0, 10.0));
	TestTrue(TEXT("fixed stays"), Cameras->GetViewTransform().Equals(Before, 1e-6));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtCameraDefaultViewTest, "PoolToolUE.Camera.DefaultView", PtTestFlags)

bool FPtCameraDefaultViewTest::RunTest(const FString& Parameters)
{
	FPtTestWorld TestWorld;
	UPtCameraSubsystem* Cameras = TestWorld.Get()->GetSubsystem<UPtCameraSubsystem>();

	for (const FPtTableGeometry& Table : {MakeTable(1.12, 2.24), MakeTable(1.4, 2.8), MakeTable(0.5, 1.0)})
	{
		Cameras->ApplyDefaultView(Table);
		TestEqual(TEXT("default view is orbit"), Cameras->GetMode(), EPtCameraMode::Orbit);
		FTransform View = Cameras->GetViewTransform();
		const float Fov = Cameras->GetFieldOfView();
		bool bAll = true;
		for (const double X : {0.0, Table.W})
		{
			for (const double Y : {0.0, Table.L})
			{
				bAll &= InView(View, Fov, PtUnits::ToUnrealLocation(PoolToolCore::PtVector{X, Y, 0.0}));
			}
		}
		TestTrue(FString::Printf(TEXT("orbit view shows all four corners of %.2f x %.2f"), Table.W, Table.L), bAll);
		TestTrue(TEXT("view from above"), Cameras->GetTheta() > 10.0 && Cameras->GetTheta() < 80.0);
		const double Distance = Cameras->GetDistance();
		TestTrue(TEXT("fitted, not far off"), Distance > 80.0 && Distance < 600.0);

		Cameras->SetMode(EPtCameraMode::Top);
		View = Cameras->GetViewTransform();
		TestNearlyEqual(TEXT("top looks straight down"), View.Rotator().Pitch, -90.0, 1e-3);
		const FVector Centre = PtUnits::ToUnrealLocation(PoolToolCore::PtVector{Table.W * 0.5, Table.L * 0.5, 0.0});
		TestNearlyEqual(TEXT("top is above the centre x"), View.GetLocation().X, Centre.X, 1e-3);
		TestNearlyEqual(TEXT("top is above the centre y"), View.GetLocation().Y, Centre.Y, 1e-3);
		bAll = true;
		for (const double X : {-0.15, Table.W + 0.15})
		{
			for (const double Y : {-0.15, Table.L + 0.15})
			{
				bAll &= InView(View, Cameras->GetFieldOfView(), PtUnits::ToUnrealLocation(PoolToolCore::PtVector{X, Y, 0.05}));
			}
		}
		TestTrue(TEXT("top view shows the rails"), bAll);
		// The long side of the table runs across the screen.
		const FRotationMatrix Axes(View.Rotator());
		TestTrue(TEXT("long side across"), FMath::Abs(Axes.GetUnitAxis(EAxis::Y).Y) < 1e-6 && FMath::Abs(Axes.GetUnitAxis(EAxis::Y).X) > 0.999999);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtCameraSlotsTest, "PoolToolUE.Camera.Slots", PtTestFlags)

bool FPtCameraSlotsTest::RunTest(const FString& Parameters)
{
	FPtTestWorld TestWorld;
	UPtCameraSubsystem* Cameras = TestWorld.Get()->GetSubsystem<UPtCameraSubsystem>();
	TestFalse(TEXT("empty slot"), Cameras->LoadSlot(1));
	TestFalse(TEXT("slot 0 does not exist"), Cameras->LoadSlot(0));

	Cameras->SetFocus(FVector(80.0, 20.0, 3.0));
	Cameras->SetMode(EPtCameraMode::Orbit);
	Cameras->Orbit(40.0f, 15.0f);
	Cameras->Zoom(0.2f);
	const FTransform Saved = Cameras->GetViewTransform();
	Cameras->SaveSlot(3);
	TestTrue(TEXT("slot filled"), Cameras->HasSlot(3));

	Cameras->Orbit(-90.0f, -30.0f);
	Cameras->Pan(FVector2D(20.0, -5.0));
	TestFalse(TEXT("moved"), Cameras->GetViewTransform().Equals(Saved, 1e-3));
	TestTrue(TEXT("load"), Cameras->LoadSlot(3));
	TestTrue(TEXT("camera as saved"), Cameras->GetViewTransform().Equals(Saved, 1e-4));
	TestEqual(TEXT("mode as saved"), Cameras->GetMode(), EPtCameraMode::Orbit);

	// pooltool loads a slot saved in aim mode into the view mode.
	Cameras->SetMode(EPtCameraMode::Aim);
	Cameras->SetAimYaw(33.0);
	const FTransform AimView = Cameras->GetViewTransform();
	Cameras->SaveSlot(1);
	Cameras->SetMode(EPtCameraMode::Top);
	TestTrue(TEXT("load aim slot"), Cameras->LoadSlot(1));
	TestEqual(TEXT("aim slot loads as orbit"), Cameras->GetMode(), EPtCameraMode::Orbit);
	TestTrue(TEXT("aim slot pose"), Cameras->GetViewTransform().Equals(AimView, 1e-4));

	// Protocol cameras, with their field of view, are saved as they are.
	FPtCamera Protocol;
	Protocol.Position = PoolToolCore::PtVector{1.0, 0.0, 0.8};
	Protocol.LookAt = PoolToolCore::PtVector{0.5, 1.0, 0.0};
	Protocol.Fov = 70.0;
	Cameras->ApplyCamera(Protocol);
	const FTransform FixedView = Cameras->GetViewTransform();
	Cameras->SaveSlot(9);
	Cameras->SetMode(EPtCameraMode::Top);
	TestNotEqual(TEXT("fov back to default in top"), Cameras->GetFieldOfView(), 70.0f);
	TestTrue(TEXT("load fixed"), Cameras->LoadSlot(9));
	TestEqual(TEXT("fixed again"), Cameras->GetMode(), EPtCameraMode::Fixed);
	TestTrue(TEXT("fixed pose"), Cameras->GetViewTransform().Equals(FixedView, 1e-4));
	TestNearlyEqual(TEXT("fixed fov"), Cameras->GetFieldOfView(), 70.0f, 1e-4f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtCameraFreeTest, "PoolToolUE.Camera.Free", PtTestFlags)

bool FPtCameraFreeTest::RunTest(const FString& Parameters)
{
	FPtTestWorld TestWorld;
	UPtCameraSubsystem* Cameras = TestWorld.Get()->GetSubsystem<UPtCameraSubsystem>();
	Cameras->SetMode(EPtCameraMode::Orbit);
	const FTransform Start = Cameras->GetViewTransform();
	Cameras->SetMode(EPtCameraMode::Free);
	TestTrue(TEXT("free starts where orbit was"), Cameras->GetViewTransform().Equals(Start, 1e-6));

	const FVector Forward = Start.GetRotation().GetForwardVector();
	Cameras->MoveFree(FVector(50.0, 0.0, 0.0));
	TestTrue(TEXT("forward"), (Cameras->GetViewTransform().GetLocation() - Start.GetLocation()).Equals(Forward * 50.0, 1e-6));
	Cameras->Orbit(20.0f, 150.0f);
	TestNearlyEqual(TEXT("look pitch clamped"), Cameras->GetViewTransform().Rotator().Pitch, 89.0, 1e-3);
	Cameras->Zoom(0.1f);

	// Back to orbit: the rig orbits the cloth point the camera looks at (or in front of it).
	Cameras->Orbit(0.0f, -200.0f);
	Cameras->MoveFree(FVector(0.0, 0.0, 80.0));
	const FTransform Free = Cameras->GetViewTransform();
	Cameras->SetMode(EPtCameraMode::Orbit);
	TestTrue(TEXT("orbit continues from the free pose"), Cameras->GetViewTransform().Equals(Free, 1e-3));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
