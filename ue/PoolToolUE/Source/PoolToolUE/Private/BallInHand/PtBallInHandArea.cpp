// Owner: C11 (ball in hand). See PtBallInHandArea.h; the rules follow
// ptserver/game.py (Match.place_cue_ball, _semicircle) word for word.

#include "BallInHand/PtBallInHandArea.h"

EPtBallInHandKind FPtBallInHandArea::ParseKind(const FString& BallInHand)
{
	if (BallInHand == PtProtocol::BallInHand::Anywhere)
	{
		return EPtBallInHandKind::Anywhere;
	}
	if (BallInHand == PtProtocol::BallInHand::BehindLine)
	{
		return EPtBallInHandKind::BehindLine;
	}
	if (BallInHand == PtProtocol::BallInHand::Semicircle)
	{
		return EPtBallInHandKind::Semicircle;
	}
	return EPtBallInHandKind::None;
}

FPtBallInHandArea FPtBallInHandArea::Make(const FString& BallInHand, const FPtTableGeometry& Geometry)
{
	FPtBallInHandArea Area;
	Area.Kind = ParseKind(BallInHand);
	Area.W = Geometry.W;
	Area.L = Geometry.L;
	switch (Area.Kind)
	{
	case EPtBallInHandKind::BehindLine:
		Area.LineY = PtBallInHand::HeadString * Geometry.L;
		break;
	case EPtBallInHandKind::Semicircle:
		Area.Center = FPtVec2{PtBallInHand::BrownX * Geometry.W, PtBallInHand::BrownY * Geometry.L};
		Area.Radius = (PtBallInHand::YellowX - PtBallInHand::GreenX) / 2.0 * Geometry.W;
		Area.LineY = Area.Center.Y;
		break;
	default:
		break;
	}
	return Area;
}

bool FPtBallInHandArea::Contains(const FPtVec2& P, double R) const
{
	return OutsideReason(P, R).IsEmpty();
}

FString FPtBallInHandArea::OutsideReason(const FPtVec2& P, double R) const
{
	if (!IsValid())
	{
		return TEXT("the player has no ball in hand");
	}
	// The same comparisons as ptserver, in the same order.
	if (!(R <= P.X && P.X <= W - R && R <= P.Y && P.Y <= L - R))
	{
		return TEXT("outside the playing surface");
	}
	if (Kind == EPtBallInHandKind::BehindLine && P.Y > LineY + PtBallInHand::ServerEpsilon)
	{
		return FString::Printf(TEXT("behind the head string only (y <= %.4f m)"), LineY);
	}
	if (Kind == EPtBallInHandKind::Semicircle &&
		(P.Y > Center.Y + PtBallInHand::ServerEpsilon ||
			FMath::Sqrt(FMath::Square(P.X - Center.X) + FMath::Square(P.Y - Center.Y)) > Radius + PtBallInHand::ServerEpsilon))
	{
		return TEXT("inside the D only");
	}
	return FString();
}

FPtVec2 FPtBallInHandArea::Clamp(const FPtVec2& P, double R) const
{
	if (!IsValid())
	{
		return P;
	}
	const double Margin = PtBallInHand::EdgeMargin;
	const double XMin = R + Margin;
	const double XMax = FMath::Max(XMin, W - R - Margin);
	const double YMin = R + Margin;
	double YMax = FMath::Max(YMin, L - R - Margin);
	FPtVec2 Out = P;
	if (Kind == EPtBallInHandKind::BehindLine)
	{
		YMax = FMath::Max(YMin, FMath::Min(YMax, LineY - Margin));
	}
	else if (Kind == EPtBallInHandKind::Semicircle)
	{
		// The nearest point of the half disc: down to the baulk line, then radially into the
		// circle. From a point on the baulk line side the radial step keeps y below the line.
		Out.Y = FMath::Min(Out.Y, LineY - Margin);
		const double Dx = Out.X - Center.X;
		const double Dy = Out.Y - Center.Y;
		const double Distance = FMath::Sqrt(Dx * Dx + Dy * Dy);
		const double Inner = FMath::Max(0.0, Radius - Margin);
		if (Distance > Inner && Distance > 0.0)
		{
			Out.X = Center.X + Dx * Inner / Distance;
			Out.Y = Center.Y + Dy * Inner / Distance;
		}
	}
	Out.X = FMath::Clamp(Out.X, XMin, XMax);
	Out.Y = FMath::Clamp(Out.Y, YMin, YMax);
	return Out;
}

