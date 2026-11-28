// Tests of Sampling.h: interpolation and its edge cases (CONTRACT.md 4.3).

#include <cmath>
#include <limits>
#include <numbers>
#include <vector>

#include "MiniTest.h"
#include "PoolToolCore/Sampling.h"
#include "PoolToolCore/Units.h"

using namespace PoolToolCore;

namespace
{

constexpr double Degree = std::numbers::pi / 180.0;

Sample At(float Time, float X, float Y = 0.0f, float Z = 0.028575f, PtQuat Rotation = {})
{
    return Sample{Time,
                  X,
                  Y,
                  Z,
                  static_cast<float>(Rotation.W),
                  static_cast<float>(Rotation.X),
                  static_cast<float>(Rotation.Y),
                  static_cast<float>(Rotation.Z)};
}

BallTrack Track(std::vector<Sample> Samples, std::uint32_t Flags = 0, std::string Id = "cue")
{
    BallTrack Result;
    Result.Id = std::move(Id);
    Result.Flags = Flags;
    Result.Samples = std::move(Samples);
    return Result;
}

PtQuat AboutZ(double Degrees)
{
    return PtQuat{std::cos(0.5 * Degrees * Degree), 0.0, 0.0, std::sin(0.5 * Degrees * Degree)};
}

/** Rotation angle of a unit quaternion in degrees, 0 to 180 (q and -q alike). */
double AngleDegrees(const PtQuat& Rotation)
{
    const double Half = std::atan2(std::sqrt(Rotation.X * Rotation.X + Rotation.Y * Rotation.Y + Rotation.Z * Rotation.Z),
                                   std::abs(Rotation.W));
    return 2.0 * Half / Degree;
}

} // namespace

PT_TEST(HoldsTheFirstSampleBeforeTheStart)
{
    const BallTrack Ball = Track({At(0.5f, 1.0f), At(1.0f, 2.0f)});
    for (const double Time : {-10.0, 0.0, 0.5, std::numeric_limits<double>::quiet_NaN(),
                              -std::numeric_limits<double>::infinity()})
    {
        const PtPose Pose = SampleBall(Ball, Time);
        PT_EXPECT_NEAR(Pose.Position.X, 1.0, 0.0);
        PT_EXPECT(Pose.Visible);
    }
}

PT_TEST(HoldsTheLastSampleAfterTheEnd)
{
    const BallTrack Ball = Track({At(0.0f, 1.0f), At(1.0f, 2.0f, 3.0f)});
    for (const double Time : {1.0, 1.0001, 100.0, std::numeric_limits<double>::infinity()})
    {
        const PtPose Pose = SampleBall(Ball, Time);
        PT_EXPECT_NEAR(Pose.Position.X, 2.0, 0.0);
        PT_EXPECT_NEAR(Pose.Position.Y, 3.0, 0.0);
        PT_EXPECT(Pose.Visible);
    }
}

PT_TEST(PocketedAndOffTableBallsVanishAfterTheirLastSample)
{
    for (const std::uint32_t Flags : {BallFlag::Pocketed, BallFlag::LeftTable, BallFlag::Pocketed | BallFlag::LeftTable})
    {
        const BallTrack Ball = Track({At(0.0f, 1.0f), At(2.0f, 2.0f)}, Flags);
        PT_EXPECT(SampleBall(Ball, 1.0).Visible);
        PT_EXPECT(SampleBall(Ball, 2.0).Visible); // at exactly the last sample: still shown
        PT_EXPECT(!SampleBall(Ball, 2.0 + 1e-9).Visible);
        PT_EXPECT(!SampleBallUnreal(Ball, 5.0).Visible);
        PT_EXPECT_NEAR(SampleBall(Ball, 5.0).Position.X, 2.0, 0.0); // where it was last
    }
    const BallTrack Plain = Track({At(0.0f, 1.0f), At(2.0f, 2.0f)});
    PT_EXPECT(SampleBall(Plain, 5.0).Visible);
}

PT_TEST(AbsentBallsAreHiddenForTheWholeShot)
{
    // Wave D (C2's request): a ball already pocketed or off the table when the shot
    // starts is hidden at every time, alone or with the other flags.
    for (const std::uint32_t Flags : {BallFlag::Absent, BallFlag::Absent | BallFlag::Pocketed, BallFlag::Absent | BallFlag::LeftTable})
    {
        const BallTrack Ball = Track({At(0.0f, 1.0f), At(2.0f, 2.0f)}, Flags);
        PT_EXPECT(Ball.IsAbsent());
        for (const double Time : {-1.0, 0.0, 1.0, 2.0, 5.0})
        {
            PT_EXPECT(!SampleBall(Ball, Time).Visible);
            PT_EXPECT(!SampleBallUnreal(Ball, Time).Visible);
        }
    }
}

