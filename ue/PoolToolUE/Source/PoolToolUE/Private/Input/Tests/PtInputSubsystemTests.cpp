// Owner: C8 (input and stroke). UPtInputSubsystem without a window: inject controls, mouse
// motion and pointer rays, check the stroke, the clamping and the events of every mode
// against pooltool's numbers (pooltool/ani/constants.py and modes/*.py).

#include "Core/Tests/PtTestUtils.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Core/PtUnits.h"
#include "Input/PtInputSubsystem.h"
#include "Input/Tests/PtInputTestUtils.h"

namespace PtInputSubsystemTest
{
	using C = EPtInputControl;
	using M = EPtInputMode;
	namespace Tune = PtInputTuning;

	constexpr double Eps = 1e-9;

	UPtInputSubsystem* MakeAimSubsystem(FPtTestWorld& TestWorld, double PhiDegrees = 90.0)
	{
		UWorld* World = TestWorld.Get();
		PtInputTest::PlaceBall(World, TEXT("cue"), 0.5, 1.0);
		UPtInputSubsystem* Input = World->GetSubsystem<UPtInputSubsystem>();
		FPtStroke Stroke;
		Stroke.PhiDegrees = PhiDegrees;
		Stroke.CueBall = TEXT("cue");
		Input->SetStroke(Stroke);
		Input->SetInputMode(M::Aim);
		return Input;
	}

	/** One frame with this mouse motion. */
	void Frame(UPtInputSubsystem* Input, const FVector2D& Look, float DeltaSeconds = 1.0f / 60.0f)
	{
		Input->AddLookDelta(Look);
		Input->Update(DeltaSeconds);
	}
}

// ---- The key map ---------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtInputKeyMapTest, "PoolToolUE.Input.KeyMap", PtTestFlags)

bool FPtInputKeyMapTest::RunTest(const FString& Parameters)
{
	using namespace PtInputSubsystemTest;
	const TArray<FPtKeyBinding>& Bindings = PtInput::GetKeyBindings();

	// Every control has a key, and no key means two things in one mode.
	for (int32 Index = 0; Index < static_cast<int32>(C::Count); ++Index)
	{
		const C Control = static_cast<C>(Index);
		TestTrue(TEXT("a key for ") + PtInput::ControlName(Control),
			Bindings.ContainsByPredicate([Control](const FPtKeyBinding& Binding) { return Binding.Control == Control && Binding.Modes != 0; }));
	}
	for (int32 ModeIndex = 0; ModeIndex <= static_cast<int32>(M::None); ++ModeIndex)
	{
		const M Mode = static_cast<M>(ModeIndex);
		TMap<FKey, C> Seen;
		for (const FPtKeyBinding& Binding : Bindings)
		{
			if ((Binding.Modes & PtInput::ModeBit(Mode)) == 0)
			{
				continue;
			}
			if (const C* Other = Seen.Find(Binding.Key))
			{
				TestEqual(FString::Printf(TEXT("%s: %s means one control"), *PtInput::ModeName(Mode), *Binding.Key.ToString()),
					PtInput::ControlName(*Other), PtInput::ControlName(Binding.Control));
			}
			Seen.Add(Binding.Key, Binding.Control);
		}
	}

	// pooltool's keys (modes/aim.py, view.py, stroke.py, shot.py, ball_in_hand.py, call_shot.py,
	// pick_ball.py, cam_save.py, cam_load.py; the viewer's Enter).
	struct FExpect
	{
		FKey Key;
		M Mode;
		C Control;
	};
	const FExpect Expected[] = {
		{EKeys::Escape, M::Aim, C::Cancel},
		{EKeys::Escape, M::Menu, C::Cancel},
		{EKeys::Escape, M::Viewer, C::Cancel},
		{EKeys::H, M::Aim, C::Help},
		{EKeys::F, M::Aim, C::Fine},
		{EKeys::T, M::Aim, C::Head},
		{EKeys::LeftMouseButton, M::Aim, C::Zoom},
		{EKeys::LeftMouseButton, M::Watch, C::Zoom},
		{EKeys::J, M::Aim, C::RotateLeft},
		{EKeys::K, M::Aim, C::RotateRight},
		{EKeys::S, M::Aim, C::Stroke},
		{EKeys::V, M::Aim, C::Move},
		{EKeys::V, M::Watch, C::Move},
		{EKeys::A, M::Aim, C::AimKey},
		{EKeys::A, M::Watch, C::AimKey},
		{EKeys::One, M::Aim, C::CameraSave},
		{EKeys::Two, M::Watch, C::CameraLoad},
		{EKeys::Q, M::Aim, C::PickBall},
		{EKeys::C, M::Aim, C::CallShot},
		{EKeys::G, M::Aim, C::BallInHand},
		{EKeys::B, M::Aim, C::Elevation},
		{EKeys::E, M::Aim, C::English},
		{EKeys::X, M::Aim, C::Power},
		{EKeys::SpaceBar, M::Aim, C::Shoot},
		{EKeys::P, M::Aim, C::PreviousShot},
		{EKeys::SpaceBar, M::Watch, C::TogglePause},
		{EKeys::Up, M::Viewer, C::Faster},
		{EKeys::Down, M::Viewer, C::Slower},
		{EKeys::Left, M::Watch, C::ScrubBack},
		{EKeys::Right, M::Watch, C::ScrubForward},
		{EKeys::R, M::Viewer, C::Restart},
		{EKeys::Z, M::Watch, C::Undo},
		{EKeys::N, M::Viewer, C::NextShot},
		{EKeys::P, M::Viewer, C::PreviousShot},
		{EKeys::Enter, M::Viewer, C::Parallel},
		{EKeys::G, M::BallInHand, C::BallInHand},
		{EKeys::LeftMouseButton, M::BallInHand, C::Confirm},
		{EKeys::C, M::CallShot, C::CallShot},
		{EKeys::Q, M::CallShot, C::PickBall},
		{EKeys::LeftMouseButton, M::CallShot, C::Confirm},
		{EKeys::Enter, M::Watch, C::Confirm},
	};
	for (const FExpect& Expect : Expected)
	{
		const bool bFound = Bindings.ContainsByPredicate([&Expect](const FPtKeyBinding& Binding) {
			return Binding.Key == Expect.Key && Binding.Control == Expect.Control && (Binding.Modes & PtInput::ModeBit(Expect.Mode)) != 0;
		});
		TestTrue(FString::Printf(TEXT("%s in %s is %s"), *Expect.Key.ToString(), *PtInput::ModeName(Expect.Mode),
					 *PtInput::ControlName(Expect.Control)),
			bFound);
	}

	// Menus have Esc only; None has nothing; mouse motion steers wherever a camera is.
	for (const FPtKeyBinding& Binding : Bindings)
	{
		if ((Binding.Modes & PtInput::ModeBit(M::Menu)) != 0)
		{
			TestEqual(TEXT("menu key ") + Binding.Key.ToString(), PtInput::ControlName(Binding.Control), PtInput::ControlName(C::Cancel));
		}
		TestEqual(TEXT("no key in None: ") + Binding.Key.ToString(), static_cast<int32>(Binding.Modes & PtInput::ModeBit(M::None)), 0);
	}
	for (const M Mode : {M::Aim, M::BallInHand, M::CallShot, M::Watch, M::Viewer})
	{
		TestTrue(TEXT("look in ") + PtInput::ModeName(Mode), PtInput::IsAxisInMode(EPtInputAxis::Look, Mode));
	}
	TestFalse(TEXT("no look in menus"), PtInput::IsAxisInMode(EPtInputAxis::Look, M::Menu));
	TestFalse(TEXT("no look in None"), PtInput::IsAxisInMode(EPtInputAxis::Look, M::None));
	return true;
}

