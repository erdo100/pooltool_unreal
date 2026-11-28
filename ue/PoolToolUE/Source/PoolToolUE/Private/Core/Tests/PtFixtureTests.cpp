// Core tests (owner: the integrator). The golden fixtures of A3 (ue/fixtures) read through
// FPtTrajectory and compared with their .expected.json: the raw samples exactly, the
// poses at the listed times within the fixtures' tolerances (0.01 cm per axis,
// 1 - |dot| <= 1e-4), the end time, and the shot message of each fixture.

#include "Core/Tests/PtTestUtils.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Core/PtLink.h"
#include "Core/PtTrajectory.h"
#include "Dom/JsonObject.h"

namespace PtFixtureTestDetail
{
	bool ReadVector(const TSharedPtr<FJsonObject>& Json, const TCHAR* Name, int32 Count, double* Out)
	{
		const TArray<TSharedPtr<FJsonValue>>* Items = nullptr;
		if (!Json->TryGetArrayField(Name, Items) || Items->Num() != Count)
		{
			return false;
		}
		for (int32 Index = 0; Index < Count; ++Index)
		{
			Out[Index] = (*Items)[Index]->AsNumber();
		}
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtGoldenFixturesTest, "PoolToolUE.Core.Fixtures.Golden", PtTestFlags)

bool FPtGoldenFixturesTest::RunTest(const FString& Parameters)
{
	using namespace PtFixtureTestDetail;
	const TArray<FString> Names = PtTest::GoldenShotNames();
	TestTrue(TEXT("at least five golden shots in ") + PtTest::FixtureDir(), Names.Num() >= 5);
	int32 SamplesChecked = 0;
	int32 PosesChecked = 0;
	for (const FString& Name : Names)
	{
		const FString Base = PtTest::FixtureDir() + Name;
		TArray<uint8> Frame;
		FString ExpectedText;
		FString ShotText;
		if (!TestTrue(Name + TEXT(": files"), PtTest::ReadBytes(Base + TEXT(".pttr"), Frame) &&
			PtTest::ReadText(Base + TEXT(".expected.json"), ExpectedText) && PtTest::ReadText(Base + TEXT(".json"), ShotText)))
		{
			continue;
		}

		// The shot message and its frame, as the link would hand them on.
		FPtIncoming Incoming;
		FPtShot Shot;
		FString Error;
		if (!TestTrue(Name + TEXT(": shot message ") + Error, PtProtocol::Parse(ShotText, Incoming, Error) && PtProtocol::ReadBody(Incoming, Shot, Error)))
		{
			continue;
		}
		TestEqual(Name + TEXT(": binary_follows"), Incoming.Envelope.BinaryFollows, 1);
		FPtShotData Data;
		if (!TestTrue(Name + TEXT(": FPtShotData::FromShot ") + Error, FPtShotData::FromShot(Shot, Frame, Data, Error)))
		{
			continue;
		}
		const FPtTrajectory& Trajectory = *Data.Trajectory;
		TestNearlyEqual(Name + TEXT(": dt"), Trajectory.GetNominalDt(), Shot.Header.Dt, 1e-7);
		TestTrue(Name + TEXT(": playback ends at or after the last event"), Trajectory.GetEndTime() >= Shot.Header.Duration - 1e-6);

		const TSharedPtr<FJsonValue> ExpectedValue = PtTest::ParseJson(ExpectedText);
		if (!TestTrue(Name + TEXT(": expected.json is an object"), ExpectedValue.IsValid() && ExpectedValue->Type == EJson::Object))
		{
			continue;
		}
		const TSharedPtr<FJsonObject> Expected = ExpectedValue->AsObject();
		const TSharedPtr<FJsonObject> Tolerance = Expected->GetObjectField(TEXT("tolerance"));
		const double TolCm = Tolerance->GetNumberField(TEXT("position_cm"));
		const double TolRotation = Tolerance->GetNumberField(TEXT("rotation"));
		TestNearlyEqual(Name + TEXT(": t_end"), Trajectory.GetEndTime(), Expected->GetNumberField(TEXT("t_end")), 1e-9);

		const TSharedPtr<FJsonObject> Balls = Expected->GetObjectField(TEXT("balls"));
		TestEqual(Name + TEXT(": ball count"), Trajectory.NumBalls(), Balls->Values.Num());
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Entry : Balls->Values)
		{
			const FString What = Name + TEXT(" ") + Entry.Key;
			const int32 Index = Trajectory.FindBall(Entry.Key);
			if (!TestTrue(What + TEXT(": in the frame"), Index != INDEX_NONE))
			{
				continue;
			}
			const TSharedPtr<FJsonObject> Ball = Entry.Value->AsObject();
			const int32 Flags = static_cast<int32>(Ball->GetNumberField(TEXT("flags")));
			TestEqual(What + TEXT(": pocketed flag"), Trajectory.IsPocketed(Index), (Flags & 1) != 0);
			TestEqual(What + TEXT(": left-table flag"), Trajectory.LeavesTable(Index), (Flags & 2) != 0);
			TestEqual(What + TEXT(": sample count"), Trajectory.NumSamples(Index), static_cast<int32>(Ball->GetNumberField(TEXT("sample_count"))));

			// Raw samples: float32 in the frame, the same float32 widened in the JSON.
			const PoolToolCore::BallTrack& Track = Trajectory.GetCore().Balls[static_cast<std::size_t>(Index)];
			for (const TSharedPtr<FJsonValue>& SampleValue : Ball->GetArrayField(TEXT("samples")))
			{
				const TSharedPtr<FJsonObject> Sample = SampleValue->AsObject();
				const int32 SampleIndex = static_cast<int32>(Sample->GetNumberField(TEXT("index")));
				double Position[3];
				double Quaternion[4];
				if (!TestTrue(What + TEXT(": sample fields"), SampleIndex >= 0 && SampleIndex < static_cast<int32>(Track.Samples.size()) &&
					ReadVector(Sample, TEXT("position"), 3, Position) && ReadVector(Sample, TEXT("quaternion"), 4, Quaternion)))
				{
					continue;
				}
				const PoolToolCore::Sample& Got = Track.Samples[static_cast<std::size_t>(SampleIndex)];
				const bool bSame = Got.T == Sample->GetNumberField(TEXT("t")) && Got.X == Position[0] && Got.Y == Position[1] &&
					Got.Z == Position[2] && Got.QW == Quaternion[0] && Got.QX == Quaternion[1] && Got.QY == Quaternion[2] && Got.QZ == Quaternion[3];
				TestTrue(FString::Printf(TEXT("%s: sample %d bit for bit"), *What, SampleIndex), bSame);
				++SamplesChecked;
			}

			// Poses at chosen times, in Unreal's units and axes.
			for (const TSharedPtr<FJsonValue>& AtValue : Ball->GetArrayField(TEXT("at_time")))
			{
				const TSharedPtr<FJsonObject> At = AtValue->AsObject();
				const double Time = At->GetNumberField(TEXT("t"));
				const TSharedPtr<FJsonObject> Unreal = At->GetObjectField(TEXT("unreal"));
				double Location[3];
				double Quat[4];
				if (!TestTrue(What + TEXT(": at_time fields"), ReadVector(Unreal, TEXT("position_cm"), 3, Location) && ReadVector(Unreal, TEXT("quat_xyzw"), 4, Quat)))
				{
					continue;
				}
				const FPtBallPose Pose = Trajectory.Sample(Index, Time);
				const FString When = FString::Printf(TEXT("%s at t=%.6f"), *What, Time);
				TestEqual(When + TEXT(": visible"), Pose.bVisible, At->GetBoolField(TEXT("visible")));
				const double DX = FMath::Abs(Pose.Location.X - Location[0]);
				const double DY = FMath::Abs(Pose.Location.Y - Location[1]);
				const double DZ = FMath::Abs(Pose.Location.Z - Location[2]);
				if (!TestTrue(FString::Printf(TEXT("%s: location within %.3g cm (off by %.3g, %.3g, %.3g)"), *When, TolCm, DX, DY, DZ),
					DX <= TolCm && DY <= TolCm && DZ <= TolCm))
				{
					continue;
				}
				const double Dot = Pose.Rotation.X * Quat[0] + Pose.Rotation.Y * Quat[1] + Pose.Rotation.Z * Quat[2] + Pose.Rotation.W * Quat[3];
				TestTrue(FString::Printf(TEXT("%s: rotation 1 - |dot| = %.3g <= %.3g"), *When, 1.0 - FMath::Abs(Dot), TolRotation),
					1.0 - FMath::Abs(Dot) <= TolRotation);
				++PosesChecked;
			}
		}
	}
	AddInfo(FString::Printf(TEXT("%d golden shots, %d raw samples and %d poses compared"), Names.Num(), SamplesChecked, PosesChecked));
	TestTrue(TEXT("poses were compared"), PosesChecked > 100);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
