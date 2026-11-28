// Owner: D3 (sounds). See Public/Audio/PtAudioSchedule.h.

#include "Audio/PtAudioSchedule.h"

#include "Core/PtLog.h"

namespace PtAudio
{
	const TCHAR* ToString(EPtSoundKind Kind)
	{
		switch (Kind)
		{
		case EPtSoundKind::CueStrike: return TEXT("CueStrike");
		case EPtSoundKind::BallBall: return TEXT("BallBall");
		case EPtSoundKind::Cushion: return TEXT("Cushion");
		case EPtSoundKind::PocketDrop: return TEXT("PocketDrop");
		case EPtSoundKind::PocketBottom: return TEXT("PocketBottom");
		case EPtSoundKind::ClothLand: return TEXT("ClothLand");
		case EPtSoundKind::RollLoop: return TEXT("RollLoop");
		}
		return TEXT("?");
	}

	FString GetAssetPath(EPtSoundKind Kind)
	{
		return FString::Printf(TEXT("/Game/PoolTool/Audio/SW_%s"), ToString(Kind));
	}
}

namespace
{
	/** Window before an impact over which the speed is taken (seconds before the event). */
	constexpr double PreFrom = 0.020;
	constexpr double PreTo = 0.005;
	/** Window after the strike. */
	constexpr double PostTo = 0.020;

	/** Velocity in m/s over [From, To] (the samples are clamped, so use times inside the shot). */
	FVector BallVelocity(const FPtTrajectory& Trajectory, int32 BallIndex, double From, double To)
	{
		From = FMath::Max(From, 0.0);
		if (To - From < 1e-6)
		{
			return FVector::ZeroVector;
		}
		return (Trajectory.Sample(BallIndex, To).Location - Trajectory.Sample(BallIndex, From).Location) / (To - From) / 100.0;
	}

	/** Velocity just before an event at Time; a strike at 0 has nothing before it: look after. */
	FVector PreVelocity(const FPtTrajectory& Trajectory, int32 BallIndex, double Time)
	{
		if (Time - PreTo <= 1e-6)
		{
			return BallVelocity(Trajectory, BallIndex, Time, Time + PostTo);
		}
		return BallVelocity(Trajectory, BallIndex, Time - PreFrom, Time - PreTo);
	}

	int32 FindBallAgent(const FPtTrajectory& Trajectory, const FPtEvent& Event, int32 Skip, int32& OutAgentIndex)
	{
		for (int32 Index = Skip; Index < Event.Agents.Num(); ++Index)
		{
			if (Event.Agents[Index].Type == TEXT("ball"))
			{
				const int32 BallIndex = Trajectory.FindBall(Event.Agents[Index].Id);
				if (BallIndex != INDEX_NONE)
				{
					OutAgentIndex = Index;
					return BallIndex;
				}
			}
		}
		return INDEX_NONE;
	}

	/** A pitch within +-4 % that depends only on the event's index, so a shot always sounds the same. */
	float PitchFor(int32 EventIndex, EPtSoundKind Kind)
	{
		const uint32 Hash = HashCombineFast(GetTypeHash(EventIndex), GetTypeHash(static_cast<uint8>(Kind)));
		return 1.0f + 0.04f * (static_cast<float>(Hash % 2001) / 1000.0f - 1.0f);
	}
}

float FPtAudioSchedule::VolumeFromSpeed(float Speed, float FullSpeed, float Floor)
{
	const float X = FMath::Clamp(Speed / FullSpeed, 0.0f, 1.0f);
	return Floor + (1.0f - Floor) * FMath::Sqrt(X);
}

float FPtAudioSchedule::BallSpeed(const FPtTrajectory& Trajectory, int32 BallIndex, double From, double To)
{
	return static_cast<float>(BallVelocity(Trajectory, BallIndex, From, To).Size());
}