// ---- Every control in every mode -------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtInputEventsPerModeTest, "PoolToolUE.Input.EventsPerMode", PtTestFlags)

bool FPtInputEventsPerModeTest::RunTest(const FString& Parameters)
{
	using namespace PtInputSubsystemTest;

	// The events a press and release of each control gives, per mode; everything not listed
	// gives none (held controls act in Update, tested elsewhere).
	TMap<TPair<M, C>, FString> Expected;
	auto Expect = [&Expected](C Control, std::initializer_list<M> Modes, const TCHAR* Events) {
		for (const M Mode : Modes)
		{
			Expected.Add(TPair<M, C>(Mode, Control), Events);
		}
	};
	Expect(C::Cancel, {M::Menu, M::Aim, M::BallInHand, M::CallShot, M::Watch, M::Viewer}, TEXT("Cancel"));
	Expect(C::Help, {M::Aim, M::BallInHand, M::CallShot, M::Watch, M::Viewer}, TEXT("ToggleHelp"));
	Expect(C::Shoot, {M::Aim}, TEXT("Shoot"));
	Expect(C::PreviousShot, {M::Aim, M::Watch, M::Viewer}, TEXT("PreviousShot"));
	Expect(C::NextShot, {M::Watch, M::Viewer}, TEXT("NextShot"));
	// g, c, q in their own modes (entered by the game, not by a held key): nothing.
	Expect(C::BallInHand, {M::Aim}, TEXT("RequestBallInHand"));
	Expect(C::CallShot, {M::Aim}, TEXT("RequestCallShot"));
	Expect(C::PickBall, {M::Aim}, TEXT("RequestPickBall"));
	Expect(C::Confirm, {M::BallInHand, M::CallShot, M::Watch}, TEXT("Confirm"));
	Expect(C::TogglePause, {M::Watch, M::Viewer}, TEXT("TogglePause"));
	Expect(C::Faster, {M::Watch, M::Viewer}, TEXT("Faster"));
	Expect(C::Slower, {M::Watch, M::Viewer}, TEXT("Slower"));
	Expect(C::Restart, {M::Watch, M::Viewer}, TEXT("Rewind"));
	Expect(C::Undo, {M::Watch}, TEXT("UndoShot"));
	Expect(C::AimKey, {M::Watch}, TEXT("RequestAim"));
	Expect(C::Parallel, {M::Viewer}, TEXT("ToggleParallel"));

	PtInputTest::FRecorder Recorder;
	FPtTestWorld TestWorld;
	UWorld* World = TestWorld.Get();
	PtInputTest::PlaceBall(World, TEXT("cue"), 0.5, 1.0);
	UPtInputSubsystem* Input = World->GetSubsystem<UPtInputSubsystem>();
	Recorder.Bind(Input);

	int32 Checked = 0;
	for (int32 ModeIndex = 0; ModeIndex <= static_cast<int32>(M::None); ++ModeIndex)
	{
		const M Mode = static_cast<M>(ModeIndex);
		for (int32 Index = 0; Index < static_cast<int32>(C::Count); ++Index)
		{
			const C Control = static_cast<C>(Index);
			Input->SetInputMode(M::None);
			Input->SetInputMode(Mode);
			Recorder.Reset();
			Input->SetControl(Control, true);
			Input->SetControl(Control, false);
			const FString* Want = Expected.Find(TPair<M, C>(Mode, Control));
			TestEqual(FString::Printf(TEXT("%s, %s"), *PtInput::ModeName(Mode), *PtInput::ControlName(Control)), Recorder.Joined(),
				Want != nullptr ? *Want : FString());
			++Checked;
		}
	}
	TestEqual(TEXT("every control in every mode"), Checked, static_cast<int32>(C::Count) * (static_cast<int32>(M::None) + 1));

	// Holding a control does not repeat its event; a release without a press does nothing.
	Input->SetInputMode(M::Watch);
	Recorder.Reset();
	Input->SetControl(C::TogglePause, true);
	Input->SetControl(C::TogglePause, true);
	Input->SetControl(C::TogglePause, false);
	Input->SetControl(C::TogglePause, false);
	TestEqual(TEXT("one pause per press"), Recorder.Joined(), FString(TEXT("TogglePause")));

	// pooltool's hold g: pressed in aim, the mode changes while g is held, the release leaves.
	Input->SetInputMode(M::Aim);
	Recorder.Reset();
	Input->SetControl(C::BallInHand, true);
	Input->SetInputMode(M::BallInHand);
	Input->SetControl(C::Confirm, true);
	Input->SetControl(C::Confirm, false);
	Input->SetControl(C::BallInHand, false);
	TestEqual(TEXT("hold g, click, release g"), Recorder.Joined(), FString(TEXT("RequestBallInHand,Confirm,RequestLeave")));

	// The same with q into call shot (pick ball); a release after the game already went back
	// to aiming leaves nothing.
	Input->SetInputMode(M::Aim);
	Recorder.Reset();
	Input->SetControl(C::PickBall, true);
	Input->SetInputMode(M::CallShot);
	Input->SetControl(C::PickBall, false);
	Input->SetControl(C::CallShot, true);
	Input->SetControl(C::CallShot, false);
	Input->SetInputMode(M::Aim);
	Input->SetControl(C::BallInHand, true);
	Input->SetInputMode(M::BallInHand);
	Input->SetInputMode(M::Aim);
	Input->SetControl(C::BallInHand, false);
	TestEqual(TEXT("hold q; tap c; g released back in aim"), Recorder.Joined(),
		FString(TEXT("RequestPickBall,RequestLeave,RequestBallInHand")));

	// A key held into a mode that does not have it is forgotten: no stuck elevation.
	Input->SetInputMode(M::Aim);
	Input->SetControl(C::Elevation, true);
	Input->SetInputMode(M::Watch);
	TestFalse(TEXT("b forgotten in watch"), Input->IsControlDown(C::Elevation));
	Input->SetInputMode(M::Aim);
	TestFalse(TEXT("b not down back in aim"), Input->IsControlDown(C::Elevation));
	return true;
}

