// Core (shared, owner: the integrator).

#include "Core/PtLink.h"

bool FPtShotData::FromHeader(const FPtShotHeader& Header, TConstArrayView<uint8> Frame, FPtShotData& Out, FString& OutError)
{
	Out = FPtShotData();
	TSharedRef<FPtTrajectory> Trajectory = MakeShared<FPtTrajectory>();
	if (!FPtTrajectory::Parse(Frame, *Trajectory, OutError))
	{
		return false;
	}
	Out.Header = Header;
	Out.Trajectory = Trajectory;
	return true;
}

bool FPtShotData::FromShot(const FPtShot& Shot, TConstArrayView<uint8> Frame, FPtShotData& Out, FString& OutError)
{
	if (!FromHeader(Shot.Header, Frame, Out, OutError))
	{
		return false;
	}
	Out.Cue = Shot.Cue;
	Out.Result = Shot.Result;
	Out.bReplay = Shot.bReplay;
	return true;
}
