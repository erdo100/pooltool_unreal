// Owner: D3 (sounds). Plays the sounds of a shot in step with the player (C2).
//
// No registration and no caller: the subsystem listens to UPtPlaybackSubsystem::OnStarted
// (added by D3, broadcast by Play) to get the shot's events, builds the schedule
// (FPtAudioSchedule), and each tick walks it up to UPtPlaybackSubsystem::GetTime(). So
// pause (time stands still: silence), speed (time-based: same sounds, faster), seek (a
// jump: no sound for what is skipped) and rewind (the strike sounds again) all follow the
// player with nothing in C9 to wire. A playback that did not start with Play (PlayMany,
// the viewer's parallel mode) is silent.
//
// Sounds are the synthesised assets of Scripts/import_audio_sounds.py; one that is missing
// is logged once and skipped. The world needs an audio device to play (a game run with
// -NoSound has none: the cues still go through OnSoundCue, nothing is played).

#pragma once

#include "CoreMinimal.h"
#include "Audio/PtAudioSchedule.h"
#include "Subsystems/WorldSubsystem.h"

#include "PtAudioSubsystem.generated.h"

class UAudioComponent;
class USoundAttenuation;
class USoundBase;
class UPtPlaybackSubsystem;

/** A cue sounded: the cue and the volume it got (master volume applied; 0 when sounds are off). */
DECLARE_MULTICAST_DELEGATE_TwoParams(FPtOnSoundCue, const FPtSoundCue& /*Cue*/, float /*FinalVolume*/);

UCLASS()
class POOLTOOLUE_API UPtAudioSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	/** Build the schedule of this shot and start from its beginning (Playback's OnStarted calls it). */
	void SetShot(const FPtShotData& Shot);

	/** Forget the shot; the rolling falls silent. */
	void ClearShot();

	const FPtAudioSchedule& GetSchedule() const { return Schedule; }
	bool HasShot() const { return Schedule.GetTrajectory() != nullptr; }

	/** The loudness of the rolling now, 0 to 1 (0 paused, finished or without a shot), before the master volume. */
	float GetRollLevel() const { return RollLevel; }

	/** How many cues sounded since the shot was set (for tests and the log). */
	int32 GetNumSounded() const { return NumSounded; }

	/** Every cue that sounds, with its final volume; tests listen here. */
	FPtOnSoundCue OnSoundCue;

	// UWorldSubsystem
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// UTickableWorldSubsystem
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

private:
	void HandlePlaybackStarted(const FPtShotData& Shot);
	void Sound(const FPtSoundCue& Cue);
	USoundBase* GetSound(EPtSoundKind Kind);
	USoundAttenuation* GetAttenuation();
	void UpdateRolling();
	bool HasAudioDevice() const;

	FPtAudioSchedule Schedule;
	FPtAudioCursor Cursor;
	TArray<int32> Fired;
	float RollLevel = 0.0f;
	int32 NumSounded = 0;

	TWeakObjectPtr<UPtPlaybackSubsystem> BoundPlayback;
	FDelegateHandle StartedHandle;

	UPROPERTY(Transient)
	TMap<uint8, TObjectPtr<USoundBase>> Sounds;
	TSet<uint8> MissingLogged;

	UPROPERTY(Transient)
	TObjectPtr<USoundAttenuation> Attenuation;

	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> RollComponent;
};
