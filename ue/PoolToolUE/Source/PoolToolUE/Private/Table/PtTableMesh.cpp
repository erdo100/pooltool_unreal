// Owner: C3 (tables and balls). See PtTableMesh.h.

#include "Table/PtTableMesh.h"

namespace
{
	constexpr double CmPerMetre = 100.0;

	FVector2D Perpendicular(const FVector2D& Direction)
	{
		return FVector2D(-Direction.Y, Direction.X);
	}

	FVector ToVector(const FVector2D& Plan, double Z = 0.0)
	{
		return FVector(Plan.X, Plan.Y, Z);
	}
}

// ---------------------------------------------------------------------------------------
// FPtMeshSection

int32 FPtMeshSection::AddVertex(const FVector& Position, const FVector& Normal, const FVector2D& UV)
{
	Vertices.Add(Position);
	Normals.Add(Normal.GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector));
	return UVs.Add(UV);
}

void FPtMeshSection::AddTriangle(int32 A, int32 B, int32 C, const FVector& Facing)
{
	const FVector Cross = FVector::CrossProduct(Vertices[B] - Vertices[A], Vertices[C] - Vertices[A]);
	if (Cross.SizeSquared() < 1e-12)
	{
		return; // degenerate (a sharp corner of a sweep)
	}
	Triangles.Add(A);
	if (FVector::DotProduct(Cross, Facing) > 0.0)
	{
		Triangles.Add(C);
		Triangles.Add(B);
	}
	else
	{
		Triangles.Add(B);
		Triangles.Add(C);
	}
}

void FPtMeshSection::AddQuad(int32 A, int32 B, int32 C, int32 D, const FVector& Facing)
{
	AddTriangle(A, B, C, Facing);
	AddTriangle(A, C, D, Facing);
}

FBox FPtMeshSection::GetBounds() const
{
	FBox Box(ForceInit);
	for (const FVector& Vertex : Vertices)
	{
		Box += Vertex;
	}
	return Box;
}

FBox FPtTableMesh::GetBounds() const
{
	FBox Box(ForceInit);
	for (const FPtMeshSection& Section : Parts)
	{
		if (!Section.IsEmpty())
		{
			Box += Section.GetBounds();
		}
	}
	return Box;
}

int32 FPtTableMesh::NumTriangles() const
{
	int32 Count = 0;
	for (const FPtMeshSection& Section : Parts)
	{
		Count += Section.NumTriangles();
	}
	return Count;
}

double FPtTableOutline::RadiusAt(double Distance) const
{
	const double HalfX = FMath::Max(0.0, Half.X + Distance);
	const double HalfY = FMath::Max(0.0, Half.Y + Distance);
	return FMath::Clamp(CornerRadius + Distance - CornerAt, 0.0, FMath::Min(HalfX, HalfY));
}

namespace PtTableMesh
{
	namespace
	{
		/** One ring of the outline at distance D: positions, outward normals, length along it (cm). */
		struct FRing
		{
			TArray<FVector2D> Positions;
			TArray<FVector2D> Outwards;
			TArray<double> Lengths;
		};

		void MakeRing(const FPtTableOutline& Outline, double Distance, FRing& Out)
		{
			const int32 Segments = FMath::Max(1, Outline.CornerSegments);
			const double HalfX = FMath::Max(0.0, Outline.Half.X + Distance);
			const double HalfY = FMath::Max(0.0, Outline.Half.Y + Distance);
			const double Radius = Outline.RadiusAt(Distance);
			static const FVector2D Signs[4] = {FVector2D(1, 1), FVector2D(-1, 1), FVector2D(-1, -1), FVector2D(1, -1)};
			Out.Positions.Reset();
			Out.Outwards.Reset();
			Out.Lengths.Reset();
			for (int32 Corner = 0; Corner < 4; ++Corner)
			{
				const FVector2D Centre = Outline.Center + FVector2D(Signs[Corner].X * (HalfX - Radius), Signs[Corner].Y * (HalfY - Radius));
				for (int32 Step = 0; Step <= Segments; ++Step)
				{
					const double Angle = UE_HALF_PI * (Corner + static_cast<double>(Step) / Segments);
					const FVector2D Outward(FMath::Cos(Angle), FMath::Sin(Angle));
					Out.Positions.Add(Centre + Radius * Outward);
					Out.Outwards.Add(Outward);
				}
			}
			// Close the loop with a copy of the first point (a UV seam).
			const FVector2D FirstPosition = Out.Positions[0];
			const FVector2D FirstOutward = Out.Outwards[0];
			Out.Positions.Add(FirstPosition);
			Out.Outwards.Add(FirstOutward);
			double Length = 0.0;
			for (int32 Index = 0; Index < Out.Positions.Num(); ++Index)
			{
				if (Index > 0)
				{
					Length += FVector2D::Distance(Out.Positions[Index], Out.Positions[Index - 1]);
				}
				Out.Lengths.Add(Length);
			}
		}
	}