// ---- Aim: phi, camera, view ------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtInputAimTest, "PoolToolUE.Input.Aim", PtTestFlags)

bool FPtInputAimTest::RunTest(const FString& Parameters)
{
	using namespace PtInputSubsystemTest;
	PtInputTest::FRecorder Recorder;
	FPtTestWorld TestWorld;
	UPtInputSubsystem* Input = MakeAimSubsystem(TestWorld, 90.0);
	Recorder.Bind(Input);
	const FPtCameraInputLog& Log = Input->GetCameraInputLog();

	TestTrue(TEXT("aim stage"), Input->GetAimStage() == EPtAimStage::Aim);
	TestTrue(TEXT("camera in aim mode"), Log.Mode.IsSet() && Log.Mode.GetValue() == EPtCameraMode::Aim);
	TestNearlyEqual(TEXT("camera along phi 90"), Log.AimYaw.Get(-1.0), PtUnits::YawFromPhi(90.0), Eps);
	TestTrue(TEXT("cue shown in aim"), Input->WantsCueVisible());
	TestTrue(TEXT("mouse relative in aim"), Input->WantsRelativeMouse());

	// Mouse right turns the cue right: phi falls by 19 per unit (rotate_sensitivity_x).
	Input->ResetCameraInputLog();
	Frame(Input, FVector2D(0.1, 0.0));
	TestNearlyEqual(TEXT("phi after mouse right"), Input->GetStroke().PhiDegrees, 90.0 - 1.9, Eps);
	TestNearlyEqual(TEXT("camera follows the cue"), Log.AimYaw.Get(-1.0), PtUnits::YawFromPhi(88.1), Eps);
	TestEqual(TEXT("no orbit yaw in aim"), Log.OrbitYaw, 0.0);
	TestEqual(TEXT("stroke changed once"), Recorder.StrokeChanges, 1);

	// Mouse up lowers the camera: theta -5 per unit (rotate_sensitivity_y, C5's Orbit pitch); phi stays.
	Frame(Input, FVector2D(0.0, 0.1));
	TestNearlyEqual(TEXT("phi unchanged by mouse y"), Input->GetStroke().PhiDegrees, 88.1, Eps);
	TestNearlyEqual(TEXT("camera pitch"), Log.OrbitPitch, -0.5, Eps);

	// Fine control: 2 per unit, no pitch.
	Input->SetControl(C::Fine, true);
	Frame(Input, FVector2D(0.1, 0.1));
	TestNearlyEqual(TEXT("fine phi"), Input->GetStroke().PhiDegrees, 88.1 - 0.2, Eps);
	TestNearlyEqual(TEXT("fine pitch"), Log.OrbitPitch, -0.5, Eps);
	Input->SetControl(C::Fine, false);

	// j and k: 2 (fine 0.1) degrees per frame at pooltool's 45 frames per second.
	Input->SetControl(C::RotateLeft, true);
	Frame(Input, FVector2D::ZeroVector, 0.5f);
	TestNearlyEqual(TEXT("j turns left"), Input->GetStroke().PhiDegrees, 87.9 + 45.0, 1e-6);
	Input->SetControl(C::RotateLeft, false);
	Input->SetControl(C::Fine, true);
	Input->SetControl(C::RotateRight, true);
	Frame(Input, FVector2D::ZeroVector, 1.0f);
	TestNearlyEqual(TEXT("fine k turns right"), Input->GetStroke().PhiDegrees, 132.9 - 4.5, 1e-6);
	Input->SetControl(C::RotateRight, false);
	Input->SetControl(C::Fine, false);

	// phi wraps into [0, 360).
	FPtStroke Stroke = Input->GetStroke();
	Stroke.PhiDegrees = 1.0;
	Input->SetStroke(Stroke);
	Frame(Input, FVector2D(0.1, 0.0));
	TestNearlyEqual(TEXT("phi wraps"), Input->GetStroke().PhiDegrees, 359.1, 1e-9);

	// v: the view. The camera orbits, the cue stays and hides.
	Input->ResetCameraInputLog();
	Input->SetControl(C::Move, true);
	Input->SetControl(C::Move, false);
	TestTrue(TEXT("view stage"), Input->GetAimStage() == EPtAimStage::View);
	TestTrue(TEXT("camera orbits in the view"), Log.Mode.IsSet() && Log.Mode.GetValue() == EPtCameraMode::Orbit);
	TestFalse(TEXT("cue hidden in the view"), Input->WantsCueVisible());
	const double PhiInView = Input->GetStroke().PhiDegrees;
	Frame(Input, FVector2D(0.1, 0.1));
	TestNearlyEqual(TEXT("view: phi unchanged"), Input->GetStroke().PhiDegrees, PhiInView, Eps);
	TestNearlyEqual(TEXT("view: orbit yaw"), Log.OrbitYaw, 1.9, Eps);
	TestNearlyEqual(TEXT("view: orbit pitch"), Log.OrbitPitch, -0.5, Eps);

	// Hold v in the view: pan 0.6 m per unit.
	Input->SetControl(C::Move, true);
	Frame(Input, FVector2D(0.1, -0.05));
	TestTrue(TEXT("pan in cm"), Log.Pan.Equals(FVector2D(6.0, -3.0), 1e-9));
	Input->SetControl(C::Move, false);

	// b in the view shows the cue while held (pooltool's view_elevate_cue).
	Input->SetControl(C::Elevation, true);
	TestTrue(TEXT("cue shown while b is held"), Input->WantsCueVisible());
	Input->SetControl(C::Elevation, false);
	TestFalse(TEXT("cue hidden again"), Input->WantsCueVisible());

	// a: back to aiming along the cue.
	Input->SetControl(C::AimKey, true);
	Input->SetControl(C::AimKey, false);
	TestTrue(TEXT("aim stage again"), Input->GetAimStage() == EPtAimStage::Aim);
	TestTrue(TEXT("camera back in aim mode"), Log.Mode.IsSet() && Log.Mode.GetValue() == EPtCameraMode::Aim);
	TestNearlyEqual(TEXT("camera along the cue"), Log.AimYaw.Get(-1.0), PtUnits::YawFromPhi(PhiInView), Eps);

	// Zoom: hold the left button, mouse up zooms out (pooltool's zoom(-dy * 0.3)); wheel zooms in.
	Input->ResetCameraInputLog();
	Input->SetControl(C::Zoom, true);
	Frame(Input, FVector2D(0.3, 0.1));
	TestNearlyEqual(TEXT("drag zoom"), Log.Zoom, -0.03, Eps);
	TestNearlyEqual(TEXT("no aim while zooming"), Input->GetStroke().PhiDegrees, PhiInView, Eps);
	Input->SetControl(C::Zoom, false);
	Input->AddWheel(2.0f);
	Input->Update(1.0f / 60.0f);
	TestNearlyEqual(TEXT("wheel zoom"), Log.Zoom, -0.03 + 0.2, 1e-6);

	// Head (t): camera height only.
	Input->ResetCameraInputLog();
	Input->SetControl(C::Head, true);
	Frame(Input, FVector2D(0.5, -0.2));
	TestNearlyEqual(TEXT("head pitch"), Log.OrbitPitch, 1.0, Eps);
	TestNearlyEqual(TEXT("head keeps phi"), Input->GetStroke().PhiDegrees, PhiInView, Eps);
	Input->SetControl(C::Head, false);

	// Alt frees the cursor: the mouse no longer aims.
	Input->SetControl(C::FreeCursor, true);
	TestTrue(TEXT("cursor shown with Alt"), Input->WantsVisibleCursor());
	Frame(Input, FVector2D(0.5, 0.0));
	TestNearlyEqual(TEXT("no aim with Alt"), Input->GetStroke().PhiDegrees, PhiInView, Eps);
	Input->SetControl(C::FreeCursor, false);
	TestTrue(TEXT("relative again"), Input->WantsRelativeMouse());
	return true;
}

