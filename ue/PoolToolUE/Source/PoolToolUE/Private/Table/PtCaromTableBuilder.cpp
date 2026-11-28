// Owner: C3 (tables and balls). See PtCaromTableBuilder.h.

#include "Table/PtCaromTableBuilder.h"

namespace
{
	using namespace PtTableMesh;

	constexpr double Cm = 100.0;
	/** Thickness of the apron's wall (cm); its inside is closed by the underside. */
	constexpr double ApronWall = 3.0;
	/** Height of the floor plates, levellers and pads (cm). */
	constexpr double FootHeight = 2.0;

	/** The frame's numbers in centimetres. */
	struct FTableFrame
	{
		FVector2D Center;
		FVector2D Half;
		double CushionWidth = 0.0;
		double CushionTop = 0.0;
		double RailTop = 0.0;
		/** The rail's outer edge (distance outside the cushion line). */
		double RailEdge = 0.0;
		/** The apron's outer face at its lower edge. */
		double ApronFace = 0.0;
		double ApronBottom = 0.0;
		double UndersideZ = 0.0;
		double FloorZ = 0.0;
		FPtTableOutline Outline;

		FVector2D ApronHalf() const { return Half + FVector2D(ApronFace, ApronFace); }
	};

	FPtProfilePoint Hard(double D, double Z)
	{
		return FPtProfilePoint{FVector2D(D, Z), true};
	}

	FPtProfilePoint Smooth(double D, double Z)
	{
		return FPtProfilePoint{FVector2D(D, Z), false};
	}

	/** Arc points from angle A0 to A1 (degrees, 0 outwards, 90 up) around Centre; smooth inside. */
	void AddArc(TArray<FPtProfilePoint>& Out, const FVector2D& Centre, double RadiusD, double RadiusZ, double A0, double A1, int32 Segments, bool bIncludeStart)
	{
		for (int32 Step = bIncludeStart ? 0 : 1; Step <= Segments; ++Step)
		{
			const double Angle = FMath::DegreesToRadians(FMath::Lerp(A0, A1, static_cast<double>(Step) / Segments));
			Out.Add(Smooth(Centre.X + RadiusD * FMath::Cos(Angle), Centre.Y + RadiusZ * FMath::Sin(Angle)));
		}
	}

