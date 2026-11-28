// Owner: C4 (cue and cue collision).
//
// The cue's geometry in pooltool's frame (metres, right-handed, z up, phi and theta in
// degrees; CONTRACT.md 4.4), without any Unreal object: where the cue stands for a stroke,
// and pooltool's CueAvoid (pooltool/ani/collision.py), the lowest elevation at which the
// cue clears the cushions and the other balls.
//
// pooltool poses the cue as a chain of nodes: a focus at the cue ball's centre, turned by
// the heading phi + 180 degrees and rolled by -theta; below it the stick, shifted by the
// contact point (side -a, height b, scaled by 1 + tip radius / ball radius) and by the
// stroke offset along the axis (positive when drawn back); below that the model, one ball
// radius further out, tip at its origin and the butt at +x. PtCue::ComputePose follows that
// chain; PtCue::MinimumElevation is a line by line port of CueAvoid, the Panda3D collision
// solids replaced by the geometry they stand for:
//
//  - the cue is a segment from the tip to the butt that CueAvoid lays flat (roll
//    cancelled), horizontal at the tip's height and pointing along the heading;
//  - each of the table's four cushion planes (the vertical plane through the cushion line,
//    normal toward the table) that the segment crosses gives an angle, from the cushion's
//    nose height;
//  - every other ball is a capsule (a cylinder of the shaft radius at the tip plus the
//    ball radius, one ball radius above and below the ball's centre, with spherical ends)
//    that the segment may enter; the first point of entry and the capsule's normal there
//    give an angle.
//
// The result is the largest angle (0 when nothing is in the way). It depends on the
// stroke's current theta (the tip's height decides what the flat segment hits), exactly as
// in pooltool, which raises theta to this value each frame.

#pragma once

#include "CoreMinimal.h"
#include "Core/PtProtocol.h"
#include "PoolToolCore/VectorMath.h"

namespace PtCue
{
	/** Cue dimensions in metres: pooltool's CueSpecs plus the length of the model. */
	struct POOLTOOLUE_API FCueSpecs
	{
		double TipRadius = 0.0106045;
		double ShaftRadiusAtTip = 0.0065;
		double ShaftRadiusAtButt = 0.02;
		/** The extent of the model along the cue: pooltool's collision segment and cue length. */
		double ModelLength = 1.8113078;
		/** pooltool's cue_snooker model instead of the pool cue. */
		bool bSnooker = false;
	};

	/** pooltool's POOL_GENERIC (also used for the carom tables, as pooltool does). */
	POOLTOOLUE_API FCueSpecs PoolSpecs();

	/** pooltool's SNOOKER_GENERIC. */
	POOLTOOLUE_API FCueSpecs SnookerSpecs();

	/** The specs for a table: snooker's for TableType "SNOOKER", else the pool cue's. */
	POOLTOOLUE_API FCueSpecs SpecsForTableType(const FString& TableType);

	/** Where the cue stands (pooltool frame). */
	struct POOLTOOLUE_API FCuePose
	{
		/** The tip of the model (its origin). */
		PoolToolCore::PtVector Tip;
		/** Unit vector from the tip along the cue toward the butt (pointing away from the aim, and up). */
		PoolToolCore::PtVector Axis{1.0, 0.0, 0.0};
		/** Unit vector perpendicular to Axis, in the vertical plane of the cue, pointing up. */
		PoolToolCore::PtVector Up{0.0, 0.0, 1.0};
		/** Butt end: Tip + ModelLength * Axis. */
		PoolToolCore::PtVector Butt;
	};

	/**
	 * The pose of the cue for a stroke at a ball.
	 * @param BallCentre   Centre of the cue ball, metres.
	 * @param PhiDegrees   pooltool's aim angle.
	 * @param ThetaDegrees Elevation.
	 * @param A, B         Contact point (-1 to 1; +A the ball's left, +B the top).
	 * @param StrokeOffset The stick's distance drawn back from the ball, metres (0 at the aim).
	 */
	POOLTOOLUE_API FCuePose ComputePose(const PoolToolCore::PtVector& BallCentre, double BallRadius, double PhiDegrees,
		double ThetaDegrees, double A, double B, const FCueSpecs& Specs, double StrokeOffset = 0.0);

	/** A vertical cushion plane: a point on it (z the nose height) and the normal toward the table. */
	struct POOLTOOLUE_API FCushionPlane
	{
		FString Id;
		double X = 0.0;
		double Y = 0.0;
		double NoseHeight = 0.0;
		double NormalX = 0.0;
		double NormalY = 0.0;
	};

	/** Another ball the cue may be blocked by. */
	struct POOLTOOLUE_API FBlockingBall
	{
		PoolToolCore::PtVector Centre;
		double Radius = 0.028575;
	};

	/**
	 * The cushion planes pooltool checks (the linear cushions "3", "9", "12" and "18", the
	 * four sides) from a table geometry's cushion lines; the normal faces the table's centre.
	 * Missing ids are skipped (a table without them gets no cushion check).
	 */
	POOLTOOLUE_API TArray<FCushionPlane> CushionPlanes(const FPtTableGeometry& Geometry);

	/** The same from the lines' end points (z of P1 the nose height), for tests. */
	POOLTOOLUE_API FCushionPlane MakeCushionPlane(const FString& Id, const PoolToolCore::PtVector& P1,
		const PoolToolCore::PtVector& P2, double CentreX, double CentreY);

	/** One query of pooltool's CueAvoid. */
	struct POOLTOOLUE_API FAvoidQuery
	{
		PoolToolCore::PtVector BallCentre;
		double BallRadius = 0.028575;
		double PhiDegrees = 90.0;
		double ThetaDegrees = 0.0;
		double A = 0.0;
		double B = 0.0;
		FCueSpecs Specs;
		TArray<FCushionPlane> Cushions;
		/** The balls other than the cue ball (pocketed ones left out). */
		TArray<FBlockingBall> Others;
	};

	/** The lowest elevation in degrees at which the cue clears everything, 0 if level is fine. */
	POOLTOOLUE_API double MinimumElevation(const FAvoidQuery& Query);
}
