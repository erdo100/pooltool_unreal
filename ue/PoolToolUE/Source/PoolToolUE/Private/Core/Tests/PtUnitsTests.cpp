// Core tests (owner: the integrator). The axis and unit conversion of CONTRACT.md 4.4
// against Unreal's own FQuat, FRotator and FVector (what A4's stand-in headers could not
// show), and a rolling ball from a golden shot that must roll forward in Unreal.

#include "Core/Tests/PtTestUtils.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Core/PtLink.h"
#include "Core/PtTrajectory.h"
#include "Core/PtUnits.h"
#include "Math/RandomStream.h"
#include "Mock/PtMockLink.h"

namespace PtUnitsTestDetail
{
	double QuatDistance(const FQuat& A, const FQuat& B)
	{
		return 1.0 - FMath::Abs(A.X * B.X + A.Y * B.Y + A.Z * B.Z + A.W * B.W);
	}

	PoolToolCore::PtQuat AxisAngle(const PoolToolCore::PtVector& Axis, double Radians)
	{
		const double Length = FMath::Sqrt(Axis.X * Axis.X + Axis.Y * Axis.Y + Axis.Z * Axis.Z);
		const double S = FMath::Sin(Radians / 2.0) / Length;
		return PoolToolCore::PtQuat{FMath::Cos(Radians / 2.0), Axis.X * S, Axis.Y * S, Axis.Z * S};
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtUnitsContractTest, "PoolToolUE.Core.Units.Contract", PtTestFlags)

bool FPtUnitsContractTest::RunTest(const FString& Parameters)
{
	// Unreal.X = 100 y, Unreal.Y = 100 x, Unreal.Z = 100 z
	const FVector Location = PtUnits::ToUnrealLocation(PoolToolCore::PtVector{0.25, 1.5, 0.028575});
	TestNearlyEqual(TEXT("X = 100 y"), Location.X, 150.0, 1e-12);
	TestNearlyEqual(TEXT("Y = 100 x"), Location.Y, 25.0, 1e-12);
	TestNearlyEqual(TEXT("Z = 100 z"), Location.Z, 2.8575, 1e-12);
	const PoolToolCore::PtVector Back = PtUnits::ToPooltoolPosition(Location);
	TestTrue(TEXT("position round trip"), FMath::Abs(Back.X - 0.25) < 1e-15 && FMath::Abs(Back.Y - 1.5) < 1e-15 && FMath::Abs(Back.Z - 0.028575) < 1e-15);
	const FPtVec2 Point = PtUnits::ToPooltoolTablePoint(FVector(150.0, 25.0, 99.0));
	TestTrue(TEXT("table point"), FMath::Abs(Point.X - 0.25) < 1e-15 && FMath::Abs(Point.Y - 1.5) < 1e-15);

	// FQuat(X = -qy, Y = -qx, Z = -qz, W = qw)
	const FQuat Quat = PtUnits::ToUnrealRotation(PoolToolCore::PtQuat{0.8, 0.2, -0.4, 0.4});
	TestTrue(TEXT("quaternion formula"), Quat.X == 0.4 && Quat.Y == -0.2 && Quat.Z == -0.4 && Quat.W == 0.8);

	// pooltool's +90 deg about z (x turns into y) is yaw -90 in Unreal, which turns +Y
	// (pooltool x) into +X (pooltool y): checked with Unreal's FRotator and FQuat.
	const FQuat Quarter = PtUnits::ToUnrealRotation(PtUnitsTestDetail::AxisAngle({0.0, 0.0, 1.0}, UE_DOUBLE_HALF_PI));
	TestTrue(TEXT("+90 about z is FRotator(0, -90, 0)"), PtUnitsTestDetail::QuatDistance(Quarter, FRotator(0.0, -90.0, 0.0).Quaternion()) < 1e-12);
	TestTrue(TEXT("+Y turns into +X"), Quarter.RotateVector(FVector(0.0, 1.0, 0.0)).Equals(FVector(1.0, 0.0, 0.0), 1e-12));

	// For any rotation and vector: converting after rotating equals rotating (with
	// Unreal's FQuat) after converting, and products are kept.
	FRandomStream Random(20261128);
	double WorstVector = 0.0;
	double WorstProduct = 0.0;
	for (int32 Trial = 0; Trial < 1000; ++Trial)
	{
		const PoolToolCore::PtQuat Q = PtUnitsTestDetail::AxisAngle({Random.FRandRange(-1, 1), Random.FRandRange(-1, 1), Random.FRandRange(-1, 1) + 1e-3}, Random.FRandRange(-PI, PI));
		const PoolToolCore::PtQuat R = PtUnitsTestDetail::AxisAngle({Random.FRandRange(-1, 1) + 1e-3, Random.FRandRange(-1, 1), Random.FRandRange(-1, 1)}, Random.FRandRange(-PI, PI));
		const PoolToolCore::PtVector V{Random.FRandRange(-2, 2), Random.FRandRange(-2, 2), Random.FRandRange(-2, 2)};
		const FVector Expected = PtUnits::ToUnrealDirection(PoolToolCore::Rotate(Q, V));
		const FVector Got = PtUnits::ToUnrealRotation(Q).RotateVector(PtUnits::ToUnrealDirection(V));
		WorstVector = FMath::Max(WorstVector, (Expected - Got).GetAbsMax());
		const FQuat ProductThenConvert = PtUnits::ToUnrealRotation(PoolToolCore::Multiply(Q, R));
		const FQuat ConvertThenProduct = PtUnits::ToUnrealRotation(Q) * PtUnits::ToUnrealRotation(R);
		WorstProduct = FMath::Max(WorstProduct, PtUnitsTestDetail::QuatDistance(ProductThenConvert, ConvertThenProduct));
	}
	TestTrue(FString::Printf(TEXT("rotate then convert = convert then FQuat::RotateVector (worst %.3g)"), WorstVector), WorstVector < 1e-12);
	TestTrue(FString::Printf(TEXT("products kept under FQuat's operator* (worst %.3g)"), WorstProduct), WorstProduct < 1e-12);

	// The cue at FRotator(0, YawFromPhi(phi), 0) points along pooltool's (cos phi, sin phi).
	double WorstAim = 0.0;
	for (double Phi = -360.0; Phi <= 720.0; Phi += 7.5)
	{
		const double Radians = FMath::DegreesToRadians(Phi);
		const FVector Expected = PtUnits::ToUnrealDirection(PoolToolCore::PtVector{FMath::Cos(Radians), FMath::Sin(Radians), 0.0});
		const FVector Aim = FRotator(0.0, PtUnits::YawFromPhi(Phi), 0.0).Vector();
		WorstAim = FMath::Max(WorstAim, (Expected - Aim).GetAbsMax());
		const double PhiBack = PtUnits::PhiFromYaw(PtUnits::YawFromPhi(Phi));
		TestTrue(FString::Printf(TEXT("phi %.1f round trip in [0, 360)"), Phi), PhiBack >= 0.0 && PhiBack < 360.0 &&
			FMath::Abs(FMath::Fmod(PhiBack - Phi + 720.0, 360.0)) < 1e-9);
	}
	TestTrue(FString::Printf(TEXT("aim direction from yaw (worst %.3g)"), WorstAim), WorstAim < 1e-12);

	// WorldRotation(Relative, Start) applies Start first, as FQuat's product does.
	const FQuat Start = FRotator(10.0, 20.0, 30.0).Quaternion();
	const FQuat Relative = FRotator(-40.0, 50.0, 5.0).Quaternion();
	const FVector Probe(1.0, 2.0, 3.0);
	TestTrue(TEXT("WorldRotation = Relative after Start"),
		PtUnits::WorldRotation(Relative, Start).RotateVector(Probe).Equals(Relative.RotateVector(Start.RotateVector(Probe)), 1e-12));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtUnitsRollingBallTest, "PoolToolUE.Core.Units.RollingBall", PtTestFlags)

bool FPtUnitsRollingBallTest::RunTest(const FString& Parameters)
{
	// In pool_pot the cue ball rolls from about 0.19 s to 2.1 s. A rolling ball's top moves
	// forward relative to its centre: rotating the top point by the rotation between two
	// samples must move it along the ball's direction of travel, in Unreal's frame.
	FPtShotData Shot;
	FString Error;
	if (!TestTrue(TEXT("pool_pot loads ") + Error, FPtMockLink::LoadFixtureShot(TEXT("pool_pot"), Shot, Error)))
	{
		return false;
	}
	const FPtTrajectory& Trajectory = *Shot.Trajectory;
	const int32 Cue = Trajectory.FindBall(TEXT("cue"));
	TestTrue(TEXT("cue ball"), Cue != INDEX_NONE);
	int32 Checked = 0;
	for (double Time = 0.4; Time < 1.9; Time += 0.1)
	{
		const FPtBallPose A = Trajectory.Sample(Cue, Time);
		// A short step, so that the chord of the top point's arc points forward (the
		// angle between chord and travel is half the turn).
		const FPtBallPose B = Trajectory.Sample(Cue, Time + 0.004);
		const FVector Travel = B.Location - A.Location;
		if (Travel.Size() < 1e-3)
		{
			continue;
		}
		const double Radius = A.Location.Z;
		const FQuat Step = B.Rotation * A.Rotation.Inverse();
		const FVector Top(0.0, 0.0, Radius);
		const FVector TopMoved = Step.RotateVector(Top) - Top;
		const double Cosine = FVector::DotProduct(TopMoved.GetSafeNormal(), Travel.GetSafeNormal());
		TestTrue(FString::Printf(TEXT("t=%.1f: the top moves forward (cos %.4f)"), Time, Cosine), Cosine > 0.99);
		// Rolling without slipping: the top moves (relative to the centre) as far as the centre.
		TestNearlyEqual(FString::Printf(TEXT("t=%.1f: rolling, top displacement = travel"), Time), TopMoved.Size(), Travel.Size(), 0.02 * Travel.Size());
		++Checked;
	}
	TestTrue(TEXT("rolling samples checked"), Checked >= 10);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
