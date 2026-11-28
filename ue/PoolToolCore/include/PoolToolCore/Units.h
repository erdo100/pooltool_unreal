// PoolToolCore: pooltool's units and axes to Unreal's and back.
//
// Exactly ue_port/CONTRACT.md, section 4.4:
//
//   pooltool: metres, right-handed, x across the table, y along it (head rail to foot
//             rail), z up, playing surface at z = 0.
//   Unreal:   centimetres, left-handed, X forward, Y right, Z up.
//
//   Unreal.X = 100 * y      Unreal.Y = 100 * x      Unreal.Z = 100 * z
//   FQuat(X = -qy, Y = -qx, Z = -qz, W = qw)        from pooltool (qw, qx, qy, qz)
//   yaw_unreal = 90 deg - phi                       phi = 90 deg - yaw_unreal
//
// Swapping x and y is a mirror, which turns right-handed into left-handed. A rotation R
// becomes M R M^-1 with the mirror M; for a mirror that means the quaternion's vector
// part goes through -M, hence the minus signs. The map keeps products, so it does not
// matter whether a composition is done before or after converting (tested).

#pragma once

#include "PoolToolCore/VectorMath.h"

namespace PoolToolCore
{

/** Unreal units (centimetres) per pooltool unit (metre). */
inline constexpr double CentimetresPerMetre = 100.0;

/** A position: metres in pooltool's axes to centimetres in Unreal's. */
UeVector ToUnrealPosition(const PtVector& Position) noexcept;

/** A direction (normal, velocity, angular velocity axis): axes only, no scaling. */
UeVector ToUnrealDirection(const PtVector& Direction) noexcept;

/** A rotation: pooltool (qw, qx, qy, qz) to FQuat (X = -qy, Y = -qx, Z = -qz, W = qw). */
UeQuat ToUnrealRotation(const PtQuat& Rotation) noexcept;

/** The inverse of ToUnrealPosition: centimetres in Unreal's axes to metres in pooltool's. */
PtVector ToPooltoolPosition(const UeVector& Location) noexcept;

/** The inverse of ToUnrealDirection. */
PtVector ToPooltoolDirection(const UeVector& Direction) noexcept;

/** The inverse of ToUnrealRotation. */
PtQuat ToPooltoolRotation(const UeQuat& Rotation) noexcept;

/**
 * Unreal's yaw (degrees, about +Z) of a cue aimed at pooltool's phi (degrees, 0 toward
 * +x, 90 toward +y): 90 - phi, wrapped into (-180, 180] like FRotator::Normalize.
 */
double UnrealYawFromPhi(double PhiDegrees) noexcept;

/**
 * pooltool's phi for a cue at Unreal's yaw: 90 - yaw, wrapped into [0, 360), the
 * range pooltool reports phi in.
 */
double PhiFromUnrealYaw(double YawDegrees) noexcept;

/**
 * A ball's world rotation at time t: the trajectory's rotation (relative to the start
 * of the shot) applied after the ball's rotation when the shot started, Relative *
 * Start in FQuat's product (the right operand is applied first).
 */
UeQuat WorldRotation(const UeQuat& RelativeToStart, const UeQuat& StartRotation) noexcept;

/** Degrees wrapped into [0, 360). */
double WrapDegrees360(double Degrees) noexcept;

/** Degrees wrapped into (-180, 180]. */
double WrapDegrees180(double Degrees) noexcept;

} // namespace PoolToolCore
