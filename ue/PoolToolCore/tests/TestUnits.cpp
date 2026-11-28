// Tests of Units.h: the conversion of CONTRACT.md 4.4, its round trip, and that it
// turns pooltool's rotations into the same motions in Unreal's frame.

#include <cmath>
#include <numbers>
#include <random>

#include "MiniTest.h"
#include "PoolToolCore/Units.h"

using namespace PoolToolCore;

namespace
{

constexpr double Degree = std::numbers::pi / 180.0;

std::mt19937_64& Random()
{
    static std::mt19937_64 Engine(20261128);
    return Engine;
}

double Uniform(double Low, double High)
{
    return std::uniform_real_distribution<double>(Low, High)(Random());
}

PtQuat RandomRotation()
{
    std::normal_distribution<double> Normal;
    return Normalized(PtQuat{Normal(Random()), Normal(Random()), Normal(Random()), Normal(Random())});
}

PtVector RandomVector()
{
    return PtVector{Uniform(-3, 3), Uniform(-3, 3), Uniform(-3, 3)};
}

/** A rotation by Angle (radians) about a unit axis. */
template <class Q, class V>
Q AxisAngle(const V& Axis, double Angle)
{
    Q Result{};
    Result.W = std::cos(0.5 * Angle);
    Result.X = Axis.X * std::sin(0.5 * Angle);
    Result.Y = Axis.Y * std::sin(0.5 * Angle);
    Result.Z = Axis.Z * std::sin(0.5 * Angle);
    return Result;
}

/** Quaternions equal as rotations: q and -q are the same rotation. */
template <class Q>
double RotationDistance(const Q& A, const Q& B)
{
    return 1.0 - std::abs(Dot(Normalized(A), Normalized(B)));
}

#define PT_EXPECT_VECTOR(Actual, Expected, Tolerance)                                                          \
    do                                                                                                         \
    {                                                                                                          \
        const auto PtA = (Actual);                                                                             \
        const auto PtE = (Expected);                                                                           \
        PT_EXPECT_NEAR(PtA.X, PtE.X, Tolerance);                                                               \
        PT_EXPECT_NEAR(PtA.Y, PtE.Y, Tolerance);                                                               \
        PT_EXPECT_NEAR(PtA.Z, PtE.Z, Tolerance);                                                               \
    } while (0)

} // namespace

PT_TEST(ConversionFollowsTheContractFormulas)
{
    const UeVector Location = ToUnrealPosition(PtVector{1.0, 2.0, 3.0});
    PT_EXPECT(Location.X == 200.0 && Location.Y == 100.0 && Location.Z == 300.0);
    const UeVector Direction = ToUnrealDirection(PtVector{1.0, 2.0, 3.0});
    PT_EXPECT(Direction.X == 2.0 && Direction.Y == 1.0 && Direction.Z == 3.0);
    const UeQuat Rotation = ToUnrealRotation(PtQuat{0.5, 0.1, 0.2, 0.3});
    PT_EXPECT(Rotation.X == -0.2 && Rotation.Y == -0.1 && Rotation.Z == -0.3 && Rotation.W == 0.5);
}

PT_TEST(ConversionRoundTrips)
{
    for (int Trial = 0; Trial < 1000; ++Trial)
    {
        const PtVector Position = RandomVector();
        PT_EXPECT_VECTOR(ToPooltoolPosition(ToUnrealPosition(Position)), Position, 1e-15);
        PT_EXPECT_VECTOR(ToPooltoolDirection(ToUnrealDirection(Position)), Position, 0.0);
        const PtQuat Rotation = RandomRotation();
        const PtQuat Back = ToPooltoolRotation(ToUnrealRotation(Rotation));
        PT_EXPECT(Back.W == Rotation.W && Back.X == Rotation.X && Back.Y == Rotation.Y && Back.Z == Rotation.Z);
        const UeVector Location{Uniform(-300, 300), Uniform(-300, 300), Uniform(-300, 300)};
        PT_EXPECT_VECTOR(ToUnrealPosition(ToPooltoolPosition(Location)), Location, 1e-12);
    }
}

