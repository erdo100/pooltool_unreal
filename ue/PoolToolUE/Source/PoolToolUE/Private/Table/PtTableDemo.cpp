// Owner: C3 (tables and balls). See PtTableDemo.h.

#include "Table/PtTableDemo.h"

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/RectLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/RectLight.h"
#include "Core/PtLaunch.h"
#include "Core/PtLog.h"
#include "Dom/JsonObject.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Table/PtCaromStyle.h"
#include "Table/PtTableActor.h"
#include "Table/PtTableMaterials.h"
#include "Table/PtTableSubsystem.h"

namespace PtTableDemo
{
	bool LoadMockGame(FMockGame& Out, FString& OutError)
	{
		const FString Path = FPaths::Combine(PtLaunch::GetFixtureDir(), TEXT("protocol"), TEXT("mock_game.json"));
		FString Text;
		if (!FFileHelper::LoadFileToString(Text, *Path))
		{
			OutError = FString::Printf(TEXT("cannot read %s"), *Path);
			return false;
		}
		TSharedPtr<FJsonObject> Root;
		if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root.IsValid())
		{
			OutError = FString::Printf(TEXT("%s is not a JSON object"), *Path);
			return false;
		}
		const TSharedPtr<FJsonObject>* Welcome = nullptr;
		if (!Root->TryGetObjectField(TEXT("welcome"), Welcome) || !FPtWelcome::FromJson(**Welcome, Out.Welcome, OutError))
		{
			OutError = FString::Printf(TEXT("%s: welcome: %s"), *Path, *OutError);
			return false;
		}
		const TSharedPtr<FJsonObject>* States = nullptr;
		if (Root->TryGetObjectField(TEXT("states"), States))
		{
			for (const TPair<FString, TSharedPtr<FJsonValue>>& Entry : (*States)->Values)
			{
				FPtState State;
				FString Error;
				if (Entry.Value.IsValid() && Entry.Value->Type == EJson::Object && FPtState::FromJson(*Entry.Value->AsObject(), State, Error))
				{
					Out.States.Add(Entry.Key, MoveTemp(State));
				}
			}
		}
		return true;
	}

	bool ViewFor(const FString& View, const FBox& Bounds, double FloorZ, FVector& OutLocation, FVector& OutTarget, double& OutFov)
	{
		const FVector Centre = Bounds.GetCenter();
		const FVector Half = Bounds.GetExtent();
		double Azimuth = -132.0;
		double Elevation = 15.0;
		double Distance = 3.25 * Half.X;
		OutFov = 45.0;
		OutTarget = FVector(Centre.X, Centre.Y, 0.36 * FloorZ);
		if (View == TEXT("corner"))
		{
		}
		else if (View == TEXT("side"))
		{
			Azimuth = -90.0;
			Elevation = 9.0;
			Distance = 3.5 * Half.X;
			OutTarget.Z = 0.38 * FloorZ;
		}
		else if (View == TEXT("end"))
		{
			Azimuth = 180.0;
			Elevation = 13.0;
			Distance = 3.0 * Half.X;
			OutTarget.Z = 0.35 * FloorZ;
		}
		else if (View == TEXT("top"))
		{
			Elevation = 89.0;
			Azimuth = -90.0;
			Distance = 3.1 * Half.X;
			OutTarget.Z = 0.0;
		}
		else if (View == TEXT("close"))
		{
			OutTarget = FVector(Bounds.Min.X + 14.0, Bounds.Min.Y + 14.0, -2.0);
			Azimuth = -140.0;
			Elevation = 34.0;
			Distance = 85.0;
			OutFov = 50.0;
		}
		else if (View == TEXT("low"))
		{
			Azimuth = -122.0;
			Elevation = 2.0;
			Distance = 2.45 * Half.X;
			OutTarget.Z = 0.42 * FloorZ;
		}
		else if (View == TEXT("lamp"))
		{
			Azimuth = -110.0;
			Elevation = 10.0;
			Distance = 3.3 * Half.X;
			OutTarget.Z = 75.0;
			OutFov = 52.0;
		}
		else
		{
			return false;
		}
		const double Az = FMath::DegreesToRadians(Azimuth);
		const double El = FMath::DegreesToRadians(Elevation);
		OutLocation = OutTarget + Distance * FVector(FMath::Cos(El) * FMath::Cos(Az), FMath::Cos(El) * FMath::Sin(Az), FMath::Sin(El));
		return true;
	}

	void Run(UWorld& World, UPtTableSubsystem& Tables)
	{
		const TCHAR* Command = FCommandLine::Get();
		FString TableName = TEXT("BILLIARD_WIP");
		FParse::Value(Command, TEXT("-PtDemoTable="), TableName);
		FString Style;
		if (FParse::Value(Command, TEXT("-PtDemoStyle="), Style))
		{
			Tables.SetCaromStyle(FName(*Style));
		}
		FString Cloth;
		if (FParse::Value(Command, TEXT("-PtDemoCloth="), Cloth))
		{
			Tables.SetCaromCloth(FName(*Cloth));
		}
		FString View = TEXT("corner");
		FParse::Value(Command, TEXT("-PtDemoView="), View);

		FMockGame Mock;
		FString Error;
		if (!LoadMockGame(Mock, Error))
		{
			UE_LOG(LogPoolTool, Error, TEXT("[Table] demo: %s"), *Error);
			return;
		}
		const FPtTableGeometry* Geometry = Mock.Welcome.TableGeometries.IsSet() ? Mock.Welcome.TableGeometries->Find(TableName) : nullptr;
		if (Geometry == nullptr)
		{
			UE_LOG(LogPoolTool, Error, TEXT("[Table] demo: the mock has no table %s"), *TableName);
			return;
		}
		APtTableActor* Table = Tables.SpawnTable(TableName, *Geometry);
		if (Table == nullptr)
		{
			UE_LOG(LogPoolTool, Error, TEXT("[Table] demo: SpawnTable failed"));
			return;
		}

		// The balls of a game played on this table (three-cushion first for the carom table).
		const FPtState* State = nullptr;
		for (const TCHAR* GameType : {TEXT("THREECUSHION"), TEXT("NINEBALL"), TEXT("EIGHTBALL"), TEXT("SNOOKER"), TEXT("SUMTOTHREE")})
		{
			const FPtState* Candidate = Mock.States.Find(GameType);
			if (Candidate != nullptr && Candidate->TableName == TableName)
			{
				State = Candidate;
				break;
			}
		}
		if (State != nullptr)
		{
			Tables.SyncBalls(State->Balls);
		}

		// The room for the demo only (D2 owns the real light and room): a dark floor, the
		// lamp a little softer and a front light, as in a product photo, so that apron and
		// base read as well as the cloth.
		for (TActorIterator<AActor> It(&World); It; ++It)
		{
			if (It->ActorHasTag(TEXT("PtFloor")))
			{
				if (UStaticMeshComponent* Floor = It->FindComponentByClass<UStaticMeshComponent>())
				{
					Floor->SetMaterial(0, PtTableMaterials::Make(Floor, FPtSurfaceLook::Paint(FLinearColor::FromSRGBColor(FColor(46, 40, 36)), 0.85f)));
				}
			}
			else if (It->ActorHasTag(TEXT("PtLamp")))
			{
				if (URectLightComponent* Lamp = It->FindComponentByClass<URectLightComponent>())
				{
					Lamp->SetIntensity(Lamp->Intensity * 0.55f);
				}
			}
			else if (It->ActorHasTag(TEXT("PtSkyLight")))
			{
				if (USkyLightComponent* Sky = It->FindComponentByClass<USkyLightComponent>())
				{
					Sky->SetIntensity(Sky->Intensity * 3.5f);
				}
			}
		}

		// The camera.
		const FPtTableBox& Box = Geometry->Box;
		const double Cm = PoolToolCore::CentimetresPerMetre;
		const FBox Bounds(FVector(Box.YMin * Cm, Box.XMin * Cm, Box.Floor * Cm), FVector(Box.YMax * Cm, Box.XMax * Cm, Box.Top * Cm));
		FVector Location;
		FVector Target;
		double Fov = 45.0;
		if (!ViewFor(View, Bounds, Box.Floor * Cm, Location, Target, Fov))
		{
			UE_LOG(LogPoolTool, Warning, TEXT("[Table] demo: unknown view %s, using corner"), *View);
			ViewFor(TEXT("corner"), Bounds, Box.Floor * Cm, Location, Target, Fov);
		}
		const FVector Forward = (Target - Location).GetSafeNormal();
		const FRotator Rotation = FMath::Abs(Forward.Z) > 0.99 ? FRotationMatrix::MakeFromXZ(Forward, FVector::YAxisVector).Rotator() : Forward.Rotation();
		if (Location.Z > Geometry->LightsHeight * Cm - 5.0)
		{
			Table->SetLampVisible(false); // the camera is above the lamp
		}
		FActorSpawnParameters Parameters;
		Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		ACameraActor* Camera = World.SpawnActor<ACameraActor>(Location, Rotation, Parameters);
		if (Camera != nullptr)
		{
			Camera->GetCameraComponent()->SetFieldOfView(static_cast<float>(Fov));
			Camera->GetCameraComponent()->SetConstraintAspectRatio(false);
			if (APlayerController* Controller = World.GetFirstPlayerController())
			{
				Controller->SetViewTarget(Camera);
			}
		}
		// The front light: from the camera's side, lower, aimed at apron and base.
		const FVector LightAt(Location.X, Location.Y, FMath::Clamp(0.5 * Location.Z, 30.0, 120.0));
		const FVector Aim(Target.X, Target.Y, 0.5 * Box.Floor * Cm);
		if (ARectLight* Front = World.SpawnActor<ARectLight>(LightAt, (Aim - LightAt).Rotation(), Parameters))
		{
			URectLightComponent* Light = Front->RectLightComponent;
			Light->SetMobility(EComponentMobility::Movable);
			Light->SetIntensity(2500.0f);
			Light->SetSourceWidth(260.0f);
			Light->SetSourceHeight(140.0f);
			Light->SetAttenuationRadius(1200.0f);
			// A fill light: no shadows (its virtual shadow map hung the GPU now and then).
			Light->SetCastShadows(false);
			Light->SetLightColor(FLinearColor(1.0f, 0.96f, 0.9f));
			UE_LOG(LogPoolTool, Log, TEXT("[Table] demo: front light at %s towards %s, %.0f %s, visible %d"), *LightAt.ToString(), *Aim.ToString(), Light->Intensity,
				*StaticEnum<ELightUnits>()->GetNameStringByValue(static_cast<int64>(Light->IntensityUnits)), Light->IsVisible() ? 1 : 0);
		}
		else
		{
			UE_LOG(LogPoolTool, Warning, TEXT("[Table] demo: no front light"));
		}
		// The fill light from the camera's side too (a directional light reaches under the frame).
		for (TActorIterator<AActor> It(&World); It; ++It)
		{
			if (It->ActorHasTag(TEXT("PtFill")))
			{
				It->SetActorRotation((Aim - LightAt).GetSafeNormal().Rotation() + FRotator(-12.0, 0.0, 0.0));
				if (UDirectionalLightComponent* Fill = It->FindComponentByClass<UDirectionalLightComponent>())
				{
					Fill->SetIntensity(Fill->Intensity * 4.0f);
				}
			}
		}
		UE_LOG(LogPoolTool, Log, TEXT("[Table] demo: %s, style %s (%s), cloth %s, view %s, %d balls"), *TableName, *Tables.GetCaromStyle().ToString(),
			*Tables.GetCaromStyleDisplayName(Tables.GetCaromStyle()), *Tables.GetEffectiveCaromCloth().ToString(), *View, Tables.GetBalls().Num());
		UE_LOG(LogPoolTool, Log, TEXT("[Table] demo ready"));
	}
}