// ---- Elevation and cue collision -------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtInputElevationTest, "PoolToolUE.Input.Elevation", PtTestFlags)

bool FPtInputElevationTest::RunTest(const FString& Parameters)
{
	using namespace PtInputSubsystemTest;
	double Minimum = 12.0;
	FVector SeenBall = FVector::ZeroVector;
	PtInputTest::FRecorder Recorder;
	FPtTestWorld TestWorld;
	UWorld* World = TestWorld.Get();
	UPtInputSubsystem* Input = World->GetSubsystem<UPtInputSubsystem>();
	Input->SetMinimumElevationSource([&Minimum, &SeenBall](const FPtStroke&, const FVector& Ball) {
		SeenBall = Ball;
		return Minimum;
	});
	Input = MakeAimSubsystem(TestWorld, 90.0);
	Recorder.Bind(Input);
	TestNearlyEqual(TEXT("entering aim lifts the cue to the minimum"), Input->GetStroke().ThetaDegrees, 12.0, Eps);
	TestTrue(TEXT("the minimum is asked at the cue ball"), SeenBall.Equals(FVector(100.0, 50.0, 100.0 * PtInputTest::PoolBallRadius), 1e-9));

	// b + mouse: 13 degrees per unit, never below the minimum (it sticks within 0.2).
	Input->SetControl(C::Elevation, true);
	Frame(Input, FVector2D(0.0, -0.5));
	TestNearlyEqual(TEXT("clamped at the minimum"), Input->GetStroke().ThetaDegrees, 12.0, Eps);
	Frame(Input, FVector2D(0.0, 1.0));
	TestNearlyEqual(TEXT("raised by 13"), Input->GetStroke().ThetaDegrees, 25.0, Eps);
	Input->SetControl(C::Elevation, false);

	// The cushion rises above the cue (the aim moved): the cue goes up with it.
	Minimum = 30.0;
	Frame(Input, FVector2D(0.01, 0.0));
	TestNearlyEqual(TEXT("cue avoidance lifts"), Input->GetStroke().ThetaDegrees, 30.0, Eps);
	// The minimum falls again: the player's 30 stays (the magnet is off).
	Minimum = 20.0;
	Frame(Input, FVector2D(0.01, 0.0));
	TestNearlyEqual(TEXT("a set elevation stays"), Input->GetStroke().ThetaDegrees, 30.0, Eps);

	// Lowered to within 0.2 of the minimum: the cue sticks to it and follows it down.
	Input->SetControl(C::Elevation, true);
	Frame(Input, FVector2D(0.0, -9.9 / 13.0));
	TestNearlyEqual(TEXT("magnet catches"), Input->GetStroke().ThetaDegrees, 20.0, Eps);
	Input->SetControl(C::Elevation, false);
	Minimum = 8.0;
	Frame(Input, FVector2D(0.01, 0.0));
	TestNearlyEqual(TEXT("magnet follows the minimum down"), Input->GetStroke().ThetaDegrees, 8.0, Eps);

	// Top: 89.9 degrees (max_elevate).
	Input->SetControl(C::Elevation, true);
	Frame(Input, FVector2D(0.0, 10.0));
	TestNearlyEqual(TEXT("at most 89.9"), Input->GetStroke().ThetaDegrees, Tune::MaxElevationDegrees, Eps);
	Input->SetControl(C::Elevation, false);

	// SetStroke clamps too (a new shot), and the stroke event carries the clamped value.
	FPtStroke Stroke = Input->GetStroke();
	Stroke.ThetaDegrees = 3.0;
	FPtStroke Seen;
	const FDelegateHandle Handle = Input->OnStrokeChanged.AddLambda([&Seen](const FPtStroke& Changed) { Seen = Changed; });
	Input->SetStroke(Stroke);
	TestNearlyEqual(TEXT("SetStroke clamps"), Input->GetStroke().ThetaDegrees, 8.0, Eps);
	TestNearlyEqual(TEXT("event carries the clamp"), Seen.ThetaDegrees, 8.0, Eps);
	Stroke.ThetaDegrees = 50.0;
	Input->SetStroke(Stroke);
	TestNearlyEqual(TEXT("SetStroke keeps a higher one"), Input->GetStroke().ThetaDegrees, 50.0, Eps);
	Input->OnStrokeChanged.Remove(Handle);

	// Without a source the minimum is C4's (its stub says 0).
	Input->SetMinimumElevationSource(nullptr);
	TestNearlyEqual(TEXT("C4's minimum"), Input->GetMinimumElevation(), 0.0, Eps);
	return true;
}

