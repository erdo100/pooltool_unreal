// Owner: C11 (ball in hand). Where a ball in hand may go, as plain functions without a
// world, so the rules can be tested alone and match the server's.
//
// The server is the referee (ptserver/game.py, Match.place_cue_ball): a ball in hand must
// be movable, lie inside the cushions (its centre at least its radius from every edge),
// inside the ruleset's area and touch no other ball on the table. This file repeats those
// rules so the game can show free or blocked while the player moves the ball, and clamps
// the pointer into the area so the ball never leaves it. The answer to place_cue_ball
// still decides; a spot this file calls free and the server refuses is shown as refused.
//
// All values in pooltool's units and axes (metres; x across, y along the table, CONTRACT.md 4.4).

#pragma once

#include "CoreMinimal.h"
#include "Core/PtProtocol.h"

namespace PtBallInHand
{
	/** The head string as a fraction of the length: BEHIND_LINE is y <= l / 4 (ptserver.game.HEAD_STRING). */
	inline constexpr double HeadString = 0.25;

	/** The brown spot, centre of the D, as fractions of (w, l) (pooltool.layouts.snooker_color_locs). */
	inline constexpr double BrownX = 0.5;
	inline constexpr double BrownY = 0.2045;

	/** x of the green and yellow spots as fractions of w: the D's radius is half their distance. */
	inline constexpr double GreenX = 0.333;
	inline constexpr double YellowX = 0.666;

	/** The server's tolerance on the area borders (ptserver.game._EPS). */
	inline constexpr double ServerEpsilon = 1e-9;

	/**
	 * Distance kept inside every border when the pointer is clamped (m): a clamped point
	 * never lies on a border the server's comparisons could read as outside after rounding.
	 */
	inline constexpr double EdgeMargin = 1e-6;

	/**
	 * The local overlap test is this much stricter than the server's (m): a spot shown free
	 * is never refused for touching another ball because of rounding.
	 */
	inline constexpr double OverlapMargin = 1e-6;
}

/** state.ball_in_hand as an enum. */
enum class EPtBallInHandKind : uint8
{
	/** NONE, or a value this client does not know. */
	None,
	/** The whole playing surface. */
	Anywhere,
	/** Behind the head string: y <= l / 4. */
	BehindLine,
	/** Inside the D of a snooker table. */
	Semicircle,
};

/** The area a ball in hand may be placed in, for one table and one ball_in_hand value. */
struct POOLTOOLUE_API FPtBallInHandArea
{
	EPtBallInHandKind Kind = EPtBallInHandKind::None;

	/** The playing surface: 0 <= x <= W, 0 <= y <= L. */
	double W = 0.0;
	double L = 0.0;

	/** BehindLine: the head string, y <= LineY. Semicircle: the baulk line through the D's centre. */
	double LineY = 0.0;

	/** Semicircle: the D's centre (the brown spot) and its radius. */
	FPtVec2 Center;
	double Radius = 0.0;

	/** NONE, ANYWHERE, BEHIND_LINE, SEMICIRCLE; anything else is None. */
	static EPtBallInHandKind ParseKind(const FString& BallInHand);

	/** The area of state.ball_in_hand on this table; Kind None for NONE or an unknown value. */
	static FPtBallInHandArea Make(const FString& BallInHand, const FPtTableGeometry& Geometry);

	bool IsValid() const { return Kind != EPtBallInHandKind::None && W > 0.0 && L > 0.0; }

	/** Whether a ball of radius R may lie with its centre at P, by the server's comparisons. */
	bool Contains(const FPtVec2& P, double R) const;

	/** Why a centre at P is not allowed, in the server's words; empty when Contains. */
	FString OutsideReason(const FPtVec2& P, double R) const;

	/** The point of the area nearest to P, EdgeMargin inside its borders (P itself when well inside). */
	FPtVec2 Clamp(const FPtVec2& P, double R) const;

	/** Where a ball goes that has no place in the area yet: the table centre clamped into it. */
	FPtVec2 DefaultPoint(double R) const;
};

/** Why a spot is not free. */
enum class EPtBallInHandProblem : uint8
{
	None,
	/** The ball is not in state.movable. */
	NotMovable,
	/** Outside the cushions or the ruleset's area. */
	OutsideArea,
	/** It touches another ball on the table (OtherBall). */
	Overlap,
	/** The server refused the spot (its reason), or answered with an error. */
	Refused,
	/** Nothing to place (no ball, no table). */
	NoBall,
};

/** Free or blocked, and why. */
struct POOLTOOLUE_API FPtBallInHandSpot
{
	bool bFree = false;
	EPtBallInHandProblem Problem = EPtBallInHandProblem::NoBall;
	/** Overlap: the ball in the way. */
	FString OtherBall;
	/** Empty when free; otherwise the reason, worded like the server's. */
	FString Reason;

	static FPtBallInHandSpot Free()
	{
		FPtBallInHandSpot Spot;
		Spot.bFree = true;
		Spot.Problem = EPtBallInHandProblem::None;
		return Spot;
	}

	static FPtBallInHandSpot Blocked(EPtBallInHandProblem Problem, const FString& Reason, const FString& OtherBall = FString())
	{
		FPtBallInHandSpot Spot;
		Spot.Problem = Problem;
		Spot.Reason = Reason;
		Spot.OtherBall = OtherBall;
		return Spot;
	}

	bool operator==(const FPtBallInHandSpot& Other) const
	{
		return bFree == Other.bFree && Problem == Other.Problem && OtherBall == Other.OtherBall && Reason == Other.Reason;
	}
	bool operator!=(const FPtBallInHandSpot& Other) const { return !(*this == Other); }
};

namespace PtBallInHand
{
	/** The ball of State with this id, or null. */
	POOLTOOLUE_API const FPtBall* FindBall(const FPtState& State, const FString& BallId);

	/** The radius of a ball in metres (its own, else state.ball_radius). */
	POOLTOOLUE_API double BallRadius(const FPtState& State, const FString& BallId);

	/** Whether state.movable allows moving this ball (unset: every ball). */
	POOLTOOLUE_API bool IsMovable(const FPtState& State, const FString& BallId);

	/** The balls the player may pick up: movable and on the table, in state order. */
	POOLTOOLUE_API TArray<FString> PickableBalls(const FPtState& State);

	/**
	 * Whether BallId may lie with its centre at P: movable, inside the area, and no other
	 * ball on the table touching it (pooltool's own test: touching counts; OverlapMargin
	 * stricter than the server).
	 */
	POOLTOOLUE_API FPtBallInHandSpot CheckSpot(const FPtState& State, const FPtBallInHandArea& Area, const FString& BallId, const FPtVec2& P);

	/**
	 * The free spot nearest to Preferred (clamped into the area first), searched on rings
	 * around it a ball radius apart; unset when the area has no free spot at all.
	 */
	POOLTOOLUE_API TOptional<FPtVec2> FindFreeSpot(const FPtState& State, const FPtBallInHandArea& Area, const FString& BallId, const FPtVec2& Preferred);
}
