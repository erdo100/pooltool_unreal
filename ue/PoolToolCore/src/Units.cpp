// PoolToolCore: pooltool's units and axes to Unreal's and back (CONTRACT.md 4.4).

#include "PoolToolCore/Units.h"

#include <cmath>

namespace PoolToolCore
{

UeVector ToUnrealPosition(const PtVector& Position) noexcept
{
    return UeVector{CentimetresPerMetre * Position.Y, CentimetresPerMetre * Position.X,
                    CentimetresPerMetre * Position.Z};
}

UeVector ToUnrealDirection(const PtVector& Direction) noexcept
{
    return UeVector{Direction.Y, Direction.X, Direction.Z};
}

UeQuat ToUnrealRotation(const PtQuat& Rotation) noexcept
{
    return UeQuat{-Rotation.Y, -Rotation.X, -Rotation.Z, Rotation.W};
}

PtVector ToPooltoolPosition(const UeVector& Location) noexcept
{
    return PtVector{Location.Y / CentimetresPerMetre, Location.X / CentimetresPerMetre,
                    Location.Z / CentimetresPerMetre};
}

PtVector ToPooltoolDirection(const UeVector& Direction) noexcept
{
    return PtVector{Direction.Y, Direction.X, Direction.Z};
}

PtQuat ToPooltoolRotation(const UeQuat& Rotation) noexcept
{
    // FQuat X = -qy, Y = -qx, Z = -qz, so qx = -Y, qy = -X, qz = -Z.
    return PtQuat{Rotation.W, -Rotation.Y, -Rotation.X, -Rotation.Z};
}

double WrapDegrees360(double Degrees) noexcept
{
    double Wrapped = std::fmod(Degrees, 360.0);
    if (Wrapped < 0.0)
    {
        Wrapped += 360.0;
    }
    // fmod of a tiny negative number plus 360 can round to exactly 360.
    return Wrapped >= 360.0 ? 0.0 : Wrapped;
}

double WrapDegrees180(double Degrees) noexcept
{
    const double Wrapped = WrapDegrees360(Degrees);
    return Wrapped > 180.0 ? Wrapped - 360.0 : Wrapped;
}

double UnrealYawFromPhi(double PhiDegrees) noexcept
{
    return WrapDegrees180(90.0 - PhiDegrees);
}

double PhiFromUnrealYaw(double YawDegrees) noexcept
{
    return WrapDegrees360(90.0 - YawDegrees);
}

UeQuat WorldRotation(const UeQuat& RelativeToStart, const UeQuat& StartRotation) noexcept
{
    return Multiply(RelativeToStart, StartRotation);
}

} // namespace PoolToolCore
