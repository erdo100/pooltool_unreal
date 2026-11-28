// Core (shared, owner: the integrator). Written by A4 as a draft, moved here and compiled
// against Unreal 5.8 by B1; tested by the automation tests in Private/Core/Tests.
//
// pooltool's units and axes with Unreal's types: CONTRACT.md 4.4, implemented in
// PoolToolCore/Units.h (tested there) and only wrapped here.
//
//   Unreal.X = 100 * y      Unreal.Y = 100 * x      Unreal.Z = 100 * z
//   FQuat(X = -qy, Y = -qx, Z = -qz, W = qw)
//   yaw = 90 deg - phi

#pragma once

#include "CoreMinimal.h"
#include "PoolToolCore/Units.h"
#include "PoolToolCore/VectorMath.h"

/**
 * A point on the table in pooltool's frame (metres; Vec2 of the protocol, for example
 * place_cue_ball.pos). Its own type so that it is never mistaken for an FVector2D in
 * Unreal's frame.
 */
struct FPtVec2
{
	double X = 0.0;
	double Y = 0.0;
};

namespace PtUnits
{
	/** pooltool metres to an Unreal location in centimetres. */
	POOLTOOLUE_API FVector ToUnrealLocation(const PoolToolCore::PtVector& PooltoolPosition);

	/** A pooltool direction (normal, velocity) to Unreal's axes, not scaled. */
	POOLTOOLUE_API FVector ToUnrealDirection(const PoolToolCore::PtVector& PooltoolDirection);

	/** A pooltool rotation to an FQuat. */
	POOLTOOLUE_API FQuat ToUnrealRotation(const PoolToolCore::PtQuat& PooltoolRotation);

	/** An Unreal location in centimetres to pooltool metres. */
	POOLTOOLUE_API PoolToolCore::PtVector ToPooltoolPosition(const FVector& UnrealLocation);

	/** An Unreal direction to pooltool's axes, not scaled. */
	POOLTOOLUE_API PoolToolCore::PtVector ToPooltoolDirection(const FVector& UnrealDirection);

	/** An FQuat to a pooltool rotation. */
	POOLTOOLUE_API PoolToolCore::PtQuat ToPooltoolRotation(const FQuat& UnrealRotation);

	/** An Unreal location on the cloth to the table point pooltool expects (z dropped). */
	POOLTOOLUE_API FPtVec2 ToPooltoolTablePoint(const FVector& UnrealLocation);

	/** A pooltool table point to an Unreal location at height ZCentimetres. */
	POOLTOOLUE_API FVector ToUnrealLocation(const FPtVec2& PooltoolPoint, double ZCentimetres);

	/** The cue's yaw in Unreal for pooltool's phi: 90 - phi, in (-180, 180]. */
	POOLTOOLUE_API double YawFromPhi(double PhiDegrees);

	/** pooltool's phi for the cue's yaw in Unreal: 90 - yaw, in [0, 360). Sent in shoot. */
	POOLTOOLUE_API double PhiFromYaw(double YawDegrees);

	/**
	 * A ball's world rotation: the trajectory's rotation (relative to the start of the
	 * shot) after the ball's rotation when the shot started, RelativeToStart * Start.
	 */
	POOLTOOLUE_API FQuat WorldRotation(const FQuat& RelativeToStart, const FQuat& StartRotation);
}
