// Playback tests (owner: C2). The player on real actors in FPtTestWorld:
//
//   PoolToolUE.Playback.Golden          every golden shot played with Play on the table
//                                       subsystem's balls, every expected pose of
//                                       .expected.json reached by Seek, with the start
//                                       rotation identity and random
//   PoolToolUE.Playback.GoldenParallel  all golden shots at once with PlayMany
//   PoolToolUE.Playback.Ticking         playing by world ticks at two speeds: time, poses,
//                                       the end, flagged balls hidden, OnFinished once
//   PoolToolUE.Playback.Controls        pause, speed, seek, rewind, stop, auto-advance,
//                                       missing and destroyed actors, a shot of length 0,
//                                       a listener that plays the next shot
//   PoolToolUE.Playback.TickCost        the cost of one tick that moves 16 balls
//
// Tolerances are the fixtures' own: 0.01 cm per axis, 1 - |dot| <= 1e-4.

#include "Core/Tests/PtTestUtils.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/PrimitiveComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/PtLog.h"
#include "Core/PtUnits.h"
#include "Dom/JsonObject.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HAL/PlatformTime.h"
#include "Math/RandomStream.h"
#include "Mock/PtMockLink.h"
#include "Playback/PtPlaybackSubsystem.h"
#include "Table/PtBallActor.h"
#include "Table/PtTableSubsystem.h"

#include <limits>
#include <string>

namespace PtPlaybackTestDetail
{
	/** One entry of a ball's at_time list in .expected.json (Unreal's frame). */
	struct FExpectedPose
	{
		double Time = 0.0;
		bool bVisible = true;
		FVector Location = FVector::ZeroVector;
		/** Relative to the ball's rotation at shot start. */
		FQuat Rotation = FQuat::Identity;
	};

	struct FExpectedBall
	{
		FString Id;
		int32 Flags = 0;
		TArray<FExpectedPose> At;
	};

	/** A golden shot with what playback must show. */
	struct FGolden
	{
		FString Name;
		FPtShotData Shot;
		double EndTime = 0.0;
		double TolCm = 0.01;
		double TolRotation = 1e-4;
		TArray<FExpectedBall> Balls;
	};

	bool ReadNumbers(const TSharedPtr<FJsonObject>& Json, const TCHAR* Name, int32 Count, double* Out)
	{
		const TArray<TSharedPtr<FJsonValue>>* Items = nullptr;
		if (!Json.IsValid() || !Json->TryGetArrayField(Name, Items) || Items->Num() != Count)
		{
			return false;
		}
		for (int32 Index = 0; Index < Count; ++Index)
		{
			Out[Index] = (*Items)[Index]->AsNumber();
		}
		return true;
	}

