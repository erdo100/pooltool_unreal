// Core (shared, owner: the integrator). Written by A4 as a draft, moved here and compiled
// against Unreal 5.8 by B1; tested by the automation tests in Private/Core/Tests.

#include "Core/PtUnits.h"

namespace PtUnits
{
	FVector ToUnrealLocation(const PoolToolCore::PtVector& PooltoolPosition)
	{
		const PoolToolCore::UeVector Location = PoolToolCore::ToUnrealPosition(PooltoolPosition);
		return FVector(Location.X, Location.Y, Location.Z);
	}

	FVector ToUnrealDirection(const PoolToolCore::PtVector& PooltoolDirection)
	{
		const PoolToolCore::UeVector Direction = PoolToolCore::ToUnrealDirection(PooltoolDirection);
		return FVector(Direction.X, Direction.Y, Direction.Z);
	}

	FQuat ToUnrealRotation(const PoolToolCore::PtQuat& PooltoolRotation)
	{
		const PoolToolCore::UeQuat Rotation = PoolToolCore::ToUnrealRotation(PooltoolRotation);
		return FQuat(Rotation.X, Rotation.Y, Rotation.Z, Rotation.W);
	}

	PoolToolCore::PtVector ToPooltoolPosition(const FVector& UnrealLocation)
	{
		return PoolToolCore::ToPooltoolPosition(PoolToolCore::UeVector{UnrealLocation.X, UnrealLocation.Y, UnrealLocation.Z});
	}

	PoolToolCore::PtVector ToPooltoolDirection(const FVector& UnrealDirection)
	{
		return PoolToolCore::ToPooltoolDirection(PoolToolCore::UeVector{UnrealDirection.X, UnrealDirection.Y, UnrealDirection.Z});
	}

	PoolToolCore::PtQuat ToPooltoolRotation(const FQuat& UnrealRotation)
	{
		return PoolToolCore::ToPooltoolRotation(PoolToolCore::UeQuat{UnrealRotation.X, UnrealRotation.Y, UnrealRotation.Z, UnrealRotation.W});
	}

	FPtVec2 ToPooltoolTablePoint(const FVector& UnrealLocation)
	{
		const PoolToolCore::PtVector Position = ToPooltoolPosition(UnrealLocation);
		return FPtVec2{Position.X, Position.Y};
	}

	FVector ToUnrealLocation(const FPtVec2& PooltoolPoint, double ZCentimetres)
	{
		FVector Location = ToUnrealLocation(PoolToolCore::PtVector{PooltoolPoint.X, PooltoolPoint.Y, 0.0});
		Location.Z = ZCentimetres;
		return Location;
	}

	double YawFromPhi(double PhiDegrees)
	{
		return PoolToolCore::UnrealYawFromPhi(PhiDegrees);
	}

	double PhiFromYaw(double YawDegrees)
	{
		return PoolToolCore::PhiFromUnrealYaw(YawDegrees);
	}

	FQuat WorldRotation(const FQuat& RelativeToStart, const FQuat& StartRotation)
	{
		// FQuat's product applies the right operand first, as PoolToolCore::WorldRotation.
		return RelativeToStart * StartRotation;
	}
}