PT_TEST(PositionIsLinearBetweenSamples)
{
    const BallTrack Ball = Track({At(0.0f, 0.0f, 1.0f), At(0.25f, 1.0f, 1.0f), At(1.0f, 4.0f, -2.0f)});
    PT_EXPECT_NEAR(SampleBall(Ball, 0.125).Position.X, 0.5, 1e-15);
    PT_EXPECT_NEAR(SampleBall(Ball, 0.25).Position.X, 1.0, 0.0);
    PT_EXPECT_NEAR(SampleBall(Ball, 0.4375).Position.X, 1.75, 1e-15); // a quarter of the second span
    PT_EXPECT_NEAR(SampleBall(Ball, 0.4375).Position.Y, 0.25, 1e-15);
    PT_EXPECT_NEAR(SampleBall(Ball, 0.4375).Position.Z, 0.028575f, 1e-9);
}

PT_TEST(SampleTimesGiveTheSamples)
{
    std::vector<Sample> Samples;
    for (int Index = 0; Index < 50; ++Index)
    {
        Samples.push_back(At(0.01f * static_cast<float>(Index), 0.1f * static_cast<float>(Index * Index), 0.0f,
                             0.028575f, AboutZ(7.0 * Index)));
    }
    const BallTrack Ball = Track(Samples);
    for (const Sample& Each : Samples)
    {
        const PtPose Pose = SampleBall(Ball, Each.T);
        PT_EXPECT_NEAR(Pose.Position.X, Each.X, 0.0);
        PT_EXPECT_NEAR(std::abs(Dot(Pose.Rotation, Normalized(PtQuat{Each.QW, Each.QX, Each.QY, Each.QZ}))), 1.0,
                       1e-12);
    }
}

PT_TEST(EqualNeighbouringTimesTakeTheLaterSample)
{
    // A jump at t = 1: approaching from below ends at the first of the two samples, at
    // t = 1 and after it the later one applies. No division by zero anywhere.
    const BallTrack Ball = Track({At(0.0f, 0.0f), At(1.0f, 1.0f), At(1.0f, 5.0f), At(2.0f, 6.0f)});
    PT_EXPECT_NEAR(SampleBall(Ball, 0.5).Position.X, 0.5, 1e-15);
    PT_EXPECT_NEAR(SampleBall(Ball, 1.0 - 1e-12).Position.X, 1.0, 1e-9);
    PT_EXPECT_NEAR(SampleBall(Ball, 1.0).Position.X, 5.0, 0.0);
    PT_EXPECT_NEAR(SampleBall(Ball, 1.5).Position.X, 5.5, 1e-15);

    const BallTrack EqualEnd = Track({At(0.0f, 0.0f), At(1.0f, 1.0f), At(1.0f, 2.0f)}, BallFlag::Pocketed);
    PT_EXPECT_NEAR(SampleBall(EqualEnd, 1.0).Position.X, 2.0, 0.0);
    PT_EXPECT(SampleBall(EqualEnd, 1.0).Visible);
    PT_EXPECT(!SampleBall(EqualEnd, 1.5).Visible);
    for (double Time = -0.5; Time < 2.0; Time += 0.001)
    {
        const PtPose Pose = SampleBall(EqualEnd, Time);
        PT_EXPECT(std::isfinite(Pose.Position.X) && std::isfinite(Pose.Rotation.W));
    }
}

PT_TEST(OneSampleIsEnough)
{
    const BallTrack Ball = Track({At(0.0f, 3.0f)}, BallFlag::Pocketed);
    PT_EXPECT_NEAR(SampleBall(Ball, -1.0).Position.X, 3.0, 0.0);
    PT_EXPECT_NEAR(SampleBall(Ball, 0.0).Position.X, 3.0, 0.0);
    PT_EXPECT(SampleBall(Ball, 0.0).Visible);
    PT_EXPECT(!SampleBall(Ball, 0.1).Visible);
}

PT_TEST(NoSamplesGiveAnInvisibleBall)
{
    const BallTrack Ball = Track({});
    const PtPose Pose = SampleBall(Ball, 1.0);
    PT_EXPECT(!Pose.Visible);
    PT_EXPECT(Pose.Rotation.W == 1.0);
}

PT_TEST(SlerpHalfwayIsHalfTheAngle)
{
    const BallTrack Ball = Track({At(0.0f, 0.0f, 0.0f, 0.0f, AboutZ(0)), At(1.0f, 0.0f, 0.0f, 0.0f, AboutZ(120))});
    PT_EXPECT_NEAR(AngleDegrees(SampleBall(Ball, 0.5).Rotation), 60.0, 1e-5);
    PT_EXPECT_NEAR(AngleDegrees(SampleBall(Ball, 0.25).Rotation), 30.0, 1e-5);
    // The rotation keeps its axis (z): x and y stay 0.
    const PtQuat Quarter = SampleBall(Ball, 0.25).Rotation;
    PT_EXPECT_NEAR(Quarter.X, 0.0, 1e-7);
    PT_EXPECT_NEAR(Quarter.Y, 0.0, 1e-7);
}

PT_TEST(SlerpTakesTheShortArc)
{
    // The second sample is -q of a 10 deg turn: the same rotation. Halfway must be 5 deg,
    // not the long way round (185 deg).
    const PtQuat Ten = AboutZ(10);
    const BallTrack Ball =
        Track({At(0.0f, 0.0f), At(1.0f, 0.0f, 0.0f, 0.0f, PtQuat{-Ten.W, -Ten.X, -Ten.Y, -Ten.Z})});
    PT_EXPECT_NEAR(AngleDegrees(SampleBall(Ball, 0.5).Rotation), 5.0, 1e-5);
}