// ---- English and power -------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtInputEnglishPowerTest, "PoolToolUE.Input.EnglishAndPower", PtTestFlags)

bool FPtInputEnglishPowerTest::RunTest(const FString& Parameters)
{
	using namespace PtInputSubsystemTest;
	PtInputTest::FRecorder Recorder;
	FPtTestWorld TestWorld;
	UPtInputSubsystem* Input = MakeAimSubsystem(TestWorld, 90.0);
	Recorder.Bind(Input);

	// e + mouse: the tip moves 0.1 m per unit; the contact point is that over R + tip radius.
	// Mouse right strikes the ball's right side (a < 0), mouse up its top (b > 0).
	const double PerUnit = Tune::EnglishSensitivity / (PtInputTest::PoolBallRadius + Tune::TipRadiusMetres);
	Input->SetControl(C::English, true);
	Frame(Input, FVector2D(0.01, 0.02));
	TestNearlyEqual(TEXT("a"), Input->GetStroke().A, -0.01 * PerUnit, Eps);
	TestNearlyEqual(TEXT("b"), Input->GetStroke().B, 0.02 * PerUnit, Eps);
	TestNearlyEqual(TEXT("aim unchanged"), Input->GetStroke().PhiDegrees, 90.0, Eps);

	// Never farther out than 0.6 (max_english), in the direction moved.
	Frame(Input, FVector2D(0.5, 0.5));
	const FPtStroke& Stroke = Input->GetStroke();
	TestNearlyEqual(TEXT("|(a, b)| clamped"), FMath::Sqrt(Stroke.A * Stroke.A + Stroke.B * Stroke.B), Tune::MaxEnglish, 1e-12);
	const double DirA = -0.51 * PerUnit;
	const double DirB = 0.52 * PerUnit;
	TestNearlyEqual(TEXT("direction kept"), Stroke.A / Stroke.B, DirA / DirB, 1e-9);
	Input->SetControl(C::English, false);

	// x + mouse: 2 m/s per unit, from 0.05 to 7 m/s.
	const double V0 = Input->GetStroke().V0;
	Input->SetControl(C::Power, true);
	Frame(Input, FVector2D(0.0, 0.5));
	TestNearlyEqual(TEXT("power up"), Input->GetStroke().V0, V0 + 1.0, Eps);
	Frame(Input, FVector2D(0.0, 10.0));
	TestNearlyEqual(TEXT("at most 7 m/s"), Input->GetStroke().V0, Tune::MaxStrokeSpeed, Eps);
	Frame(Input, FVector2D(0.0, -10.0));
	TestNearlyEqual(TEXT("at least 0.05 m/s"), Input->GetStroke().V0, Tune::MinStrokeSpeed, Eps);
	Input->SetControl(C::Power, false);

	// Space shoots the stroke as set.
	Recorder.Reset();
	Input->SetControl(C::Shoot, true);
	Input->SetControl(C::Shoot, false);
	if (TestEqual(TEXT("one shot"), Recorder.Shots.Num(), 1))
	{
		const FPtStroke& Shot = Recorder.Shots[0];
		TestNearlyEqual(TEXT("shot V0"), Shot.V0, Tune::MinStrokeSpeed, Eps);
		TestNearlyEqual(TEXT("shot a"), Shot.A, Input->GetStroke().A, Eps);
		TestEqual(TEXT("shot cue ball"), Shot.CueBall, FString(TEXT("cue")));
	}
	return true;
}

// ---- Stroke ------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtInputStrokeTest, "PoolToolUE.Input.Stroke", PtTestFlags)