PT_TEST(RotatedThenConvertedEqualsConvertedThenRotated)
{
    // The whole point of 4.4: a ball that turns by q in pooltool turns by the converted
    // q in Unreal. Checked on directions and on positions about a pivot.
    for (int Trial = 0; Trial < 1000; ++Trial)
    {
        const PtQuat Rotation = RandomRotation();
        const PtVector Vector = RandomVector();
        const UeVector Expected = ToUnrealDirection(Rotate(Rotation, Vector));
        const UeVector Actual = Rotate(ToUnrealRotation(Rotation), ToUnrealDirection(Vector));
        PT_EXPECT_VECTOR(Actual, Expected, 1e-12);

        const PtVector Pivot = RandomVector();
        const PtVector Offset{Vector.X - Pivot.X, Vector.Y - Pivot.Y, Vector.Z - Pivot.Z};
        const PtVector Turned = Rotate(Rotation, Offset);
        const UeVector ExpectedPoint =
            ToUnrealPosition(PtVector{Pivot.X + Turned.X, Pivot.Y + Turned.Y, Pivot.Z + Turned.Z});
        const UeVector UePivot = ToUnrealPosition(Pivot);
        const UeVector UePoint = ToUnrealPosition(Vector);
        const UeVector UeTurned = Rotate(ToUnrealRotation(Rotation),
                                         UeVector{UePoint.X - UePivot.X, UePoint.Y - UePivot.Y, UePoint.Z - UePivot.Z});
        PT_EXPECT_VECTOR((UeVector{UePivot.X + UeTurned.X, UePivot.Y + UeTurned.Y, UePivot.Z + UeTurned.Z}),
                         ExpectedPoint, 1e-10);
    }
}

PT_TEST(ConversionKeepsProducts)
{
    // q_i = dq_i * q_{i-1} in pooltool must equal the same product of the converted
    // quaternions, so composing before or after the conversion does not matter.
    for (int Trial = 0; Trial < 1000; ++Trial)
    {
        const PtQuat First = RandomRotation();
        const PtQuat Second = RandomRotation();
        const UeQuat Expected = ToUnrealRotation(Multiply(First, Second));
        const UeQuat Actual = Multiply(ToUnrealRotation(First), ToUnrealRotation(Second));
        PT_EXPECT_NEAR(Actual.X, Expected.X, 1e-14);
        PT_EXPECT_NEAR(Actual.Y, Expected.Y, 1e-14);
        PT_EXPECT_NEAR(Actual.Z, Expected.Z, 1e-14);
        PT_EXPECT_NEAR(Actual.W, Expected.W, 1e-14);
    }
}

PT_TEST(Plus90AboutPooltoolZIsYawMinus90)
{
    // CONTRACT.md 4.4: pooltool's +90 deg about z (x turns into y) is yaw -90 in Unreal,
    // which turns +Y (pooltool x) into +X (pooltool y).
    const PtQuat Pooltool = AxisAngle<PtQuat>(PtVector{0, 0, 1}, 90 * Degree);
    const UeQuat Unreal = ToUnrealRotation(Pooltool);
    const UeQuat YawMinus90 = AxisAngle<UeQuat>(UeVector{0, 0, 1}, -90 * Degree);
    PT_EXPECT_NEAR(RotationDistance(Unreal, YawMinus90), 0.0, 1e-15);
    PT_EXPECT_VECTOR(Rotate(Unreal, UeVector{0, 1, 0}), (UeVector{1, 0, 0}), 1e-15);
    PT_EXPECT_VECTOR(Rotate(Pooltool, PtVector{1, 0, 0}), (PtVector{0, 1, 0}), 1e-15);
}

PT_TEST(RollingDirectionSurvivesTheMirror)
{
    // A ball rolling toward pooltool's +y without slipping spins about z x v = -x, so
    // its top moves toward +y. In Unreal it rolls toward +X; the converted rotation
    // must carry the ball's top toward +X as well.
    const PtVector Axis{-1, 0, 0}; // z x (+y) = -x
    const PtQuat Rolling = AxisAngle<PtQuat>(Axis, 10 * Degree);
    const PtVector Top{0, 0, 1};
    const PtVector TopAfter = Rotate(Rolling, Top);
    PT_EXPECT(TopAfter.Y > 0.0); // the top moves forward (+y) in pooltool
    const UeVector UeTopAfter = Rotate(ToUnrealRotation(Rolling), UeVector{0, 0, 1});
    PT_EXPECT(UeTopAfter.X > 0.0); // and forward (+X) in Unreal
    PT_EXPECT_NEAR(UeTopAfter.X, TopAfter.Y, 1e-15);
}