	bool LoadGolden(const FString& Name, FGolden& Out, FString& OutError)
	{
		Out = FGolden();
		Out.Name = Name;
		if (!FPtMockLink::LoadFixtureShot(Name, Out.Shot, OutError))
		{
			return false;
		}
		FString Text;
		if (!PtTest::ReadText(PtTest::FixtureDir() + Name + TEXT(".expected.json"), Text))
		{
			OutError = Name + TEXT(".expected.json not found");
			return false;
		}
		const TSharedPtr<FJsonValue> Value = PtTest::ParseJson(Text);
		if (!Value.IsValid() || Value->Type != EJson::Object)
		{
			OutError = Name + TEXT(".expected.json is not an object");
			return false;
		}
		const TSharedPtr<FJsonObject> Root = Value->AsObject();
		Out.EndTime = Root->GetNumberField(TEXT("t_end"));
		const TSharedPtr<FJsonObject> Tolerance = Root->GetObjectField(TEXT("tolerance"));
		Out.TolCm = Tolerance->GetNumberField(TEXT("position_cm"));
		Out.TolRotation = Tolerance->GetNumberField(TEXT("rotation"));
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Entry : Root->GetObjectField(TEXT("balls"))->Values)
		{
			const TSharedPtr<FJsonObject> Ball = Entry.Value->AsObject();
			FExpectedBall& Expected = Out.Balls.AddDefaulted_GetRef();
			Expected.Id = Entry.Key;
			Expected.Flags = static_cast<int32>(Ball->GetNumberField(TEXT("flags")));
			for (const TSharedPtr<FJsonValue>& AtValue : Ball->GetArrayField(TEXT("at_time")))
			{
				const TSharedPtr<FJsonObject> At = AtValue->AsObject();
				const TSharedPtr<FJsonObject> Unreal = At->GetObjectField(TEXT("unreal"));
				double Location[3];
				double Quat[4];
				if (!ReadNumbers(Unreal, TEXT("position_cm"), 3, Location) || !ReadNumbers(Unreal, TEXT("quat_xyzw"), 4, Quat))
				{
					OutError = FString::Printf(TEXT("%s %s: bad at_time entry"), *Name, *Entry.Key);
					return false;
				}
				FExpectedPose& Pose = Expected.At.AddDefaulted_GetRef();
				Pose.Time = At->GetNumberField(TEXT("t"));
				Pose.bVisible = At->GetBoolField(TEXT("visible"));
				Pose.Location = FVector(Location[0], Location[1], Location[2]);
				Pose.Rotation = FQuat(Quat[0], Quat[1], Quat[2], Quat[3]);
			}
		}
		return true;
	}

	/** Every golden shot; a missing or unreadable one fails the test. */
	TArray<FGolden> LoadAllGolden(FAutomationTestBase& Test)
	{
		TArray<FGolden> Result;
		const TArray<FString> Names = PtTest::GoldenShotNames();
		Test.TestTrue(TEXT("at least five golden shots in ") + PtTest::FixtureDir(), Names.Num() >= 5);
		for (const FString& Name : Names)
		{
			FGolden Golden;
			FString Error;
			const bool bLoaded = LoadGolden(Name, Golden, Error);
			if (Test.TestTrue(Name + TEXT(": loaded ") + Error, bLoaded))
			{
				Result.Add(MoveTemp(Golden));
			}
		}
		return Result;
	}

	/** A plain actor with a scene root (no mesh), for PlayMany. */
	AActor* SpawnPlainActor(UWorld* World)
	{
		AActor* Actor = World->SpawnActor<AActor>();
		if (Actor != nullptr)
		{
			USceneComponent* Root = NewObject<USceneComponent>(Actor, TEXT("Root"));
			Root->SetMobility(EComponentMobility::Movable);
			Actor->SetRootComponent(Root);
			Root->RegisterComponent();
		}
		return Actor;
	}

	/**
	 * Whether the actor is drawn: not hidden itself, and (if it has primitives) at least one
	 * of them visible, so the check holds however C3's SetOnTable hides a ball.
	 */
	bool IsShown(const AActor* Actor)
	{
		if (Actor == nullptr || Actor->IsHidden())
		{
			return false;
		}
		TInlineComponentArray<UPrimitiveComponent*> Primitives(Actor);
		if (Primitives.Num() == 0)
		{
			return true;
		}
		for (const UPrimitiveComponent* Primitive : Primitives)
		{
			if (Primitive != nullptr && Primitive->IsVisible())
			{
				return true;
			}
		}
		return false;
	}

	/** The actor against an expected pose; world rotation = expected relative rotation * Start (CONTRACT 4.4). */
	bool CheckPose(FAutomationTestBase& Test, const FString& What, const AActor* Actor, const FExpectedPose& Expected, const FQuat& Start,
		double TolCm, double TolRotation)
	{
		const FVector Location = Actor->GetActorLocation();
		const FVector Delta = (Location - Expected.Location).GetAbs();
		const bool bLocation = Delta.X <= TolCm && Delta.Y <= TolCm && Delta.Z <= TolCm;
		const FQuat World = Expected.Rotation * Start;
		const FQuat Got = Actor->GetActorQuat();
		const double Off = 1.0 - FMath::Abs(Got.X * World.X + Got.Y * World.Y + Got.Z * World.Z + Got.W * World.W);
		const bool bRotation = Off <= TolRotation;
		const bool bVisible = IsShown(Actor) == Expected.bVisible;
		if (bLocation && bRotation && bVisible)
		{
			return true;
		}
		Test.AddError(FString::Printf(TEXT("%s at t=%.6f: location off by (%.3g, %.3g, %.3g) cm, rotation 1-|dot| %.3g, shown %d expected %d"),
			*What, Expected.Time, Delta.X, Delta.Y, Delta.Z, Off, IsShown(Actor) ? 1 : 0, Expected.bVisible ? 1 : 0));
		return false;
	}

	/** Put every ball of the shot on the table subsystem (group 0) at its first sample. */
	void SyncShotBalls(UPtTableSubsystem* Tables, const FPtTrajectory& Trajectory)
	{
		TArray<FPtBall> Balls;
		for (int32 BallIndex = 0; BallIndex < Trajectory.NumBalls(); ++BallIndex)
		{
			const PoolToolCore::Sample& First = Trajectory.GetCore().Balls[static_cast<std::size_t>(BallIndex)].Samples.front();
			FPtBall& Ball = Balls.AddDefaulted_GetRef();
			Ball.Id = Trajectory.GetBallId(BallIndex);
			Ball.Pos = PoolToolCore::PtVector{First.X, First.Y, First.Z};
			Ball.Radius = 0.028575;
			Ball.bOnTable = true;
		}
		Tables->SyncBalls(Balls);
	}

	/**
	 * A synthetic trajectory: NumBalls balls on circles, each rolling about a tilted axis,
	 * NumSamples samples Spacing seconds apart (0: all at t = 0, a shot standing still);
	 * FlaggedBall (if >= 0) gets the POCKETED flag.
	 */
	TSharedPtr<const FPtTrajectory> MakeTrajectory(int32 NumBalls, int32 NumSamples, double Spacing, int32 FlaggedBall = INDEX_NONE)
	{
		PoolToolCore::Trajectory Core;
		Core.Dt = 0.01f;
		for (int32 Ball = 0; Ball < NumBalls; ++Ball)
		{
			PoolToolCore::BallTrack Track;
			Track.Id = "b" + std::to_string(Ball);
			Track.Flags = Ball == FlaggedBall ? PoolToolCore::BallFlag::Pocketed : 0u;
			const double Phase = 2.0 * UE_DOUBLE_PI * Ball / FMath::Max(NumBalls, 1);
			for (int32 Index = 0; Index < NumSamples; ++Index)
			{
				const double T = Index * Spacing;
				const double Angle = 4.0 * T;
				PoolToolCore::Sample Sample;
				Sample.T = static_cast<float>(T);
				Sample.X = static_cast<float>(0.635 + 0.4 * FMath::Cos(Phase + 0.7 * T));
				Sample.Y = static_cast<float>(1.27 + 0.4 * FMath::Sin(Phase + 0.7 * T));
				Sample.Z = 0.028575f;
				Sample.QW = static_cast<float>(FMath::Cos(0.5 * Angle));
				Sample.QX = static_cast<float>(0.6 * FMath::Sin(0.5 * Angle));
				Sample.QY = static_cast<float>(0.8 * FMath::Sin(0.5 * Angle));
				Sample.QZ = 0.0f;
				Track.Samples.push_back(Sample);
			}
			Core.Balls.push_back(MoveTemp(Track));
		}
		const PoolToolCore::Result<std::vector<std::uint8_t>> Encoded = PoolToolCore::EncodeTrajectoryFrame(Core);
		if (!Encoded.Ok())
		{
			return nullptr;
		}
		const TArray<uint8> Bytes(Encoded.Value.data(), static_cast<int32>(Encoded.Value.size()));
		TSharedPtr<FPtTrajectory> Trajectory = MakeShared<FPtTrajectory>();
		FString Error;
		if (!FPtTrajectory::Parse(Bytes, *Trajectory, Error))
		{
			return nullptr;
		}
		return Trajectory;
	}

	/** Seconds per tick, sorted, as mean / median / p99 / max in microseconds. */
	FString Summarize(TArray<double> Seconds, double& OutMeanMicroseconds)
	{
		Seconds.Sort();
		double Sum = 0.0;
		for (double Each : Seconds)
		{
			Sum += Each;
		}
		const int32 N = Seconds.Num();
		OutMeanMicroseconds = N > 0 ? 1e6 * Sum / N : 0.0;
		if (N == 0)
		{
			return TEXT("no ticks");
		}
		return FString::Printf(TEXT("mean %.1f us, median %.1f us, p99 %.1f us, max %.1f us over %d ticks"), OutMeanMicroseconds,
			1e6 * Seconds[N / 2], 1e6 * Seconds[FMath::Min(N - 1, (N * 99) / 100)], 1e6 * Seconds.Last(), N);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtPlaybackGoldenTest, "PoolToolUE.Playback.Golden", PtTestFlags)

