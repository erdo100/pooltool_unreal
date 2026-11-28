// Owner: D4 (pocket drops and balls in the air). See PtPocketShadow.h.

#include "Table/PtPocketShadow.h"

#include "Core/PtUnits.h"

namespace PtPocket
{
	namespace
	{
		/** The shadow is at full strength on the surface and thins out over this many ball radii. */
		constexpr double FadeRadii = 20.0;
		/** A ball in the air never gets fainter than this fraction of the strength on the surface. */
		constexpr double MinimumFraction = 0.4;
		/** Strength of the shadow of a ball on the surface. */
		constexpr double ContactStrength = 0.7;
		/** The disc grows to this many radii while the ball rises by FadeRadii radii. */
		constexpr double GrowthRadii = 0.6;
		/** Below its surface by this much a ball counts as in a hole, not above the surface. */
		constexpr double BelowTolerance = 0.2;
	}

	FShadowScene MakeShadowScene(const FPtTableGeometry& Geometry)
	{
		FShadowScene Scene;
		const double Cm = PoolToolCore::CentimetresPerMetre;
		// pooltool x (0..w) is Unreal Y, y (0..l) is Unreal X.
		Scene.Surface = FBox2D(FVector2D(0.0, 0.0), FVector2D(Geometry.L * Cm, Geometry.W * Cm));
		Scene.Outer = FBox2D(FVector2D(Geometry.Box.YMin * Cm, Geometry.Box.XMin * Cm), FVector2D(Geometry.Box.YMax * Cm, Geometry.Box.XMax * Cm));
		Scene.ClothZ = 0.0;
		Scene.FloorZ = Geometry.Box.Floor * Cm;
		for (const FPtPocket& Pocket : Geometry.Pockets)
		{
			const FVector Centre = PtUnits::ToUnrealLocation(Pocket.Center);
			Scene.Pockets.Add({FVector2D(Centre.X, Centre.Y), Pocket.Radius * Cm});
		}
		Scene.bValid = Scene.Surface.bIsValid && Scene.Outer.bIsValid && Geometry.L > 0.0 && Geometry.W > 0.0;
		return Scene;
	}

	FContactShadow ComputeContactShadow(const FShadowScene& Scene, const FVector& Centre, double Radius)
	{
		FContactShadow Shadow;
		if (!Scene.bValid || Radius <= 0.0)
		{
			return Shadow;
		}
		const FVector2D Xy(Centre.X, Centre.Y);
		double SurfaceZ = 0.0;
		if (Scene.Surface.IsInside(Xy))
		{
			// In or over a pocket mouth the ball is leaving the cloth, not above it.
			for (const FPocketDisc& Pocket : Scene.Pockets)
			{
				if (FVector2D::Distance(Xy, Pocket.Centre) < Pocket.Radius + 0.25 * Radius)
				{
					return Shadow;
				}
			}
			SurfaceZ = Scene.ClothZ;
		}
		else if (!Scene.Outer.IsInside(Xy))
		{
			SurfaceZ = Scene.FloorZ;
			Shadow.bOnFloor = true;
		}
		else
		{
			// Over a rail, an apron or a pocket cup: no surface to draw on.
			return Shadow;
		}
		const double Height = Centre.Z - Radius - SurfaceZ;
		if (Height < -BelowTolerance)
		{
			return Shadow;
		}
		Shadow.Height = FMath::Max(Height, 0.0);
		const double Rise = FMath::Clamp(Shadow.Height / (FadeRadii * Radius), 0.0, 1.0);
		Shadow.bVisible = true;
		Shadow.Location = FVector(Xy.X, Xy.Y, SurfaceZ + ShadowLift);
		Shadow.Radius = Radius * (1.0 + GrowthRadii * Rise);
		Shadow.Strength = static_cast<float>(ContactStrength * (MinimumFraction + (1.0 - MinimumFraction) * (1.0 - Rise)));
		return Shadow;
	}
}
