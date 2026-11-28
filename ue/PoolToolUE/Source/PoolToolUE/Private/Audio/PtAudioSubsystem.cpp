// Owner: D3 (sounds). See Public/Audio/PtAudioSubsystem.h.

#include "Audio/PtAudioSubsystem.h"

#include "Audio/PtAudioSettings.h"
#include "AudioDevice.h"
#include "Components/AudioComponent.h"
#include "Core/PtLog.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/PackageName.h"
#include "Playback/PtPlaybackSubsystem.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundBase.h"

namespace
{
	/** The rolling is a quiet bed under the impacts. */
	constexpr float RollGain = 0.35f;
}

bool UPtAudioSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UPtAudioSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	// Playback exists before this one; it tells us when a shot starts.
	Collection.InitializeDependency<UPtPlaybackSubsystem>();
	if (UPtPlaybackSubsystem* Playback = GetWorld() != nullptr ? GetWorld()->GetSubsystem<UPtPlaybackSubsystem>() : nullptr)
	{
		BoundPlayback = Playback;
		StartedHandle = Playback->OnStarted.AddUObject(this, &UPtAudioSubsystem::HandlePlaybackStarted);
	}
}

void UPtAudioSubsystem::Deinitialize()
{
	if (UPtPlaybackSubsystem* Playback = BoundPlayback.Get())
	{
		Playback->OnStarted.Remove(StartedHandle);
	}
	StartedHandle.Reset();
	ClearShot();
	if (RollComponent != nullptr)
	{
		RollComponent->Stop();
		RollComponent = nullptr;
	}
	Super::Deinitialize();
}

TStatId UPtAudioSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UPtAudioSubsystem, STATGROUP_Tickables);
}

void UPtAudioSubsystem::HandlePlaybackStarted(const FPtShotData& Shot)
{
	SetShot(Shot);
}

void UPtAudioSubsystem::SetShot(const FPtShotData& Shot)
{
	Schedule = FPtAudioSchedule::Build(Shot);
	Cursor.Reset();
	NumSounded = 0;
	RollLevel = 0.0f;
	UE_LOG(LogPoolTool, Log, TEXT("[Audio] shot with %d event(s): %d sound(s) scheduled (%d before thinning)"), Shot.Header.Events.Num(),
		Schedule.GetCues().Num(), Schedule.GetUnthinnedCount());
}

void UPtAudioSubsystem::ClearShot()
{
	Schedule = FPtAudioSchedule();
	Cursor.Reset();
	RollLevel = 0.0f;
}

bool UPtAudioSubsystem::HasAudioDevice() const
{
	return GetWorld() != nullptr && GetWorld()->GetAudioDeviceRaw() != nullptr;
}

void UPtAudioSubsystem::Tick(float DeltaTime)
{
	const UPtPlaybackSubsystem* Playback = BoundPlayback.Get();
	const bool bSameShot = Playback != nullptr && Playback->HasShot() && Playback->GetItems().Num() == 1
		&& Playback->GetItems()[0].Trajectory.Get() == Schedule.GetTrajectory();
	if (!bSameShot)
	{
		if (HasShot())
		{
			ClearShot(); // another playback took over (PlayMany) or the shot was stopped
		}
		UpdateRolling();
		return;
	}

	const double Now = Playback->GetTime();
	if (!Playback->IsAutoAdvance())
	{
		Fired.Reset();
		Cursor.Time = Now; // time moves by Seek only (frame export): follow it silently
	}
	else
	{
		const double MaxStep = FMath::Max(0.25, 2.0 * DeltaTime * Playback->GetSpeed() + 0.05);
		Schedule.Advance(Cursor, Now, MaxStep, Fired, 1.01 * DeltaTime * Playback->GetSpeed());
		for (const int32 Index : Fired)
		{
			Sound(Schedule.GetCues()[Index]);
		}
	}

	RollLevel = 0.0f;
	if (Playback->IsPlaying() && Playback->IsAutoAdvance())
	{
		FVector Location;
		float Pitch;
		RollLevel = FPtAudioSchedule::RollLevel(*Schedule.GetTrajectory(), Now, Location, Pitch);
		if (RollComponent != nullptr)
		{
			RollComponent->SetWorldLocation(Location);
			RollComponent->SetPitchMultiplier(Pitch);
		}
	}
	UpdateRolling();
}

