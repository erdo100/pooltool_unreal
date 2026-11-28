// Owner: D3 (sounds). The two audio settings: sounds on or off, and the master volume.
//
// Stored in GameUserSettings.ini (section [PoolToolAudio]), beside UPtUserSettings but not
// in it, so that D3 touches no shared file. The settings menu (C7) puts a switch and a
// slider on these four functions; UPtAudioSubsystem reads them on every sound.

#pragma once

#include "CoreMinimal.h"

namespace PtAudio
{
	inline constexpr float DefaultMasterVolume = 0.8f;

	/** Sounds on (default true). */
	POOLTOOLUE_API bool IsEnabled();

	/** Master volume, 0 to 1 (default DefaultMasterVolume). */
	POOLTOOLUE_API float GetMasterVolume();

	/** bSave false keeps the value in memory only (tests). */
	POOLTOOLUE_API void SetEnabled(bool bEnabled, bool bSave = true);

	/** Clamped to 0..1. */
	POOLTOOLUE_API void SetMasterVolume(float Volume, bool bSave = true);

	/** What a sound of this schedule volume gets: 0 when off, else Volume times the master volume. */
	POOLTOOLUE_API float EffectiveVolume(float Volume);
}