bool FPtInputStrokeTest::RunTest(const FString& Parameters)
{
	using namespace PtInputSubsystemTest;
	PtInputTest::FRecorder Recorder;
	FPtTestWorld TestWorld;
	UPtInputSubsystem* Input = MakeAimSubsystem(TestWorld, 90.0);
	Recorder.Bind(Input);
	constexpr float Dt = 1.0f / 64.0f;

	// A jab: three frames back, then into the ball. Too short to be a stroke: no shot,
	// the cue rests at the ball (pooltool's is_shot).
	Input->SetControl(C::Stroke, true);
	TestTrue(TEXT("stroke stage"), Input->GetAimStage() == EPtAimStage::Stroke);
	for (int32 Index = 0; Index < 3; ++Index)
	{
		Frame(Input, FVector2D(0.0, -0.025), Dt);
	}
	TestNearlyEqual(TEXT("drawn back 3 cm"), Input->GetStrokeDrawBackCm(), 3.0, 1e-9);
	Frame(Input, FVector2D(0.0, 0.2), Dt);
	TestEqual(TEXT("no shot from a jab"), Recorder.Shots.Num(), 0);
	TestNearlyEqual(TEXT("cue at the ball"), Input->GetStrokeDrawBackCm(), 0.0, Eps);
	Input->SetControl(C::Stroke, false);
	TestTrue(TEXT("back to aim"), Input->GetAimStage() == EPtAimStage::Aim);
	TestEqual(TEXT("draw back reported as 0 at the end"), Recorder.Draws.Num() > 0 ? Recorder.Draws.Last() : -1.0, 0.0);

	// A stroke: 25 frames back by 1 cm each (mouse down), then forward by 2 cm per frame
	// (1.28 m/s) until the cue meets the ball on the 13th frame. V0 is the position of the
	// last sample more than 0.1 s before the strike over 0.1 s: 7 frames back, 0.25 - 6 *
	// 0.02 = 0.13 m, so 1.3 m/s (pooltool's StrokeRecording.V0).
	Recorder.Reset();
	Input->SetControl(C::Stroke, true);
	for (int32 Index = 0; Index < 25; ++Index)
	{
		Frame(Input, FVector2D(0.0, -0.025), Dt);
	}
	TestNearlyEqual(TEXT("drawn back 25 cm"), Input->GetStrokeDrawBackCm(), 25.0, 1e-9);
	for (int32 Index = 0; Index < 12; ++Index)
	{
		Frame(Input, FVector2D(0.0, 0.05), Dt);
	}
	TestEqual(TEXT("not yet at the ball"), Recorder.Shots.Num(), 0);
	Frame(Input, FVector2D(0.0, 0.05), Dt);
	if (TestEqual(TEXT("one shot"), Recorder.Shots.Num(), 1))
	{
		TestNearlyEqual(TEXT("stroke V0"), Recorder.Shots[0].V0, 1.3, 1e-9);
		TestNearlyEqual(TEXT("the stroke keeps its V0"), Input->GetStroke().V0, 1.3, 1e-9);
	}
	TestTrue(TEXT("aim stage after the strike"), Input->GetAimStage() == EPtAimStage::Aim);
	TestNearlyEqual(TEXT("cue back at the ball"), Input->GetStrokeDrawBackCm(), 0.0, Eps);
	TestNearlyEqual(TEXT("deepest draw 25 cm"), FMath::Max(Recorder.Draws), 25.0, 1e-9);

	// s still held after the strike: nothing more until it is released and pressed again.
	for (int32 Index = 0; Index < 30; ++Index)
	{
		Frame(Input, FVector2D(0.0, Index < 20 ? -0.025 : 0.2), Dt);
	}
	TestEqual(TEXT("one shot per press"), Recorder.Shots.Num(), 1);
	Input->SetControl(C::Stroke, false);

	// The draw back is capped at half the cue (0.7366 m); a fast push is capped at 7 m/s of cue speed.
	Input->SetControl(C::Stroke, true);
	Frame(Input, FVector2D(0.0, -5.0), Dt);
	TestNearlyEqual(TEXT("draw back capped"), Input->GetStrokeDrawBackCm(), 100.0 * Tune::CueLengthMetres * Tune::BackstrokeFraction, 1e-9);
	Frame(Input, FVector2D(0.0, 5.0), Dt);
	const double MaxStepCm = 100.0 * Tune::MaxStrokeSpeed * Dt;
	TestNearlyEqual(TEXT("forward step capped"), Input->GetStrokeDrawBackCm(),
		100.0 * Tune::CueLengthMetres * Tune::BackstrokeFraction - MaxStepCm, 1e-9);
	Input->SetControl(C::Stroke, false);
	TestNearlyEqual(TEXT("release puts the cue back"), Input->GetStrokeDrawBackCm(), 0.0, Eps);

	// The game leaves aim mid-stroke: the cue goes back to the ball, the camera is not touched
	// (the game flow sets it up for the next phase), no shot.
	Input->SetControl(C::Stroke, true);
	Frame(Input, FVector2D(0.0, -0.1), Dt);
	Input->ResetCameraInputLog();
	Recorder.Reset();
	Input->SetInputMode(EPtInputMode::Watch);
	TestNearlyEqual(TEXT("cue back on leaving"), Input->GetStrokeDrawBackCm(), 0.0, Eps);
	TestTrue(TEXT("draw back 0 reported"), Recorder.Draws.Num() == 1 && Recorder.Draws[0] == 0.0);
	TestFalse(TEXT("no camera mode set on leaving"), Input->GetCameraInputLog().Mode.IsSet());
	TestEqual(TEXT("no shot on leaving"), Recorder.Shots.Num(), 0);
	TestTrue(TEXT("stroke stage left"), Input->GetAimStage() != EPtAimStage::Stroke);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtInputStrokeRecordingTest, "PoolToolUE.Input.StrokeRecording", PtTestFlags)

