// Core (shared, owner: the integrator). Written by A4 as a draft, moved here and compiled
// against Unreal 5.8 by B1; tested by the automation tests in Private/Core/Tests.

#include "Core/PtTrajectory.h"

#include <span>

namespace PtTrajectoryDetail
{
	FPtBallPose ToBallPose(const PoolToolCore::UePose& Pose)
	{
		FPtBallPose Result;
		Result.Location = FVector(Pose.Location.X, Pose.Location.Y, Pose.Location.Z);
		Result.Rotation = FQuat(Pose.Rotation.X, Pose.Rotation.Y, Pose.Rotation.Z, Pose.Rotation.W);
		Result.bVisible = Pose.Visible;
		return Result;
	}
}

bool FPtTrajectory::Parse(TConstArrayView<uint8> Bytes, FPtTrajectory& Out, FString& OutError)
{
	Out = FPtTrajectory();
	const std::span<const std::uint8_t> View(Bytes.GetData(), static_cast<std::size_t>(Bytes.Num()));
	PoolToolCore::Result<PoolToolCore::Trajectory> Parsed = PoolToolCore::ParseTrajectoryFrame(View);
	if (!Parsed.Ok())
	{
		OutError = UTF8_TO_TCHAR(Parsed.Error.c_str());
		return false;
	}
	Out.Core = MoveTemp(Parsed.Value);
	Out.BallIds.Reserve(static_cast<int32>(Out.Core.Balls.size()));
	for (const PoolToolCore::BallTrack& Track : Out.Core.Balls)
	{
		Out.BallIds.Add(FString(UTF8_TO_TCHAR(Track.Id.c_str())));
	}
	return true;
}

int32 FPtTrajectory::NumBalls() const
{
	return BallIds.Num();
}

const FString& FPtTrajectory::GetBallId(int32 BallIndex) const
{
	static const FString None;
	return BallIds.IsValidIndex(BallIndex) ? BallIds[BallIndex] : None;
}

int32 FPtTrajectory::FindBall(const FString& BallId) const
{
	return BallIds.IndexOfByKey(BallId);
}

bool FPtTrajectory::IsPocketed(int32 BallIndex) const
{
	return BallIds.IsValidIndex(BallIndex) && Core.Balls[static_cast<std::size_t>(BallIndex)].IsPocketed();
}

bool FPtTrajectory::LeavesTable(int32 BallIndex) const
{
	return BallIds.IsValidIndex(BallIndex) && Core.Balls[static_cast<std::size_t>(BallIndex)].LeavesTable();
}

int32 FPtTrajectory::NumSamples(int32 BallIndex) const
{
	return BallIds.IsValidIndex(BallIndex) ? static_cast<int32>(Core.Balls[static_cast<std::size_t>(BallIndex)].Samples.size()) : 0;
}

double FPtTrajectory::GetEndTime() const
{
	return Core.EndTime();
}

double FPtTrajectory::GetNominalDt() const
{
	return Core.Dt;
}

FPtBallPose FPtTrajectory::Sample(int32 BallIndex, double Time) const
{
	if (!BallIds.IsValidIndex(BallIndex))
	{
		FPtBallPose Missing;
		Missing.bVisible = false;
		return Missing;
	}
	return PtTrajectoryDetail::ToBallPose(PoolToolCore::SampleBallUnreal(Core.Balls[static_cast<std::size_t>(BallIndex)], Time));
}

void FPtTrajectory::SampleAll(double Time, TArray<FPtBallPose>& Out) const
{
	Out.SetNum(BallIds.Num());
	for (int32 BallIndex = 0; BallIndex < BallIds.Num(); ++BallIndex)
	{
		Out[BallIndex] = PtTrajectoryDetail::ToBallPose(PoolToolCore::SampleBallUnreal(Core.Balls[static_cast<std::size_t>(BallIndex)], Time));
	}
}