	/** Mark the profile's interior points smooth where it turns by less than MaxTurnDegrees. */
	TArray<FPtProfilePoint> WithCreases(TConstArrayView<FVector2D> Points, double MaxTurnDegrees)
	{
		TArray<FPtProfilePoint> Out;
		for (int32 Index = 0; Index < Points.Num(); ++Index)
		{
			bool bHard = true;
			if (Index > 0 && Index + 1 < Points.Num())
			{
				const FVector2D In = (Points[Index] - Points[Index - 1]).GetSafeNormal();
				const FVector2D OutDir = (Points[Index + 1] - Points[Index]).GetSafeNormal();
				const double Turn = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector2D::DotProduct(In, OutDir), -1.0, 1.0)));
				bHard = Turn >= MaxTurnDegrees;
			}
			Out.Add(FPtProfilePoint{Points[Index], bHard});
		}
		return Out;
	}

	/** The apron's lower edge and inner wall, from the outer face at (Face, z) down to the bottom. */
	void AddApronFoot(TArray<FPtProfilePoint>& Run, double Face, double Bottom)
	{
		const double Round = 0.6;
		Run.Add(Smooth(Face, Bottom + Round));
		AddArc(Run, FVector2D(Face - Round, Bottom + Round), Round, Round, 0.0, -90.0, 3, false);
		Run.Last().bHard = true;
		Run.Add(Hard(Face - ApronWall, Bottom));
		Run.Add(Hard(Face - ApronWall, Bottom + ApronWall));
	}

	void AddPlanQuad(FPtMeshSection& Out, const FVector2D& Min, const FVector2D& Max, double Z, const FVector& Facing)
	{
		const FVector Normal = Facing.GetSafeNormal();
		const int32 A = Out.AddVertex(FVector(Min.X, Min.Y, Z), Normal, Min / Cm);
		const int32 B = Out.AddVertex(FVector(Max.X, Min.Y, Z), Normal, FVector2D(Max.X, Min.Y) / Cm);
		const int32 C = Out.AddVertex(FVector(Max.X, Max.Y, Z), Normal, Max / Cm);
		const int32 D = Out.AddVertex(FVector(Min.X, Max.Y, Z), Normal, FVector2D(Min.X, Max.Y) / Cm);
		Out.AddQuad(A, B, C, D, Normal);
	}

	// -- Frame ---------------------------------------------------------------------------

	void BuildFrame(FPtCaromBuild& Build, const FTableFrame& F, const FPtCaromStyle& Style)
	{
		FPtTableMesh& Mesh = Build.Mesh;
		const double D0 = F.CushionWidth;
		const double RT = F.RailTop;
		const double Dr = F.RailEdge;
		const double Edge = Style.EdgeRadius * Cm;

		// Rail top, from the cushion's back up the step to the rail top.
		TArray<FPtProfilePoint> Rail = {Hard(D0, F.CushionTop), Hard(D0, RT)};
		if (Style.InsertWidth > 0.0)
		{
			const double Insert = D0 + Style.InsertWidth * Cm;
			TArray<FPtProfilePoint> InsertRun = {Hard(D0, F.CushionTop), Hard(D0, RT), Hard(Insert, RT)};
			SweepAroundTable(Mesh[EPtTablePart::Insert], F.Outline, InsertRun);
			Rail = {Hard(Insert, RT)};
		}

		switch (Style.RailEdge)
		{
		case EPtRailEdge::Rounded:
		{
			Rail.Add(Smooth(Dr - Edge, RT));
			AddArc(Rail, FVector2D(Dr - Edge, RT - Edge), Edge, Edge, 90.0, 0.0, 4, false);
			SweepAroundTable(Mesh[EPtTablePart::Rail], F.Outline, Rail);
			TArray<FPtProfilePoint> Apron = {Smooth(Dr, RT - Edge)};
			AddApronFoot(Apron, Dr, F.ApronBottom);
			SweepAroundTable(Mesh[EPtTablePart::Apron], F.Outline, Apron);
			break;
		}
		case EPtRailEdge::Bullnose:
		{
			// The flat rail runs into a half round; below it the apron, set back, with a
			// thin metal line under the round.
			const double Start = Dr - Edge;
			const double Face = Dr - Style.ApronSetback * Cm;
			Rail.Add(Hard(Start, RT));
			SweepAroundTable(Mesh[EPtTablePart::Rail], F.Outline, Rail);
			TArray<FPtProfilePoint> Nose = {Smooth(Start, RT)};
			AddArc(Nose, FVector2D(Start, RT - Edge), Edge, Edge, 90.0, 0.0, 6, false);
			const double Curl = Dr - Face;
			AddArc(Nose, FVector2D(Face, RT - Edge), Curl, Curl, 0.0, -90.0, 4, false);
			Nose.Last().bHard = true;
			SweepAroundTable(Mesh[EPtTablePart::RailEdge], F.Outline, Nose);
			double Top = RT - Edge - Curl;
			if (Style.bTrimLine)
			{
				const double Line = 0.7;
				TArray<FPtProfilePoint> Trim = {Hard(Face, Top), Hard(Face + 0.15, Top), Hard(Face + 0.15, Top - Line), Hard(Face, Top - Line)};
				SweepAroundTable(Mesh[EPtTablePart::Trim], F.Outline, Trim);
				Top -= Line;
			}
			TArray<FPtProfilePoint> Apron = {Hard(Face, Top)};
			AddApronFoot(Apron, Face, F.ApronBottom);
			SweepAroundTable(Mesh[EPtTablePart::Apron], F.Outline, Apron);
			break;
		}
		case EPtRailEdge::Pillow:
		{
			// One convex curve from the rail top round the outside down to the apron's
			// lower edge, bulging Edge outside the rail's edge, fullest a third of the way down.
			const double Start = Dr - 1.5;
			Rail.Add(Hard(Start, RT));
			SweepAroundTable(Mesh[EPtTablePart::Rail], F.Outline, Rail);
			const double Height = RT - F.ApronBottom;
			const double Out = Dr + Edge - Start;
			const double Upper = 0.36 * Height;
			const double Lower = Height - Upper;
			TArray<FPtProfilePoint> Pillow;
			AddArc(Pillow, FVector2D(Start, RT - Upper), Out, Upper, 90.0, 0.0, 10, true);
			AddArc(Pillow, FVector2D(Start, RT - Upper), Out, Lower, 0.0, -90.0, 12, false);
			Pillow.Last().bHard = true;
			Pillow.Add(Hard(Start - ApronWall, F.ApronBottom));
			Pillow.Add(Hard(Start - ApronWall, F.ApronBottom + ApronWall));
			SweepAroundTable(Mesh[EPtTablePart::RailEdge], F.Outline, Pillow);
			if (Style.bSideLine)
			{
				// A thin satin line along the fullest part of each long side.
				const double Y0 = F.Center.Y - F.Half.Y - (Dr + Edge) - 0.05;
				const double Y1 = F.Center.Y + F.Half.Y + (Dr + Edge) + 0.05;
				const double Z = RT - Upper;
				const FVector Half(0.32 * F.Half.X * 2.0 * 0.5, 0.12, 0.2);
				AddBox(Mesh[EPtTablePart::Trim], FVector(F.Center.X, Y0, Z), Half);
				AddBox(Mesh[EPtTablePart::Trim], FVector(F.Center.X, Y1, Z), Half);
			}
			break;
		}
		}

		// The frame's closed bottom, inside the apron wall.
		TArray<FPtProfilePoint> Bottom = {Hard(F.ApronFace - ApronWall, F.UndersideZ), Hard(-F.Half.Y, F.UndersideZ)};
		SweepAroundTable(Mesh[EPtTablePart::Underside], F.Outline, Bottom);

		if (Style.bCornerPosts)
		{
			// Square posts at the corners, proud of the apron, from under the rail edge to
			// just below the apron.
			const double Size = Style.CornerPostSize * Cm;
			const double Proud = Style.CornerPostProud * Cm;
			const double Top = RT - Edge - 0.5;
			const double BottomZ = F.ApronBottom - 1.0;
			const FVector2D Reach = F.Half + FVector2D(F.ApronFace + Proud, F.ApronFace + Proud);
			for (int32 Corner = 0; Corner < 4; ++Corner)
			{
				const FVector2D Sign(Corner % 2 == 0 ? -1.0 : 1.0, Corner < 2 ? -1.0 : 1.0);
				const FVector2D Centre = F.Center + Sign * (Reach - FVector2D(Size, Size) * 0.5);
				AddBox(Mesh[EPtTablePart::Corner], FVector(Centre, 0.5 * (Top + BottomZ)), FVector(Size * 0.5, Size * 0.5, 0.5 * (Top - BottomZ)));
				// A socket bolt on the rail edge's corner, on the diagonal.
				const double Radius = F.Outline.RadiusAt(Dr);
				const FVector2D ArcCentre = F.Center + Sign * (F.Half + FVector2D(Dr, Dr) - FVector2D(Radius, Radius));
				const FVector2D Diagonal = Sign.GetSafeNormal();
				AddCylinder(Mesh[EPtTablePart::Corner], FVector(ArcCentre + Diagonal * (Radius - 0.1), RT - Edge), FVector(Diagonal, 0.0), 0.25, 0.55, 0.5, 12);
			}
		}
	}

	// -- Diamonds ------------------------------------------------------------------------

	void BuildDiamonds(FPtCaromBuild& Build, const FTableFrame& F, const FPtTableGeometry& Geometry, const FPtCaromStyle& Style)
	{
		// Where along the rails comes from the server; how far out from the style, unless the
		// server's offset lies on the flat rail top.
		const double D0 = F.CushionWidth;
		const double Size = Style.DiamondSize * Cm;
		double FlatEnd = F.RailEdge;
		switch (Style.RailEdge)
		{
		case EPtRailEdge::Rounded: FlatEnd = F.RailEdge - Style.EdgeRadius * Cm; break;
		case EPtRailEdge::Bullnose: FlatEnd = F.RailEdge - Style.EdgeRadius * Cm; break;
		case EPtRailEdge::Pillow: FlatEnd = F.RailEdge - 1.5; break;
		}
		double Offset = 0.5 * (D0 + FlatEnd);
		if (Style.InsertWidth > 0.0)
		{
			Offset = D0 + 0.5 * Style.InsertWidth * Cm;
		}
		else if (Geometry.Diamonds.IsSet())
		{
			const double Server = Geometry.Diamonds->Offset * Cm;
			if (Server >= D0 + Size && Server <= FlatEnd - Size)
			{
				Offset = Server;
			}
		}
		Build.DiamondOffset = Offset;

		TArray<double> Long;
		TArray<double> Short;
		if (Geometry.Diamonds.IsSet())
		{
			Long = Geometry.Diamonds->Long;
			Short = Geometry.Diamonds->Short;
		}
		else
		{
			for (int32 Index = 1; Index < 8; ++Index)
			{
				Long.Add(Geometry.L * Index / 8.0);
			}
			for (int32 Index = 1; Index < 4; ++Index)
			{
				Short.Add(Geometry.W * Index / 4.0);
			}
		}

		TArray<FVector2D> Polygon;
		if (Style.DiamondShape == EPtDiamondShape::Rhombus)
		{
			const double Width = 0.42 * Size;
			Polygon = {FVector2D(0.5 * Size, 0.0), FVector2D(0.0, 0.5 * Width), FVector2D(-0.5 * Size, 0.0), FVector2D(0.0, -0.5 * Width)};
		}
		const double Height = 0.05;
		auto Place = [&](const FVector2D& At, double Yaw)
		{
			const FVector Centre(At, F.RailTop);
			if (Polygon.Num() > 0)
			{
				AddInlay(Build.Mesh[EPtTablePart::Diamond], Centre, Yaw, Polygon, Height);
			}
			else
			{
				AddDisc(Build.Mesh[EPtTablePart::Diamond], Centre, 0.5 * Size, Height);
			}
			Build.Diamonds.Add(Centre + FVector(0, 0, Height));
		};
		const double L = 2.0 * F.Half.X;
		const double W = 2.0 * F.Half.Y;
		// Long rails: pooltool y along Unreal X, at pooltool x = -offset and w + offset.
		for (const double Y : Long)
		{
			Place(FVector2D(Y * Cm, -Offset), 0.0);
			Place(FVector2D(Y * Cm, W + Offset), 0.0);
		}
		for (const double X : Short)
		{
			Place(FVector2D(-Offset, X * Cm), 90.0);
			Place(FVector2D(L + Offset, X * Cm), 90.0);
		}
	}

	// -- Bases ---------------------------------------------------------------------------

	TArray<FVector2D> LegPositions(const FTableFrame& F, double Inset, int32 Count)
	{
		const FVector2D Reach = F.ApronHalf() - FVector2D(Inset, Inset);
		TArray<FVector2D> Positions = {
			F.Center + FVector2D(-Reach.X, -Reach.Y),
			F.Center + FVector2D(Reach.X, -Reach.Y),
			F.Center + FVector2D(-Reach.X, Reach.Y),
			F.Center + FVector2D(Reach.X, Reach.Y),
		};
		if (Count >= 6)
		{
			Positions.Add(F.Center + FVector2D(0.0, -Reach.Y));
			Positions.Add(F.Center + FVector2D(0.0, Reach.Y));
		}
		return Positions;
	}

	void BuildTaperedLegs(FPtCaromBuild& Build, const FTableFrame& F, const FPtCaromStyle& Style)
	{
		const double Half = 0.5 * Style.LegSize * Cm;
		const double Foot = 0.72 * Half;
		for (const FVector2D& At : LegPositions(F, Style.LegInset * Cm, Style.LegCount))
		{
			const TArray<FVector> Rings = {
				FVector(F.FloorZ + FootHeight, Foot, Foot),
				FVector(F.ApronBottom - 9.0, 0.93 * Half, 0.93 * Half),
				FVector(F.ApronBottom - 8.0, Half, Half),
				FVector(F.UndersideZ, Half, Half),
			};
			AddLoft(Build.Mesh[EPtTablePart::Leg], At, Rings);
			AddCylinder(Build.Mesh[EPtTablePart::Foot], FVector(At, F.FloorZ), FVector::UpVector, FootHeight, 0.8 * Foot, 0.75 * Foot);
			Build.FloorContacts.Add(FVector(At, F.FloorZ));
		}
	}

	/** Half width and fin reach of a fluted leg at height fraction T (0 floor, 1 top). */
	double Hourglass(double T, double Bottom, double Waist, double Top)
	{
		constexpr double WaistAt = 0.55;
		if (T < WaistAt)
		{
			return FMath::Lerp(Waist, Bottom, FMath::Square((WaistAt - T) / WaistAt));
		}
		return FMath::Lerp(Waist, Top, FMath::Square((T - WaistAt) / (1.0 - WaistAt)));
	}

	void AddFlutedColumn(FPtMeshSection& Out, const FVector2D& At, double Z0, double Z1, double Size,
		const FVector& HalfShape, const FVector& ReachShape)
	{
		constexpr int32 Rings = 18;
		TArray<FVector> Core;
		TArray<double> Zs;
		TArray<double> Halves;
		TArray<double> Reaches;
		for (int32 Index = 0; Index < Rings; ++Index)
		{
			const double T = static_cast<double>(Index) / (Rings - 1);
			const double Z = FMath::Lerp(Z0, Z1, T);
			const double Half = Size * Hourglass(T, HalfShape.X, HalfShape.Y, HalfShape.Z);
			Zs.Add(Z);
			Halves.Add(Half);
			Reaches.Add(Size * Hourglass(T, ReachShape.X, ReachShape.Y, ReachShape.Z));
			Core.Add(FVector(Z, Half, Half));
		}
		AddLoft(Out, At, Core);

		const double Thickness = 1.1;
		const FVector Origin(At, 0.0);
		auto Fin = [&](const FVector2D& Direction, double Lateral, double InnerScale, double ReachScale)
		{
			const FVector U(Direction.X, Direction.Y, 0.0);
			const FVector Side(-Direction.Y, Direction.X, 0.0);
			TArray<FVector2D> Inner;
			TArray<FVector2D> Outer;
			for (int32 Index = 0; Index < Rings; ++Index)
			{
				Inner.Add(FVector2D(Halves[Index] * InnerScale - 0.6, Zs[Index]));
				Outer.Add(FVector2D(Halves[Index] * InnerScale + Reaches[Index] * ReachScale, Zs[Index]));
			}
			AddRuledPlate(Out, Origin + Side * Lateral, U, FVector::UpVector, Side, Inner, Outer, Thickness);
		};
		const double Spread = 0.6 * Size * HalfShape.Y;
		static const FVector2D Faces[4] = {FVector2D(1, 0), FVector2D(0, 1), FVector2D(-1, 0), FVector2D(0, -1)};
		for (const FVector2D& Face : Faces)
		{
			Fin(Face, -Spread, 1.0, 0.75);
			Fin(Face, 0.0, 1.0, 1.0);
			Fin(Face, Spread, 1.0, 0.75);
		}
		static const FVector2D Diagonals[4] = {FVector2D(1, 1), FVector2D(-1, 1), FVector2D(-1, -1), FVector2D(1, -1)};
		for (const FVector2D& Diagonal : Diagonals)
		{
			Fin(Diagonal.GetSafeNormal(), 0.0, UE_SQRT_2, 0.85);
		}
	}

	void BuildFlutedLegs(FPtCaromBuild& Build, const FTableFrame& F, const FPtCaromStyle& Style)
	{
		const double Size = Style.LegSize * Cm;
		const FVector HalfShape(0.52, 0.20, 0.36);
		const FVector ReachShape(0.40, 0.06, 0.12);
		const TArray<FVector2D> Positions = LegPositions(F, Style.LegInset * Cm, Style.LegCount);
		for (const FVector2D& At : Positions)
		{
			AddFlutedColumn(Build.Mesh[EPtTablePart::Leg], At, F.FloorZ + FootHeight, F.UndersideZ, Size, HalfShape, ReachShape);
			const double Plate = Size * (HalfShape.X + ReachShape.X) + 2.5;
			AddBox(Build.Mesh[EPtTablePart::Foot], FVector(At, F.FloorZ + 0.5 * FootHeight), FVector(Plate, Plate, 0.5 * FootHeight));
			Build.FloorContacts.Add(FVector(At, F.FloorZ));
		}

		// A smaller fin structure under the middle of each short side.
		const FVector2D Apron = F.ApronHalf();
		for (const double Sign : {-1.0, 1.0})
		{
			const FVector2D At = F.Center + FVector2D(Sign * (Apron.X - 0.5 * Size), 0.0);
			const double Bottom = F.ApronBottom - 0.45 * (F.ApronBottom - F.FloorZ);
			AddFlutedColumn(Build.Mesh[EPtTablePart::LegTrim], At, Bottom, F.UndersideZ, 0.7 * Size, FVector(0.18, 0.22, 0.42), FVector(0.02, 0.10, 0.22));
		}

		if (Style.bSkirt)
		{
			// Slats behind the long aprons between the legs; their lower ends draw an arch
			// from leg to leg, long at the legs and short in the middle.
			const double Pitch = 7.5;
			const double SlatWidth = 3.4;
			const double SlatDepth = 1.6;
			const double LegReach = Size * (HalfShape.Z + ReachShape.Z) + 3.0;
			const double Longest = 0.5 * (F.ApronBottom - F.FloorZ);
			const double Shortest = 4.0;
			TArray<double> Xs;
			for (const FVector2D& At : Positions)
			{
				Xs.AddUnique(At.X);
			}
			Xs.Sort();
			for (const double Sign : {-1.0, 1.0})
			{
				const double Y = F.Center.Y + Sign * (Apron.Y - ApronWall - 0.5 * SlatDepth - 0.2);
				for (int32 Span = 0; Span + 1 < Xs.Num(); ++Span)
				{
					const double X0 = Xs[Span] + LegReach;
					const double X1 = Xs[Span + 1] - LegReach;
					const int32 Count = FMath::Max(1, FMath::FloorToInt((X1 - X0) / Pitch));
					for (int32 Index = 0; Index <= Count; ++Index)
					{
						const double X = FMath::Lerp(X0, X1, static_cast<double>(Index) / Count);
						const double U = (2.0 * (X - X0) / (X1 - X0)) - 1.0;
						const double Length = FMath::Lerp(Shortest, Longest, FMath::Square(U));
						const double Top = F.UndersideZ;
						const double Low = F.ApronBottom - Length;
						AddBox(Build.Mesh[EPtTablePart::Skirt], FVector(X, Y, 0.5 * (Top + Low)), FVector(0.5 * SlatWidth, 0.5 * SlatDepth, 0.5 * (Top - Low)));
					}
				}
			}
		}

		if (Style.bHeaterPanel)
		{
			// A small brass control panel hanging under the front long apron near a corner.
			const FVector2D Apron2 = F.ApronHalf();
			const double X = F.Center.X - Apron2.X + 42.0;
			const double Y = F.Center.Y - Apron2.Y + 1.2;
			const double Top = F.ApronBottom - 0.3;
			const FVector Centre(X, Y, Top - 5.0);
			AddBox(Build.Mesh[EPtTablePart::Panel], Centre, FVector(6.5, 0.8, 5.0));
			AddBox(Build.Mesh[EPtTablePart::PanelDisplay], Centre + FVector(0.0, -0.85, 1.2), FVector(2.4, 0.1, 1.0));
		}
	}

	void BuildPedestals(FPtCaromBuild& Build, const FTableFrame& F, const FPtCaromStyle& Style)
	{
		// Three trapezoid pedestals across the table: a flat black panel, wide at the top and
		// narrower at the floor with an arched lower edge, framed by slanted posts on round
		// feet; two straight stretchers between them along the table.
		const FVector2D Apron = F.ApronHalf();
		const double Depth = 9.0;
		const double PostWidth = Style.LegSize * Cm;
		const double TopHalf = Apron.Y - 13.0;
		const double FootRise = 5.0;
		const double BottomZ = F.FloorZ + FootRise;
		const double BottomHalf = TopHalf - 0.42 * (F.UndersideZ - BottomZ);
		const double Arch = 7.0;
		const TArray<double> Xs = {F.Center.X - (Apron.X - 36.0), F.Center.X, F.Center.X + (Apron.X - 36.0)};
		const FVector U = FVector::YAxisVector;
		const FVector V = FVector::UpVector;
		const FVector Normal = FVector::XAxisVector;
		for (const double X : Xs)
		{
			const FVector Origin(X, F.Center.Y, 0.0);
			constexpr int32 Steps = 16;
			TArray<FVector2D> Top;
			TArray<FVector2D> Low;
			for (int32 Index = 0; Index <= Steps; ++Index)
			{
				const double S = static_cast<double>(Index) / Steps * 2.0 - 1.0;
				Top.Add(FVector2D(S * (TopHalf - 2.0), F.UndersideZ));
				Low.Add(FVector2D(S * (BottomHalf - 2.0), BottomZ + 3.0 + Arch * (1.0 - S * S)));
			}
			AddRuledPlate(Build.Mesh[EPtTablePart::Leg], Origin, U, V, Normal, Top, Low, Depth);
			for (const double Side : {-1.0, 1.0})
			{
				// The post: a bar along the slanted edge, a little deeper than the panel.
				const FVector2D Foot(Side * BottomHalf, BottomZ);
				const FVector2D Head(Side * TopHalf, F.UndersideZ);
				const FVector2D Axis = (Head - Foot).GetSafeNormal();
				FVector2D Across(Axis.Y, -Axis.X);
				if (Across.X * Side < 0.0)
				{
					Across = -Across;
				}
				const TArray<FVector2D> Outer = {Foot + Across * (0.35 * PostWidth), Head + Across * (0.35 * PostWidth)};
				const TArray<FVector2D> Inner = {Foot - Across * (0.65 * PostWidth), Head - Across * (0.65 * PostWidth)};
				AddRuledPlate(Build.Mesh[EPtTablePart::LegTrim], Origin, U, V, Normal, Outer, Inner, Depth + 4.0);
				const FVector FootAt(X, F.Center.Y + Foot.X - Across.X * 0.15 * PostWidth, F.FloorZ);
				AddCylinder(Build.Mesh[EPtTablePart::Foot], FootAt, FVector::UpVector, FootRise, 7.0, 5.2, 28);
				Build.FloorContacts.Add(FootAt);
			}
			// A plate across the top.
			AddBox(Build.Mesh[EPtTablePart::LegTrim], FVector(X, F.Center.Y, F.UndersideZ - 1.0), FVector(0.5 * Depth + 4.0, TopHalf + 2.0, 1.0));
		}
		// Stretchers at mid height, along the table.
		const double Z = FMath::Lerp(BottomZ, F.UndersideZ, 0.42);
		const double HalfAtZ = FMath::Lerp(BottomHalf, TopHalf, (Z - BottomZ) / (F.UndersideZ - BottomZ)) - 0.65 * PostWidth - 4.0;
		for (const double Side : {-1.0, 1.0})
		{
			const double X0 = Xs[0];
			const double X1 = Xs.Last();
			AddBox(Build.Mesh[EPtTablePart::LegTrim], FVector(0.5 * (X0 + X1), F.Center.Y + Side * HalfAtZ, Z), FVector(0.5 * (X1 - X0), 3.0, 4.5));
		}
	}

	void BuildVLegs(FPtCaromBuild& Build, const FTableFrame& F, const FPtCaromStyle& Style)
	{
		// Under each long side two V shapes of flat bars: the point on the floor at a quarter
		// and three quarters of the length, one arm to the corner and one to the middle;
		// cross members join the two sides under the frame.
		const FVector2D Apron = F.ApronHalf();
		const double Width = Style.LegSize * Cm;
		const double Thickness = 5.0;
		const double Inset = Style.LegInset * Cm;
		const double PointZ = F.FloorZ + FootHeight + 0.5 * Width;
		const double TopZ = F.UndersideZ;
		for (const double SideY : {-1.0, 1.0})
		{
			const double Y = F.Center.Y + SideY * (Apron.Y - Inset);
			for (const double SideX : {-1.0, 1.0})
			{
				const double PointX = F.Center.X + SideX * 0.52 * Apron.X;
				const double CornerX = F.Center.X + SideX * (Apron.X - 16.0);
				const double MiddleX = F.Center.X + SideX * 14.0;
				const FVector Origin(0.0, Y, 0.0);
				for (const double TopX : {CornerX, MiddleX})
				{
					const FVector2D Bottom(PointX, PointZ);
					const FVector2D Head(TopX, TopZ);
					const FVector2D Axis = (Head - Bottom).GetSafeNormal();
					const FVector2D Across(Axis.Y, -Axis.X);
					// The bar's edges, cut level at the frame's underside.
					auto Cut = [&](const FVector2D& Offset)
					{
						const FVector2D Start = Bottom + Offset;
						const double T = (TopZ - Start.Y) / Axis.Y;
						return TArray<FVector2D>{Start, Start + Axis * T};
					};
					AddRuledPlate(Build.Mesh[EPtTablePart::Leg], Origin, FVector::XAxisVector, FVector::UpVector, FVector::YAxisVector,
						Cut(Across * (0.5 * Width)), Cut(-Across * (0.5 * Width)), Thickness);
				}
				// The rounded point and its pad.
				AddCylinder(Build.Mesh[EPtTablePart::Leg], FVector(PointX, Y - 0.5 * Thickness, PointZ), FVector::YAxisVector, Thickness, 0.5 * Width, 0.5 * Width, 20);
				AddBox(Build.Mesh[EPtTablePart::Foot], FVector(PointX, Y, F.FloorZ + 0.5 * FootHeight), FVector(8.0, 0.5 * Thickness + 2.0, 0.5 * FootHeight));
				Build.FloorContacts.Add(FVector(PointX, Y, F.FloorZ));
			}
		}
		for (const double SideX : {-1.0, 1.0})
		{
			const double X = F.Center.X + SideX * 0.52 * Apron.X;
			AddBox(Build.Mesh[EPtTablePart::LegTrim], FVector(X, F.Center.Y, TopZ - 3.0), FVector(3.0, Apron.Y - Inset, 3.0));
		}
	}

	// -- Lamp ----------------------------------------------------------------------------

	void BuildLamp(FPtCaromBuild& Build, const FTableFrame& F, const FPtCaromStyle& Style, double LightsHeight)
	{
		FPtTableMesh& Mesh = Build.Mesh;
		const double Z = LightsHeight;
		Build.LampZ = Z;
		Build.LampCenter = FVector(F.Center, Z);
		TArray<FVector2D> Hangers;
		if (Style.Lamp == EPtLampStyle::Frame)
		{
			// A thin rectangular frame a little larger than the table, an LED strip under it.
			FPtTableOutline Outline = F.Outline;
			Outline.CornerAt = 1e6; // square corners at every distance
			Outline.CornerRadius = 0.0;
			const FVector2D Apron = F.ApronHalf();
			const double Outer = Apron.X - F.Half.X + 8.0;
			const double Inner = Outer - 6.0;
			const TArray<FPtProfilePoint> Body = {Hard(Inner + 1.0, Z), Hard(Inner, Z + 0.6), Hard(Inner, Z + 4.5), Hard(Outer, Z + 4.5), Hard(Outer, Z + 0.6), Hard(Outer - 1.0, Z)};
			SweepAroundTable(Mesh[EPtTablePart::Lamp], Outline, Body);
			const TArray<FPtProfilePoint> Strip = {Hard(Outer - 1.0, Z), Hard(Inner + 1.0, Z)};
			SweepAroundTable(Mesh[EPtTablePart::LampLight], Outline, Strip);
			const FVector2D Reach = F.Half + FVector2D(Outer - 3.0, Outer - 3.0) - FVector2D(30.0, 0.0);
			Hangers = {F.Center + FVector2D(-Reach.X, -Reach.Y), F.Center + FVector2D(Reach.X, -Reach.Y), F.Center + FVector2D(-Reach.X, Reach.Y), F.Center + FVector2D(Reach.X, Reach.Y)};
		}
		else
		{
			// A flat canopy over the playing surface with a glowing underside.
			const FVector2D Half(0.47 * 2.0 * F.Half.X, 0.48 * 2.0 * F.Half.Y);
			const double Height = 10.0;
			AddBox(Mesh[EPtTablePart::Lamp], FVector(F.Center, Z + 0.5 * Height), FVector(Half, 0.5 * Height), FQuat::Identity, 1 << 5);
			AddPlanQuad(Mesh[EPtTablePart::Lamp], F.Center - Half, F.Center + Half, Z, -FVector::UpVector);
			const FVector2D Glow = Half - FVector2D(4.0, 4.0);
			AddPlanQuad(Mesh[EPtTablePart::LampLight], F.Center - Glow, F.Center + Glow, Z - 0.3, -FVector::UpVector);
			const FVector2D Reach = Half - FVector2D(25.0, 15.0);
			Hangers = {F.Center + FVector2D(-Reach.X, -Reach.Y), F.Center + FVector2D(Reach.X, -Reach.Y), F.Center + FVector2D(-Reach.X, Reach.Y), F.Center + FVector2D(Reach.X, Reach.Y)};
		}
		for (const FVector2D& At : Hangers)
		{
			AddCylinder(Mesh[EPtTablePart::Lamp], FVector(At, Z + 4.0), FVector::UpVector, 160.0, 0.35, 0.35, 8);
		}
	}
}

