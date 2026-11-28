// Owner: D4 (pocket drops and balls in the air). See PtPocketDemo.h.

#include "Table/PtPocketDemo.h"

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/RectLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Containers/Ticker.h"
#include "Core/PtLaunch.h"
#include "Core/PtLog.h"
#include "Core/PtUnits.h"
#include "Dom/JsonObject.h"
#include "Engine/RectLight.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Mock/PtMockLink.h"
#include "Playback/PtPlaybackSubsystem.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Table/PtBallActor.h"
#include "Table/PtTableActor.h"
#include "Table/PtTableDemo.h"
#include "Table/PtTableSubsystem.h"

namespace
{
	/** Frames a pose stays on screen before its log line (the renderer is a frame or two behind). */
	constexpr int32 SettleTicks = 8;
	/** Frames between the log line and the next seek (the screenshot tool captures in between). */
	constexpr int32 HoldTicks = 45;

	struct FDemoState
	{
		TWeakObjectPtr<UWorld> World;
		TWeakObjectPtr<AActor> Camera;
		TWeakObjectPtr<AActor> Light;
		TSharedPtr<const FPtTrajectory> Trajectory;
		/** The ball the camera follows (INDEX_NONE: a fixed camera) and where it stands from the ball. */
		int32 FollowIndex = INDEX_NONE;
		FVector FollowOffset = FVector::ZeroVector;
		FVector LightOffset = FVector::ZeroVector;
		TArray<double> Times;
		int32 Index = 0;
		int32 Ticks = 0;
	};

	bool ReadFixtureInfo(const FString& Name, FString& OutTable, FString& OutGameType)
	{
		FString Text;
		if (!FFileHelper::LoadFileToString(Text, *(PtLaunch::GetFixtureDir() + Name + TEXT(".json"))))
		{
			return false;
		}
		TSharedPtr<FJsonObject> Root;
		const TSharedPtr<FJsonObject>* Fixture = nullptr;
		if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root.IsValid() || !Root->TryGetObjectField(TEXT("fixture"), Fixture))
		{
			return false;
		}
		return (*Fixture)->TryGetStringField(TEXT("table"), OutTable) && (*Fixture)->TryGetStringField(TEXT("game_type"), OutGameType);
	}

	/** "a,b,c" as numbers; empty when any part is not one. */
	TArray<double> ParseNumbers(const FString& Text)
	{
		TArray<FString> Parts;
		Text.ParseIntoArray(Parts, TEXT(","));
		TArray<double> Numbers;
		for (const FString& Part : Parts)
		{
			if (!Part.TrimStartAndEnd().IsNumeric())
			{
				return TArray<double>();
			}
			Numbers.Add(FCString::Atod(*Part));
		}
		return Numbers;
	}

	/** Times that show the shot's pocket drop (around the pocket event), or its whole length. */
	TArray<double> DefaultTimes(const FPtShotData& Shot, double EndTime)
	{
		TArray<double> Times;
		for (const FPtEvent& Event : Shot.Header.Events)
		{
			if (Event.Type == TEXT("ball_pocket"))
			{
				for (const double Offset : {-0.10, -0.04, 0.02, 0.06, 0.10, 0.14})
				{
					Times.Add(FMath::Clamp(Event.Time + Offset, 0.0, EndTime));
				}
				Times.Add(EndTime);
				return Times;
			}
		}
		for (int32 Step = 1; Step <= 8; ++Step)
		{
			Times.Add(EndTime * Step / 8.0);
		}
		return Times;
	}
}