bool FPtPlaybackGoldenTest::RunTest(const FString& Parameters)
{
	using namespace PtPlaybackTestDetail;
	const TArray<FGolden> Goldens = LoadAllGolden(*this);
	FRandomStream Random(20261128);
	int32 PosesChecked = 0;
	for (const FGolden& Golden : Goldens)
	{
		const FPtTrajectory& Trajectory = *Golden.Shot.Trajectory;
		// Pass 0: the balls start unrotated (the fixtures' own frame); pass 1: each ball
		// starts with a random rotation, which the trajectory's rotation is applied after.
		for (int32 Pass = 0; Pass < 2; ++Pass)
		{
			const FString Prefix = FString::Printf(TEXT("%s (%s start)"), *Golden.Name, Pass == 0 ? TEXT("identity") : TEXT("random"));
			FPtTestWorld TestWorld;
			UPtTableSubsystem* Tables = TestWorld.Get()->GetSubsystem<UPtTableSubsystem>();
			UPtPlaybackSubsystem* Playback = TestWorld.Get()->GetSubsystem<UPtPlaybackSubsystem>();
			SyncShotBalls(Tables, Trajectory);
			TMap<FString, FQuat> Starts;
			for (const FExpectedBall& Ball : Golden.Balls)
			{
				FQuat Start = FQuat::Identity;
				if (Pass == 1)
				{
					Start = FQuat(Random.GetUnitVector(), Random.FRandRange(-UE_DOUBLE_PI, UE_DOUBLE_PI));
				}
				if (APtBallActor* Actor = Tables->FindBall(Ball.Id))
				{
					Actor->SetActorRotation(Start);
					Starts.Add(Ball.Id, Actor->GetActorQuat());
				}
			}

			Playback->Play(Golden.Shot);
			TestEqual(Prefix + TEXT(": every ball bound"), Playback->GetNumBoundBalls(), Trajectory.NumBalls());
			TestNearlyEqual(Prefix + TEXT(": end time is t_end"), Playback->GetEndTime(), Golden.EndTime, 1e-9);
			TestTrue(Prefix + TEXT(": end at or after the shot's duration"), Playback->GetEndTime() >= Golden.Shot.Header.Duration - 1e-6);
			TestTrue(Prefix + TEXT(": playing from 0"), Playback->IsPlaying() && Playback->GetTime() == 0.0);

			for (const FExpectedBall& Ball : Golden.Balls)
			{
				const APtBallActor* Actor = Tables->FindBall(Ball.Id);
				if (!TestNotNull(Prefix + TEXT(" ") + Ball.Id + TEXT(": actor"), Actor))
				{
					continue;
				}
				for (const FExpectedPose& Expected : Ball.At)
				{
					Playback->Seek(Expected.Time);
					TestNearlyEqual(FString::Printf(TEXT("%s: time after Seek(%.6f)"), *Prefix, Expected.Time), Playback->GetTime(),
						FMath::Min(Expected.Time, Golden.EndTime), 1e-12);
					if (CheckPose(*this, Prefix + TEXT(" ") + Ball.Id, Actor, Expected, Starts.FindRef(Ball.Id), Golden.TolCm, Golden.TolRotation))
					{
						++PosesChecked;
					}
				}
			}

			// Rewind brings every ball back to its first pose, shown, at its start rotation.
			Playback->Rewind();
			for (const FExpectedBall& Ball : Golden.Balls)
			{
				if (const APtBallActor* Actor = Tables->FindBall(Ball.Id); Actor != nullptr && Ball.At.Num() > 0 && Ball.At[0].Time == 0.0)
				{
					CheckPose(*this, Prefix + TEXT(" ") + Ball.Id + TEXT(" after Rewind"), Actor, Ball.At[0], Starts.FindRef(Ball.Id), Golden.TolCm,
						Golden.TolRotation);
					TestTrue(Prefix + TEXT(" ") + Ball.Id + TEXT(": start rotation kept"),
						Actor->GetActorQuat().AngularDistance(Starts.FindRef(Ball.Id)) < 1e-3);
				}
			}
			Tables->ClearTable();
		}
	}
	AddInfo(FString::Printf(TEXT("%d golden shots, %d actor poses compared"), Goldens.Num(), PosesChecked));
	TestTrue(TEXT("poses were compared"), PosesChecked > 200);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtPlaybackGoldenParallelTest, "PoolToolUE.Playback.GoldenParallel", PtTestFlags)