namespace PtCaromTable
{
	FPtCaromTable CaromOf(const FPtTableGeometry& Geometry)
	{
		if (Geometry.Carom.IsSet() && Geometry.Carom->CushionProfile.Num() >= 2)
		{
			return *Geometry.Carom;
		}
		// ptserver.geometry's design values for a table the server sent without them.
		const double Width = Geometry.CushionWidth.Get(0.0508);
		const double Height = Geometry.CushionHeight.Get(0.037);
		const double Nose = 0.001;
		FPtCaromTable Carom;
		Carom.CushionProfile = {FVector2D(0.0, 0.0), FVector2D(0.0, Height - Nose), FVector2D(Nose, Height), FVector2D(Width, Height + 0.004), FVector2D(Width, 0.0)};
		Carom.RailWidth = 0.10;
		Carom.RailTop = Height + 0.008;
		Carom.SlateThickness = 0.045;
		Carom.ApronDepth = 0.12;
		Carom.LegSize = 0.12;
		Carom.LegInset = 0.08;
		Carom.DiamondRadius = 0.006;
		Carom.Cloth = FPtRgb{0.07, 0.30, 0.55};
		Carom.Rail = FPtRgb{0.28, 0.16, 0.08};
		Carom.Diamond = FPtRgb{0.93, 0.90, 0.80};
		return Carom;
	}