bool FPtInputStrokeRecordingTest::RunTest(const FString& Parameters)
{
	// pooltool's StrokeRecording on hand-made recordings.
	FPtStrokeRecording Recording;
	double V0 = 0.0;
	TestFalse(TEXT("empty: no shot"), Recording.IsShot());
	TestFalse(TEXT("empty: no V0"), Recording.V0(V0));

	// Back for 0.5 s to 0.25 m, forward in 0.25 s at 1 m/s; frames of 1/32 s (exact in binary).
	for (int32 Index = 0; Index <= 16; ++Index)
	{
		Recording.Add(Index / 64.0, Index / 32.0);
	}
	for (int32 Index = 1; Index <= 8; ++Index)
	{
		Recording.Add(0.25 - Index / 32.0, 0.5 + Index / 32.0);
	}
	double Backstroke = 0.0;
	double Apex = 0.0;
	double Strike = 0.0;
	TestTrue(TEXT("key times"), Recording.KeyTimes(Backstroke, Apex, Strike));
	TestNearlyEqual(TEXT("backstroke start"), Backstroke, 0.0, 1e-12);
	TestNearlyEqual(TEXT("apex"), Apex, 0.5, 1e-12);
	TestNearlyEqual(TEXT("strike"), Strike, 0.75, 1e-12);
	TestTrue(TEXT("a shot"), Recording.IsShot());
	// The last sample more than 0.1 s before the strike is at 0.625 s, 0.125 m out: 1.25 m/s.
	TestTrue(TEXT("V0 measured"), Recording.V0(V0));
	TestNearlyEqual(TEXT("V0"), V0, 1.25, 1e-12);

	// Too few frames, or too quick from the backswing to the strike: no shot.
	FPtStrokeRecording Short;
	for (int32 Index = 0; Index < 9; ++Index)
	{
		Short.Add(0.01, Index / 32.0);
	}
	TestFalse(TEXT("nine frames are not a shot"), Short.IsShot());
	FPtStrokeRecording Quick;
	for (int32 Index = 0; Index < 12; ++Index)
	{
		Quick.Add(Index < 6 ? 0.01 * Index : 0.05 - 0.01 * (Index - 6), Index / 64.0);
	}
	TestFalse(TEXT("0.17 s is not a shot"), Quick.IsShot());

	// The apex inside the window: StrokeError.
	FPtStrokeRecording Late;
	for (int32 Index = 0; Index < 20; ++Index)
	{
		Late.Add(0.01 * Index, 0.02 * Index);
	}
	Late.Add(0.0, 0.42);
	TestFalse(TEXT("apex in the window"), Late.V0(V0));
	return true;
}

// ---- Pointer ---------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtInputPointerTest, "PoolToolUE.Input.Pointer", PtTestFlags)

bool FPtInputPointerTest::RunTest(const FString& Parameters)
{
	using namespace PtInputSubsystemTest;
	PtInputTest::FRecorder Recorder;
	FPtTestWorld TestWorld;
	UPtInputSubsystem* Input = TestWorld.Get()->GetSubsystem<UPtInputSubsystem>();
	Recorder.Bind(Input);
	FVector Point;

	TestFalse(TEXT("no pointer at first"), Input->GetPointerOnCloth(Point));

	// A ray from 3 m up, down through (100, 50) cm on the cloth.
	const FVector Origin(40.0, 20.0, 300.0);
	Input->SetPointerRay(Origin, (FVector(100.0, 50.0, 0.0) - Origin).GetSafeNormal());
	TestTrue(TEXT("pointer on the cloth"), Input->GetPointerOnCloth(Point));
	TestTrue(TEXT("the point"), Point.Equals(FVector(100.0, 50.0, 0.0), 1e-6));
	TestEqual(TEXT("no pointer event outside ball in hand and call shot"), Recorder.Events.Num(), 0);

	// Up into the air, or along the cloth: off.
	Input->SetPointerRay(Origin, FVector(0.3, 0.0, 1.0).GetSafeNormal());
	TestFalse(TEXT("ray upwards"), Input->GetPointerOnCloth(Point));
	Input->SetPointerRay(Origin, FVector(1.0, 0.0, -1e-9).GetSafeNormal());
	TestFalse(TEXT("ray along the cloth"), Input->GetPointerOnCloth(Point));

	for (const EPtInputMode Mode : {EPtInputMode::BallInHand, EPtInputMode::CallShot})
	{
		Input->SetInputMode(Mode);
		Recorder.Reset();
		Input->SetPointerRay(Origin, (FVector(100.0, 50.0, 0.0) - Origin).GetSafeNormal());
		Input->SetPointerRay(Origin, (FVector(100.0, 50.0, 0.0) - Origin).GetSafeNormal());
		Input->SetPointerRay(Origin, (FVector(120.0, 60.0, 0.0) - Origin).GetSafeNormal());
		const FString Name = PtInput::ModeName(Mode);
		if (TestEqual(Name + TEXT(": one event per move"), Recorder.Pointers.Num(), 2))
		{
			TestTrue(Name + TEXT(": first"), Recorder.Pointers[0].Equals(FVector(100.0, 50.0, 0.0), 1e-6));
			TestTrue(Name + TEXT(": second"), Recorder.Pointers[1].Equals(FVector(120.0, 60.0, 0.0), 1e-6));
		}
		TestTrue(Name + TEXT(": cursor visible"), Input->WantsVisibleCursor());
		TestFalse(Name + TEXT(": mouse not relative"), Input->WantsRelativeMouse());
	}

	// Pointer modes: right drag orbits, middle drag pans, the wheel zooms.
	Input->ResetCameraInputLog();
	const FPtCameraInputLog& Log = Input->GetCameraInputLog();
	Frame(Input, FVector2D(0.1, 0.1));
	TestEqual(TEXT("plain motion moves no camera"), Log.NumOrbit + Log.NumPan, 0);
	Input->SetControl(C::Orbit, true);
	Frame(Input, FVector2D(0.1, 0.1));
	Input->SetControl(C::Orbit, false);
	TestNearlyEqual(TEXT("right drag orbits"), Log.OrbitYaw, 1.9, Eps);
	Input->SetControl(C::Pan, true);
	Frame(Input, FVector2D(0.1, 0.0));
	Input->SetControl(C::Pan, false);
	TestTrue(TEXT("middle drag pans"), Log.Pan.Equals(FVector2D(6.0, 0.0), 1e-9));
	Input->AddWheel(-1.0f);
	Input->Update(0.01f);
	TestNearlyEqual(TEXT("wheel"), Log.Zoom, -0.1, 1e-6);
	return true;
}