bool FPtPlaybackGoldenParallelTest::RunTest(const FString& Parameters)
{
	using namespace PtPlaybackTestDetail;
	const TArray<FGolden> Goldens = LoadAllGolden(*this);
	FPtTestWorld TestWorld;
	UWorld* World = TestWorld.Get();
	UPtPlaybackSubsystem* Playback = World->GetSubsystem<UPtPlaybackSubsystem>();

	// One item per golden shot, each on its own plain actors (the viewer's parallel mode).
	TArray<FPtPlaybackItem> Items;
	TArray<TMap<FString, AActor*>> Actors;
	double EndTime = 0.0;
	int32 NumBalls = 0;
	for (const FGolden& Golden : Goldens)
	{
		FPtPlaybackItem& Item = Items.AddDefaulted_GetRef();
		TMap<FString, AActor*>& Own = Actors.AddDefaulted_GetRef();
		Item.Trajectory = Golden.Shot.Trajectory;
		for (int32 BallIndex = 0; BallIndex < Golden.Shot.Trajectory->NumBalls(); ++BallIndex)
		{
			AActor* Actor = SpawnPlainActor(World);
			if (TestNotNull(TEXT("plain actor"), Actor))
			{
				Item.BallActors.Add(Golden.Shot.Trajectory->GetBallId(BallIndex), Actor);
				Own.Add(Golden.Shot.Trajectory->GetBallId(BallIndex), Actor);
				++NumBalls;
			}
		}
		EndTime = FMath::Max(EndTime, Golden.EndTime);
	}
	Playback->PlayMany(Items);
	TestEqual(TEXT("every ball of every shot bound"), Playback->GetNumBoundBalls(), NumBalls);
	TestNearlyEqual(TEXT("end time is the latest t_end"), Playback->GetEndTime(), EndTime, 1e-9);

	int32 PosesChecked = 0;
	for (int32 Shot = 0; Shot < Goldens.Num(); ++Shot)
	{
		const FGolden& Golden = Goldens[Shot];
		for (const FExpectedBall& Ball : Golden.Balls)
		{
			const AActor* Actor = Actors[Shot].FindRef(Ball.Id);
			if (!TestNotNull(Golden.Name + TEXT(" ") + Ball.Id + TEXT(": actor"), Actor))
			{
				continue;
			}
			for (const FExpectedPose& Expected : Ball.At)
			{
				// One clock for all shots: a shot that ended earlier holds its last poses
				// (and hides its flagged balls) while the others go on.
				Playback->Seek(Expected.Time);
				if (CheckPose(*this, TEXT("parallel ") + Golden.Name + TEXT(" ") + Ball.Id, Actor, Expected, FQuat::Identity, Golden.TolCm,
					Golden.TolRotation))
				{
					++PosesChecked;
				}
			}
		}
	}
	AddInfo(FString::Printf(TEXT("%d golden shots in parallel, %d actor poses compared"), Goldens.Num(), PosesChecked));
	TestTrue(TEXT("poses were compared"), PosesChecked > 100);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtPlaybackTickingTest, "PoolToolUE.Playback.Ticking", PtTestFlags)