	void SweepAroundTable(FPtMeshSection& Out, const FPtTableOutline& Outline, TConstArrayView<FPtProfilePoint> Profile)
	{
		const int32 NumPoints = Profile.Num();
		if (NumPoints < 2)
		{
			return;
		}
		// Normals of the segments (the left side of the walking direction), then per point.
		TArray<FVector2D> SegmentNormals;
		TArray<double> ProfileLength;
		ProfileLength.Add(0.0);
		for (int32 Index = 0; Index + 1 < NumPoints; ++Index)
		{
			const FVector2D Step = Profile[Index + 1].P - Profile[Index].P;
			SegmentNormals.Add(Perpendicular(Step.GetSafeNormal()));
			ProfileLength.Add(ProfileLength.Last() + Step.Size());
		}
		const bool bClosed = Profile[0].P.Equals(Profile.Last().P, 1e-9);

		TMap<double, FRing> Rings;
		auto RingAt = [&](double Distance) -> const FRing&
		{
			if (const FRing* Found = Rings.Find(Distance))
			{
				return *Found;
			}
			FRing& Ring = Rings.Add(Distance);
			MakeRing(Outline, Distance, Ring);
			return Ring;
		};

		for (int32 Segment = 0; Segment + 1 < NumPoints; ++Segment)
		{
			const FVector2D& Normal = SegmentNormals[Segment];
			if (Normal.IsNearlyZero())
			{
				continue;
			}
			// The normal at each end: the segment's own at a crease, else the average.
			FVector2D EndNormals[2];
			for (int32 End = 0; End < 2; ++End)
			{
				const int32 PointIndex = Segment + End;
				const int32 Neighbour = End == 0 ? Segment - 1 : Segment + 1;
				int32 Other = Neighbour;
				if (bClosed && Other < 0)
				{
					Other = NumPoints - 2;
				}
				else if (bClosed && Other >= NumPoints - 1)
				{
					Other = 0;
				}
				const bool bSmooth = !Profile[PointIndex].bHard && Other >= 0 && Other < SegmentNormals.Num();
				EndNormals[End] = bSmooth ? (Normal + SegmentNormals[Other]).GetSafeNormal() : Normal;
				if (EndNormals[End].IsNearlyZero())
				{
					EndNormals[End] = Normal;
				}
			}

			int32 FirstIndex[2] = {0, 0};
			int32 Count = 0;
			for (int32 End = 0; End < 2; ++End)
			{
				const FVector2D& Point = Profile[Segment + End].P;
				const FRing& Ring = RingAt(Point.X);
				Count = Ring.Positions.Num();
				FirstIndex[End] = Out.Vertices.Num();
				const double V = ProfileLength[Segment + End] / CmPerMetre;
				for (int32 Index = 0; Index < Count; ++Index)
				{
					const FVector Normal3 = ToVector(Ring.Outwards[Index]) * EndNormals[End].X + FVector::UpVector * EndNormals[End].Y;
					Out.AddVertex(ToVector(Ring.Positions[Index], Point.Y), Normal3, FVector2D(Ring.Lengths[Index] / CmPerMetre, V));
				}
			}
			for (int32 Index = 0; Index + 1 < Count; ++Index)
			{
				const int32 A = FirstIndex[0] + Index;
				const int32 B = FirstIndex[0] + Index + 1;
				const int32 C = FirstIndex[1] + Index + 1;
				const int32 D = FirstIndex[1] + Index;
				const FVector Facing = Out.Normals[A] + Out.Normals[B] + Out.Normals[C] + Out.Normals[D];
				Out.AddQuad(A, B, C, D, Facing);
			}
		}
	}