FPtAudioSchedule FPtAudioSchedule::Build(const FPtShotData& Shot, const FPtAudioThinning& Thinning)
{
	FPtAudioSchedule Schedule;
	if (!Shot.IsValid())
	{
		return Schedule;
	}
	Schedule.Trajectory = Shot.Trajectory;
	const FPtTrajectory& Trajectory = *Shot.Trajectory;

	auto Add = [&](double Time, EPtSoundKind Kind, const FVector& Location, float Volume, float Speed, int32 EventIndex)
	{
		FPtSoundCue& Cue = Schedule.Cues.AddDefaulted_GetRef();
		Cue.Time = Time;
		Cue.Kind = Kind;
		Cue.Location = Location;
		Cue.Volume = FMath::Clamp(Volume, 0.0f, 1.0f);
		Cue.Pitch = PitchFor(EventIndex, Kind);
		Cue.Speed = Speed;
		Cue.EventIndex = EventIndex;
	};

	for (int32 EventIndex = 0; EventIndex < Shot.Header.Events.Num(); ++EventIndex)
	{
		const FPtEvent& Event = Shot.Header.Events[EventIndex];
		const FString& Type = Event.Type;
		int32 AgentIndex = 0;
		const int32 First = FindBallAgent(Trajectory, Event, 0, AgentIndex);
		if (First == INDEX_NONE)
		{
			continue; // no ball involved (none, spinning_stationary of a missing ball, ...)
		}
		const FVector FirstLocation = Trajectory.Sample(First, Event.Time).Location;

		if (Type == TEXT("stick_ball"))
		{
			const float Speed = BallVelocity(Trajectory, First, Event.Time, Event.Time + PostTo).Size();
			++Schedule.Unthinned;
			Add(Event.Time, EPtSoundKind::CueStrike, FirstLocation, VolumeFromSpeed(Speed, 6.0f, 0.3f), Speed, EventIndex);
		}
		else if (Type == TEXT("ball_ball"))
		{
			const int32 Second = FindBallAgent(Trajectory, Event, AgentIndex + 1, AgentIndex);
			if (Second == INDEX_NONE)
			{
				continue;
			}
			const FVector Relative = PreVelocity(Trajectory, First, Event.Time) - PreVelocity(Trajectory, Second, Event.Time);
			const float Speed = Relative.Size();
			++Schedule.Unthinned;
			if (Speed < Thinning.MinBallBallSpeed)
			{
				continue; // balls of a rack resting against each other: no click
			}
			const FVector Middle = 0.5 * (FirstLocation + Trajectory.Sample(Second, Event.Time).Location);
			Add(Event.Time, EPtSoundKind::BallBall, Middle, VolumeFromSpeed(Speed, 3.0f, 0.15f), Speed, EventIndex);
		}
		else if (Type == TEXT("ball_linear_cushion") || Type == TEXT("ball_circular_cushion"))
		{
			const float Speed = PreVelocity(Trajectory, First, Event.Time).Size();
			++Schedule.Unthinned;
			if (Speed < Thinning.MinCushionSpeed)
			{
				continue;
			}
			Add(Event.Time, EPtSoundKind::Cushion, FirstLocation, VolumeFromSpeed(Speed, 3.0f, 0.1f), Speed, EventIndex);
		}
		else if (Type == TEXT("ball_pocket"))
		{
			const float Speed = PreVelocity(Trajectory, First, Event.Time).Size();
			const float Volume = VolumeFromSpeed(Speed, 2.5f, 0.35f);
			Schedule.Unthinned += 2;
			Add(Event.Time, EPtSoundKind::PocketDrop, FirstLocation, Volume, Speed, EventIndex);
			Add(Event.Time + PtAudio::PocketFallSeconds, EPtSoundKind::PocketBottom, FirstLocation, 0.7f * Volume, Speed, EventIndex);
		}
		else if (Type == TEXT("ball_table"))
		{
			const float Speed = PreVelocity(Trajectory, First, Event.Time).Size();
			++Schedule.Unthinned;
			Add(Event.Time, EPtSoundKind::ClothLand, FirstLocation, 0.8f * VolumeFromSpeed(Speed, 2.0f, 0.0f), Speed, EventIndex);
		}
	}
	Schedule.Cues.StableSort([](const FPtSoundCue& A, const FPtSoundCue& B) { return A.Time < B.Time; });
	Thin(Schedule.Cues, Thinning);
	return Schedule;
}