	FPtCaromBuild Build(const FPtTableGeometry& Geometry, const FPtCaromStyle& Style)
	{
		FPtCaromBuild Build;
		const FPtCaromTable Carom = CaromOf(Geometry);

		FTableFrame F;
		const double L = Geometry.L * Cm;
		const double W = Geometry.W * Cm;
		F.Center = FVector2D(0.5 * L, 0.5 * W);
		F.Half = FVector2D(0.5 * L, 0.5 * W);
		for (const FVector2D& Point : Carom.CushionProfile)
		{
			Build.CushionProfile.Add(Point * Cm);
			F.CushionWidth = FMath::Max(F.CushionWidth, Point.X * Cm);
		}
		for (const FVector2D& Point : Build.CushionProfile)
		{
			if (Point.X >= F.CushionWidth - 1e-6)
			{
				F.CushionTop = FMath::Max(F.CushionTop, Point.Y);
			}
		}
		F.RailTop = FMath::Max(Carom.RailTop * Cm, F.CushionTop + 0.2);
		const double RailWidth = FMath::Max(0.03, Style.RailWidth) * Cm;
		F.RailEdge = F.CushionWidth + RailWidth;
		F.ApronFace = F.RailEdge;
		if (Style.RailEdge == EPtRailEdge::Bullnose)
		{
			F.ApronFace = F.RailEdge - Style.ApronSetback * Cm;
		}
		else if (Style.RailEdge == EPtRailEdge::Pillow)
		{
			F.ApronFace = F.RailEdge - 1.5;
		}
		F.ApronBottom = F.RailTop - FMath::Max(0.05, Style.ApronHeight) * Cm;
		F.UndersideZ = F.ApronBottom + ApronWall;
		F.FloorZ = -Geometry.Height * Cm;
		F.Outline.Center = F.Center;
		F.Outline.Half = F.Half;
		F.Outline.CornerAt = F.RailEdge;
		// The corners stay mitred up to the cushion's back.
		F.Outline.CornerRadius = FMath::Clamp(Style.CornerRadius * Cm, 0.0, RailWidth);
		F.Outline.CornerSegments = 12;

		Build.RailTopZ = F.RailTop;
		Build.ApronBottomZ = F.ApronBottom;
		Build.FloorZ = F.FloorZ;

		// Bed: the cloth over the slate, under the cushions to the rail.
		AddPlanQuad(Build.Mesh[EPtTablePart::Cloth], FVector2D(-F.CushionWidth, -F.CushionWidth), FVector2D(L + F.CushionWidth, W + F.CushionWidth), 0.0, FVector::UpVector);

		// Cushions: the server's profile, exactly, with mitred corners.
		FPtTableOutline CushionOutline = F.Outline;
		CushionOutline.CornerAt = F.CushionWidth;
		CushionOutline.CornerRadius = 0.0;
		SweepAroundTable(Build.Mesh[EPtTablePart::Cloth], CushionOutline, WithCreases(Build.CushionProfile, 60.0));

		BuildFrame(Build, F, Style);
		BuildDiamonds(Build, F, Geometry, Style);
		switch (Style.Base)
		{
		case EPtTableBase::TaperedLegs: BuildTaperedLegs(Build, F, Style); break;
		case EPtTableBase::FlutedLegs: BuildFlutedLegs(Build, F, Style); break;
		case EPtTableBase::Pedestals: BuildPedestals(Build, F, Style); break;
		case EPtTableBase::VLegs: BuildVLegs(Build, F, Style); break;
		}
		BuildLamp(Build, F, Style, Geometry.LightsHeight * Cm);

		const FBox Frame = Build.Mesh[EPtTablePart::Rail].GetBounds() + Build.Mesh[EPtTablePart::RailEdge].GetBounds() + Build.Mesh[EPtTablePart::Apron].GetBounds();
		Build.Outer = FBox2D(FVector2D(Frame.Min), FVector2D(Frame.Max));
		return Build;
	}

	FPtCaromBuild BuildLampOnly(const FPtTableGeometry& Geometry, const FPtCaromStyle& Style)
	{
		FPtCaromBuild Build;
		FTableFrame F;
		F.Center = FVector2D(0.5 * Geometry.L * Cm, 0.5 * Geometry.W * Cm);
		F.Half = F.Center;
		// The frame's outer extent from the box (pooltool x across is Unreal Y).
		const FPtTableBox& Box = Geometry.Box;
		F.ApronFace = FMath::Max(1.0, Cm * FMath::Max(FMath::Max(-Box.XMin, Box.XMax - Geometry.W), FMath::Max(-Box.YMin, Box.YMax - Geometry.L)));
		F.RailEdge = F.ApronFace;
		F.Outline.Center = F.Center;
		F.Outline.Half = F.Half;
		F.FloorZ = -Geometry.Height * Cm;
		BuildLamp(Build, F, Style, Geometry.LightsHeight * Cm);
		Build.FloorZ = F.FloorZ;
		return Build;
	}
}