	void AddBox(FPtMeshSection& Out, const FVector& Center, const FVector& HalfSize, const FQuat& Rotation, uint8 SkipFaces)
	{
		// Each face: normal axis, and the two axes spanning it.
		static const FVector Axes[6] = {FVector::XAxisVector, -FVector::XAxisVector, FVector::YAxisVector, -FVector::YAxisVector, FVector::ZAxisVector, -FVector::ZAxisVector};
		for (int32 Face = 0; Face < 6; ++Face)
		{
			if (SkipFaces & (1 << Face))
			{
				continue;
			}
			const FVector N = Axes[Face];
			const FVector U = FMath::Abs(N.Z) > 0.5 ? FVector::XAxisVector : FVector::ZAxisVector;
			const FVector V = FVector::CrossProduct(N, U);
			const double HalfN = FMath::Abs(FVector::DotProduct(HalfSize, N));
			const double HalfU = FMath::Abs(FVector::DotProduct(HalfSize, U));
			const double HalfV = FMath::Abs(FVector::DotProduct(HalfSize, V));
			const FVector WorldN = Rotation.RotateVector(N);
			int32 Index[4];
			static const FVector2D Corners[4] = {FVector2D(-1, -1), FVector2D(1, -1), FVector2D(1, 1), FVector2D(-1, 1)};
			for (int32 Corner = 0; Corner < 4; ++Corner)
			{
				const FVector Local = N * HalfN + U * (Corners[Corner].X * HalfU) + V * (Corners[Corner].Y * HalfV);
				const FVector2D UV((Corners[Corner].X * HalfU + HalfU) / CmPerMetre, (Corners[Corner].Y * HalfV + HalfV) / CmPerMetre);
				Index[Corner] = Out.AddVertex(Center + Rotation.RotateVector(Local), WorldN, UV);
			}
			Out.AddQuad(Index[0], Index[1], Index[2], Index[3], WorldN);
		}
	}

	void AddLoft(FPtMeshSection& Out, const FVector2D& Axis, TConstArrayView<FVector> Rings)
	{
		const int32 NumRings = Rings.Num();
		if (NumRings < 2)
		{
			return;
		}
		// Four sides: +X, +Y, -X, -Y; each smooth along the height, creased at the vertical edges.
		static const FVector2D SideNormals[4] = {FVector2D(1, 0), FVector2D(0, 1), FVector2D(-1, 0), FVector2D(0, -1)};
		for (int32 Side = 0; Side < 4; ++Side)
		{
			const FVector2D N = SideNormals[Side];
			const FVector2D T(-N.Y, N.X);
			auto HalfAlong = [&](const FVector& Ring, const FVector2D& Direction)
			{
				return FMath::Abs(Direction.X) * Ring.Y + FMath::Abs(Direction.Y) * Ring.Z;
			};
			// The side's slope per segment, then the normal per ring.
			TArray<FVector> SegmentNormals;
			for (int32 Index = 0; Index + 1 < NumRings; ++Index)
			{
				const double Out0 = HalfAlong(Rings[Index], N);
				const double Out1 = HalfAlong(Rings[Index + 1], N);
				const double Rise = Rings[Index + 1].X - Rings[Index].X;
				const FVector Slope = FVector(N.X, N.Y, 0.0) * (Out1 - Out0) + FVector::UpVector * Rise;
				const FVector Across(T.X, T.Y, 0.0);
				FVector Normal = FVector::CrossProduct(Slope, Across).GetSafeNormal();
				if (FVector::DotProduct(Normal, FVector(N.X, N.Y, 0.0)) < 0.0)
				{
					Normal = -Normal;
				}
				SegmentNormals.Add(Normal);
			}
			TArray<int32> Left;
			TArray<int32> Right;
			double V = 0.0;
			for (int32 Index = 0; Index < NumRings; ++Index)
			{
				const FVector& Ring = Rings[Index];
				FVector Normal = Index == 0 ? SegmentNormals[0] : (Index == NumRings - 1 ? SegmentNormals.Last() : (SegmentNormals[Index - 1] + SegmentNormals[Index]));
				const double Out0 = HalfAlong(Ring, N);
				const double Across = HalfAlong(Ring, T);
				if (Index > 0)
				{
					V += FVector::Distance(FVector(Out0, 0, Ring.X), FVector(HalfAlong(Rings[Index - 1], N), 0, Rings[Index - 1].X)) / CmPerMetre;
				}
				// U runs up the column, so a wood grain runs along it.
				const FVector2D Mid = Axis + N * Out0;
				Left.Add(Out.AddVertex(ToVector(Mid - T * Across, Ring.X), Normal, FVector2D(V, 0.0)));
				Right.Add(Out.AddVertex(ToVector(Mid + T * Across, Ring.X), Normal, FVector2D(V, 2.0 * Across / CmPerMetre)));
			}
			for (int32 Index = 0; Index + 1 < NumRings; ++Index)
			{
				Out.AddQuad(Left[Index], Right[Index], Right[Index + 1], Left[Index + 1], FVector(N.X, N.Y, 0.0));
			}
		}
		// Caps.
		for (int32 End = 0; End < 2; ++End)
		{
			const FVector& Ring = End == 0 ? Rings[0] : Rings.Last();
			const FVector Normal = End == 0 ? -FVector::UpVector : FVector::UpVector;
			int32 Index[4];
			static const FVector2D Corners[4] = {FVector2D(-1, -1), FVector2D(1, -1), FVector2D(1, 1), FVector2D(-1, 1)};
			for (int32 Corner = 0; Corner < 4; ++Corner)
			{
				const FVector2D Plan = Axis + FVector2D(Corners[Corner].X * Ring.Y, Corners[Corner].Y * Ring.Z);
				Index[Corner] = Out.AddVertex(ToVector(Plan, Ring.X), Normal, Plan / CmPerMetre);
			}
			Out.AddQuad(Index[0], Index[1], Index[2], Index[3], Normal);
		}
	}