void FPtAudioSchedule::Thin(TArray<FPtSoundCue>& Cues, const FPtAudioThinning& Thinning)
{
	// Merge: a cue of the same kind within MergeSeconds of the last one kept becomes part of it.
	if (Thinning.MergeSeconds > 0.0)
	{
		TArray<FPtSoundCue> Merged;
		Merged.Reserve(Cues.Num());
		TMap<EPtSoundKind, int32> LastOfKind;
		for (const FPtSoundCue& Cue : Cues)
		{
			const int32* Last = LastOfKind.Find(Cue.Kind);
			if (Last != nullptr && Cue.Time - Merged[*Last].Time <= Thinning.MergeSeconds)
			{
				FPtSoundCue& Kept = Merged[*Last];
				if (Cue.Volume > Kept.Volume)
				{
					Kept.Volume = Cue.Volume;
					Kept.Location = Cue.Location;
					Kept.Speed = Cue.Speed;
				}
				continue;
			}
			LastOfKind.Add(Cue.Kind, Merged.Add(Cue));
		}
		Cues = MoveTemp(Merged);
	}
	// Limit: at most MaxPerWindow ball and cushion clicks start within any WindowSeconds.
	if (Thinning.MaxPerWindow > 0 && Thinning.WindowSeconds > 0.0)
	{
		TArray<FPtSoundCue> Limited;
		Limited.Reserve(Cues.Num());
		TArray<double> Started; // times of the clicks kept, in order
		int32 First = 0;
		for (const FPtSoundCue& Cue : Cues)
		{
			const bool bClick = Cue.Kind == EPtSoundKind::BallBall || Cue.Kind == EPtSoundKind::Cushion;
			if (bClick)
			{
				while (First < Started.Num() && Started[First] <= Cue.Time - Thinning.WindowSeconds)
				{
					++First;
				}
				if (Started.Num() - First >= Thinning.MaxPerWindow)
				{
					continue;
				}
				Started.Add(Cue.Time);
			}
			Limited.Add(Cue);
		}
		Cues = MoveTemp(Limited);
	}
}

FPtAudioSchedule::EAdvance FPtAudioSchedule::Advance(
	FPtAudioCursor& Cursor, double Now, double MaxStep, TArray<int32>& OutFired, double StartWindow) const
{
	OutFired.Reset();
	if (Now < Cursor.Time || Now - Cursor.Time > MaxStep)
	{
		if (Now > StartWindow)
		{
			Cursor.Time = Now;
			return EAdvance::Jumped;
		}
		Cursor.Reset(); // landed at the start: the strike belongs to this pass
	}
	const double Step = Now - Cursor.Time;
	if (Step <= 0.0)
	{
		return EAdvance::Idle;
	}
	for (int32 Index = 0; Index < Cues.Num(); ++Index)
	{
		const double Time = Cues[Index].Time;
		if (Time > Now)
		{
			break;
		}
		if (Time > Cursor.Time)
		{
			OutFired.Add(Index);
		}
	}
	Cursor.Time = Now;
	return EAdvance::Played;
}

float FPtAudioSchedule::RollLevel(const FPtTrajectory& Trajectory, double Time, FVector& OutLocation, float& OutPitch)
{
	constexpr double Half = 0.01;
	const double From = FMath::Max(Time - Half, 0.0);
	const double To = Time + Half;
	float Sum = 0.0f;
	float Fastest = 0.0f;
	OutLocation = FVector::ZeroVector;
	for (int32 BallIndex = 0; BallIndex < Trajectory.NumBalls(); ++BallIndex)
	{
		const FPtBallPose Now = Trajectory.Sample(BallIndex, Time);
		if (!Now.bVisible)
		{
			continue;
		}
		FVector Velocity = BallVelocity(Trajectory, BallIndex, From, To);
		Velocity.Z = 0.0; // a ball falling into a pocket does not roll
		const float Speed = static_cast<float>(Velocity.Size());
		if (Speed < 0.03f)
		{
			continue;
		}
		Sum += FMath::Min(Speed, 1.5f);
		if (Speed > Fastest)
		{
			Fastest = Speed;
			OutLocation = Now.Location;
		}
	}
	OutPitch = 0.85f + 0.3f * FMath::Clamp(Fastest / 2.0f, 0.0f, 1.0f);
	return FMath::Clamp(Sum / 1.5f, 0.0f, 1.0f);
}
