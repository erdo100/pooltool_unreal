// Owner: D3 (sounds). See Public/Audio/PtAudioSettings.h.

#include "Audio/PtAudioSettings.h"

#include "Misc/ConfigCacheIni.h"

namespace
{
	const TCHAR* Section = TEXT("PoolToolAudio");

	struct FState
	{
		bool bLoaded = false;
		bool bEnabled = true;
		float MasterVolume = PtAudio::DefaultMasterVolume;
	};

	FState& State()
	{
		static FState Instance;
		if (!Instance.bLoaded)
		{
			Instance.bLoaded = true;
			if (GConfig != nullptr)
			{
				bool bEnabled = true;
				float Volume = PtAudio::DefaultMasterVolume;
				if (GConfig->GetBool(Section, TEXT("SoundEnabled"), bEnabled, GGameUserSettingsIni))
				{
					Instance.bEnabled = bEnabled;
				}
				if (GConfig->GetFloat(Section, TEXT("MasterVolume"), Volume, GGameUserSettingsIni))
				{
					Instance.MasterVolume = FMath::Clamp(Volume, 0.0f, 1.0f);
				}
			}
		}
		return Instance;
	}

	void Save()
	{
		if (GConfig != nullptr)
		{
			GConfig->SetBool(Section, TEXT("SoundEnabled"), State().bEnabled, GGameUserSettingsIni);
			GConfig->SetFloat(Section, TEXT("MasterVolume"), State().MasterVolume, GGameUserSettingsIni);
			GConfig->Flush(false, GGameUserSettingsIni);
		}
	}
}

namespace PtAudio
{
	bool IsEnabled()
	{
		return State().bEnabled;
	}

	float GetMasterVolume()
	{
		return State().MasterVolume;
	}

	void SetEnabled(bool bEnabled, bool bSave)
	{
		State().bEnabled = bEnabled;
		if (bSave)
		{
			Save();
		}
	}

	void SetMasterVolume(float Volume, bool bSave)
	{
		State().MasterVolume = FMath::Clamp(Volume, 0.0f, 1.0f);
		if (bSave)
		{
			Save();
		}
	}

	float EffectiveVolume(float Volume)
	{
		return State().bEnabled ? FMath::Clamp(Volume, 0.0f, 1.0f) * State().MasterVolume : 0.0f;
	}
}