	void AddRuledPlate(FPtMeshSection& Out, const FVector& Origin, const FVector& U, const FVector& V, const FVector& Normal,
		TConstArrayView<FVector2D> A, TConstArrayView<FVector2D> B, double Thickness)
	{
		const int32 Count = FMath::Min(A.Num(), B.Num());
		if (Count < 2)
		{
			return;
		}
		const FVector Half = Normal.GetSafeNormal() * (0.5 * Thickness);
		auto Point = [&](const FVector2D& P) { return Origin + U * P.X + V * P.Y; };

		// Both faces.
		for (int32 Face = 0; Face < 2; ++Face)
		{
			const FVector Offset = Face == 0 ? Half : -Half;
			const FVector FaceNormal = Face == 0 ? Normal : -Normal;
			TArray<int32> RowA;
			TArray<int32> RowB;
			for (int32 Index = 0; Index < Count; ++Index)
			{
				RowA.Add(Out.AddVertex(Point(A[Index]) + Offset, FaceNormal, A[Index] / CmPerMetre));
				RowB.Add(Out.AddVertex(Point(B[Index]) + Offset, FaceNormal, B[Index] / CmPerMetre));
			}
			for (int32 Index = 0; Index + 1 < Count; ++Index)
			{
				Out.AddQuad(RowA[Index], RowA[Index + 1], RowB[Index + 1], RowB[Index], FaceNormal);
			}
		}

		// Edges: along A (away from B), along B (away from A), and the two ends.
		auto Edge = [&](const FVector& P0, const FVector& P1, const FVector& AwayFrom, double Length0)
		{
			const FVector Along = P1 - P0;
			FVector Outward = FVector::CrossProduct(Normal, Along).GetSafeNormal();
			if (FVector::DotProduct(Outward, P0 - AwayFrom) < 0.0)
			{
				Outward = -Outward;
			}
			const double Length1 = Length0 + Along.Size() / CmPerMetre;
			const int32 I0 = Out.AddVertex(P0 + Half, Outward, FVector2D(Length0, 0.0));
			const int32 I1 = Out.AddVertex(P1 + Half, Outward, FVector2D(Length1, 0.0));
			const int32 I2 = Out.AddVertex(P1 - Half, Outward, FVector2D(Length1, Thickness / CmPerMetre));
			const int32 I3 = Out.AddVertex(P0 - Half, Outward, FVector2D(Length0, Thickness / CmPerMetre));
			Out.AddQuad(I0, I1, I2, I3, Outward);
			return Length1;
		};
		double Length = 0.0;
		for (int32 Index = 0; Index + 1 < Count; ++Index)
		{
			Length = Edge(Point(A[Index]), Point(A[Index + 1]), Point(B[Index]), Length);
		}
		Length = 0.0;
		for (int32 Index = 0; Index + 1 < Count; ++Index)
		{
			Length = Edge(Point(B[Index]), Point(B[Index + 1]), Point(A[Index]), Length);
		}
		Edge(Point(A[0]), Point(B[0]), Point(A[1]), 0.0);
		Edge(Point(A[Count - 1]), Point(B[Count - 1]), Point(A[Count - 2]), 0.0);
	}