namespace PtPocketDemo
{
	void Run(UWorld& World, UPtTableSubsystem& Tables)
	{
		const TCHAR* Command = FCommandLine::Get();
		FString ShotName = TEXT("pool_pot");
		FParse::Value(Command, TEXT("-PtDemoShot="), ShotName);

		FPtShotData Shot;
		FString Error;
		FString TableName;
		FString GameType;
		PtTableDemo::FMockGame Mock;
		if (!FPtMockLink::LoadFixtureShot(ShotName, Shot, Error) || !ReadFixtureInfo(ShotName, TableName, GameType) || !PtTableDemo::LoadMockGame(Mock, Error))
		{
			UE_LOG(LogPoolTool, Error, TEXT("[Pocket] demo: %s"), *Error);
			return;
		}
		const FPtTableGeometry* Geometry = Mock.Welcome.TableGeometries.IsSet() ? Mock.Welcome.TableGeometries->Find(TableName) : nullptr;
		if (Geometry == nullptr || !Shot.IsValid())
		{
			UE_LOG(LogPoolTool, Error, TEXT("[Pocket] demo: no table %s in the mock, or no trajectory"), *TableName);
			return;
		}
		APtTableActor* Table = Tables.SpawnTable(TableName, *Geometry);
		if (Table == nullptr)
		{
			UE_LOG(LogPoolTool, Error, TEXT("[Pocket] demo: SpawnTable failed"));
			return;
		}

		// The balls of the shot, with the radius and set of the game it belongs to.
		const FPtState* State = Mock.States.Find(GameType);
		TArray<FPtShotBall> Balls;
		for (int32 Index = 0; Index < Shot.Trajectory->NumBalls(); ++Index)
		{
			FPtShotBall Ball;
			Ball.Id = Shot.Trajectory->GetBallId(Index);
			const FPtBall* Known = State != nullptr ? State->Balls.FindByPredicate([&Ball](const FPtBall& Candidate) { return Candidate.Id == Ball.Id; }) : nullptr;
			Ball.Radius = Known != nullptr ? Known->Radius : (State != nullptr ? State->BallRadius : 0.028575);
			Ball.BallSet = Known != nullptr ? Known->BallSet : (State != nullptr ? State->BallSet : TOptional<FString>());
			Balls.Add(Ball);
		}
		Tables.SpawnShotBalls(Balls, *Shot.Trajectory, 0);
		UPtPlaybackSubsystem* Playback = World.GetSubsystem<UPtPlaybackSubsystem>();
		if (Playback == nullptr)
		{
			UE_LOG(LogPoolTool, Error, TEXT("[Pocket] demo: no playback subsystem"));
			return;
		}
		Playback->Play(Shot);
		Playback->SetAutoAdvance(false);
		const double EndTime = Playback->GetEndTime();

		// What the camera looks at: the pocket a ball ends in, or a point.
		const TMap<FString, FVector> Pockets = Table->GetPocketLocations();
		FString PocketId;
		FParse::Value(Command, TEXT("-PtDemoPocket="), PocketId);
		FVector Target = FVector::ZeroVector;
		bool bHaveTarget = false;
		FVector Lowest = FVector(0.0, 0.0, 1e9);
		FVector LowestStart = FVector::ZeroVector;
		for (int32 Index = 0; Index < Shot.Trajectory->NumBalls(); ++Index)
		{
			const FVector End = Shot.Trajectory->Sample(Index, EndTime).Location;
			if (End.Z < Lowest.Z)
			{
				Lowest = End;
				LowestStart = Shot.Trajectory->Sample(Index, 0.0).Location;
			}
		}
		if (!PocketId.IsEmpty() && Pockets.Contains(PocketId))
		{
			Target = Pockets[PocketId];
			bHaveTarget = true;
		}
		else if (Pockets.Num() > 0 && Lowest.Z < -1.0)
		{
			double Nearest = 1e18;
			for (const TPair<FString, FVector>& Pocket : Pockets)
			{
				const double Distance = FVector::DistSquaredXY(Pocket.Value, Lowest);
				if (Distance < Nearest)
				{
					Nearest = Distance;
					Target = Pocket.Value;
					bHaveTarget = true;
				}
			}
		}
		FString At;
		if (FParse::Value(Command, TEXT("-PtDemoAt="), At, false))
		{
			const TArray<double> Xy = ParseNumbers(At);
			if (Xy.Num() == 2)
			{
				Target = FVector(Xy[1] * 100.0, Xy[0] * 100.0, 0.0);
				bHaveTarget = true;
			}
		}
		const FBox2D Surface = Table->GetPlayingSurface();
		const FVector2D Middle = Surface.GetCenter();
		if (!bHaveTarget)
		{
			Target = FVector(Middle.X, Middle.Y, 0.0);
		}
		Target.Z = -2.0;

		FString View = Pockets.Num() > 0 && Lowest.Z < -1.0 && Lowest.Z > -20.0 ? TEXT("pocket") : TEXT("wide");
		if (Lowest.Z <= -20.0)
		{
			View = TEXT("flight");
		}
		FParse::Value(Command, TEXT("-PtDemoView="), View);
		FString FollowId;
		FVector2D FollowPath = FVector2D::ZeroVector;
		FParse::Value(Command, TEXT("-PtDemoFollow="), FollowId);
		// Azimuth of the camera as seen from the target, elevation, distance, look-at height, fov.
		const FVector2D Inward = FVector2D(Middle.X - Target.X, Middle.Y - Target.Y).GetSafeNormal();
		double Azimuth = FMath::RadiansToDegrees(FMath::Atan2(Inward.Y, Inward.X));
		double Elevation = 32.0;
		double Distance = 55.0;
		double Fov = 50.0;
		if (View == TEXT("low"))
		{
			Elevation = 10.0;
			Distance = 45.0;
			Azimuth += 35.0;
		}
		else if (View == TEXT("wide"))
		{
			Target = FVector(Middle.X, Middle.Y, 0.0);
			Azimuth = -132.0;
			Elevation = 28.0;
			Distance = 330.0;
			Fov = 45.0;
		}
		else if (View == TEXT("flight"))
		{
			// The flight over the rail and down to the floor, seen from the side: the camera
			// stands at right angles to the ball's path, over its middle.
			const FVector2D Path(Lowest.X - LowestStart.X, Lowest.Y - LowestStart.Y);
			const FVector2D Half = 0.5 * (FVector2D(Lowest.X, Lowest.Y) + FVector2D(LowestStart.X, LowestStart.Y));
			Target = FVector(Half.X, Half.Y, 0.35 * Lowest.Z);
			Azimuth = FMath::RadiansToDegrees(FMath::Atan2(Path.Y, Path.X)) - 90.0;
			Elevation = 7.0;
			Distance = FMath::Max(220.0, 1.3 * Path.Size() + 80.0);
			Fov = 50.0;
		}
		else if (View == TEXT("top"))
		{
			Elevation = 88.0;
			Distance = 120.0;
		}
		else if (View == TEXT("air"))
		{
			// A camera that follows the ball that rises highest, from the side of its path:
			// the ball, its shadow on the cloth and the rail beside them in one picture.
			double Highest = -1e9;
			for (int32 Index = 0; Index < Shot.Trajectory->NumBalls(); ++Index)
			{
				for (int32 Step = 0; Step <= 200; ++Step)
				{
					const FVector At3 = Shot.Trajectory->Sample(Index, EndTime * Step / 200.0).Location;
					if (At3.Z > Highest)
					{
						Highest = At3.Z;
						FollowId = Shot.Trajectory->GetBallId(Index);
						FollowPath = FVector2D(Shot.Trajectory->Sample(Index, EndTime).Location - Shot.Trajectory->Sample(Index, 0.0).Location);
					}
				}
			}
			Azimuth = FMath::RadiansToDegrees(FMath::Atan2(FollowPath.Y, FollowPath.X)) - 90.0;
			Elevation = 9.0;
			Distance = 150.0;
			Fov = 50.0;
		}
		FString Cam;
		if (FParse::Value(Command, TEXT("-PtDemoCam="), Cam, false))
		{
			const TArray<double> Numbers = ParseNumbers(Cam);
			if (Numbers.Num() >= 3)
			{
				Azimuth = Numbers[0];
				Elevation = Numbers[1];
				Distance = Numbers[2];
				if (Numbers.Num() >= 4)
				{
					Target.Z = Numbers[3];
				}
				if (Numbers.Num() >= 5)
				{
					Fov = Numbers[4];
				}
			}
		}
		const double Az = FMath::DegreesToRadians(Azimuth);
		const double El = FMath::DegreesToRadians(Elevation);
		const FVector Location = Target + Distance * FVector(FMath::Cos(El) * FMath::Cos(Az), FMath::Cos(El) * FMath::Sin(Az), FMath::Sin(El));
		const FVector Forward = (Target - Location).GetSafeNormal();
		const FRotator Rotation = FMath::Abs(Forward.Z) > 0.99 ? FRotationMatrix::MakeFromXZ(Forward, FVector::YAxisVector).Rotator() : Forward.Rotation();
		FActorSpawnParameters Parameters;
		Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		if (Location.Z > Geometry->LightsHeight * PoolToolCore::CentimetresPerMetre - 5.0)
		{
			Table->SetLampVisible(false);
		}
		TSharedRef<FDemoState> Steps = MakeShared<FDemoState>();
		Steps->Trajectory = Shot.Trajectory;
		Steps->FollowIndex = FollowId.IsEmpty() ? INDEX_NONE : Shot.Trajectory->FindBall(FollowId);
		Steps->FollowOffset = Location - Target;
		ACameraActor* Camera = World.SpawnActor<ACameraActor>(Location, Rotation, Parameters);
		Steps->Camera = Camera;
		if (Camera != nullptr)
		{
			Camera->GetCameraComponent()->SetFieldOfView(static_cast<float>(Fov));
			Camera->GetCameraComponent()->SetConstraintAspectRatio(false);
			if (APlayerController* Controller = World.GetFirstPlayerController())
			{
				Controller->SetViewTarget(Camera);
			}
		}

		// The level's light (D2) shows the cups as they are. -PtDemoFrontLight adds, as in the
		// table demo, a light from the camera's side without shadows and a stronger sky, to see
		// into a pocket from low down.
		if (FParse::Param(Command, TEXT("PtDemoFrontLight")))
		{
			for (TActorIterator<AActor> It(&World); It; ++It)
			{
				if (It->ActorHasTag(TEXT("PtSkyLight")))
				{
					if (USkyLightComponent* Sky = It->FindComponentByClass<USkyLightComponent>())
					{
						Sky->SetIntensity(Sky->Intensity * 3.0f);
					}
				}
			}
			const FVector LightAt = Target + 0.8 * (Location - Target) + FVector(0.0, 0.0, 40.0);
			if (ARectLight* Front = World.SpawnActor<ARectLight>(LightAt, (Target - LightAt).Rotation(), Parameters))
			{
				URectLightComponent* Light = Front->RectLightComponent;
				Light->SetMobility(EComponentMobility::Movable);
				Light->SetIntensity(1500.0f);
				Light->SetSourceWidth(120.0f);
				Light->SetSourceHeight(80.0f);
				Light->SetAttenuationRadius(1500.0f);
				Light->SetCastShadows(false);
				Light->SetLightColor(FLinearColor(1.0f, 0.96f, 0.9f));
				Steps->Light = Front;
				Steps->LightOffset = LightAt - Location;
			}
		}

		// The steps: seek, let the picture settle, log, hold.
		Steps->World = &World;
		FString TimesText;
		if (FParse::Value(Command, TEXT("-PtDemoTimes="), TimesText, false))
		{
			Steps->Times = ParseNumbers(TimesText);
		}
		if (Steps->Times.IsEmpty())
		{
			Steps->Times = DefaultTimes(Shot, EndTime);
		}
		UE_LOG(LogPoolTool, Log, TEXT("[Pocket] demo: shot %s on %s, view %s at %s, %d times, end %.3f s"), *ShotName, *TableName, *View, *Target.ToString(), Steps->Times.Num(), EndTime);
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Steps](float) -> bool {
			UWorld* StepWorld = Steps->World.Get();
			UPtPlaybackSubsystem* Player = StepWorld != nullptr ? StepWorld->GetSubsystem<UPtPlaybackSubsystem>() : nullptr;
			if (Player == nullptr)
			{
				return false;
			}
			if (Steps->Index >= Steps->Times.Num())
			{
				UE_LOG(LogPoolTool, Log, TEXT("[Pocket] demo done"));
				return false;
			}
			if (Steps->Ticks == 0)
			{
				Player->Seek(Steps->Times[Steps->Index]);
				if (Steps->FollowIndex != INDEX_NONE && Steps->Trajectory.IsValid() && Steps->Camera.IsValid())
				{
					// The camera keeps its direction and distance and looks at the ball, a little
					// lower, so that the cloth under it is in the picture too.
					FVector Ball = Steps->Trajectory->Sample(Steps->FollowIndex, Steps->Times[Steps->Index]).Location;
					Ball.Z = FMath::Max(0.5 * Ball.Z, -10.0);
					const FVector Place = Ball + Steps->FollowOffset;
					Steps->Camera->SetActorLocationAndRotation(Place, (Ball - Place).Rotation());
					if (Steps->Light.IsValid())
					{
						Steps->Light->SetActorLocationAndRotation(Place + Steps->LightOffset, (Ball - (Place + Steps->LightOffset)).Rotation());
					}
				}
			}
			++Steps->Ticks;
			if (Steps->Ticks == SettleTicks)
			{
				UE_LOG(LogPoolTool, Log, TEXT("[Pocket] frame %d t=%.3f"), Steps->Index + 1, Steps->Times[Steps->Index]);
			}
			else if (Steps->Ticks >= SettleTicks + HoldTicks)
			{
				++Steps->Index;
				Steps->Ticks = 0;
			}
			return true;
		}));
	}
}
