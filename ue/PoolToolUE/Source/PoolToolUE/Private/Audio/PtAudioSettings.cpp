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

	/** A test's own ini file instead of GameUserSettings.ini (ReloadForTests); empty in the game. */
	FString& TestIni()
	{
		static FString File;
		return File;
	}

	const TCHAR* EnabledKey = TEXT("SoundEnabled");
	const TCHAR* VolumeKey = TEXT("MasterVolume");

	FState& Instance()
	{
		static FState Value;
		return Value;
	}

	/** Read both values from the game's ini through GConfig, or from the test's file on disk. */
	void Load(FState& Out)
	{
		bool bEnabled = true;
		float Volume = PtAudio::DefaultMasterVolume;
		bool bHasEnabled = false;
		bool bHasVolume = false;
		if (!TestIni().IsEmpty())
		{
			FConfigFile File;
			File.Read(TestIni());
			bHasEnabled = File.GetBool(Section, EnabledKey, bEnabled);
			bHasVolume = File.GetFloat(Section, VolumeKey, Volume);
		}
		else if (GConfig != nullptr)
		{
			bHasEnabled = GConfig->GetBool(Section, EnabledKey, bEnabled, GGameUserSettingsIni);
			bHasVolume = GConfig->GetFloat(Section, VolumeKey, Volume, GGameUserSettingsIni);
		}
		if (bHasEnabled)
		{
			Out.bEnabled = bEnabled;
		}
		if (bHasVolume)
		{
			Out.MasterVolume = FMath::Clamp(Volume, 0.0f, 1.0f);
		}
	}

	FState& State()
	{
		FState& Instance = ::Instance();
		if (!Instance.bLoaded)
		{
			Instance.bLoaded = true;
			Load(Instance);
		}
		return Instance;
	}

	void Save()
	{
		if (!TestIni().IsEmpty())
		{
			FConfigFile File;
			File.Read(TestIni());
			File.SetBool(Section, EnabledKey, State().bEnabled);
			File.SetFloat(Section, VolumeKey, State().MasterVolume);
			File.Write(TestIni());
		}
		else if (GConfig != nullptr)
		{
			GConfig->SetBool(Section, EnabledKey, State().bEnabled, GGameUserSettingsIni);
			GConfig->SetFloat(Section, VolumeKey, State().MasterVolume, GGameUserSettingsIni);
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

	void ReloadForTests(const FString& IniPath)
	{
		TestIni() = IniPath;
		Instance() = FState();
	}

	float EffectiveVolume(float Volume)
	{
		return State().bEnabled ? FMath::Clamp(Volume, 0.0f, 1.0f) * State().MasterVolume : 0.0f;
	}
}
