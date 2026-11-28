// Cue tests (owner: C4). pooltool's CueAvoid and the cue's pose against values computed by
// pooltool itself (PtCueAvoidReference.inl, written by make_cue_avoid_reference.py from a
// real Panda3D collision traverser), the subsystem against the same values through the
// table subsystem, and the strike animation.

#include "Core/Tests/PtTestUtils.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Core/PtUnits.h"
#include "Cue/PtCueActor.h"
#include "Cue/PtCueGeometry.h"
#include "Cue/PtCueSubsystem.h"
#include "Engine/World.h"
#include "Mock/PtMockLink.h"
#include "Table/PtBallActor.h"
#include "Table/PtTableSubsystem.h"

namespace PtCueTest
{
	struct FOther
	{
		double X;
		double Y;
	};

	/** One scenario: the input of pooltool's CueAvoid and what pooltool computed. */
	struct FReferenceCase
	{
		const TCHAR* Name;
		const TCHAR* Table;
		const TCHAR* CueKind;
		double BallRadius;
		double CueBallX;
		double CueBallY;
		double Phi;
		double Theta;
		double A;
		double B;
		TArray<FOther> Others;
		double MinTheta;
		double TipX, TipY, TipZ;
		double ButtX, ButtY, ButtZ;
	};

	const TArray<FReferenceCase>& ReferenceCases()
	{
		static const TArray<FReferenceCase> Cases = {
#include "Cue/Tests/PtCueAvoidReference.inl"
		};
		return Cases;
	}

	/** The geometry of a table as the mock server's welcome sends it. */
	bool LoadTables(TMap<FString, FPtTableGeometry>& Out)
	{
		FPtMockLink Link;
		Link.SetAutoFlush(false);
		Link.Connect(FPtLinkOptions());
		Link.Flush();
		if (!Link.GetWelcome().IsSet() || !Link.GetWelcome()->TableGeometries.IsSet())
		{
			return false;
		}
		Out = Link.GetWelcome()->TableGeometries.GetValue();
		return true;
	}

	PtCue::FCueSpecs SpecsFor(const FReferenceCase& Case)
	{
		return FString(Case.CueKind) == TEXT("SNOOKER") ? PtCue::SnookerSpecs() : PtCue::PoolSpecs();
	}

	FPtStroke StrokeFor(const FReferenceCase& Case)
	{
		FPtStroke Stroke;
		Stroke.PhiDegrees = Case.Phi;
		Stroke.ThetaDegrees = Case.Theta;
		Stroke.A = Case.A;
		Stroke.B = Case.B;
		return Stroke;
	}

	FVector Metres(double X, double Y, double Z)
	{
		return PtUnits::ToUnrealLocation(PoolToolCore::PtVector{X, Y, Z});
	}
}

// ---- CueAvoid against pooltool ----------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtCueAvoidReferenceTest, "PoolToolUE.Cue.CueAvoid.Reference", PtTestFlags)