void UPtAudioSubsystem::UpdateRolling()
{
	const float Volume = PtAudio::EffectiveVolume(RollLevel * RollGain);
	if (!HasAudioDevice())
	{
		return;
	}
	if (Volume <= 0.001f)
	{
		if (RollComponent != nullptr && RollComponent->IsPlaying())
		{
			RollComponent->Stop();
		}
		return;
	}
	if (RollComponent == nullptr)
	{
		USoundBase* Loop = GetSound(EPtSoundKind::RollLoop);
		if (Loop == nullptr)
		{
			return;
		}
		RollComponent = UGameplayStatics::SpawnSoundAtLocation(GetWorld(), Loop, FVector::ZeroVector, FRotator::ZeroRotator, Volume, 1.0f, 0.0f,
			GetAttenuation(), nullptr, false);
	}
	if (RollComponent != nullptr)
	{
		RollComponent->SetVolumeMultiplier(Volume);
		if (!RollComponent->IsPlaying())
		{
			RollComponent->Play();
		}
	}
}

void UPtAudioSubsystem::Sound(const FPtSoundCue& Cue)
{
	++NumSounded;
	const float Volume = PtAudio::EffectiveVolume(Cue.Volume);
	UE_LOG(LogPoolTool, Verbose, TEXT("[Audio] %.3f s %s volume %.2f (speed %.2f m/s, master %.2f)"), Cue.Time, PtAudio::ToString(Cue.Kind), Volume,
		Cue.Speed, PtAudio::GetMasterVolume());
	OnSoundCue.Broadcast(Cue, Volume);
	if (Volume <= 0.001f || !HasAudioDevice())
	{
		return;
	}
	if (USoundBase* Wave = GetSound(Cue.Kind))
	{
		UGameplayStatics::PlaySoundAtLocation(GetWorld(), Wave, Cue.Location, FRotator::ZeroRotator, Volume, Cue.Pitch, 0.0f, GetAttenuation());
	}
}

USoundBase* UPtAudioSubsystem::GetSound(EPtSoundKind Kind)
{
	const uint8 Key = static_cast<uint8>(Kind);
	if (const TObjectPtr<USoundBase>* Found = Sounds.Find(Key))
	{
		return *Found;
	}
	if (MissingLogged.Contains(Key))
	{
		return nullptr;
	}
	const FString Path = PtAudio::GetAssetPath(Kind);
	USoundBase* Wave = nullptr;
	if (FPackageName::DoesPackageExist(Path))
	{
		Wave = LoadObject<USoundBase>(nullptr, *(Path + TEXT(".") + FPackageName::GetShortName(Path)));
	}
	if (Wave == nullptr)
	{
		MissingLogged.Add(Key);
		UE_LOG(LogPoolTool, Warning, TEXT("[Audio] %s is missing (run ue\\tools\\rebuild_assets.ps1); that sound stays silent"), *Path);
		return nullptr;
	}
	Sounds.Add(Key, Wave);
	return Wave;
}

USoundAttenuation* UPtAudioSubsystem::GetAttenuation()
{
	if (Attenuation == nullptr)
	{
		Attenuation = NewObject<USoundAttenuation>(this);
		FSoundAttenuationSettings& Settings = Attenuation->Attenuation;
		Settings.bAttenuate = true;
		Settings.bSpatialize = true;
		Settings.AttenuationShape = EAttenuationShape::Sphere;
		Settings.AttenuationShapeExtents = FVector(400.0, 0.0, 0.0); // full volume inside 4 m: a table is 2.5 m
		Settings.FalloffDistance = 1000.0f;
		Settings.DistanceAlgorithm = EAttenuationDistanceModel::Linear;
	}
	return Attenuation;
}
