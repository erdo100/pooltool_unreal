// PoolToolCore: trajectory sampling and interpolation (CONTRACT.md 4.3).

#include "PoolToolCore/Sampling.h"

#include <algorithm>

#include "PoolToolCore/Units.h"

namespace PoolToolCore
{
namespace
{

PtVector PositionOf(const Sample& At) noexcept
{
    return PtVector{At.X, At.Y, At.Z};
}

PtQuat RotationOf(const Sample& At) noexcept
{
    return Normalized(PtQuat{At.QW, At.QX, At.QY, At.QZ});
}

PtPose PoseAt(const Sample& At) noexcept
{
    PtPose Pose;
    Pose.Position = PositionOf(At);
    Pose.Rotation = RotationOf(At);
    return Pose;
}

} // namespace

PtPose SampleBall(const BallTrack& Track, double Time) noexcept
{
    const std::vector<Sample>& Samples = Track.Samples;
    if (Samples.empty())
    {
        PtPose Nothing;
        Nothing.Visible = false;
        return Nothing;
    }
    const Sample& First = Samples.front();
    const Sample& Last = Samples.back();
    if (Track.IsAbsent())
    {
        PtPose Pose = PoseAt(First);
        Pose.Visible = false; // gone before the shot started
        return Pose;
    }
    if (!(Time > double(First.T)))
    {
        return PoseAt(First);
    }
    if (Time >= double(Last.T))
    {
        PtPose Pose = PoseAt(Last);
        Pose.Visible = !(Time > double(Last.T) && Track.HiddenAfterEnd());
        return Pose;
    }
    // First.T < Time < Last.T: After is the first sample later than Time, so the one
    // before it is at or before Time and strictly earlier than After (no division by 0).
    const auto After = std::upper_bound(Samples.begin(), Samples.end(), Time,
                                        [](double Value, const Sample& Each) { return Value < double(Each.T); });
    const Sample& B = *After;
    const Sample& A = *(After - 1);
    const double Alpha = (Time - double(A.T)) / (double(B.T) - double(A.T));
    PtPose Pose;
    Pose.Position = Lerp(PositionOf(A), PositionOf(B), Alpha);
    Pose.Rotation = Slerp(RotationOf(A), RotationOf(B), Alpha);
    return Pose;
}

UePose SampleBallUnreal(const BallTrack& Track, double Time) noexcept
{
    const PtPose Native = SampleBall(Track, Time);
    UePose Pose;
    Pose.Location = ToUnrealPosition(Native.Position);
    Pose.Rotation = ToUnrealRotation(Native.Rotation);
    Pose.Visible = Native.Visible;
    return Pose;
}

void SampleAllUnreal(const Trajectory& Frame, double Time, std::vector<UePose>& Out)
{
    Out.resize(Frame.Balls.size());
    for (std::size_t Index = 0; Index < Frame.Balls.size(); ++Index)
    {
        Out[Index] = SampleBallUnreal(Frame.Balls[Index], Time);
    }
}

} // namespace PoolToolCore