	void AddCylinder(FPtMeshSection& Out, const FVector& Base, const FVector& Axis, double Height, double R0, double R1, int32 Segments)
	{
		const FVector Up = Axis.GetSafeNormal();
		const FVector Side = (FMath::Abs(Up.Z) < 0.9 ? FVector::CrossProduct(Up, FVector::UpVector) : FVector::CrossProduct(Up, FVector::XAxisVector)).GetSafeNormal();
		const FVector Other = FVector::CrossProduct(Up, Side);
		const FVector Top = Base + Up * Height;
		const double Slope = (R0 - R1) / FMath::Max(Height, 1e-6);
		TArray<int32> Bottom;
		TArray<int32> Upper;
		for (int32 Step = 0; Step <= Segments; ++Step)
		{
			const double Angle = UE_TWO_PI * Step / Segments;
			const FVector Radial = Side * FMath::Cos(Angle) + Other * FMath::Sin(Angle);
			const FVector Normal = (Radial + Up * Slope).GetSafeNormal();
			const double U = Angle * 0.5 * (R0 + R1) / CmPerMetre;
			Bottom.Add(Out.AddVertex(Base + Radial * R0, Normal, FVector2D(U, 0.0)));
			Upper.Add(Out.AddVertex(Top + Radial * R1, Normal, FVector2D(U, Height / CmPerMetre)));
		}
		for (int32 Step = 0; Step < Segments; ++Step)
		{
			const FVector Facing = Out.Normals[Bottom[Step]] + Out.Normals[Bottom[Step + 1]];
			Out.AddQuad(Bottom[Step], Bottom[Step + 1], Upper[Step + 1], Upper[Step], Facing);
		}
		for (int32 End = 0; End < 2; ++End)
		{
			const FVector Centre = End == 0 ? Base : Top;
			const double Radius = End == 0 ? R0 : R1;
			const FVector Normal = End == 0 ? -Up : Up;
			if (Radius <= 0.0)
			{
				continue;
			}
			const int32 Middle = Out.AddVertex(Centre, Normal, FVector2D(0.0, 0.0));
			int32 Previous = INDEX_NONE;
			for (int32 Step = 0; Step <= Segments; ++Step)
			{
				const double Angle = UE_TWO_PI * Step / Segments;
				const FVector Radial = Side * FMath::Cos(Angle) + Other * FMath::Sin(Angle);
				const int32 Current = Out.AddVertex(Centre + Radial * Radius, Normal, FVector2D(Radial.X, Radial.Y) * (Radius / CmPerMetre));
				if (Previous != INDEX_NONE)
				{
					Out.AddTriangle(Middle, Previous, Current, Normal);
				}
				Previous = Current;
			}
		}
	}

	void AddInlay(FPtMeshSection& Out, const FVector& Center, double YawDegrees, TConstArrayView<FVector2D> Polygon, double Height)
	{
		const int32 Count = Polygon.Num();
		if (Count < 3)
		{
			return;
		}
		const FQuat Turn(FVector::UpVector, FMath::DegreesToRadians(YawDegrees));
		auto Place = [&](const FVector2D& P, double Z) { return Center + Turn.RotateVector(FVector(P.X, P.Y, Z)); };
		const int32 Middle = Out.AddVertex(Center + FVector(0, 0, Height), FVector::UpVector, FVector2D(0.5, 0.5));
		TArray<int32> Ring;
		for (const FVector2D& P : Polygon)
		{
			Ring.Add(Out.AddVertex(Place(P, Height), FVector::UpVector, P / CmPerMetre));
		}
		for (int32 Index = 0; Index < Count; ++Index)
		{
			Out.AddTriangle(Middle, Ring[Index], Ring[(Index + 1) % Count], FVector::UpVector);
		}
		for (int32 Index = 0; Index < Count; ++Index)
		{
			const FVector2D& P0 = Polygon[Index];
			const FVector2D& P1 = Polygon[(Index + 1) % Count];
			const FVector2D Edge = P1 - P0;
			const FVector Outward = Turn.RotateVector(FVector(Edge.Y, -Edge.X, 0.0)).GetSafeNormal();
			const int32 A = Out.AddVertex(Place(P0, 0.0), Outward, FVector2D(0, 0));
			const int32 B = Out.AddVertex(Place(P1, 0.0), Outward, FVector2D(1, 0));
			const int32 C = Out.AddVertex(Place(P1, Height), Outward, FVector2D(1, 1));
			const int32 D = Out.AddVertex(Place(P0, Height), Outward, FVector2D(0, 1));
			Out.AddQuad(A, B, C, D, Outward);
		}
	}

	void AddDisc(FPtMeshSection& Out, const FVector& Center, double Radius, double Height, int32 Segments)
	{
		TArray<FVector2D> Polygon;
		for (int32 Step = 0; Step < Segments; ++Step)
		{
			const double Angle = UE_TWO_PI * Step / Segments;
			Polygon.Add(FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * Radius);
		}
		AddInlay(Out, Center, 0.0, Polygon, Height);
	}
}
