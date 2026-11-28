// Owner: D4 (pocket drops and balls in the air). See PtPocketBasket.h.

#include "Table/PtPocketBasket.h"

#include "Core/PtUnits.h"

namespace PtPocket
{
	namespace
	{
		/** Pool balls are 2.86 cm, snooker balls 2.62 cm in radius; the floor leaves room for either. */
		constexpr double BallRadiusAllowanceCm = 3.0;
		/** The basket starts a little under the cloth. */
		constexpr double TopCm = -0.2;
		/** The wall stands this fraction inside the pocket radius (against z fighting with the slate's hole). */
		constexpr double WallInset = 0.985;
	}

	bool PocketHasCup(const FString& Model, const FString& PocketId)
	{
		// Measured on the glTF files (PoolToolUE.Pocket.PocketCups): the pool model carries a
		// cup mesh under each pocket; the snooker model has a floor under its four corner
		// pockets (8.75 cm down) and a bare hole in the slate at the two middle pockets.
		if (Model == TEXT("seven_foot_showood"))
		{
			return true;
		}
		if (Model == TEXT("snooker_generic"))
		{
			return PocketId != TEXT("lc") && PocketId != TEXT("rc");
		}
		return false;
	}

	double BasketBottomZ(double DepthMetres)
	{
		return -(DepthMetres * PoolToolCore::CentimetresPerMetre + BallRadiusAllowanceCm);
	}

	void AddBasket(FPtMeshSection& Out, const FVector2D& Centre, double Radius, double TopZ, double BottomZ, int32 Segments)
	{
		Segments = FMath::Max(Segments, 8);
		const int32 FloorCentre = Out.AddVertex(FVector(Centre.X, Centre.Y, BottomZ), FVector::UpVector, FVector2D(0.5, 0.5));
		TArray<int32> Ring;
		for (int32 Index = 0; Index <= Segments; ++Index)
		{
			const double Angle = UE_TWO_PI * Index / Segments;
			const FVector2D Direction(FMath::Cos(Angle), FMath::Sin(Angle));
			const FVector Inward(-Direction.X, -Direction.Y, 0.0);
			const FVector2D Rim = Centre + Radius * Direction;
			const double U = static_cast<double>(Index) / Segments;
			Ring.Add(Out.AddVertex(FVector(Rim.X, Rim.Y, TopZ), Inward, FVector2D(U, 0.0)));
			Ring.Add(Out.AddVertex(FVector(Rim.X, Rim.Y, BottomZ), Inward, FVector2D(U, 1.0)));
			Ring.Add(Out.AddVertex(FVector(Rim.X, Rim.Y, BottomZ), FVector::UpVector, FVector2D(0.5 + 0.5 * Direction.X, 0.5 + 0.5 * Direction.Y)));
		}
		for (int32 Index = 0; Index < Segments; ++Index)
		{
			const int32 TopA = Ring[Index * 3];
			const int32 BottomA = Ring[Index * 3 + 1];
			const int32 FloorA = Ring[Index * 3 + 2];
			const int32 TopB = Ring[(Index + 1) * 3];
			const int32 BottomB = Ring[(Index + 1) * 3 + 1];
			const int32 FloorB = Ring[(Index + 1) * 3 + 2];
			const double Middle = UE_TWO_PI * (Index + 0.5) / Segments;
			Out.AddQuad(TopA, TopB, BottomB, BottomA, FVector(-FMath::Cos(Middle), -FMath::Sin(Middle), 0.0));
			Out.AddTriangle(FloorCentre, FloorA, FloorB, FVector::UpVector);
		}
	}

	FPtMeshSection MakeBaskets(const FPtTableGeometry& Geometry)
	{
		FPtMeshSection Section;
		for (const FPtPocket& Pocket : Geometry.Pockets)
		{
			if (Geometry.Model.IsSet() && PocketHasCup(*Geometry.Model, Pocket.Id))
			{
				continue;
			}
			const FVector Centre = PtUnits::ToUnrealLocation(Pocket.Center);
			AddBasket(Section, FVector2D(Centre.X, Centre.Y), Pocket.Radius * PoolToolCore::CentimetresPerMetre * WallInset, TopCm, BasketBottomZ(Pocket.Depth));
		}
		return Section;
	}
}