// ---- Watch and viewer ----------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtInputPlaybackTest, "PoolToolUE.Input.Playback", PtTestFlags)

bool FPtInputPlaybackTest::RunTest(const FString& Parameters)
{
	using namespace PtInputSubsystemTest;
	PtInputTest::FRecorder Recorder;
	FPtTestWorld TestWorld;
	UPtInputSubsystem* Input = TestWorld.Get()->GetSubsystem<UPtInputSubsystem>();
	Recorder.Bind(Input);
	const FPtCameraInputLog& Log = Input->GetCameraInputLog();

	for (const EPtInputMode Mode : {EPtInputMode::Watch, EPtInputMode::Viewer})
	{
		const FString Name = PtInput::ModeName(Mode) + TEXT(": ");
		Input->SetInputMode(EPtInputMode::None);
		Input->SetInputMode(Mode);
		Input->ResetCameraInputLog();
		Recorder.Reset();
		TestTrue(Name + TEXT("mouse relative"), Input->WantsRelativeMouse());
		TestFalse(Name + TEXT("no cue"), Input->WantsCueVisible());

		// No rotation for the first 0.3 s (pooltool's rotate_downtime), then 19 and 5 per unit.
		Frame(Input, FVector2D(0.1, 0.1), 0.2f);
		TestEqual(Name + TEXT("still during the downtime"), Log.NumOrbit, 0);
		Frame(Input, FVector2D(0.1, 0.1), 0.2f);
		TestNearlyEqual(Name + TEXT("orbit yaw"), Log.OrbitYaw, 1.9, Eps);
		TestNearlyEqual(Name + TEXT("orbit pitch"), Log.OrbitPitch, -0.5, Eps);

		Input->SetControl(C::Zoom, true);
		Frame(Input, FVector2D(0.0, 0.1));
		Input->SetControl(C::Zoom, false);
		TestNearlyEqual(Name + TEXT("zoom"), Log.Zoom, -0.03, Eps);
		Input->SetControl(C::Move, true);
		Frame(Input, FVector2D(0.1, -0.05));
		Input->SetControl(C::Move, false);
		TestTrue(Name + TEXT("pan"), Log.Pan.Equals(FVector2D(6.0, -3.0), 1e-9));

		// Arrows held: 0.03 (fine 0.008) playback seconds per frame at 45 frames per second.
		Input->SetControl(C::ScrubBack, true);
		Input->Update(0.5f);
		Input->SetControl(C::ScrubBack, false);
		Input->SetControl(C::Fine, true);
		Input->SetControl(C::ScrubForward, true);
		Input->Update(0.5f);
		Input->SetControl(C::ScrubForward, false);
		Input->SetControl(C::Fine, false);
		if (TestEqual(Name + TEXT("two scrubs"), Recorder.Scrubs.Num(), 2))
		{
			TestNearlyEqual(Name + TEXT("rewind"), Recorder.Scrubs[0], -0.03 * 45.0 * 0.5, 1e-9);
			TestNearlyEqual(Name + TEXT("fine fast forward"), Recorder.Scrubs[1], 0.008 * 45.0 * 0.5, 1e-9);
		}
	}
	return true;
}

// ---- Camera slots ----------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtInputCameraSlotsTest, "PoolToolUE.Input.CameraSlots", PtTestFlags)

bool FPtInputCameraSlotsTest::RunTest(const FString& Parameters)
{
	using namespace PtInputSubsystemTest;
	PtInputTest::FRecorder Recorder;
	FPtTestWorld TestWorld;
	UPtInputSubsystem* Input = MakeAimSubsystem(TestWorld, 90.0);
	Recorder.Bind(Input);
	const FPtCameraInputLog& Log = Input->GetCameraInputLog();

	// Hold 1, point at a slot (nine across the window), release: saved there.
	Input->SetControl(C::CameraSave, true);
	TestTrue(TEXT("cursor shown to choose"), Input->WantsVisibleCursor());
	TestFalse(TEXT("mouse not relative while choosing"), Input->WantsRelativeMouse());
	Input->SetPointerScreen(FVector2D(0.5, 0.5));
	TestEqual(TEXT("middle is slot 5"), Input->GetCameraSlot(), 5);
	Input->SetPointerScreen(FVector2D(0.99, 0.3));
	const double PhiBefore = Input->GetStroke().PhiDegrees;
	Frame(Input, FVector2D(0.5, 0.0));
	TestNearlyEqual(TEXT("no aiming while choosing"), Input->GetStroke().PhiDegrees, PhiBefore, Eps);
	Input->SetControl(C::CameraSave, false);
	TestTrue(TEXT("saved in slot 9"), Log.SavedSlots == TArray<int32>{9});
	TestTrue(TEXT("choice closed"), Input->GetCameraSlotAction() == EPtCameraSlotAction::None);
	TestTrue(TEXT("events: open at 5, 9, closed"),
		Recorder.Slots.Num() >= 3 && Recorder.Slots.Last().Key == EPtCameraSlotAction::None
			&& Recorder.Slots.ContainsByPredicate([](const TPair<EPtCameraSlotAction, int32>& Slot) { return Slot.Key == EPtCameraSlotAction::Save && Slot.Value == 9; }));

	// Hold 2 at the left edge: load slot 1; in aim this switches to the view so the loaded camera stays.
	Input->SetControl(C::CameraLoad, true);
	Input->SetPointerScreen(FVector2D(0.05, 0.5));
	Input->SetControl(C::CameraLoad, false);
	TestTrue(TEXT("loaded slot 1"), Log.LoadedSlots == TArray<int32>{1});
	TestTrue(TEXT("view after loading"), Input->GetAimStage() == EPtAimStage::View);

	// No pointer on the window: nothing chosen, nothing saved.
	Input->ClearPointer();
	Input->SetControl(C::CameraSave, true);
	Input->SetControl(C::CameraSave, false);
	TestEqual(TEXT("nothing saved without a pointer"), Log.SavedSlots.Num(), 1);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
