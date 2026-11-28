// PoolToolCore: a ball's position and rotation at any time t (CONTRACT.md 4.3).
//
// Between neighbouring samples the position is interpolated linearly and the rotation
// by slerp along the shorter arc. Before its first sample a ball holds the first,
// after its last it holds the last; a ball flagged POCKETED or LEFT_TABLE is hidden
// after its last sample (at exactly that time it is still shown), and a ball flagged
// ABSENT (not on the table when the shot starts) is hidden at every time. Balls may have
// different sample counts and unevenly spaced samples; equal neighbouring times are
// allowed, and the later of the two wins.

#pragma once

#include <vector>

#include "PoolToolCore/TrajectoryFrame.h"
#include "PoolToolCore/VectorMath.h"

namespace PoolToolCore
{

/** A ball at one time, in pooltool's units and axes. */
struct PtPose
{
    PtVector Position;
    /** Relative to the ball's rotation at the start of the shot. */
    PtQuat Rotation;
    bool Visible = true;
};

/** A ball at one time, in Unreal's units and axes. */
struct UePose
{
    /** Centimetres. */
    UeVector Location;
    /** Relative to the ball's rotation at the start of the shot; see WorldRotation. */
    UeQuat Rotation;
    bool Visible = true;
};

/**
 * Track at Time (seconds from the strike). A NaN time counts as before the first
 * sample. A track without samples (only possible if built by hand) gives an
 * invisible pose at the origin.
 */
PtPose SampleBall(const BallTrack& Track, double Time) noexcept;

/** SampleBall, converted with Units.h. */
UePose SampleBallUnreal(const BallTrack& Track, double Time) noexcept;

/** Every ball of Frame at Time, in the frame's ball order; Out is resized, not reallocated each call. */
void SampleAllUnreal(const Trajectory& Frame, double Time, std::vector<UePose>& Out);

} // namespace PoolToolCore