bool FPtPlaybackTickingTest::RunTest(const FString& Parameters)
{
	using namespace PtPlaybackTestDetail;
	const TArray<FGolden> Goldens = LoadAllGolden(*this);
	const float Dt = 1.0f / 60.0f;
	for (const FGolden& Golden : Goldens)
	{
		const FPtTrajectory& Trajectory = *Golden.Shot.Trajectory;
		for (const double Speed : {1.0, 2.5})
		{
			const FString Prefix = FString::Printf(TEXT("%s at speed %.1f"), *Golden.Name, Speed);
			FPtTestWorld TestWorld;
			UPtTableSubsystem* Tables = TestWorld.Get()->GetSubsystem<UPtTableSubsystem>();
			UPtPlaybackSubsystem* Playback = TestWorld.Get()->GetSubsystem<UPtPlaybackSubsystem>();
			SyncShotBalls(Tables, Trajectory);
			TArray<FQuat> Starts;
			for (int32 BallIndex = 0; BallIndex < Trajectory.NumBalls(); ++BallIndex)
			{
				const APtBallActor* Actor = Tables->FindBall(Trajectory.GetBallId(BallIndex));
				Starts.Add(Actor != nullptr ? Actor->GetActorQuat() : FQuat::Identity);
			}
			int32 Finished = 0;
			Playback->OnFinished.AddLambda([&Finished]() { ++Finished; });
			Playback->SetSpeed(Speed);
			Playback->Play(Golden.Shot);

			// Tick the world; every tick moves time by Dt * Speed and the balls to their poses.
			const int32 ExpectedTicks = FMath::CeilToInt32(Golden.EndTime / (static_cast<double>(Dt) * Speed));
			int32 Ticks = 0;
			int32 Mismatches = 0;
			double MaxLocationOff = 0.0;
			double MaxRotationOff = 0.0;
			while (!Playback->IsFinished() && Ticks < ExpectedTicks + 5)
			{
				const double Before = Playback->GetTime();
				TestWorld.Tick(Dt);
				++Ticks;
				const double Now = Playback->GetTime();
				if (FMath::Abs(Now - FMath::Min(Before + static_cast<double>(Dt) * Speed, Golden.EndTime)) > 1e-9)
				{
					AddError(FString::Printf(TEXT("%s: tick %d moved time from %.6f to %.6f"), *Prefix, Ticks, Before, Now));
				}
				if (Now >= Golden.EndTime)
				{
					break;
				}
				TestEqual(Prefix + TEXT(": no OnFinished before the end"), Finished, 0);
				for (int32 BallIndex = 0; BallIndex < Trajectory.NumBalls(); ++BallIndex)
				{
					const APtBallActor* Actor = Tables->FindBall(Trajectory.GetBallId(BallIndex));
					const FPtBallPose Pose = Trajectory.Sample(BallIndex, Now);
					if (Actor == nullptr)
					{
						++Mismatches;
						continue;
					}
					const double LocationOff = (Actor->GetActorLocation() - Pose.Location).GetAbsMax();
					const FQuat World = Pose.Rotation * Starts[BallIndex];
					const FQuat Got = Actor->GetActorQuat();
					const double RotationOff = 1.0 - FMath::Abs(Got.X * World.X + Got.Y * World.Y + Got.Z * World.Z + Got.W * World.W);
					MaxLocationOff = FMath::Max(MaxLocationOff, LocationOff);
					MaxRotationOff = FMath::Max(MaxRotationOff, RotationOff);
					// USceneComponent skips a move smaller than UE_KINDA_SMALL_NUMBER per component
					// (1e-4 cm, 1e-4 of a quaternion component; FVector/FQuat::Equals in
					// InternalSetWorldLocationAndRotation), so a ball that creeps may lag by that.
					if (LocationOff > UE_KINDA_SMALL_NUMBER || RotationOff > 1e-8 || IsShown(Actor) != Pose.bVisible)
					{
						if (Mismatches++ < 3)
						{
							AddError(FString::Printf(TEXT("%s: %s at t=%.6f: location off by %.3g cm, rotation 1-|dot| %.3g, shown %d expected %d"), *Prefix,
								*Trajectory.GetBallId(BallIndex), Now, LocationOff, RotationOff, IsShown(Actor) ? 1 : 0, Pose.bVisible ? 1 : 0));
						}
					}
				}
			}
			TestEqual(Prefix + TEXT(": actors at the trajectory's poses on every tick"), Mismatches, 0);
			AddInfo(FString::Printf(TEXT("%s: %d ticks, actors off the trajectory by at most %.3g cm and 1-|dot| %.3g"), *Prefix, Ticks,
				MaxLocationOff, MaxRotationOff));
			TestEqual(Prefix + TEXT(": ticks to the end"), Ticks, ExpectedTicks);
			TestTrue(Prefix + TEXT(": finished at the end"), Playback->IsFinished() && !Playback->IsPlaying());
			TestNearlyEqual(Prefix + TEXT(": time stops at the end"), Playback->GetTime(), Golden.EndTime, 1e-12);
			TestEqual(Prefix + TEXT(": OnFinished once"), Finished, 1);

			// After the end every ball holds its last pose and flagged balls are hidden:
			// the .expected.json entries after t_end.
			for (const FExpectedBall& Ball : Golden.Balls)
			{
				const APtBallActor* Actor = Tables->FindBall(Ball.Id);
				const int32 BallIndex = Trajectory.FindBall(Ball.Id);
				for (const FExpectedPose& Expected : Ball.At)
				{
					if (Actor != nullptr && Starts.IsValidIndex(BallIndex) && Expected.Time > Golden.EndTime)
					{
						CheckPose(*this, Prefix + TEXT(" ") + Ball.Id + TEXT(" at the end"), Actor, Expected, Starts[BallIndex], Golden.TolCm,
							Golden.TolRotation);
						break;
					}
				}
			}
			for (int32 Extra = 0; Extra < 10; ++Extra)
			{
				TestWorld.Tick(Dt);
			}
			TestNearlyEqual(Prefix + TEXT(": time stays at the end"), Playback->GetTime(), Golden.EndTime, 1e-12);
			TestEqual(Prefix + TEXT(": OnFinished still once"), Finished, 1);
			Tables->ClearTable();
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtPlaybackControlsTest, "PoolToolUE.Playback.Controls", PtTestFlags)

bool FPtPlaybackControlsTest::RunTest(const FString& Parameters)
{
	using namespace PtPlaybackTestDetail;
	FGolden Golden;
	FString Error;
	if (!TestTrue(TEXT("pool_pot ") + Error, LoadGolden(TEXT("pool_pot"), Golden, Error)))
	{
		return false;
	}
	const FPtTrajectory& Trajectory = *Golden.Shot.Trajectory;
	FPtTestWorld TestWorld;
	UWorld* World = TestWorld.Get();
	UPtTableSubsystem* Tables = World->GetSubsystem<UPtTableSubsystem>();
	UPtPlaybackSubsystem* Playback = World->GetSubsystem<UPtPlaybackSubsystem>();
	int32 Finished = 0;
	Playback->OnFinished.AddLambda([&Finished]() { ++Finished; });

	// Nothing loaded.
	TestFalse(TEXT("no shot"), Playback->HasShot());
	TestFalse(TEXT("not playing"), Playback->IsPlaying());
	TestFalse(TEXT("not finished"), Playback->IsFinished());
	TestEqual(TEXT("end 0"), Playback->GetEndTime(), 0.0);
	Playback->Seek(1.0);
	TestEqual(TEXT("seek without a shot stays at 0"), Playback->GetTime(), 0.0);
	TestWorld.Tick(0.1f);
	TestEqual(TEXT("no OnFinished without a shot"), Finished, 0);

	SyncShotBalls(Tables, Trajectory);
	APtBallActor* Cue = Tables->FindBall(TEXT("cue"));
	APtBallActor* One = Tables->FindBall(TEXT("1"));
	if (!TestTrue(TEXT("balls"), Cue != nullptr && One != nullptr))
	{
		return false;
	}
	const int32 CueIndex = Trajectory.FindBall(TEXT("cue"));
	const int32 OneIndex = Trajectory.FindBall(TEXT("1"));
	const double OneLast = Trajectory.GetCore().Balls[static_cast<std::size_t>(OneIndex)].EndTime();
	auto CueAt = [&Trajectory, CueIndex](double T) { return Trajectory.Sample(CueIndex, T).Location; };

	// Play, speed.
	Playback->Play(Golden.Shot);
	TestTrue(TEXT("loaded and playing"), Playback->HasShot() && Playback->IsPlaying() && !Playback->IsPaused() && !Playback->IsFinished());
	TestTrue(TEXT("auto-advance by default"), Playback->IsAutoAdvance());
	TestEqual(TEXT("one item"), Playback->GetItems().Num(), 1);
	AddExpectedMessagePlain(TEXT("[Playback] SetSpeed("), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 3);
	Playback->SetSpeed(0.0);
	Playback->SetSpeed(-1.0);
	Playback->SetSpeed(std::numeric_limits<double>::quiet_NaN());
	TestEqual(TEXT("speed must stay > 0"), Playback->GetSpeed(), 1.0);
	Playback->SetSpeed(2.0);
	TestEqual(TEXT("speed 2"), Playback->GetSpeed(), 2.0);
	TestWorld.Tick(0.1f);
	TestNearlyEqual(TEXT("0.1 s at speed 2"), Playback->GetTime(), 0.2, 1e-6);
	TestTrue(TEXT("cue moved"), Cue->GetActorLocation().Equals(CueAt(Playback->GetTime()), UE_KINDA_SMALL_NUMBER));

	// Pause.
	Playback->SetPaused(true);
	TestTrue(TEXT("paused"), Playback->IsPaused() && !Playback->IsPlaying() && Playback->HasShot());
	TestWorld.Tick(0.1f);
	TestNearlyEqual(TEXT("paused: time stands"), Playback->GetTime(), 0.2, 1e-6);
	Playback->SetPaused(false);
	TestWorld.Tick(0.05f);
	TestNearlyEqual(TEXT("resumed"), Playback->GetTime(), 0.3, 1e-6);
	Playback->SetSpeed(1.0);

	// Auto-advance off: only Seek moves time (frame export).
	Playback->SetAutoAdvance(false);
	TestWorld.Tick(0.1f);
	TestNearlyEqual(TEXT("no auto-advance: time stands"), Playback->GetTime(), 0.3, 1e-6);
	TestTrue(TEXT("still counts as playing"), Playback->IsPlaying());
	Playback->Seek(0.5);
	TestEqual(TEXT("seek 0.5"), Playback->GetTime(), 0.5);
	TestTrue(TEXT("seek applies at once"), Cue->GetActorLocation().Equals(CueAt(0.5), UE_KINDA_SMALL_NUMBER));
	TestFalse(TEXT("ball 1 hidden after its last sample"), IsShown(One));
	Playback->Seek(OneLast);
	TestTrue(TEXT("ball 1 shown at exactly its last sample"), IsShown(One));
	Playback->SetAutoAdvance(true);

	// Seek clamps; reaching the end by Seek fires OnFinished once.
	Playback->Seek(-1.0);
	TestEqual(TEXT("seek below 0"), Playback->GetTime(), 0.0);
	TestTrue(TEXT("ball 1 back on the table"), IsShown(One));
	Playback->Seek(100.0);
	TestEqual(TEXT("seek past the end"), Playback->GetTime(), Playback->GetEndTime());
	TestTrue(TEXT("finished"), Playback->IsFinished() && !Playback->IsPlaying());
	TestEqual(TEXT("OnFinished from Seek"), Finished, 1);
	Playback->Seek(Playback->GetEndTime());
	TestEqual(TEXT("OnFinished once per Play"), Finished, 1);
	AddExpectedMessagePlain(TEXT("[Playback] Seek(NaN) ignored"), ELogVerbosity::Warning);
	Playback->Seek(std::numeric_limits<double>::quiet_NaN());
	TestEqual(TEXT("NaN ignored"), Playback->GetTime(), Playback->GetEndTime());

	// Rewind and play to the end again: time and balls come back, OnFinished does not.
	Playback->Rewind();
	TestEqual(TEXT("rewound"), Playback->GetTime(), 0.0);
	TestTrue(TEXT("rewound: playing"), Playback->IsPlaying() && !Playback->IsFinished());
	TestTrue(TEXT("rewound: cue at its start"), Cue->GetActorLocation().Equals(CueAt(0.0), UE_KINDA_SMALL_NUMBER));
	TestTrue(TEXT("rewound: ball 1 shown"), IsShown(One));
	for (int32 Tick = 0; Tick < 400 && !Playback->IsFinished(); ++Tick)
	{
		TestWorld.Tick(1.0f / 60.0f);
	}
	TestTrue(TEXT("played to the end again"), Playback->IsFinished());
	TestEqual(TEXT("no second OnFinished without a new Play"), Finished, 1);

	// A new Play re-arms OnFinished.
	Playback->Play(Golden.Shot);
	TestEqual(TEXT("new Play: time 0"), Playback->GetTime(), 0.0);
	Playback->Seek(Playback->GetEndTime());
	TestEqual(TEXT("OnFinished again after a new Play"), Finished, 2);

	// Playing the loaded items again through their own array.
	Playback->PlayMany(Playback->GetItems());
	TestTrue(TEXT("PlayMany(GetItems()) restarts the same shot"),
		Playback->HasShot() && Playback->GetTime() == 0.0 && Playback->GetNumBoundBalls() == 2 && IsShown(One));
	Playback->Seek(Playback->GetEndTime());
	TestEqual(TEXT("OnFinished after PlayMany(GetItems())"), Finished, 3);

	// Stop: the shot is forgotten, the balls stay.
	Playback->Play(Golden.Shot);
	Playback->Seek(1.0);
	const FVector CueBeforeStop = Cue->GetActorLocation();
	Playback->Stop();
	TestFalse(TEXT("stopped: no shot"), Playback->HasShot() || Playback->IsPlaying() || Playback->IsFinished());
	TestEqual(TEXT("stopped: time 0"), Playback->GetTime(), 0.0);
	TestWorld.Tick(0.5f);
	Playback->Rewind();
	TestTrue(TEXT("stopped: cue stays"), Cue->GetActorLocation().Equals(CueBeforeStop, 0.0));
	TestEqual(TEXT("stopped: no OnFinished"), Finished, 3);

	// A ball actor destroyed during playback is skipped.
	Playback->Play(Golden.Shot);
	One->Destroy();
	TestWorld.Tick(0.25f);
	Playback->Seek(1.0);
	TestTrue(TEXT("cue still moves after a ball actor went away"), Cue->GetActorLocation().Equals(CueAt(1.0), UE_KINDA_SMALL_NUMBER));

	// Missing actors: the ball is logged and left alone, the others play.
	Tables->ClearTable();
	SyncShotBalls(Tables, Trajectory);
	Cue = Tables->FindBall(TEXT("cue"));
	One = Tables->FindBall(TEXT("1"));
	if (!TestTrue(TEXT("balls again"), Cue != nullptr && One != nullptr))
	{
		return false;
	}
	One->SetActorLocation(FVector(10.0, 20.0, 3.0));
	FPtPlaybackItem Partial;
	Partial.Trajectory = Golden.Shot.Trajectory;
	Partial.BallActors.Add(TEXT("cue"), Cue);
	Playback->PlayMany({Partial});
	TestEqual(TEXT("one ball bound"), Playback->GetNumBoundBalls(), 1);
	Playback->Seek(0.4);
	TestTrue(TEXT("the bound ball moves"), Cue->GetActorLocation().Equals(CueAt(0.4), UE_KINDA_SMALL_NUMBER));
	TestTrue(TEXT("the unbound ball stays"), One->GetActorLocation().Equals(FVector(10.0, 20.0, 3.0), 0.0) && IsShown(One));

	// An item without a trajectory is skipped.
	AddExpectedMessagePlain(TEXT("has no trajectory; skipped"), ELogVerbosity::Warning);
	Playback->PlayMany({FPtPlaybackItem()});
	TestFalse(TEXT("nothing valid: no shot"), Playback->HasShot());

	// A shot of length 0 (standing still, as the viewer gets an unsimulated shot):
	// finishes on the next tick, never inside PlayMany, and then hides its flagged ball.
	TSharedPtr<const FPtTrajectory> Still = MakeTrajectory(2, 2, 0.0, 1);
	if (TestTrue(TEXT("still trajectory"), Still.IsValid()))
	{
		AActor* Plain0 = SpawnPlainActor(World);
		AActor* Plain1 = SpawnPlainActor(World);
		FPtPlaybackItem Item;
		Item.Trajectory = Still;
		Item.BallActors.Add(TEXT("b0"), Plain0);
		Item.BallActors.Add(TEXT("b1"), Plain1);
		const int32 Before = Finished;
		Playback->PlayMany({Item});
		TestEqual(TEXT("still: end 0"), Playback->GetEndTime(), 0.0);
		TestFalse(TEXT("still: not playing"), Playback->IsPlaying());
		TestEqual(TEXT("still: no OnFinished inside PlayMany"), Finished, Before);
		TestTrue(TEXT("still: both shown at t = 0"), IsShown(Plain0) && IsShown(Plain1));
		TestWorld.Tick(1.0f / 60.0f);
		TestEqual(TEXT("still: OnFinished on the first tick"), Finished, Before + 1);
		TestTrue(TEXT("still: the pocketed ball is hidden after its last sample"), IsShown(Plain0) && !IsShown(Plain1));
		Playback->Seek(0.0);
		TestTrue(TEXT("still: shown again at exactly t = 0"), IsShown(Plain1));
	}

	// A listener that starts the next shot from OnFinished (as the game flow will).
	Playback->Stop();
	Playback->OnFinished.Clear();
	int32 Replays = 0;
	Playback->OnFinished.AddLambda([Playback, &Golden, &Replays]()
	{
		if (++Replays == 1)
		{
			Playback->Play(Golden.Shot);
		}
	});
	Playback->Play(Golden.Shot);
	Playback->Seek(Playback->GetEndTime());
	TestEqual(TEXT("listener ran"), Replays, 1);
	TestTrue(TEXT("the listener's Play started from 0"), Playback->GetTime() == 0.0 && Playback->IsPlaying());
	Playback->OnFinished.Clear();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtPlaybackTickCostTest, "PoolToolUE.Playback.TickCost", PtTestFlags)

bool FPtPlaybackTickCostTest::RunTest(const FString& Parameters)
{
	using namespace PtPlaybackTestDetail;
	constexpr int32 NumBalls = 16;
	constexpr int32 NumTicks = 600;
	constexpr float Dt = 1.0f / 60.0f;
	// 10 s at 100 Hz, as a long shot (CONTRACT 4.2: about 0.5 MB with 16 balls).
	TSharedPtr<const FPtTrajectory> Trajectory = MakeTrajectory(NumBalls, 1001, 0.01);
	if (!TestTrue(TEXT("synthetic trajectory"), Trajectory.IsValid()))
	{
		return false;
	}

	// The sampling alone, for comparison.
	TArray<double> SampleSeconds;
	TArray<FPtBallPose> Poses;
	for (int32 Tick = 0; Tick < NumTicks; ++Tick)
	{
		const double Start = FPlatformTime::Seconds();
		Trajectory->SampleAll((Tick + 1) * Dt, Poses);
		SampleSeconds.Add(FPlatformTime::Seconds() - Start);
	}
	double SampleMean = 0.0;
	const FString SampleSummary = Summarize(SampleSeconds, SampleMean);
	AddInfo(TEXT("sampling 16 balls: ") + SampleSummary);
	UE_LOG(LogPoolTool, Display, TEXT("[Playback] tick cost: sampling 16 balls only: %s"), *SampleSummary);

	UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	enum class EKind : uint8
	{
		BallActor,
		MeshNoCollision,
		MeshWithCollision
	};
	for (const EKind Kind : {EKind::BallActor, EKind::MeshNoCollision, EKind::MeshWithCollision})
	{
		const TCHAR* Label = Kind == EKind::BallActor ? TEXT("APtBallActor of this tree")
			: Kind == EKind::MeshNoCollision          ? TEXT("movable sphere mesh, no collision")
														: TEXT("movable sphere mesh, default collision and overlaps");
		FPtTestWorld TestWorld;
		UWorld* World = TestWorld.Get();
		UPtPlaybackSubsystem* Playback = World->GetSubsystem<UPtPlaybackSubsystem>();
		FPtPlaybackItem Item;
		Item.Trajectory = Trajectory;
		for (int32 Ball = 0; Ball < NumBalls; ++Ball)
		{
			AActor* Actor = nullptr;
			if (Kind == EKind::BallActor)
			{
				APtBallActor* BallActor = World->SpawnActor<APtBallActor>();
				if (BallActor != nullptr)
				{
					BallActor->SetBall(FString::Printf(TEXT("b%d"), Ball), TOptional<FString>(), 0.028575);
				}
				Actor = BallActor;
			}
			else
			{
				Actor = World->SpawnActor<AActor>();
				UStaticMeshComponent* Mesh = NewObject<UStaticMeshComponent>(Actor, TEXT("Mesh"));
				Mesh->SetMobility(EComponentMobility::Movable);
				if (Sphere != nullptr)
				{
					Mesh->SetStaticMesh(Sphere);
				}
				if (Kind == EKind::MeshNoCollision)
				{
					Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
					Mesh->SetGenerateOverlapEvents(false);
				}
				Actor->SetRootComponent(Mesh);
				Mesh->RegisterComponent();
			}
			if (TestNotNull(TEXT("actor"), Actor))
			{
				Item.BallActors.Add(FString::Printf(TEXT("b%d"), Ball), Actor);
			}
		}
		Playback->PlayMany({Item});
		TestEqual(FString(Label) + TEXT(": 16 balls bound"), Playback->GetNumBoundBalls(), NumBalls);

		TArray<double> TickSeconds;
		for (int32 Tick = 0; Tick < NumTicks; ++Tick)
		{
			const double Start = FPlatformTime::Seconds();
			Playback->Tick(Dt);
			TickSeconds.Add(FPlatformTime::Seconds() - Start);
		}
		TestNearlyEqual(FString(Label) + TEXT(": played 10 s"), Playback->GetTime(), 10.0, 1e-3);
		double Mean = 0.0;
		const FString Summary = Summarize(TickSeconds, Mean);
		AddInfo(FString::Printf(TEXT("one tick, 16 balls, %s: %s"), Label, *Summary));
		UE_LOG(LogPoolTool, Display, TEXT("[Playback] tick cost: 16 balls, %s%s: %s"), Label,
			Kind != EKind::BallActor && Sphere == nullptr ? TEXT(" (engine sphere not found, mesh empty)") : TEXT(""), *Summary);
		// A loose bound (a frame at 60 Hz is 16.7 ms) that only catches a gross regression,
		// also on a machine busy with other builds.
		TestTrue(FString::Printf(TEXT("%s: mean tick %.1f us below 2000 us"), Label, Mean), Mean < 2000.0);
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
