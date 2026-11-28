// Owner: C8 (input and stroke). See PtStrokeRecording.h.

#include "Input/PtStrokeRecording.h"

#include "Input/PtInputControls.h"

bool FPtStrokeRecording::KeyTimes(double& OutBackstroke, double& OutApex, double& OutStrike) const
{
	OutBackstroke = OutApex = OutStrike = 0.0;
	if (Positions.Num() == 0)
	{
		return false;
	}
	// The apex is the first highest point; the backswing starts at the first lowest point
	// before it (Python's list.index of max and min).
	int32 ApexIndex = 0;
	for (int32 Index = 1; Index < Positions.Num(); ++Index)
	{
		if (Positions[Index] > Positions[ApexIndex])
		{
			ApexIndex = Index;
		}
	}
	int32 BackstrokeIndex = 0;
	for (int32 Index = 1; Index <= ApexIndex; ++Index)
	{
		if (Positions[Index] < Positions[BackstrokeIndex])
		{
			BackstrokeIndex = Index;
		}
	}
	OutBackstroke = Times[BackstrokeIndex];
	OutApex = Times[ApexIndex];
	OutStrike = Times.Last();
	return true;
}

bool FPtStrokeRecording::IsShot() const
{
	if (Times.Num() < PtInputTuning::StrokeMinSamples)
	{
		return false;
	}
	bool bBackstroke = false;
	for (const double Position : Positions)
	{
		bBackstroke |= Position > 0.0;
	}
	if (!bBackstroke)
	{
		return false;
	}
	double Backstroke = 0.0;
	double Apex = 0.0;
	double Strike = 0.0;
	KeyTimes(Backstroke, Apex, Strike);
	return Strike - Backstroke >= PtInputTuning::StrokeMinSeconds;
}

bool FPtStrokeRecording::V0(double& OutV0) const
{
	OutV0 = 0.0;
	double Backstroke = 0.0;
	double Apex = 0.0;
	double Strike = 0.0;
	if (!KeyTimes(Backstroke, Apex, Strike) || Strike - Apex < PtInputTuning::StrokeV0WindowSeconds)
	{
		return false;
	}
	for (int32 Index = Positions.Num() - 1; Index >= 0; --Index)
	{
		if (Strike - Times[Index] > PtInputTuning::StrokeV0WindowSeconds)
		{
			OutV0 = Positions[Index] / PtInputTuning::StrokeV0WindowSeconds;
			return true;
		}
	}
	return false;
}