PT_TEST(YawFromPhi)
{
    PT_EXPECT_NEAR(UnrealYawFromPhi(0.0), 90.0, 0.0);
    PT_EXPECT_NEAR(UnrealYawFromPhi(90.0), 0.0, 0.0);
    PT_EXPECT_NEAR(UnrealYawFromPhi(180.0), -90.0, 0.0);
    PT_EXPECT_NEAR(UnrealYawFromPhi(270.0), 180.0, 0.0); // -180 wraps to 180
    PT_EXPECT_NEAR(UnrealYawFromPhi(-90.0), 180.0, 0.0);
    PT_EXPECT_NEAR(UnrealYawFromPhi(450.0), 0.0, 1e-12);
    PT_EXPECT_NEAR(PhiFromUnrealYaw(0.0), 90.0, 0.0);
    PT_EXPECT_NEAR(PhiFromUnrealYaw(90.0), 0.0, 0.0);
    PT_EXPECT_NEAR(PhiFromUnrealYaw(-90.0), 180.0, 0.0);
    PT_EXPECT_NEAR(PhiFromUnrealYaw(180.0), 270.0, 0.0);
    PT_EXPECT_NEAR(PhiFromUnrealYaw(-180.0), 270.0, 0.0);
}

PT_TEST(AimDirectionMatchesYaw)
{
    // pooltool aims along (cos phi, sin phi, 0); an Unreal actor with that yaw looks
    // along (cos yaw, sin yaw, 0) (FRotator: yaw turns X toward Y).
    for (double Phi = -360.0; Phi <= 720.0; Phi += 7.5)
    {
        const UeVector Aim = ToUnrealDirection(PtVector{std::cos(Phi * Degree), std::sin(Phi * Degree), 0.0});
        const double Yaw = UnrealYawFromPhi(Phi);
        PT_EXPECT(Yaw > -180.0 && Yaw <= 180.0);
        PT_EXPECT_NEAR(Aim.X, std::cos(Yaw * Degree), 1e-12);
        PT_EXPECT_NEAR(Aim.Y, std::sin(Yaw * Degree), 1e-12);
        const double Back = PhiFromUnrealYaw(Yaw);
        PT_EXPECT(Back >= 0.0 && Back < 360.0);
        PT_EXPECT_NEAR(std::cos(Back * Degree), std::cos(Phi * Degree), 1e-12);
        PT_EXPECT_NEAR(std::sin(Back * Degree), std::sin(Phi * Degree), 1e-12);
    }
}

PT_TEST(WrappedAnglesStayInRange)
{
    for (const double Degrees : {-1e-15, -0.0, 0.0, 360.0, -360.0, 720.5, -179.999999, 180.0, -180.0, 1e9})
    {
        const double Full = WrapDegrees360(Degrees);
        PT_EXPECT(Full >= 0.0 && Full < 360.0);
        const double Half = WrapDegrees180(Degrees);
        PT_EXPECT(Half > -180.0 && Half <= 180.0);
    }
    PT_EXPECT_NEAR(WrapDegrees180(-180.0), 180.0, 0.0);
    PT_EXPECT_NEAR(WrapDegrees360(-90.0), 270.0, 0.0);
}

PT_TEST(WorldRotationAppliesTheStartFirst)
{
    const UeQuat Start = ToUnrealRotation(RandomRotation());
    const UeQuat Relative = ToUnrealRotation(RandomRotation());
    const UeVector Vector{0.3, -0.7, 0.2};
    const UeVector Expected = Rotate(Relative, Rotate(Start, Vector));
    PT_EXPECT_VECTOR(Rotate(WorldRotation(Relative, Start), Vector), Expected, 1e-14);
}