FPtVec2 FPtBallInHandArea::DefaultPoint(double R) const
{
	return Clamp(FPtVec2{W / 2.0, L / 2.0}, R);
}

namespace PtBallInHand
{
	const FPtBall* FindBall(const FPtState& State, const FString& BallId)
	{
		return State.Balls.FindByPredicate([&BallId](const FPtBall& Ball) { return Ball.Id == BallId; });
	}

	double BallRadius(const FPtState& State, const FString& BallId)
	{
		const FPtBall* Ball = FindBall(State, BallId);
		return Ball != nullptr && Ball->Radius > 0.0 ? Ball->Radius : State.BallRadius;
	}

	bool IsMovable(const FPtState& State, const FString& BallId)
	{
		return !State.Movable.IsSet() || State.Movable->Contains(BallId);
	}

	TArray<FString> PickableBalls(const FPtState& State)
	{
		TArray<FString> Ids;
		for (const FPtBall& Ball : State.Balls)
		{
			if (Ball.bOnTable && IsMovable(State, Ball.Id))
			{
				Ids.Add(Ball.Id);
			}
		}
		return Ids;
	}

	FPtBallInHandSpot CheckSpot(const FPtState& State, const FPtBallInHandArea& Area, const FString& BallId, const FPtVec2& P)
	{
		if (BallId.IsEmpty() || !Area.IsValid())
		{
			return FPtBallInHandSpot::Blocked(EPtBallInHandProblem::NoBall, TEXT("no ball to place"));
		}
		if (!IsMovable(State, BallId))
		{
			return FPtBallInHandSpot::Blocked(EPtBallInHandProblem::NotMovable, FString::Printf(TEXT("the '%s' ball may not be moved"), *BallId));
		}
		const double R = BallRadius(State, BallId);
		const FString Outside = Area.OutsideReason(P, R);
		if (!Outside.IsEmpty())
		{
			return FPtBallInHandSpot::Blocked(EPtBallInHandProblem::OutsideArea, Outside);
		}
		for (const FPtBall& Other : State.Balls)
		{
			if (Other.Id == BallId || !Other.bOnTable)
			{
				continue;
			}
			// ptserver: |other - (x, y, R)| <= R + R_other is an overlap (touching counts).
			const double Dx = Other.Pos.X - P.X;
			const double Dy = Other.Pos.Y - P.Y;
			const double Dz = Other.Pos.Z - R;
			const double Reach = R + (Other.Radius > 0.0 ? Other.Radius : State.BallRadius) + OverlapMargin;
			if (Dx * Dx + Dy * Dy + Dz * Dz <= Reach * Reach)
			{
				return FPtBallInHandSpot::Blocked(EPtBallInHandProblem::Overlap, FString::Printf(TEXT("overlaps the '%s' ball"), *Other.Id), Other.Id);
			}
		}
		return FPtBallInHandSpot::Free();
	}

	TOptional<FPtVec2> FindFreeSpot(const FPtState& State, const FPtBallInHandArea& Area, const FString& BallId, const FPtVec2& Preferred)
	{
		if (!Area.IsValid() || BallId.IsEmpty())
		{
			return {};
		}
		const double R = BallRadius(State, BallId);
		const FPtVec2 Start = Area.Clamp(Preferred, R);
		if (CheckSpot(State, Area, BallId, Start).bFree)
		{
			return Start;
		}
		const double Step = FMath::Max(R, 0.005);
		const int32 Rings = FMath::CeilToInt32(FMath::Sqrt(Area.W * Area.W + Area.L * Area.L) / Step);
		for (int32 Ring = 1; Ring <= Rings; ++Ring)
		{
			const double Distance = Ring * Step;
			const int32 Points = FMath::Max(8, FMath::CeilToInt32(2.0 * UE_DOUBLE_PI * Ring));
			for (int32 Index = 0; Index < Points; ++Index)
			{
				const double Angle = 2.0 * UE_DOUBLE_PI * Index / Points;
				const FPtVec2 Candidate{Start.X + Distance * FMath::Cos(Angle), Start.Y + Distance * FMath::Sin(Angle)};
				// Points outside the area are skipped, not clamped: clamping would pile them on the border.
				if (Area.Contains(Candidate, R) && CheckSpot(State, Area, BallId, Candidate).bFree)
				{
					return Candidate;
				}
			}
		}
		return {};
	}
}
