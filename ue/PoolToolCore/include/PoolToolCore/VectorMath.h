// PoolToolCore: vectors and quaternions of both coordinate systems.
//
// Standard C++20, no Unreal headers. pooltool's and Unreal's vectors are separate types
// so that a pooltool position (metres, right-handed) cannot be used as an Unreal
// location (centimetres, left-handed) without going through Units.h.
//
// The quaternion functions are templates over the member names W, X, Y, Z, so they
// work on PtQuat (pooltool order w, x, y, z) and UeQuat (FQuat order x, y, z, w)
// alike. Both are Hamilton quaternions; a rotation turns a vector v into q v q*.

#pragma once

#include <cmath>

namespace PoolToolCore
{

/** A vector in pooltool's frame: metres, right-handed, z up. */
struct PtVector
{
    double X = 0.0;
    double Y = 0.0;
    double Z = 0.0;
};

/** A unit quaternion in pooltool's order (w, x, y, z); the default is the identity. */
struct PtQuat
{
    double W = 1.0;
    double X = 0.0;
    double Y = 0.0;
    double Z = 0.0;
};

/** A vector in Unreal's frame: centimetres (for positions), left-handed, Z up. */
struct UeVector
{
    double X = 0.0;
    double Y = 0.0;
    double Z = 0.0;
};

/** A unit quaternion in FQuat's member order (X, Y, Z, W); the default is the identity. */
struct UeQuat
{
    double X = 0.0;
    double Y = 0.0;
    double Z = 0.0;
    double W = 1.0;
};

template <class Q>
constexpr double Dot(const Q& A, const Q& B) noexcept
{
    return A.W * B.W + A.X * B.X + A.Y * B.Y + A.Z * B.Z;
}

template <class Q>
double Norm(const Q& A) noexcept
{
    return std::sqrt(Dot(A, A));
}

/** A scaled to unit length; the identity if A has no length (or is not finite). */
template <class Q>
Q Normalized(const Q& A) noexcept
{
    const double Length = Norm(A);
    Q Result{};
    if (!(Length > 0.0) || !std::isfinite(Length))
    {
        return Result;
    }
    Result.W = A.W / Length;
    Result.X = A.X / Length;
    Result.Y = A.Y / Length;
    Result.Z = A.Z / Length;
    return Result;
}

template <class Q>
constexpr Q Negated(const Q& A) noexcept
{
    Q Result{};
    Result.W = -A.W;
    Result.X = -A.X;
    Result.Y = -A.Y;
    Result.Z = -A.Z;
    return Result;
}

template <class Q>
constexpr Q Conjugate(const Q& A) noexcept
{
    Q Result{};
    Result.W = A.W;
    Result.X = -A.X;
    Result.Y = -A.Y;
    Result.Z = -A.Z;
    return Result;
}

/**
 * The Hamilton product A * B: the rotation B first, then A. This is FQuat's
 * operator* and pooltool's q_i = dq_i * q_{i-1}.
 */
template <class Q>
constexpr Q Multiply(const Q& A, const Q& B) noexcept
{
    Q Result{};
    Result.W = A.W * B.W - A.X * B.X - A.Y * B.Y - A.Z * B.Z;
    Result.X = A.W * B.X + A.X * B.W + A.Y * B.Z - A.Z * B.Y;
    Result.Y = A.W * B.Y - A.X * B.Z + A.Y * B.W + A.Z * B.X;
    Result.Z = A.W * B.Z + A.X * B.Y - A.Y * B.X + A.Z * B.W;
    return Result;
}

/** V rotated by the unit quaternion Rotation (q v q*). */
template <class Q, class V>
constexpr V Rotate(const Q& Rotation, const V& Vector) noexcept
{
    // t = 2 (q.xyz x v); v' = v + w t + q.xyz x t
    const double Tx = 2.0 * (Rotation.Y * Vector.Z - Rotation.Z * Vector.Y);
    const double Ty = 2.0 * (Rotation.Z * Vector.X - Rotation.X * Vector.Z);
    const double Tz = 2.0 * (Rotation.X * Vector.Y - Rotation.Y * Vector.X);
    V Result{};
    Result.X = Vector.X + Rotation.W * Tx + (Rotation.Y * Tz - Rotation.Z * Ty);
    Result.Y = Vector.Y + Rotation.W * Ty + (Rotation.Z * Tx - Rotation.X * Tz);
    Result.Z = Vector.Z + Rotation.W * Tz + (Rotation.X * Ty - Rotation.Y * Tx);
    return Result;
}

/**
 * Spherical linear interpolation along the shorter arc, Alpha in [0, 1].
 *
 * A and B are normalized first (samples are float32, so their length is off by up to
 * about 1e-7). If B is on the far hemisphere it is negated, so the ball never turns
 * the long way round. The angle comes from atan2, which stays accurate for nearly
 * equal quaternions; below 1e-9 rad the weights fall back to linear ones.
 */
template <class Q>
Q Slerp(const Q& InA, const Q& InB, double Alpha) noexcept
{
    const Q A = Normalized(InA);
    Q B = Normalized(InB);
    if (Dot(A, B) < 0.0)
    {
        B = Negated(B);
    }
    const double DiffW = A.W - B.W, DiffX = A.X - B.X, DiffY = A.Y - B.Y, DiffZ = A.Z - B.Z;
    const double SumW = A.W + B.W, SumX = A.X + B.X, SumY = A.Y + B.Y, SumZ = A.Z + B.Z;
    const double Omega = 2.0 * std::atan2(std::sqrt(DiffW * DiffW + DiffX * DiffX + DiffY * DiffY + DiffZ * DiffZ),
                                          std::sqrt(SumW * SumW + SumX * SumX + SumY * SumY + SumZ * SumZ));
    double WeightA = 1.0 - Alpha;
    double WeightB = Alpha;
    if (Omega > 1e-9)
    {
        const double SinOmega = std::sin(Omega);
        WeightA = std::sin((1.0 - Alpha) * Omega) / SinOmega;
        WeightB = std::sin(Alpha * Omega) / SinOmega;
    }
    Q Result{};
    Result.W = WeightA * A.W + WeightB * B.W;
    Result.X = WeightA * A.X + WeightB * B.X;
    Result.Y = WeightA * A.Y + WeightB * B.Y;
    Result.Z = WeightA * A.Z + WeightB * B.Z;
    return Normalized(Result);
}

/** A + Alpha (B - A), componentwise. */
template <class V>
constexpr V Lerp(const V& A, const V& B, double Alpha) noexcept
{
    V Result{};
    Result.X = A.X + Alpha * (B.X - A.X);
    Result.Y = A.Y + Alpha * (B.Y - A.Y);
    Result.Z = A.Z + Alpha * (B.Z - A.Z);
    return Result;
}

} // namespace PoolToolCore