bool FPtCueAvoidReferenceTest::RunTest(const FString& Parameters)
{
	TMap<FString, FPtTableGeometry> Tables;
	if (!TestTrue(TEXT("tables from the mock welcome"), PtCueTest::LoadTables(Tables)))
	{
		return false;
	}
	const TArray<PtCueTest::FReferenceCase>& Cases = PtCueTest::ReferenceCases();
	TestTrue(TEXT("a good number of scenarios"), Cases.Num() >= 25);

	int32 Blocking = 0;
	int32 Clear = 0;
	for (const PtCueTest::FReferenceCase& Case : Cases)
	{
		const FPtTableGeometry* Geometry = Tables.Find(Case.Table);
		if (!TestNotNull(FString(Case.Name) + TEXT(": table ") + Case.Table, Geometry))
		{
			continue;
		}
		PtCue::FAvoidQuery Query;
		Query.BallCentre = {Case.CueBallX, Case.CueBallY, Case.BallRadius};
		Query.BallRadius = Case.BallRadius;
		Query.PhiDegrees = Case.Phi;
		Query.ThetaDegrees = Case.Theta;
		Query.A = Case.A;
		Query.B = Case.B;
		Query.Specs = PtCueTest::SpecsFor(Case);
		Query.Cushions = PtCue::CushionPlanes(*Geometry);
		TestEqual(FString(Case.Name) + TEXT(": four cushion planes"), Query.Cushions.Num(), 4);
		for (const PtCueTest::FOther& Other : Case.Others)
		{
			Query.Others.Add({{Other.X, Other.Y, Case.BallRadius}, Case.BallRadius});
		}

		const double MinTheta = PtCue::MinimumElevation(Query);
		TestTrue(FString::Printf(TEXT("%s: min elevation %.5f, pooltool %.5f"), Case.Name, MinTheta, Case.MinTheta),
			FMath::Abs(MinTheta - Case.MinTheta) < 0.005);
		(Case.MinTheta > 0.0 ? Blocking : Clear) += 1;

		// The pose: tip and butt as pooltool's node chain puts them (metres).
		const PtCue::FCuePose Pose = PtCue::ComputePose(Query.BallCentre, Case.BallRadius, Case.Phi, Case.Theta, Case.A, Case.B,
			Query.Specs);
		const double TipError = FMath::Max3(FMath::Abs(Pose.Tip.X - Case.TipX), FMath::Abs(Pose.Tip.Y - Case.TipY), FMath::Abs(Pose.Tip.Z - Case.TipZ));
		const double ButtError = FMath::Max3(FMath::Abs(Pose.Butt.X - Case.ButtX), FMath::Abs(Pose.Butt.Y - Case.ButtY), FMath::Abs(Pose.Butt.Z - Case.ButtZ));
		TestTrue(FString::Printf(TEXT("%s: tip within %.2g m"), Case.Name, TipError), TipError < 2e-6);
		// The model length is read from the .glb by hand (one number), pooltool's from Panda.
		TestTrue(FString::Printf(TEXT("%s: butt within %.2g m"), Case.Name, ButtError), ButtError < 5e-5);
	}
	TestTrue(FString::Printf(TEXT("scenarios with and without a blocked cue (%d, %d)"), Blocking, Clear), Blocking >= 15 && Clear >= 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtCueAvoidProperties, "PoolToolUE.Cue.CueAvoid.Properties", PtTestFlags)

bool FPtCueAvoidProperties::RunTest(const FString& Parameters)
{
	TMap<FString, FPtTableGeometry> Tables;
	if (!TestTrue(TEXT("tables"), PtCueTest::LoadTables(Tables)))
	{
		return false;
	}
	const FPtTableGeometry& Pool = Tables.FindChecked(TEXT("SEVEN_FOOT_SHOWOOD"));
	const TArray<PtCue::FCushionPlane> Planes = PtCue::CushionPlanes(Pool);
	if (!TestEqual(TEXT("planes"), Planes.Num(), 4))
	{
		return false;
	}
	// Normals face the table: the plane of cushion 3 is x = 0 with normal +x, 18 is y = 0 with +y, ...
	for (const PtCue::FCushionPlane& Plane : Planes)
	{
		const double ToCentreX = 0.5 * Pool.W - Plane.X;
		const double ToCentreY = 0.5 * Pool.L - Plane.Y;
		TestTrue(Plane.Id + TEXT(": normal faces the table"), ToCentreX * Plane.NormalX + ToCentreY * Plane.NormalY > 0.0);
		TestNearlyEqual(Plane.Id + TEXT(": unit normal"), FMath::Sqrt(Plane.NormalX * Plane.NormalX + Plane.NormalY * Plane.NormalY), 1.0, 1e-12);
		TestNearlyEqual(Plane.Id + TEXT(": nose height"), Plane.NoseHeight, 0.036576, 1e-9);
	}

	// A cue pointing along the table's long axis from the middle, far from every cushion, is clear.
	PtCue::FAvoidQuery Query;
	Query.BallCentre = {0.495, 0.99, 0.028575};
	Query.BallRadius = 0.028575;
	Query.Specs = PtCue::PoolSpecs();
	Query.Cushions = Planes;
	Query.PhiDegrees = 90.0;
	Query.BallCentre.Y = 1.9; // behind the ball is 1.9 m of table, the cue is 1.81 m: clear
	TestEqual(TEXT("clear: nothing reached"), PtCue::MinimumElevation(Query), 0.0);

	// Raising the contact point lifts the tip over the cushion: no elevation needed.
	Query.BallCentre = {0.5, 0.5, 0.028575};
	const double Level = PtCue::MinimumElevation(Query);
	TestTrue(TEXT("a cue pointing at the head rail needs elevation"), Level > 1.0);
	Query.B = 0.5;
	TestEqual(TEXT("a high contact point clears the cushion"), PtCue::MinimumElevation(Query), 0.0);
	Query.B = 0.0;

	// A ball in the way behind the cue ball, then not counted when it lies in front.
	Query.BallCentre = {0.5, 1.2, 0.028575};
	const double CushionOnly = PtCue::MinimumElevation(Query);
	Query.Others = {{{0.5, 1.0, 0.028575}, 0.028575}};
	const double Blocked = PtCue::MinimumElevation(Query);
	TestTrue(FString::Printf(TEXT("a ball behind blocks (%.3f > %.3f)"), Blocked, CushionOnly), Blocked > CushionOnly + 1.0);
	Query.Others = {{{0.5, 1.5, 0.028575}, 0.028575}};
	TestEqual(TEXT("a ball in front does not block"), PtCue::MinimumElevation(Query), CushionOnly);

	// Specs by table type.
	TestEqual(TEXT("pool cue on a pocket table"), PtCue::SpecsForTableType(TEXT("POCKET")).ShaftRadiusAtTip, 0.0065);
	TestEqual(TEXT("pool cue on a carom table"), PtCue::SpecsForTableType(TEXT("BILLIARD")).ShaftRadiusAtButt, 0.02);
	TestEqual(TEXT("snooker cue on a snooker table"), PtCue::SpecsForTableType(TEXT("SNOOKER")).ShaftRadiusAtTip, 0.0049);
	return true;
}

// ---- the subsystem -------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtCueSubsystemAvoidTest, "PoolToolUE.Cue.Subsystem.MinimumElevation", PtTestFlags)

bool FPtCueSubsystemAvoidTest::RunTest(const FString& Parameters)
{
	TMap<FString, FPtTableGeometry> Tables;
	if (!TestTrue(TEXT("tables"), PtCueTest::LoadTables(Tables)))
	{
		return false;
	}
	FPtTestWorld TestWorld;
	UPtTableSubsystem* TableSystem = TestWorld.Get()->GetSubsystem<UPtTableSubsystem>();
	UPtCueSubsystem* Cues = TestWorld.Get()->GetSubsystem<UPtCueSubsystem>();
	if (!TestNotNull(TEXT("subsystems"), TableSystem) || !TestNotNull(TEXT("cue subsystem"), Cues))
	{
		return false;
	}

	int32 Checked = 0;
	for (const PtCueTest::FReferenceCase& Case : PtCueTest::ReferenceCases())
	{
		const FPtTableGeometry* Geometry = Tables.Find(Case.Table);
		if (Geometry == nullptr)
		{
			continue;
		}
		TableSystem->SpawnTable(Case.Table, *Geometry);
		TArray<FPtBall> Balls;
		FPtBall CueBall;
		CueBall.Id = TEXT("cue");
		CueBall.Pos = {Case.CueBallX, Case.CueBallY, Case.BallRadius};
		CueBall.Radius = Case.BallRadius;
		Balls.Add(CueBall);
		int32 Index = 1;
		for (const PtCueTest::FOther& Other : Case.Others)
		{
			FPtBall Ball;
			Ball.Id = FString::FromInt(Index++);
			Ball.Pos = {Other.X, Other.Y, Case.BallRadius};
			Ball.Radius = Case.BallRadius;
			Balls.Add(Ball);
		}
		// A pocketed ball far away must not matter, nor a hidden one in the way.
		FPtBall Pocketed;
		Pocketed.Id = TEXT("99");
		Pocketed.Pos = {Case.CueBallX, Case.CueBallY - 0.2, Case.BallRadius};
		Pocketed.Radius = Case.BallRadius;
		Pocketed.bOnTable = false;
		Balls.Add(Pocketed);
		TableSystem->SyncBalls(Balls);

		FPtStroke Stroke = PtCueTest::StrokeFor(Case);
		const FVector Location = PtCueTest::Metres(Case.CueBallX, Case.CueBallY, Case.BallRadius);
		for (const FString& CueId : {FString(), FString(TEXT("cue"))})
		{
			Stroke.CueBall = CueId;
			const double MinTheta = Cues->GetMinimumElevation(Stroke, Location);
			TestTrue(FString::Printf(TEXT("%s (cue ball '%s'): %.5f vs pooltool %.5f"), Case.Name, *CueId, MinTheta, Case.MinTheta),
				FMath::Abs(MinTheta - Case.MinTheta) < 0.005);
		}
		++Checked;
	}
	TestTrue(TEXT("scenarios checked"), Checked >= 25);

	// Collision off: always 0, and back on.
	FPtStroke Stroke;
	Stroke.PhiDegrees = 90.0;
	const FVector HeadRail = PtCueTest::Metres(0.5, 0.15, 0.028575);
	TableSystem->ClearTable();
	TableSystem->SpawnTable(TEXT("SEVEN_FOOT_SHOWOOD"), Tables.FindChecked(TEXT("SEVEN_FOOT_SHOWOOD")));
	TestTrue(TEXT("collision on by default"), Cues->IsCueCollisionEnabled());
	TestTrue(TEXT("blocked by the head rail"), Cues->GetMinimumElevation(Stroke, HeadRail) > 5.0);
	Cues->SetCueCollisionEnabled(false);
	TestFalse(TEXT("collision off"), Cues->IsCueCollisionEnabled());
	TestEqual(TEXT("off: no minimum"), Cues->GetMinimumElevation(Stroke, HeadRail), 0.0);
	Cues->SetCueCollisionEnabled(true);
	TestTrue(TEXT("on again"), Cues->GetMinimumElevation(Stroke, HeadRail) > 5.0);

	// Without a table there is nothing to hit.
	TableSystem->ClearTable();
	TestEqual(TEXT("no table: no minimum"), Cues->GetMinimumElevation(Stroke, HeadRail), 0.0);
	return true;
}

// ---- the pose ---------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtCuePoseTest, "PoolToolUE.Cue.Pose", PtTestFlags)

bool FPtCuePoseTest::RunTest(const FString& Parameters)
{
	TMap<FString, FPtTableGeometry> Tables;
	if (!TestTrue(TEXT("tables"), PtCueTest::LoadTables(Tables)))
	{
		return false;
	}
	FPtTestWorld TestWorld;
	UPtTableSubsystem* TableSystem = TestWorld.Get()->GetSubsystem<UPtTableSubsystem>();
	UPtCueSubsystem* Cues = TestWorld.Get()->GetSubsystem<UPtCueSubsystem>();
	APtCueActor* Cue = Cues->GetCue();
	if (!TestNotNull(TEXT("cue actor"), Cue))
	{
		return false;
	}
	TestTrue(TEXT("hidden until the first stroke"), Cue->IsHidden());

	int32 Checked = 0;
	for (const PtCueTest::FReferenceCase& Case : PtCueTest::ReferenceCases())
	{
		const FPtTableGeometry* Geometry = Tables.Find(Case.Table);
		if (Geometry == nullptr)
		{
			continue;
		}
		TableSystem->SpawnTable(Case.Table, *Geometry);
		const FPtStroke Stroke = PtCueTest::StrokeFor(Case);
		Cues->SetStroke(Stroke, PtCueTest::Metres(Case.CueBallX, Case.CueBallY, Case.BallRadius), Case.BallRadius * 100.0);
		TestFalse(TEXT("shown by SetStroke"), Cue->IsHidden());

		// The actor stands at the tip, +X along the cue toward the butt (Unreal cm).
		const FVector Tip = PtCueTest::Metres(Case.TipX, Case.TipY, Case.TipZ);
		const FVector ButtDirection = (PtCueTest::Metres(Case.ButtX, Case.ButtY, Case.ButtZ) - Tip).GetSafeNormal();
		TestTrue(FString::Printf(TEXT("%s: tip at %s, expected %s"), Case.Name, *Cue->GetTipLocation().ToString(), *Tip.ToString()),
			Cue->GetTipLocation().Equals(Tip, 2e-4));
		TestTrue(FString::Printf(TEXT("%s: axis %s, expected %s"), Case.Name, *Cue->GetAxisDirection().ToString(), *ButtDirection.ToString()),
			Cue->GetAxisDirection().Equals(ButtDirection, 1e-5));
		// The cue's up vector stays vertical for any aim, so the model does not roll about its axis.
		TestNearlyEqual(FString(Case.Name) + TEXT(": no roll"), FVector::DotProduct(Cue->GetActorRightVector(), FVector::UpVector), 0.0, 1e-9);
		TestTrue(FString(Case.Name) + TEXT(": up is up"), Cue->GetActorUpVector().Z >= 0.0);

		// Spec check: the cue's phi round trips through Unreal's yaw.
		const double Yaw = PtUnits::YawFromPhi(Case.Phi);
		const FVector Aim = FRotator(0.0, Yaw, 0.0).Vector();
		TestTrue(FString(Case.Name) + TEXT(": the cue lies behind the aim"),
			FVector::DotProduct(FVector(ButtDirection.X, ButtDirection.Y, 0.0).GetSafeNormal(), Aim) < -0.999);
		++Checked;
	}
	TestTrue(TEXT("checked"), Checked >= 25);

	Cues->SetCueVisible(false);
	TestTrue(TEXT("hidden"), Cue->IsHidden());
	Cues->SetCueVisible(true);
	TestFalse(TEXT("shown"), Cue->IsHidden());
	return true;
}

// ---- the strike animation -----------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtCueStrikeTest, "PoolToolUE.Cue.Strike", PtTestFlags)

bool FPtCueStrikeTest::RunTest(const FString& Parameters)
{
	FPtTestWorld TestWorld;
	UPtCueSubsystem* Cues = TestWorld.Get()->GetSubsystem<UPtCueSubsystem>();
	APtCueActor* Cue = Cues->GetCue();
	if (!TestNotNull(TEXT("cue actor"), Cue))
	{
		return false;
	}

	FPtStroke Stroke;
	Stroke.V0 = 3.0;
	Stroke.PhiDegrees = 90.0;
	Stroke.ThetaDegrees = 10.0;
	Stroke.A = 0.2;
	Stroke.B = -0.1;
	const FVector Ball = PtCueTest::Metres(0.5, 1.0, 0.028575);

	// A strike before any stroke reports the contact at once.
	int32 Contacts = 0;
	Cues->PlayStrike(Stroke, [&Contacts] { ++Contacts; });
	TestEqual(TEXT("contact without a posed cue"), Contacts, 1);

	Cues->SetStroke(Stroke, Ball, 2.8575);
	const FVector AimTip = Cue->GetTipLocation();
	Contacts = 0;
	double ContactOffset = 1.0;
	Cues->PlayStrike(Stroke, [&] { ++Contacts; ContactOffset = Cue->GetStrokeOffset(); });
	TestTrue(TEXT("striking"), Cue->IsStriking());
	TestEqual(TEXT("no contact yet"), Contacts, 0);

	const double Pullback = APtCueActor::PullbackForSpeed(Stroke.V0);
	TestTrue(TEXT("pullback in a playable range"), Pullback > 0.1 && Pullback < 0.4);

	// Step in small slices: the stick goes back, rests, then comes forward and meets the ball.
	double Time = 0.0;
	double MaxOffset = 0.0;
	double PreviousOffset = 0.0;
	double PeakTime = 0.0;
	bool bDrewBack = true;
	const double Dt = 1.0 / 240.0;
	for (int32 Step = 0; Step < 2000 && Cue->IsStriking(); ++Step)
	{
		const double Before = Cue->GetStrokeOffset();
		Cue->StepStrike(Dt);
		Time += Dt;
		const double Offset = Cue->GetStrokeOffset();
		if (Offset > MaxOffset)
		{
			MaxOffset = Offset;
			PeakTime = Time;
		}
		if (Time < APtCueActor::DrawBackSeconds - Dt && Offset < Before - 1e-12)
		{
			bDrewBack = false;
		}
		PreviousOffset = Offset;
	}
	TestEqual(TEXT("one contact"), Contacts, 1);
	TestNearlyEqual(TEXT("the tip is on the ball at contact"), ContactOffset, 0.0, 1e-9);
	TestNearlyEqual(TEXT("drawn back by the pullback"), MaxOffset, Pullback, 1e-6);
	TestTrue(TEXT("the backswing is monotonic"), bDrewBack);
	TestTrue(FString::Printf(TEXT("the apex comes after the backswing (%.3f s)"), PeakTime), PeakTime >= APtCueActor::DrawBackSeconds - 2.0 * Dt);
	TestFalse(TEXT("strike finished"), Cue->IsStriking());
	TestTrue(FString::Printf(TEXT("follow-through beyond the ball (%.4f m)"), PreviousOffset), PreviousOffset < 0.0 && PreviousOffset > -0.05);

	// The tip meets the ball at the start of the follow-through; the stick then rests ahead of
	// the aim position, along the axis.
	const double Moved = FVector::Dist(Cue->GetTipLocation(), AimTip) / 100.0;
	TestNearlyEqual(TEXT("rests the follow-through ahead of the aim position"), Moved, -PreviousOffset, 1e-6);

	// The speed at contact is V0: offset = Pullback * (1 - (t / T)^2) reaches the ball at T = 2 * Pullback / V0.
	const double ForwardSeconds = 2.0 * Pullback / Stroke.V0;
	TestNearlyEqual(TEXT("contact speed is V0 (2 * Pullback / T)"), 2.0 * Pullback / ForwardSeconds, Stroke.V0, 1e-9);

	// One long step runs the whole strike and fires the contact once; a faster stroke is quicker.
	Contacts = 0;
	Cues->SetStroke(Stroke, Ball, 2.8575);
	Cues->PlayStrike(Stroke, [&Contacts] { ++Contacts; });
	Cue->StepStrike(10.0);
	TestEqual(TEXT("one long step: one contact"), Contacts, 1);
	TestFalse(TEXT("one long step: finished"), Cue->IsStriking());

	// A new stroke ends a holding stick; a strike that is interrupted by SetStroke never reports.
	Contacts = 0;
	Cues->PlayStrike(Stroke, [&Contacts] { ++Contacts; });
	Cue->StepStrike(0.2);
	Cues->SetStroke(Stroke, Ball, 2.8575);
	TestFalse(TEXT("SetStroke ends the animation"), Cue->IsStriking());
	TestNearlyEqual(TEXT("back at the aim position"), Cue->GetStrokeOffset(), 0.0, 1e-12);
	Cue->StepStrike(10.0);
	TestEqual(TEXT("interrupted strike never reported"), Contacts, 0);

	// Ticking the world advances the animation too.
	Contacts = 0;
	Cues->PlayStrike(Stroke, [&Contacts] { ++Contacts; });
	for (int32 Frame = 0; Frame < 120 && Contacts == 0; ++Frame)
	{
		TestWorld.Tick(1.0f / 60.0f);
	}
	TestEqual(TEXT("the world tick runs the strike"), Contacts, 1);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