PT_TEST(SlerpThroughHalfATurn)
{
    // 180 deg about x: the two quaternions are orthogonal (dot 0).
    const PtQuat Half{0.0, 1.0, 0.0, 0.0};
    const BallTrack Ball = Track({At(0.0f, 0.0f), At(1.0f, 0.0f, 0.0f, 0.0f, Half)});
    const PtQuat Mid = SampleBall(Ball, 0.5).Rotation;
    PT_EXPECT_NEAR(AngleDegrees(Mid), 90.0, 1e-5);
    PT_EXPECT_NEAR(std::abs(Mid.X), std::sqrt(0.5), 1e-7);
}

PT_TEST(SlerpOfNearlyEqualRotationsIsStable)
{
    const PtQuat A = AboutZ(30.0);
    const PtQuat B = AboutZ(30.0 + 1e-7);
    PtQuat Previous = A;
    for (int Step = 0; Step <= 100; ++Step)
    {
        const PtQuat Each = Slerp(A, B, Step / 100.0);
        PT_EXPECT_NEAR(Norm(Each), 1.0, 1e-15);
        PT_EXPECT(Each.W <= Previous.W + 1e-15); // the angle grows monotonically, so w falls
        PT_EXPECT_NEAR(Dot(Each, A), 1.0, 1e-12);
        Previous = Each;
    }
    const PtQuat Same = Slerp(A, A, 0.3);
    PT_EXPECT_NEAR(Dot(Same, A), 1.0, 1e-15);
}

PT_TEST(RotationsFromFloatSamplesComeOutUnit)
{
    // float32 samples are off unit length by ~1e-7; the pose's rotation is unit anyway.
    const BallTrack Ball = Track({Sample{0.0f, 0, 0, 0, 1.0000002f, 0, 0, 0},
                                 Sample{1.0f, 0, 0, 0, 0.7071069f, 0.0f, 0.0f, 0.7071069f}});
    for (const double Time : {0.0, 0.3, 1.0})
    {
        PT_EXPECT_NEAR(Norm(SampleBall(Ball, Time).Rotation), 1.0, 1e-15);
    }
}

PT_TEST(BallsWithDifferentSampleCounts)
{
    Trajectory Frame;
    Frame.Balls.push_back(Track({At(0.0f, 0.0f), At(0.5f, 1.0f), At(1.0f, 2.0f)}, 0, "cue"));
    Frame.Balls.push_back(Track({At(0.0f, 0.0f), At(0.25f, 1.0f), At(0.5f, 2.0f), At(1.5f, 3.0f), At(2.0f, 4.0f)},
                                BallFlag::Pocketed, "1"));
    Frame.Balls.push_back(Track({At(0.0f, 7.0f), At(0.0f, 7.0f)}, 0, "2"));
    PT_EXPECT_NEAR(Frame.EndTime(), 2.0, 0.0);

    std::vector<UePose> Poses;
    SampleAllUnreal(Frame, 1.75, Poses);
    PT_REQUIRE(Poses.size() == 3);
    PT_EXPECT_NEAR(Poses[0].Location.Y, 200.0, 1e-12); // cue: clamped at x = 2 m -> Unreal Y
    PT_EXPECT(Poses[0].Visible);
    PT_EXPECT_NEAR(Poses[1].Location.Y, 350.0, 1e-12); // ball 1: halfway between 3 and 4 m
    PT_EXPECT_NEAR(Poses[2].Location.Y, 700.0, 1e-12);
    PT_EXPECT_NEAR(Poses[2].Location.Z, 2.8575, 1e-5);

    SampleAllUnreal(Frame, 2.5, Poses);
    PT_EXPECT(Poses.size() == 3);
    PT_EXPECT(!Poses[1].Visible);
    PT_EXPECT(Poses[0].Visible && Poses[2].Visible);
}

PT_TEST(UnrealPoseIsTheConvertedPooltoolPose)
{
    const BallTrack Ball = Track({At(0.0f, 0.1f, 0.2f, 0.03f), At(1.0f, 0.5f, 1.7f, 0.03f, AboutZ(80))});
    for (const double Time : {-1.0, 0.0, 0.37, 1.0, 3.0})
    {
        const PtPose Native = SampleBall(Ball, Time);
        const UePose Unreal = SampleBallUnreal(Ball, Time);
        const UeVector Location = ToUnrealPosition(Native.Position);
        const UeQuat Rotation = ToUnrealRotation(Native.Rotation);
        PT_EXPECT(Unreal.Location.X == Location.X && Unreal.Location.Y == Location.Y &&
                  Unreal.Location.Z == Location.Z);
        PT_EXPECT(Unreal.Rotation.X == Rotation.X && Unreal.Rotation.Y == Rotation.Y &&
                  Unreal.Rotation.Z == Rotation.Z && Unreal.Rotation.W == Rotation.W);
        PT_EXPECT(Unreal.Visible == Native.Visible);
    }
}
